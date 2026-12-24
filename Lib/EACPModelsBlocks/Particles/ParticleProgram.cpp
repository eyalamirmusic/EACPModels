#include "ParticleProgram.h"

#include "../Program/VectorPacking.h"
#include "ParticleKernel.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr const char* lightPlaceNames[] = {
    "lightPlace0", "lightPlace1", "lightPlace2", "lightPlace3"};
constexpr const char* lightRadianceNames[] = {
    "lightRadiance0", "lightRadiance1", "lightRadiance2", "lightRadiance3"};

// Thinner than this many pixels, a particle is drawn this wide and fainter,
// so rain does not break up into dots.
constexpr auto leastPixels = 0.7f;

// Henyey-Greenstein, scaled so that no scattering bias gives 1.
Float scatteringToward(const Float& cosine, const Float& bias)
{
    auto squared = bias * bias;
    auto base = max(1.f + squared - 2.f * bias * cosine, 1e-3f);
    return (1.f - squared) / (base * sqrt(base));
}
} // namespace

ParticleProgram::ParticleProgram()
{
    noise.sampling = {TextureFilter::Linear, TextureAddressMode::Repeat};
    viewDepth.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    depthBuffer.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
}

void ParticleProgram::reflectMembers(ShaderVisitor& visitor)
{
    // First, for texture slot 0: the vertex stage reads it, and the iOS
    // simulator ignores a vertex sampler's comparison in any other slot.
    sunShadow.visit(visitor);
    EACP_GPU_FIELDS(visitor,
                    records,
                    firstSerial,
                    capacity,
                    seed,
                    shape,
                    hasSupplied,
                    recordStride,
                    viewProjection,
                    eye,
                    forward,
                    right,
                    up,
                    sunTravel,
                    sunRadiance,
                    ambient)
    EACP_GPU_FIELDS(visitor,
                    followExtent,
                    followCentre,
                    motion,
                    size,
                    colourAtBirth,
                    colourAtDeath,
                    life,
                    glow,
                    blending,
                    wisp,
                    noise,
                    viewDepth,
                    depthBuffer,
                    viewDepthChannel,
                    depthSource)

    for (int index = 0; index < maxParticleSystemLights; ++index)
    {
        visitor(lightPlaceNames[index], lightPlaces[index]);
        visitor(lightRadianceNames[index], lightRadiances[index]);
    }

    shelter.visit(visitor);
    EACP_GPU_FIELDS(visitor, shelterHeights)
}

void ParticleProgram::setSettings(const ParticleSettings& settings,
                                  int capacityToUse)
{
    capacity = static_cast<std::uint32_t>(capacityToUse);
    seed = settings.seed;
    shape = static_cast<std::uint32_t>(settings.shape);
    hasSupplied = settings.suppliedBirths ? 1u : 0u;
    recordStride = static_cast<std::uint32_t>(recordsPerParticleOf(settings));

    auto wraps = settings.followsCamera && !settings.areas.empty();
    auto extent = wraps ? settings.areas[0].halfExtent : Vec3 {1.f, 1.f, 1.f};
    followExtent = Vec4 {std::max(extent.x, 1e-2f),
                         std::max(extent.y, 1e-2f),
                         std::max(extent.z, 1e-2f),
                         wraps ? 1.f : 0.f};
    motion = Vec4 {settings.floor.value_or(0.f),
                   settings.floor.has_value() ? 1.f : 0.f,
                   settings.spin,
                   settings.streakSeconds};
    size = Vec4 {settings.sizeAtBirth,
                 settings.sizeAtDeath,
                 settings.sizeVariation,
                 settings.brightnessVariation};
    colourAtBirth = settings.colourAtBirth;
    colourAtDeath = settings.colourAtDeath;
    life = Vec4 {settings.colourOverLife,
                 std::max(settings.fadeIn, 1e-4f),
                 std::max(settings.fadeOut, 1e-4f),
                 std::max(settings.nearFade, 1e-4f)};
    glow = Vec4 {settings.emission,
                 settings.lighting,
                 settings.blinkRate,
                 settings.blinkRate > 0.f ? settings.blinkDepth : 0.f};
    blending = Vec4 {std::max(settings.softDistance, 1e-4f),
                     settings.additive,
                     std::clamp(settings.forwardScattering, -0.95f, 0.95f),
                     settings.heightScale};
    wisp = Vec4 {std::clamp(settings.raggedness, 0.f, 1.f),
                 std::max(settings.stretchSeconds, 0.f),
                 std::clamp(settings.shadowing, 0.f, 1.f),
                 0.f};
    shelter.set(settings.shape == ParticleShape::Crown ? nullptr : settings.shelter);
}

Bool ParticleProgram::isShape(ParticleShape wanted)
{
    return shape == static_cast<unsigned>(wanted);
}

Float ParticleProgram::blinkOf(const UInt& serial, const Float& seconds)
{
    auto chance = particleRandom(serial, seed, ParticleDraw::Blink);
    auto phase = fract(seconds * glow.z() * (0.65f + 0.7f * chance) + chance * 7.f);
    auto flash = smoothstep(0.f, 0.16f, phase) * exp(phase * -4.2f) * 1.9f;
    return mix(1.f, min(flash, 1.f), glow.w());
}

Float3 ParticleProgram::lightAt(const Float3& place,
                                const Float3& toEye,
                                const Float3& normal,
                                const Float& sunShare)
{
    auto isLeaf = isShape(ParticleShape::Leaf);
    auto bias = blending.z();

    // A leaf reflects on the side that is lit and lets some light through.
    auto received = [&](const Float3& travel)
    {
        auto facing = dot(normal, travel) * -1.f;
        auto sameSide = facing * dot(normal, toEye) > 0.f;
        auto leaf = abs(facing) * select(sameSide, 1.f, 0.55f);
        return select(isLeaf, leaf, scatteringToward(dot(travel, toEye), bias));
    };

    auto light =
        ambient.xyz() + sunRadiance.xyz() * (received(sunTravel.xyz()) * sunShare);

    for (int index = 0; index < maxParticleSystemLights; ++index)
    {
        auto between = place - lightPlaces[index].xyz();
        auto squared = dot(between, between);
        auto range = max(lightPlaces[index].w(), 1e-3f);
        auto share = squared / (range * range);
        auto window = clamp(1.f - share * share, 0.f, 1.f);
        auto fade = window * window / max(squared, 0.04f);
        auto travel = between / max(sqrt(squared), 1e-3f);
        light = light + lightRadiances[index].xyz() * (fade * received(travel));
    }

    return light;
}

// Never under the centre, and lifted toward the sun: what a large particle
// has below the ground it is born on is in the ground's shadow.
Float ParticleProgram::sunShareAt(const Float3& centre,
                                  const Float3& offset,
                                  const Float& drawnSize,
                                  const Bool& isDrawn)
{
    constexpr auto spread = 0.6f;
    constexpr auto lift = 0.3f;
    auto aside = offset * spread;
    auto place = centre + float3(aside.x(), abs(aside.y()), aside.z())
                 - sunTravel.xyz() * (drawnSize * lift);
    auto share = var(constant(1.f));
    auto lookUp = [&]
    { share = mix(1.f, sampleShadowInAir(*this, sunShadow, place), wisp.z()); };
    ifThen(wisp.z() > 0.f && isDrawn, lookUp);

    // A ragged puff is thick enough to shade its own far side.
    auto sunward = clamp(dot(offset, sunTravel.xyz()) * -1.f / drawnSize, -1.f, 1.f);
    auto ownShade = max(1.f + wisp.x() * 0.6f * sunward, 0.1f);
    return share.get() * ownShade;
}

Float ParticleProgram::sceneDepthAt(const Float2& pixel)
{
    auto uv = clamp(pixel * float2(right.w(), up.w()), 0.f, 0.99999f);
    auto depth = var(constant(1e9f));

    auto texelIn = [&](const auto& extent) { return toUInt(uv * toFloat(extent)); };
    auto readView = [&]
    {
        auto texel = load(viewDepth, texelIn(dimensions(viewDepth)), 0);
        depth = dot(texel, viewDepthChannel);
    };
    auto readBuffer = [&]
    {
        auto stored = load(depthBuffer, texelIn(dimensions(depthBuffer)), 0);
        depth = depthSource.z() / min(depthSource.y() + stored, -1e-6f);
    };

    ifThen(depthSource.x() > 1.5f,
           readBuffer,
           [&] { ifThen(depthSource.x() > 0.5f, readView); });
    return depth.get();
}

Float2 ParticleProgram::turnedCorner(const Look& look)
{
    auto upright = look.corner * float2(constant(1.f), blending.w());
    return float2(upright.x() * cos(look.turn) - upright.y() * sin(look.turn),
                  upright.x() * sin(look.turn) + upright.y() * cos(look.turn));
}

Float2 ParticleProgram::raggedPuffProfile(const Look& look)
{
    auto turned = turnedCorner(look);
    auto offset = float2(look.random * 7.3f, look.random * 3.1f);
    auto broad = sampleLevel(noise, turned * 0.09f + offset + look.age * 0.03f, 0.f);
    auto warped = turned * 0.23f + offset * 1.7f - look.age * 0.05f
                  + (broad.xy() - 0.5f) * 0.3f;
    auto fine = sampleLevel(noise, warped, 0.f);

    // Each narrower one way than the other, and dented by the broad noise.
    auto narrowing = 1.f + wisp.x() * 0.9f * fract(look.random * 13.7f);
    auto shaped = float2(turned.x(), turned.y() * narrowing)
                  + (broad.xy() - 0.5f) * (wisp.x() * 1.3f);
    auto body = max(1.f - dot(shaped, shaped), 0.f);
    auto inside = max(1.f - dot(look.corner, look.corner), 0.f);

    // The older, the more of its thin parts are gone.
    auto wisps = broad.x() * 0.4f + fine.x() * 0.4f + fine.y() * 0.2f;
    auto eaten = wisp.x() * (0.55f + 0.5f * look.age) * (1.f - wisps);
    auto density = clamp((body - eaten) * 1.5f, 0.f, 1.f);
    auto edge = min(inside * 2.5f, 1.f);
    return float2(density * edge, 0.45f + wisps * 1.1f);
}

Float2 ParticleProgram::puffProfile(const Look& look)
{
    auto radius = length(look.corner);
    auto turned = turnedCorner(look);
    auto offset = float2(look.random * 7.3f, look.random * 3.1f);
    auto broad = sampleLevel(noise, turned * 0.1f + offset + look.age * 0.04f, 0.f);
    auto warped = turned * 0.21f + offset * 1.7f - look.age * 0.06f
                  + (broad.xy() - 0.5f) * 0.2f;
    auto fine = sampleLevel(noise, warped, 0.f);

    // Wisps in the middle, and nothing hard where the puff ends.
    auto body = max(1.f - radius * radius, 0.f);
    auto wisps = broad.x() * 0.5f + fine.x() * 0.35f + fine.y() * 0.15f;
    auto cut = smoothstep(0.3f, 0.78f, wisps + body * 0.16f - 0.04f);
    return float2(cut * body * body, 0.85f + broad.x() * 0.3f);
}

Float2 ParticleProgram::crownProfile(const Look& look)
{
    // From the foot of the crown, up to 2.
    auto height = look.corner.y() + 1.f;
    auto across = look.corner.x();
    auto age = look.age;
    auto rise = 4.f * age * (1.f - age);

    // Water leaves the foot in threads, each thrown a different way and as
    // far as the noise says.
    auto spread = max(0.35f + age * 0.75f, 0.05f);
    auto bearing = atan2(across, height + 0.12f) / spread;
    auto distance = length(float2(across, height));
    auto along = float2(bearing * 0.16f + look.random * 9.7f, look.random * 4.3f);
    auto throwing = sampleLevel(noise, along, 0.f);
    auto thread = sampleLevel(noise, along * 2.3f + 0.31f, 0.f);
    auto reach = rise * (0.25f + 1.9f * max(throwing.x() - 0.25f, 0.f));
    auto threads = smoothstep(0.38f, 0.72f, thread.y() + thread.x() * 0.3f - 0.1f);
    auto spray = (1.f - smoothstep(reach * 0.35f, max(reach, 1e-3f), distance))
                 * (0.25f + 0.75f * threads)
                 * max(1.f - bearing * bearing * 0.7f, 0.f);

    auto drops = constant(0.f);

    for (int index = 0; index < 4; ++index)
    {
        auto number = static_cast<float>(index) + 1.f;
        auto chance = fract(sin(look.random * 91.7f * number + number) * 437.5f);
        auto other = fract(chance * 37.3f + number * 0.61f);
        auto place = float2((chance * 2.f - 1.f) * (0.15f + age * 0.85f),
                            (0.6f + other * 1.1f) * rise + 0.03f);
        auto apart = length(float2(across, height) - place);
        auto radius = 0.03f + 0.03f * other;
        auto blur = max(look.pixel, 0.02f);
        drops = max(drops, 1.f - smoothstep(radius - blur, radius + blur, apart));
    }

    return float2(max(spray, drops * 0.85f), 1.f + drops * 0.4f);
}

Float2 ParticleProgram::leafProfile(const Look& look)
{
    auto x = look.corner.x();
    auto y = look.corner.y();
    auto outline = 0.52f * (1.f - y * y) * (1.f - 0.35f * y);
    auto edge = outline - abs(x);
    auto stem = (1.f - smoothstep(0.03f, 0.06f, abs(x)))
                * (1.f - smoothstep(-0.8f, -0.7f, y));
    auto blade = smoothstep(0.f, max(look.pixel * 1.5f, 0.05f), edge);
    auto vein = 1.f - smoothstep(0.f, 0.05f, abs(x));
    auto ribs = 0.5f + 0.5f * cos((y + abs(x) * 0.9f) * 24.f);
    return float2(max(blade, stem), 0.86f + ribs * 0.14f - vein * 0.25f);
}

Float2 ParticleProgram::profileOf(const Look& look)
{
    auto profile = var(float2(constant(0.f), 1.f));
    auto radius = length(look.corner);
    auto inside = clamp(1.f - radius, 0.f, 1.f);

    auto disc = [&]
    { profile = float2(inside * inside * (3.f - 2.f * inside), constant(1.f)); };
    auto spark = [&]
    {
        auto core = 1.f - smoothstep(0.02f, max(look.pixel * 1.6f, 0.18f), radius);
        auto halo = inside * inside * inside * inside * 0.2f;
        profile = float2(max(core, halo), constant(1.f));
    };
    auto streak = [&]
    {
        auto across = 1.f - look.corner.x() * look.corner.x();
        auto y = look.corner.y();
        auto along = smoothstep(-1.f, 0.3f, y) * (1.f - smoothstep(0.75f, 1.f, y));
        profile = float2(across * along, constant(1.f));
    };

    ifThen(isShape(ParticleShape::SoftDisc), disc);
    ifThen(isShape(ParticleShape::Glow), spark);
    ifThen(isShape(ParticleShape::Streak), streak);
    ifThen(isShape(ParticleShape::Puff) && radius < 1.f && look.clearance > 0.f,
           [&]
           {
               ifThen(
                   wisp.x() > 0.f,
                   [&] { profile = raggedPuffProfile(look); },
                   [&] { profile = puffProfile(look); });
           });
    ifThen(isShape(ParticleShape::Crown), [&] { profile = crownProfile(look); });
    ifThen(isShape(ParticleShape::Leaf), [&] { profile = leafProfile(look); });
    return profile.get();
}

void ParticleProgram::define()
{
    auto corner = vertexInput(&ParticleSystemCorner::position);
    auto serial = firstSerial + instanceId();
    auto slot = (serial % capacity) * recordStride;
    auto place = records.read4(slot);
    auto moving = records.read4(slot + 1u);

    auto isSupplied = hasSupplied > 0u;
    // Both stay on the particle's own first record where nothing was supplied.
    auto scales = records.read4(slot + hasSupplied * 2u);
    auto plane = records.read4(slot + hasSupplied * 3u);
    auto own = select(isSupplied, scales, float4(constant(1.f), 1.f, 0.f, 1.f));
    auto level = select(
        isSupplied, plane, float4(constant(0.f), 0.f, motion.x(), motion.y()));
    auto identity = serial * (1u - hasSupplied) + toUInt(own.z());
    auto draw = [&](ParticleDraw which)
    { return particleRandom(identity, seed, which); };

    auto sinceStep = eye.w();
    auto velocity = moving.xyz();
    auto seconds = place.w() + sinceStep;
    auto age = seconds / max(moving.w(), 1e-4f);

    auto carried = place.xyz() + velocity * sinceStep;
    auto ground = level.x() * carried.x() + level.y() * carried.z() + level.z();
    auto landed =
        float3(carried.x(),
               select(level.w() > 0.5f, max(carried.y(), ground), carried.y()),
               carried.z());
    auto box = followExtent.xyz() * 2.f;
    auto wrapped =
        landed
        - box * floor((landed - followCentre.xyz() + followExtent.xyz()) / box);
    auto centre = select(followExtent.w() > 0.5f, wrapped, landed);

    auto fromEye = centre - eye.xyz();
    auto depth = dot(fromEye, forward.xyz());
    auto toEye = fromEye * (-1.f / max(length(fromEye), 1e-4f));

    auto ownSize = mix(size.x(), size.y(), clamp(age, 0.f, 1.f))
                   * (1.f + size.z() * (draw(ParticleDraw::Size) * 2.f - 1.f))
                   * own.x();
    auto drawnSize = max(ownSize, max(depth, 0.f) * forward.w() * leastPixels);

    auto turn = draw(ParticleDraw::Angle);
    auto way = draw(ParticleDraw::Turn) * 2.f - 1.f;
    auto angle = turn * eacp::Maths::twoPi + motion.z() * way * seconds;

    // Upright: a puff turns the noise in it instead, in puffProfile.
    auto facing = Axes {right.xyz() * drawnSize,
                        up.xyz() * (drawnSize * blending.w()),
                        centre,
                        toEye};

    auto speed = length(velocity);
    auto heading = velocity / max(speed, 1e-4f);
    auto side = cross(heading, toEye);
    auto halfLength = speed * motion.w() * 0.5f + drawnSize;
    auto stretched = Axes {side * (drawnSize / max(length(side), 1e-3f)),
                           heading * halfLength,
                           centre - heading * halfLength,
                           toEye};

    auto worldUp = float3(constant(0.f), 1.f, 0.f);
    auto upright = normalize(worldUp + up.xyz() * 0.35f);
    auto standing = Axes {right.xyz() * drawnSize,
                          upright * drawnSize,
                          centre + upright * drawnSize,
                          toEye};

    // Sways and rolls while it falls, and lies flat where it landed.
    auto falling = smoothstep(0.02f, 0.3f, speed);
    auto beat = seconds * motion.z() * (0.7f + 0.6f * turn);
    auto tilt = (sin(beat + turn * 40.f) * 1.25f + way * 0.5f) * falling + 0.08f;
    auto roll = (beat * way + turn * 20.f) * falling + way * 0.12f;
    auto heads = float3(cos(angle), 0.f, sin(angle));
    auto beside = float3(sin(angle) * -1.f, 0.f, cos(angle));
    auto leafY = heads * cos(tilt) + worldUp * sin(tilt);
    auto flatNormal = cross(beside, leafY);
    auto leafX = beside * cos(roll) + flatNormal * sin(roll);
    auto tumbling =
        Axes {leafX * drawnSize, leafY * drawnSize, centre, cross(leafX, leafY)};

    auto isStreak = isShape(ParticleShape::Streak);
    auto isCrown = isShape(ParticleShape::Crown);
    auto isLeaf = isShape(ParticleShape::Leaf);
    auto choose = [&](Float3 Axes::* axis)
    {
        return select(isStreak,
                      stretched.*axis,
                      select(isCrown,
                             standing.*axis,
                             select(isLeaf, tumbling.*axis, facing.*axis)));
    };

    // Along the heading only, so the noise in a puff does not turn with it.
    constexpr auto mostStretch = 3.f;
    auto unstretched = facing.x * corner.x() + facing.y * corner.y();
    auto stretch = select(isStreak || isCrown || isLeaf,
                          0.f,
                          min(speed * wisp.y() / drawnSize, mostStretch));
    auto world = choose(&Axes::centre) + choose(&Axes::x) * corner.x()
                 + choose(&Axes::y) * corner.y()
                 + heading * (dot(unstretched, heading) * stretch);

    auto tone = select(life.x() > 0.5f, age, draw(ParticleDraw::Colour));
    auto colour = mix(colourAtBirth, colourAtDeath, clamp(tone, 0.f, 1.f));
    auto brightness =
        (1.f + size.w() * (draw(ParticleDraw::Brightness) * 2.f - 1.f)) * own.w();
    auto opacity = colour.w() * own.y() * clamp(age / life.y(), 0.f, 1.f)
                   * clamp((1.f - age) / life.z(), 0.f, 1.f)
                   * clamp(depth / life.w() - 0.5f, 0.f, 1.f)
                   * (ownSize / max(drawnSize, 1e-6f));
    auto cover = shelter.heightAt(shelterHeights, float2(centre.x(), centre.z()));
    auto alive = age < 1.f && opacity > 0.0005f && centre.y() >= cover;

    auto sunShare = Float {};
    vertexStage(
        [&] { sunShare = sunShareAt(centre, world - centre, drawnSize, alive); });
    auto light = lightAt(centre, toEye, choose(&Axes::normal), sunShare) * glow.y()
                 + glow.x() * blinkOf(identity, seconds);

    auto clip = viewProjection * float4(world, 1.f);
    auto nowhere = float4(constant(0.f), 0.f, -2.f, 1.f);
    setPosition(select(alive, clip, nowhere));

    auto screen = varying(corner);
    auto tint = varying(float4(colour.xyz() * brightness * light, opacity));
    auto cornerDepth = dot(world - eye.xyz(), forward.xyz());
    auto details = varying(float4(age, draw(ParticleDraw::Angle), cornerDepth, 0.f));

    auto pixel = max(depth, 0.f) * forward.w() / max(drawnSize, 1e-6f);
    auto drawing = varying(float2(pixel, angle));

    auto clearance = sceneDepthAt(fragmentCoordinate().xy()) - details.z();
    auto look =
        Look {screen, details.x(), details.y(), clearance, drawing.x(), drawing.y()};
    auto profile = profileOf(look);
    auto soft = clamp(clearance / blending.x(), 0.f, 1.f);
    auto coverage = clamp(profile.x() * tint.w() * soft, 0.f, 1.f);
    setFragment(float4(tint.xyz() * (coverage * profile.y()),
                       coverage * (1.f - blending.y())));
}
} // namespace EACPModels::Blocks
