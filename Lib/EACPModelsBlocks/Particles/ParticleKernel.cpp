#include "ParticleKernel.h"

#include "../Program/VectorPacking.h"
#include "ParticleRandom.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr const char* areaCentreNames[] = {"areaCentre0",
                                           "areaCentre1",
                                           "areaCentre2",
                                           "areaCentre3",
                                           "areaCentre4",
                                           "areaCentre5",
                                           "areaCentre6",
                                           "areaCentre7"};
constexpr const char* areaExtentNames[] = {"areaExtent0",
                                           "areaExtent1",
                                           "areaExtent2",
                                           "areaExtent3",
                                           "areaExtent4",
                                           "areaExtent5",
                                           "areaExtent6",
                                           "areaExtent7"};

// A transverse wave moves the air across the way it runs, so any sum of them
// has no divergence: particles swirl without gathering.
struct AirWave
{
    Vec3 along;
    Vec3 across;
    float frequency = 1.f;
    float strength = 1.f;
    float hurry = 1.f;
};

const AirWave airWaves[] = {
    {{0.80f, 0.36f, 0.48f}, {-0.60f, 0.48f, 0.64f}, 2.1f, 0.50f, 1.0f},
    {{-0.36f, 0.48f, 0.80f}, {0.80f, 0.60f, 0.00f}, 2.9f, 0.42f, -1.3f},
    {{0.28f, 0.00f, -0.96f}, {0.00f, 1.00f, 0.00f}, 3.7f, 0.34f, 1.7f},
    {{0.60f, -0.80f, 0.00f}, {0.48f, 0.36f, 0.80f}, 5.3f, 0.26f, -2.1f},
    {{-0.64f, 0.48f, 0.60f}, {0.60f, 0.80f, 0.00f}, 7.9f, 0.18f, 2.9f},
    {{0.48f, 0.64f, 0.60f}, {-0.80f, 0.60f, 0.00f}, 11.3f, 0.12f, -3.7f}};
} // namespace

void ParticleKernel::reflectMembers(ShaderVisitor& visitor)
{
    EACP_GPU_FIELDS(visitor,
                    records,
                    firstSerial,
                    firstBorn,
                    numBorn,
                    capacity,
                    seed,
                    seconds,
                    velocity,
                    spread,
                    gravity,
                    wind,
                    turbulence,
                    ground,
                    hasSupplied,
                    recordStride)
    EACP_GPU_FIELDS(visitor, firstSupplied, supplied)

    for (int index = 0; index < maxParticleAreas; ++index)
    {
        visitor(areaCentreNames[index], areaCentres[index]);
        visitor(areaExtentNames[index], areaExtents[index]);
    }

    shelter.visit(visitor);
    EACP_GPU_FIELDS(visitor, shelterHeights)
}

void ParticleKernel::setSettings(const ParticleSettings& settings, int capacityToUse)
{
    capacity = static_cast<std::uint32_t>(capacityToUse);
    seed = settings.seed;
    velocity = withW(settings.velocity, settings.outwardSpeed);
    spread = withW(settings.velocitySpread, settings.lifetime);
    gravity =
        withW(settings.gravity, std::clamp(settings.lifetimeSpread, 0.f, 0.95f));
    wind = withW(settings.wind, settings.drag);
    turbulence = Vec4 {settings.turbulence,
                       1.f / std::max(settings.turbulenceScale, 1e-3f),
                       settings.turbulenceRate,
                       0.f};
    ground = Vec4 {settings.floor.value_or(0.f),
                   settings.floor.has_value() ? 1.f : 0.f,
                   std::clamp(settings.bounce, 0.f, 1.f),
                   0.f};
    hasSupplied = settings.suppliedBirths ? 1u : 0u;
    recordStride = static_cast<std::uint32_t>(recordsPerParticleOf(settings));
    shelter.set(settings.shape == ParticleShape::Crown ? settings.shelter : nullptr);

    auto count = std::min(settings.areas.size(), maxParticleAreas);
    auto total = 0.f;

    for (int index = 0; index < count; ++index)
        total += std::max(settings.areas[index].weight, 0.f);

    auto passed = 0.f;

    for (int index = 0; index < maxParticleAreas; ++index)
    {
        auto used = index < count;
        auto area = used ? settings.areas[index] : ParticleArea {};
        passed += used ? std::max(area.weight, 0.f) : 0.f;
        auto last = index >= count - 1;
        auto share = last || total <= 0.f ? 2.f : passed / total;
        areaCentres[index] = withW(area.centre, share);
        areaExtents[index] = withW(area.halfExtent, area.round ? 1.f : 0.f);
    }
}

int ParticleKernel::prepareStep(const ParticleClock::Step& step, int capacityToUse)
{
    auto end = step.firstBorn + step.numBorn;
    auto count = std::min(static_cast<int>(end - step.firstAlive), capacityToUse);
    firstSerial = end - static_cast<std::uint32_t>(count);
    firstBorn = step.firstBorn;
    numBorn = step.numBorn;
    seconds = static_cast<float>(step.index) * ParticleClock::stepSeconds;
    return count;
}

Float ParticleKernel::draw(const UInt& serial, ParticleDraw which)
{
    return particleRandom(serial, seed, which);
}

Float3 ParticleKernel::airAt(const Float3& place)
{
    auto scaled = place * turbulence.y();
    auto time = seconds * turbulence.z();
    auto swirl = float3(constant(0.f), 0.f, 0.f);
    auto phase = 0.f;

    for (const auto& wave: airWaves)
    {
        auto along = float3(constant(wave.along.x), wave.along.y, wave.along.z);
        auto across = float3(constant(wave.across.x), wave.across.y, wave.across.z);
        auto turn = dot(scaled, along) * wave.frequency + time * wave.hurry + phase;
        swirl = swirl + across * (cos(turn) * wave.strength);
        phase += 1.9f;
    }

    return wind.xyz() + swirl * (turbulence.x() * 1.4f);
}

void ParticleKernel::bear(const UInt& serial,
                          Var<Float4>& place,
                          Var<Float4>& motion)
{
    auto chance = draw(serial, ParticleDraw::Area);
    auto extentOf = [&](int index) -> const Float4& { return areaExtents[index]; };
    auto centre = var(areaCentres[maxParticleAreas - 1].xyz());
    auto extent = var(extentOf(maxParticleAreas - 1));

    for (int index = maxParticleAreas - 2; index >= 0; --index)
        ifThen(chance < areaCentres[index].w(),
               [&]
               {
                   centre = areaCentres[index].xyz();
                   extent = extentOf(index);
               });

    auto x = draw(serial, ParticleDraw::PlaceX);
    auto y = draw(serial, ParticleDraw::PlaceY) * 2.f - 1.f;
    auto z = draw(serial, ParticleDraw::PlaceZ);
    auto angle = z * eacp::Maths::twoPi;
    auto inDisc = float3(sqrt(x) * cos(angle), y, sqrt(x) * sin(angle));
    auto inBox = float3(x * 2.f - 1.f, y, z * 2.f - 1.f);
    auto offset =
        select(extent.get().w() > 0.5f, inDisc, inBox) * extent.get().xyz();

    auto flat = float3(offset.x(), 0.f, offset.z());
    auto outward = flat / max(length(flat), 1e-4f);
    auto wobble = float3(draw(serial, ParticleDraw::VelocityX),
                         draw(serial, ParticleDraw::VelocityY),
                         draw(serial, ParticleDraw::VelocityZ))
                      * 2.f
                  - 1.f;
    auto start = velocity.xyz() + wobble * spread.xyz() + outward * velocity.w();

    auto lived =
        spread.w() * (1.f - gravity.w() * draw(serial, ParticleDraw::Lifetime));
    auto order = toFloat(serial - firstBorn) + 0.5f;
    auto age =
        (1.f - order / max(toFloat(numBorn), 1.f)) * ParticleClock::stepSeconds;

    auto within = centre.get() + offset;
    auto cover = shelter.heightAt(shelterHeights, float2(within.x(), within.z()));
    auto born = float3(within.x(), max(within.y(), cover), within.z());

    place = float4(born + start * age, age);
    motion = float4(start, lived);
}

void ParticleKernel::bearSupplied(const UInt& serial,
                                  const UInt& slot,
                                  Var<Float4>& place,
                                  Var<Float4>& motion)
{
    auto from =
        (serial - firstSupplied) * static_cast<unsigned>(recordsPerSuppliedParticle);
    auto born = supplied.read4(from);
    auto start = supplied.read4(from + 1u);

    place = float4(born.xyz() + start.xyz() * born.w(), born.w());
    motion = start;
    write(records, slot + 2u, supplied.read4(from + 2u));
    write(records, slot + 3u, supplied.read4(from + 3u));
}

// The plane is PackedParticleBirth's.
void ParticleKernel::move(Var<Float4>& place,
                          Var<Float4>& motion,
                          const Float4& plane)
{
    constexpr auto step = ParticleClock::stepSeconds;

    auto before = place.get();
    auto speed = motion.get().xyz();
    auto next = var(before.xyz() + speed * step);

    auto air = airAt(before.xyz());
    auto taken = exp(wind.w() * -step);
    auto eased = var(air + (speed - air) * taken + gravity.xyz() * step);

    auto floor = plane.x() * next.get().x() + plane.y() * next.get().z() + plane.z();
    ifThen(plane.w() > 0.5f && next.get().y() <= floor,
           [&]
           {
               auto thrownUp = max(speed.y() * -1.f, 0.f) * ground.z();
               next = float3(next.get().x(), floor, next.get().z());
               eased = float3(speed.x() * 0.86f, thrownUp, speed.z() * 0.86f);
           });

    place = float4(next.get(), before.w() + step);
    motion = float4(eased.get(), motion.get().w());
}

void ParticleKernel::define()
{
    auto serial = firstSerial + threadId();
    auto slot = (serial % capacity) * recordStride;
    auto place = var(records.read4(slot));
    auto motion = var(records.read4(slot + 1u));
    auto isSupplied = hasSupplied > 0u;
    auto isNew = serial - firstBorn < numBorn;
    auto plane = var(float4(constant(0.f), 0.f, ground.x(), ground.y()));

    ifThen(isSupplied && !isNew, [&] { plane = records.read4(slot + 3u); });
    ifThen(
        isNew,
        [&]
        {
            ifThen(
                isSupplied,
                [&] { bearSupplied(serial, slot, place, motion); },
                [&] { bear(serial, place, motion); });
        },
        [&] { move(place, motion, plane.get()); });

    write(records, slot, place.get());
    write(records, slot + 1u, motion.get());
}
} // namespace EACPModels::Blocks
