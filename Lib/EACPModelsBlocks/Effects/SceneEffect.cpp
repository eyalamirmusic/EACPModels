#include "SceneEffect.h"

#include "../Program/VectorPacking.h"
#include "../Sky/CloudNoise.h"
#include "EffectUniforms.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

// Every scrolling noise tiles within this, so its time may start over.
constexpr auto secondsBeforeRepeat = 1000.f;
} // namespace

RenderPipelineDescriptor effectPipeline(RenderPipelineDescriptor pipeline)
{
    auto blend = BlendState {};
    blend.enabled = true;
    blend.sourceColor = BlendFactor::One;
    blend.destinationColor = BlendFactor::OneMinusSourceAlpha;
    blend.sourceAlpha = BlendFactor::One;
    blend.destinationAlpha = BlendFactor::OneMinusSourceAlpha;
    pipeline.blend = blend;
    pipeline.depthWrite = false;
    pipeline.cullMode = CullMode::None;
    pipeline.topology = PrimitiveTopology::Triangles;
    return pipeline;
}

const Texture* EffectNoise::get()
{
    if (!Device::shared().isValid())
        return nullptr;

    if (!texture.has_value())
    {
        auto descriptor = TextureDescriptor {};
        descriptor.width = CloudNoise::size;
        descriptor.height = CloudNoise::size;
        descriptor.format = TextureFormat::RG16Float;
        auto texels = CloudNoise::shared().halfTexels();
        texture.emplace(Device::shared().makeTexture(descriptor, texels.data()));
    }

    return texture->isValid() ? &*texture : nullptr;
}

void EffectUniforms::set(const SceneEffectView& view,
                         int width,
                         int height,
                         float sunlight)
{
    const auto& lighting = view.lighting;
    auto across = static_cast<float>(std::max(width, 1));
    auto down = static_cast<float>(std::max(height, 1));

    viewProjection = lighting.viewProjection;
    eye =
        withW(lighting.camera.eye, std::fmod(view.timeSeconds, secondsBeforeRepeat));
    forward = withW(normalize(lighting.camera.forward), 0.f);
    target = Vec4 {1.f / across, 1.f / down, across / down, 0.f};
    sunTravel = withW(normalize(lighting.sunTravel), 0.f);
    sunRadiance = withW(lighting.sunRadiance * sunlight, 0.f);
    ambient = withW(lighting.ambient, 0.f);

    for (int index = 0; index < maxEffectLights; ++index)
    {
        auto light = index < lighting.lights.size() ? lighting.lights[index]
                                                    : ParticleLight {{}, {}, 1.f};
        lightPlaces[index] = withW(light.position, light.range);
        lightRadiances[index] = withW(light.radiance, 0.f);
    }

    sceneImage = *view.scene;
    sceneMotion = *lighting.sceneDepth.viewDepth;
}
} // namespace EACPModels::Blocks
