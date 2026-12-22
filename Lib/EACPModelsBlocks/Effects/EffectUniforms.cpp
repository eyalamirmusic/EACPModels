#include "EffectUniforms.h"

#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr const char* lightPlaceNames[] = {"blocksEffectLightPlace0",
                                           "blocksEffectLightPlace1",
                                           "blocksEffectLightPlace2",
                                           "blocksEffectLightPlace3"};
constexpr const char* lightRadianceNames[] = {"blocksEffectLightRadiance0",
                                              "blocksEffectLightRadiance1",
                                              "blocksEffectLightRadiance2",
                                              "blocksEffectLightRadiance3"};
} // namespace

EffectUniforms::EffectUniforms()
{
    sceneImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    sceneMotion.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    noise.sampling = {TextureFilter::Linear, TextureAddressMode::Repeat};
}

void EffectUniforms::visit(ShaderVisitor& visitor)
{
    visitor("blocksEffectViewProjection", viewProjection);
    visitor("blocksEffectEye", eye);
    visitor("blocksEffectForward", forward);
    visitor("blocksEffectTarget", target);
    visitor("blocksEffectSunTravel", sunTravel);
    visitor("blocksEffectSunRadiance", sunRadiance);
    visitor("blocksEffectAmbient", ambient);

    for (int index = 0; index < maxEffectLights; ++index)
    {
        visitor(lightPlaceNames[index], lightPlaces[index]);
        visitor(lightRadianceNames[index], lightRadiances[index]);
    }

    visitor("blocksEffectSceneImage", sceneImage);
    visitor("blocksEffectSceneMotion", sceneMotion);
    visitor("blocksEffectNoise", noise);
}

Float2 EffectUniforms::screenUv(const Float2& pixel) const
{
    return pixel * target.xy();
}

Float EffectUniforms::sceneDepthAt(const Float2& uv) const
{
    auto inside = clamp(uv, 0.f, 0.99999f);
    return load(sceneMotion, toUInt(inside * toFloat(dimensions(sceneMotion))), 0)
        .z();
}

Float EffectUniforms::viewDepthOf(const Float3& world) const
{
    return dot(world - eye.xyz(), forward.xyz());
}

Float3 EffectUniforms::sceneBehind(const Float3& world, const Float2& uv) const
{
    auto ray = world - eye.xyz();
    return eye.xyz()
           + ray * (sceneDepthAt(uv) / max(dot(ray, forward.xyz()), 1e-3f));
}

Float3 EffectUniforms::lightAt(const Float3& world, float ahead) const
{
    auto toEye = normalize(eye.xyz() - world);
    auto against = max(dot(sunTravel.xyz(), toEye), 0.f);
    auto light =
        ambient.xyz()
        + sunRadiance.xyz() * (1.f - 0.5f * ahead + against * against * 2.f * ahead);

    for (int index = 0; index < maxEffectLights; ++index)
    {
        auto between = world - lightPlaces[index].xyz();
        auto squared = dot(between, between);
        auto range = max(lightPlaces[index].w(), 1e-3f);
        auto share = squared / (range * range);
        auto window = clamp(1.f - share * share, 0.f, 1.f);
        light =
            light
            + lightRadiances[index].xyz() * (window * window / max(squared, 0.04f));
    }

    return light;
}

Float2 EffectUniforms::noiseAt(const Float2& uv) const
{
    return sampleLevel(noise, uv, 0.f).xy();
}

Float3 MirrorUniforms::place(const Float3& world) const
{
    auto image = mirror.y() * 2.f - world.y();
    return float3(world.x(), select(mirror.x() > 0.5f, image, world.y()), world.z());
}

MirrorUniforms::Reflection MirrorUniforms::reflectionAt(const EffectUniforms& effect,
                                                        const Float3& world,
                                                        const Float2& uv) const
{
    auto water = effect.sceneBehind(world, uv);
    auto isWater = 1.f - smoothstep(0.03f, 0.09f, abs(water.y() - mirror.y()));

    // From under it the water shows no image of what stands over it.
    auto toEye = normalize(effect.eye.xyz() - water);
    auto isAbove = select(toEye.y() > 0.f, 1.f, 0.f);
    auto grazing = 1.f - clamp(toEye.y(), 0.f, 1.f);
    auto squared = grazing * grazing;
    auto fresnel = 0.03f + 0.97f * squared * squared * grazing;

    auto seconds = effect.eye.w();
    auto plan = float2(water.x(), water.z() + seconds * 0.35f);
    auto waves = effect.noiseAt(plan * 0.23f) + effect.noiseAt(plan * 0.61f) - 1.f;
    auto isImage = mirror.x() > 0.5f;
    return {select(isImage, isWater * isAbove * fresnel, 1.f),
            select(isImage, (waves.x() + waves.y()) * mirror.z(), 0.f)};
}
} // namespace EACPModels::Blocks
