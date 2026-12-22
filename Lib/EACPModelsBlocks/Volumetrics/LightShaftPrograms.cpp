#include "LightShaftPrograms.h"

#include "../Shadows/LocalShadowReceivers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto inverseFourPi = 0.25f / std::numbers::pi_v<float>;

Float fractionOf(const Float& value)
{
    return value - floor(value);
}

// Interleaved gradient noise (Jimenez 2014), moved on by the golden ratio each
// frame: a per-pixel offset whose neighbours differ, cheap to blur away.
Float marchJitter(const Float2& pixel, const Float& frame)
{
    auto noise = fractionOf(
        52.9829189f * fractionOf(pixel.x() * 0.06711056f + pixel.y() * 0.00583715f));
    return fractionOf(noise + frame * 0.61803399f);
}

struct SpotUniformNames
{
    const char* viewProjection;
    const char* placement;
    const char* axis;
    const char* radiance;
    const char* cone;
};

constexpr auto spotUniformNames = std::array<SpotUniformNames, maxLightShaftSpots> {{
    {"shaftSpotViewProjection0",
     "shaftSpotPlacement0",
     "shaftSpotAxis0",
     "shaftSpotRadiance0",
     "shaftSpotCone0"},
    {"shaftSpotViewProjection1",
     "shaftSpotPlacement1",
     "shaftSpotAxis1",
     "shaftSpotRadiance1",
     "shaftSpotCone1"},
    {"shaftSpotViewProjection2",
     "shaftSpotPlacement2",
     "shaftSpotAxis2",
     "shaftSpotRadiance2",
     "shaftSpotCone2"},
    {"shaftSpotViewProjection3",
     "shaftSpotPlacement3",
     "shaftSpotAxis3",
     "shaftSpotRadiance3",
     "shaftSpotCone3"},
    {"shaftSpotViewProjection4",
     "shaftSpotPlacement4",
     "shaftSpotAxis4",
     "shaftSpotRadiance4",
     "shaftSpotCone4"},
    {"shaftSpotViewProjection5",
     "shaftSpotPlacement5",
     "shaftSpotAxis5",
     "shaftSpotRadiance5",
     "shaftSpotCone5"},
}};
} // namespace

void LightShaftSpotUniforms::visit(GPU::ShaderVisitor& visitor, int index)
{
    const auto& names = spotUniformNames[static_cast<size_t>(index)];
    visitor(names.viewProjection, viewProjection);
    visitor(names.placement, placement);
    visitor(names.axis, axis);
    visitor(names.radiance, radiance);
    visitor(names.cone, cone);
}

float henyeyGreenstein(float cosTheta, float g)
{
    auto g2 = g * g;
    auto denominator = std::max(1.f + g2 - 2.f * g * cosTheta, 1e-4f);
    return inverseFourPi * (1.f - g2) / (denominator * std::sqrt(denominator));
}

Float henyeyGreenstein(const Float& cosTheta, const Float& g)
{
    auto g2 = g * g;
    auto denominator = max(1.f + g2 - 2.f * g * cosTheta, 1e-4f);
    return inverseFourPi * (1.f - g2) / (denominator * sqrt(denominator));
}

LightShaftMarchProgram::LightShaftMarchProgram()
{
    motionImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    spotMaps.sampling = TextureSampling {
        TextureFilter::Linear, TextureAddressMode::Clamp, TextureCompare::LessEqual};
    compile();
    setVertices(fullscreenCorners);
}

void LightShaftMarchProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto pixel = fragmentCoordinate().xy();
    auto uv = pixel * target.xy();
    auto depth = sampleLevel(motionImage, uv, 0.f).z();
    auto ndcX = uv.x() * 2.f - 1.f;
    auto ndcY = 1.f - uv.y() * 2.f;
    auto through =
        camera.forward.xyz() + camera.right.xyz() * ndcX + camera.up.xyz() * ndcY;
    auto rayDirection = normalize(through);

    auto steps = max(march.z(), 1.f);
    auto endDepth = clamp(depth, 0.f, march.w());
    auto stepDepth = endDepth / steps;
    auto stepLength = length(through) * stepDepth;
    auto density = march.x();
    auto anisotropy = march.y();
    auto jitter = marchJitter(pixel, target.z());
    auto unlitNormal = rayDirection * 0.f;

    auto sunTravel = normalize(sunLight.xyz());
    auto sunPhase = henyeyGreenstein(dot(sunTravel, -rayDirection), anisotropy);

    auto spotVisibility =
        [&](const LightShaftSpotUniforms& spot, const Float3& world)
    {
        auto lookup =
            SpotShadowLookup {.maps = spotMaps,
                              .layer = toInt(spot.placement.w()),
                              .clipOf = [&](const Float3& point)
                              { return spot.viewProjection * float4(point, 1.f); },
                              .lightPosition = spot.placement.xyz(),
                              .lightAxis = normalize(spot.axis.xyz()),
                              .texelWorldSizePerDistance = spot.axis.w(),
                              .filterRadius = spot.axis.w() * 0.f,
                              .normalOffsetTexels = spot.axis.w() * 0.f};
        return sampleSpotShadow(
            *this, lookup, ShadowFilter::Single, world, unlitNormal);
    };

    auto fromSpot = [&](const LightShaftSpotUniforms& spot, const Float3& world)
    {
        auto toSpot = spot.placement.xyz() - world;
        auto distanceSquared = max(dot(toSpot, toSpot), 1e-4f);
        auto towardSpot = toSpot * rsqrt(distanceSquared);
        auto cone =
            clamp(dot(normalize(spot.axis.xyz()), -towardSpot) * spot.cone.x()
                      + spot.cone.y(),
                  0.f,
                  1.f);
        auto range = spot.cone.z();
        auto ratio = distanceSquared / max(range * range, 1e-8f);
        auto window = clamp(1.f - ratio * ratio, 0.f, 1.f);
        auto rangeFade = select(range > 0.f, window * window, 1.f);
        auto spotShadow = var(constant(1.f));
        ifThen(spot.cone.w() > 0.5f && cone > 0.f,
               [&] { spotShadow = spotVisibility(spot, world); });
        auto spotPhase = henyeyGreenstein(dot(towardSpot, rayDirection), anisotropy);
        return spot.radiance.xyz()
               * (cone * cone * rangeFade / distanceSquared * spotPhase
                  * spotShadow.get());
    };

    auto waterPhase =
        henyeyGreenstein(dot(sunTravel, -rayDirection), underWater.y());
    auto scattered = var(float3(constant(0.f), 0.f, 0.f));
    auto transmittance = var(constant(1.f));
    auto step = var(constant(0.f));

    auto marchStep = [&]
    {
        auto t = (step.get() + jitter) * stepDepth;
        auto world = camera.eye.xyz() + through * t;

        auto sunShadow = var(constant(1.f));
        ifThen(sunRadiance.w() > 0.5f && sunLight.w() > 0.5f,
               [&] { sunShadow = sampleShadowInAir(*this, sun, world); });
        auto fromSun =
            sunRadiance.xyz() * (sunRadiance.w() * sunPhase * sunShadow.get());

        // Under water the sun comes in beams, dimmed by the way down and by
        // the way on to the eye.
        auto lit = var(fromSun);
        auto breakIntoBeams = [&]
        {
            const auto& water = caustics.water;
            auto toEye = exp(-water.medium.xyz() * (length(through) * t));
            auto leftOut = underWater.z();
            auto light = max(water.lightBelow(caustics.map, world) - leftOut, 0.f)
                         / (1.f - leftOut);
            auto beams =
                sunRadiance.xyz()
                * (sunRadiance.w() * waterPhase * sunShadow.get() * underWater.x())
                * water.transmittance(world) * toEye * light;
            lit = mix(fromSun, beams, water.presence());
        };
        ifThen(caustics.water.isUnder(world), breakIntoBeams);

        for (const auto& spot: spots)
            ifThen(spot.radiance.w() > 0.5f,
                   [&] { lit = lit.get() + fromSpot(spot, world); });

        scattered = scattered.get()
                    + lit.get() * (transmittance.get() * density * stepLength);
        transmittance = transmittance.get() * exp(-density * stepLength);
        step = step.get() + 1.f;
    };

    loop(step.get() < steps, marchStep);

    setFragment(float4(scattered.get(), 1.f));
}

LightShaftCompositeProgram::LightShaftCompositeProgram()
{
    sceneImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    scatteringImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void LightShaftCompositeProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() * texelSize.xy();
    auto scene = sampleLevel(sceneImage, uv, 0.f);
    auto scattering = var(sampleLevel(scatteringImage, uv, 0.f).xyz());

    // Nine neighbours of the interleaved noise stand evenly along the march
    // between them: their mean has none of its pattern left.
    ifThen(strength.w() > 0.5f,
           [&]
           {
               auto sum = float3(constant(0.f), 0.f, 0.f);

               for (auto y: {-1.f, 0.f, 1.f})
                   for (auto x: {-1.f, 0.f, 1.f})
                   {
                       auto aside = float2(strength.y() * x, strength.z() * y);
                       sum =
                           sum + sampleLevel(scatteringImage, uv + aside, 0.f).xyz();
                   }

               scattering = sum * (1.f / 9.f);
           });

    setFragment(float4(scene.xyz() + scattering.get() * strength.x(), scene.w()));
}
} // namespace EACPModels::Blocks
