#include "EffectPrograms.h"

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

// How far behind the picture's scene a point may be before it is hidden.
Float shownInFrontOf(const Float& sceneDepth, const Float& depth, float softness)
{
    return clamp((sceneDepth - depth) / softness, 0.f, 1.f);
}

Float hashOf(const Float& number)
{
    return fract(sin(number * 12.9898f + 4.1414f) * 4375.8545f);
}

// Straight lines between random points one unit apart, from -1 to 1.
Float jagged(const Float& along, const Float& seed)
{
    auto cell = floor(along);
    auto from = hashOf(cell + seed);
    auto to = hashOf(cell + 1.f + seed);
    return mix(from, to, along - cell) * 2.f - 1.f;
}
} // namespace

void WaterfallSheetProgram::define()
{
    auto corner = vertexInput(&EffectCornerVertex::position);
    auto across = corner.x();
    auto down = corner.y();
    auto airtime = down * shape.x();
    auto side = float3(flowDirection.z(), 0.f, -flowDirection.x());
    auto halfWidth = source.w() * (1.f + shape.z() * down * down);
    auto bow = shape.w() * (1.f - across * across) * (0.4f + 0.6f * down);

    auto centre =
        source.xyz() + flowDirection.xyz() * (flowDirection.w() * airtime + bow);
    auto fallen = 0.5f * shape.y() * airtime * airtime;
    auto level = centre - float3(constant(0.f), fallen, 0.f);
    auto world = reflection.place(level + side * (across * halfWidth));
    setPosition(effect.viewProjection * float4(world, 1.f));

    auto place = varying(world);
    auto sheet = varying(corner);

    auto uv = effect.screenUv(fragmentCoordinate().xy());
    auto depth = effect.viewDepthOf(place);
    auto seen = reflection.reflectionAt(effect, place, uv);
    auto x = sheet.x() + seen.wobble * 1.6f;
    auto y = sheet.y();

    // Noise carried by the water, counted by when it left the lip: it
    // stretches as the water gathers speed, as real falling water does.
    auto left = effect.eye.w() - y * shape.x();
    auto strands = [&](const Float& at)
    {
        auto sway = effect.noiseAt(float2(left * 0.21f, at * 0.05f)).x() - 0.5f;
        auto broad = effect.noiseAt(float2(at * 0.19f + sway * 0.12f, left * 0.23f));
        auto fine =
            effect.noiseAt(float2(at * 0.71f + sway * 0.3f + 0.37f, left * 0.52f));
        auto finest = effect.noiseAt(float2(at * 1.9f + sway * 0.4f, left * 0.94f));
        auto mixed = broad.x() * 0.45f + fine.x() * 0.3f + finest.x() * 0.25f;
        return clamp((mixed - 0.48f) * 1.8f + 0.5f, 0.f, 1.f);
    };

    auto here = strands(x);
    auto slope = (strands(x + 0.05f) - here) * 9.f;

    auto flow = look.x();
    auto edge = abs(x) + (0.5f - here) * (0.35f + y * 0.8f);
    auto body = 1.f - smoothstep(0.62f, 1.f, edge);
    // It thins and tears toward the foot, more when little water runs.
    auto tearing = 0.12f + 0.3f * y - 0.2f * flow;
    auto held = smoothstep(tearing, tearing + 0.24f, here) * body;

    auto shown = shownInFrontOf(effect.sceneDepthAt(uv), depth, 0.04f);
    auto isImage = reflection.mirror.x() > 0.5f;
    auto visible = select(isImage, seen.share, shown) * held;

    auto bend = float2(slope, (here - 0.5f) * 0.6f) * (look.y() / max(depth, 0.5f));
    auto through = sampleLevel(effect.sceneImage, uv + bend, 0.f).xyz();
    auto light = effect.lightAt(place, 0.8f);

    auto crest = smoothstep(0.5f, 0.95f, here + y * 0.15f);
    auto white = clamp((0.05f + y * 0.22f + crest * 0.68f) * look.z(), 0.f, 0.96f);
    auto glint = max(slope, 0.f);
    auto shine = light * (min(glint * glint, 1.f) * 0.55f);
    auto tint = float3(constant(0.82f), 0.95f, 0.92f);
    auto colour = mix(through * tint, light * (0.55f + 0.5f * here), white) + shine;
    // An image has no scene behind it to bend.
    auto mirrored = light * (0.35f + 0.6f * white);

    setFragment(float4(select(isImage, mirrored, colour) * visible, visible));
}

void WaterfallFoamProgram::define()
{
    auto corner = vertexInput(&EffectCornerVertex::position);
    auto plan = float2(corner.x(), corner.y() * 2.f - 1.f) * landing.w();
    auto world = landing.xyz() + float3(plan.x(), 0.f, plan.y());
    setPosition(effect.viewProjection * float4(world, 1.f));

    auto place = varying(world);
    auto around = varying(plan);
    auto uv = effect.screenUv(fragmentCoordinate().xy());
    auto depth = effect.viewDepthOf(place);

    // Out from the line the sheet lands on.
    auto alongLine = clamp(around.x(), -look.y(), look.y());
    auto outward = around - float2(alongLine, 0.f);
    auto distance = length(outward);
    auto heading = outward / max(distance, 1e-3f);

    // Two patterns that spread and fade in turns, so neither ever stretches.
    auto pattern = [&](float offset)
    {
        auto phase = fract(effect.eye.w() * 0.9f + offset);
        auto fade = 1.f - abs(phase * 2.f - 1.f);
        auto spread = around - heading * (phase * look.z());
        auto broad = effect.noiseAt(spread * 0.24f + offset * 3.7f);
        auto fine = effect.noiseAt(spread * 0.83f + offset * 1.3f);
        return (broad.x() * 0.45f + fine.x() * 0.35f + fine.y() * 0.2f) * fade;
    };
    auto foam = pattern(0.f) + pattern(0.5f);

    auto reach = clamp(distance / landing.w(), 0.f, 1.f);
    auto thinning = 0.24f + 0.42f * sqrt(reach) - 0.08f * look.x();
    auto cover = smoothstep(thinning, thinning + 0.3f, foam)
                 * (1.f - smoothstep(0.55f, 1.f, reach));
    auto onWater =
        1.f - smoothstep(0.08f, 0.2f, abs(effect.sceneDepthAt(uv) - depth));
    auto alpha = cover * onWater * (0.25f + 0.65f * look.x());
    setFragment(float4(effect.lightAt(place, 0.f) * (0.78f * alpha), alpha));
}

void FlameProgram::define()
{
    auto corner = vertexInput(&EffectCornerVertex::position);
    auto toEye = effect.eye.xyz() - base.xyz();
    auto side = normalize(float3(toEye.z(), 0.f, -toEye.x()));
    auto bend = corner.y() * corner.y() * shape.w();
    auto upright = base.xyz() + side * (corner.x() * shape.x())
                   + float3(bend, corner.y() * shape.y(), 0.f);
    auto world = reflection.place(upright);
    setPosition(effect.viewProjection * float4(world, 1.f));

    auto place = varying(world);
    auto flame = varying(corner);
    auto uv = effect.screenUv(fragmentCoordinate().xy());
    auto seen = reflection.reflectionAt(effect, place, uv);
    auto isImage = reflection.mirror.x() > 0.5f;

    auto seconds = effect.eye.w();
    auto apart = shape.z();
    auto x = flame.x() + seen.wobble;
    auto y = flame.y();

    // The air tears at a flame more the higher it is.
    auto sway =
        effect.noiseAt(float2(y * 0.11f + apart, y * 0.09f - seconds * 0.19f))
        - 0.5f;
    auto lick =
        effect.noiseAt(float2(y * 0.05f + apart * 3.f, y * 0.24f - seconds * 0.43f))
        - 0.5f;
    x = x + sway.x() * (1.5f * y) + lick.x() * (0.9f * y);

    auto tongues =
        effect.noiseAt(float2(x * 0.17f + apart * 5.f, y * 0.16f - seconds * 0.37f));
    auto ragged =
        effect.noiseAt(float2(x * 0.45f + apart, y * 0.33f - seconds * 0.71f));
    auto fuel = tongues.x() * 0.6f + ragged.x() * 0.4f;

    auto strength = base.w();
    auto tall = y / max(0.35f + 0.65f * strength, 0.05f);
    auto waist = 0.82f * pow(max(1.f - tall * 0.92f, 0.f), 0.75f)
                 * (0.62f + 0.38f * smoothstep(0.f, 0.22f, y));
    auto inside = 1.f - abs(x) / max(waist, 1e-3f);
    auto heat = inside * 0.95f + (fuel - 0.47f) * (1.5f + y * 2.6f) - tall * 0.42f;
    auto burning = smoothstep(0.02f, 0.42f, heat) * smoothstep(0.f, 0.06f, y)
                   * (1.f - smoothstep(0.86f, 1.f, y))
                   * (1.f - smoothstep(0.85f, 1.f, abs(flame.x())));

    auto hot = clamp(heat * 0.95f - y * 0.28f, 0.f, 1.f);
    auto red = float3(constant(0.75f), 0.085f, 0.008f);
    auto orange = float3(constant(1.f), 0.31f, 0.035f);
    auto yellow = float3(constant(1.f), 0.66f, 0.2f);
    auto colour = mix(mix(red * 0.35f, orange, smoothstep(0.f, 0.42f, hot)),
                      yellow,
                      smoothstep(0.38f, 0.95f, hot));
    auto brightness =
        look.x() * (0.18f + hot * hot * 1.5f) * select(isImage, 0.6f, 1.f);

    auto depth = effect.viewDepthOf(place);
    auto shown = shownInFrontOf(effect.sceneDepthAt(uv), depth, 0.12f);
    auto visible = burning * smoothstep(0.f, 0.15f, strength)
                   * select(isImage, seen.share, shown);
    setFragment(float4(colour * (brightness * visible), visible * 0.3f));
}

Float LightningBoltProgram::sideways(const Float& height, const Float& seed)
{
    return jagged(height * 3.f, seed) * 0.16f
           + jagged(height * 9.f, seed + 17.f) * 0.06f
           + jagged(height * 27.f, seed + 41.f) * 0.022f
           + jagged(height * 71.f, seed + 83.f) * 0.008f;
}

void LightningBoltProgram::define()
{
    auto corner = vertexInput(&EffectCornerVertex::position);
    auto world = foot.xyz() + right.xyz() * (corner.x() * right.w())
                 + float3(constant(0.f), corner.y() * foot.w(), 0.f);
    setPosition(effect.viewProjection * float4(world, 1.f));

    auto place = varying(world);
    auto sky = varying(corner);
    auto uv = effect.screenUv(fragmentCoordinate().xy());
    auto seed = look.z();
    auto y = sky.y();
    auto x = sky.x() * (right.w() / foot.w());

    // Distance is measured across; a leaning bolt is a little thinner, as it
    // is hardly seen.
    auto trunkAt = [&](const Float& height) { return sideways(height, seed); };
    auto glowAround = [](const Float& away, const Float& width)
    {
        auto share = away / width;
        return 1.f / (1.f + share * share * share);
    };

    auto away = abs(x - trunkAt(y));
    auto bolt = glowAround(away, constant(0.0017f))
                + 0.022f * glowAround(away, constant(0.02f));

    for (int branch = 0; branch < 4; ++branch)
    {
        auto number = static_cast<float>(branch);
        auto chance = hashOf(seed + number * 7.3f);
        auto other = hashOf(seed + number * 3.1f + 0.7f);
        auto start = 0.32f + 0.16f * number + 0.1f * chance;
        auto below = start - y;
        auto way = select(hashOf(seed + number * 1.9f) > 0.5f, 1.f, -1.f);
        auto path = trunkAt(start) + way * below * (0.35f + 0.7f * other)
                    + (sideways(y, seed + 100.f * (number + 1.f))
                       - sideways(start, seed + 100.f * (number + 1.f)))
                          * 0.6f;
        auto reach = 0.16f + 0.2f * chance;
        auto alive =
            step(0.f, below) * (1.f - smoothstep(reach * 0.3f, reach, below));
        bolt = bolt + glowAround(abs(x - path), constant(0.0016f)) * alive * 0.4f;
    }

    // It comes out of the cloud and goes down behind the horizon.
    auto fromCloud = 1.f - smoothstep(0.78f, 0.94f, y);
    auto cloud = effect.noiseAt(float2(x * 0.5f, y * 0.7f) + seed * 0.13f);
    auto lit = x - trunkAt(constant(0.9f));
    auto high = y - 0.78f;
    auto cloudGlow = exp(-(lit * lit * 7.f + high * high * 11.f))
                     * (0.35f + 1.1f * cloud.x() * cloud.x() + 0.4f * cloud.y());
    auto rim = (1.f - smoothstep(0.7f, 1.f, abs(sky.x())))
               * (1.f - smoothstep(0.86f, 1.f, y)) * smoothstep(0.f, 0.12f, y);

    auto open =
        shownInFrontOf(effect.sceneDepthAt(uv), effect.viewDepthOf(place), 0.5f);
    auto light = float3(constant(0.74f), 0.82f, 1.f)
                 * (bolt * fromCloud * look.x() + cloudGlow * look.y());
    setFragment(float4(light * (rim * open), 0.f));
}
} // namespace EACPModels::Blocks
