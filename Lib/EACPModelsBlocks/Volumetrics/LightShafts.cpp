#include "LightShafts.h"

#include "../Program/VectorPacking.h"
#include "../Shadows/ShadowTargets.h"
#include "../Textures/TargetSizes.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto shaftFormat = GPU::TextureFormat::RGBA16Float;

GPU::Texture makeTarget(int width, int height)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = shaftFormat;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

template <typename Program>
void prepareFullscreen(OwningPointer<Program>& program)
{
    if (program)
        return;

    program = makeOwned<Program>();
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(shaftFormat);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    program->prepare(descriptor);
}

bool hasMap(const LightShaftSpot& spot)
{
    return spot.shadow != nullptr && spot.layer >= 0
           && spot.layer < spot.shadow->getNumSpots();
}

SpotShadowMaps* firstSpotMaps(const LightShaftLights& lights)
{
    for (int index = 0; index < lights.numSpots; ++index)
        if (hasMap(lights.spots[index]))
            return lights.spots[index].shadow;

    return nullptr;
}

void setSpot(LightShaftSpotUniforms& uniforms,
             const LightShaftSpot& spot,
             bool used,
             bool shadowed)
{
    auto fit = shadowed ? spot.shadow->getSpot(spot.layer) : SpotShadowFit {};
    uniforms.viewProjection = shadowed ? fit.viewProjection : Mat4 {};
    uniforms.placement = withW(spot.position, static_cast<float>(spot.layer));
    uniforms.axis = withW(spot.axis, shadowed ? fit.texelWorldSizePerDistance : 0.f);
    uniforms.radiance = withW(spot.radiance, used ? 1.f : 0.f);
    uniforms.cone =
        Vec4 {spot.coneScale, spot.coneOffset, spot.range, shadowed ? 1.f : 0.f};
}

void setSpots(LightShaftMarchProgram& march,
              const LightShaftLights& lights,
              const GPU::Texture& standInMaps)
{
    auto* maps = firstSpotMaps(lights);
    march.spotMaps = maps != nullptr ? maps->getTarget() : standInMaps;

    for (int index = 0; index < maxLightShaftSpots; ++index)
    {
        auto used = index < lights.numSpots;
        auto spot = used ? lights.spots[index] : LightShaftSpot {};
        auto shadowed = used && hasMap(spot) && spot.shadow == maps;
        setSpot(march.spots[index], spot, used, shadowed);
    }
}
} // namespace

bool LightShaftLights::addSpot(const LightShaftSpot& spot)
{
    if (numSpots >= maxLightShaftSpots)
        return false;

    spots[numSpots++] = spot;
    return true;
}

LightShafts::LightShafts() = default;
LightShafts::~LightShafts() = default;
LightShafts::LightShafts(LightShafts&&) noexcept = default;
LightShafts& LightShafts::operator=(LightShafts&&) noexcept = default;

bool LightShafts::prepare(int width, int height, int marchWidth, int marchHeight)
{
    prepareFullscreen(marchProgram);
    prepareFullscreen(compositeProgram);

    if (!marchProgram->pipeline().isValid()
        || !compositeProgram->pipeline().isValid())
        return false;

    if (!standInMaps.has_value())
        standInMaps = makeShadowTarget(
            {.size = 1, .kind = GPU::TextureType::TwoDArray, .layers = 1});

    if (!standInCaustics.has_value())
        standInCaustics = GPU::Device::shared().makeBuffer(
            Vector<float>(4), GPU::BufferUsage::Storage);

    if (!hasSize(scattering, marchWidth, marchHeight))
        scattering = makeTarget(marchWidth, marchHeight);

    if (!hasSize(result, width, height))
        result = makeTarget(width, height);

    return scattering->isValid() && result->isValid() && standInMaps->isValid();
}

bool LightShafts::render(GPU::Frame& frame,
                         const GPU::Texture& scene,
                         const GPU::Texture& motion,
                         const TraceCamera& camera,
                         const LightShaftLights& lights,
                         const LightShaftSettings& settings)
{
    hasResult = false;

    auto width = scene.width();
    auto height = scene.height();

    if (!settings.enabled || lights.empty() || width <= 0 || height <= 0
        || !motion.isValid())
        return false;

    auto scale = std::clamp(settings.resolutionScale, 0.1f, 1.f);
    auto marchWidth = std::max(1, static_cast<int>(std::lround(width * scale)));
    auto marchHeight = std::max(1, static_cast<int>(std::lround(height * scale)));

    if (!prepare(width, height, marchWidth, marchHeight))
        return false;

    auto& march = *marchProgram;
    march.camera.set(camera);
    march.motionImage = motion;

    if (lights.sun.has_value() && lights.sun->shadow != nullptr)
        march.sun.set(*lights.sun->shadow);
    else
        march.sun.setUnshadowed(*standInMaps);

    auto sun = lights.sun.value_or(LightShaftSun {});
    march.sunLight = withW(sun.travel, sun.shadow != nullptr ? 1.f : 0.f);
    march.sunRadiance = withW(sun.radiance, lights.sun.has_value() ? 1.f : 0.f);

    setSpots(march, lights, *standInMaps);
    march.caustics.set(lights.caustics, *standInCaustics);

    march.march = Vec4 {std::max(settings.density, 0.f),
                        std::clamp(settings.anisotropy, -0.95f, 0.95f),
                        static_cast<float>(std::max(settings.steps, 1)),
                        std::max(settings.maxDistance, 0.f)};
    const auto& underWater = settings.underWater;
    march.underWater =
        Vec4 {std::max(underWater.density, 0.f),
              std::clamp(settings.anisotropy * underWater.anisotropy, -0.95f, 0.95f),
              std::clamp(underWater.contrast, 0.f, 0.95f),
              0.f};
    march.target = Vec4 {1.f / static_cast<float>(marchWidth),
                         1.f / static_cast<float>(marchHeight),
                         static_cast<float>(frameIndex % 64),
                         0.f};

    {
        auto descriptor = GPU::RenderPassDescriptor {};
        descriptor.label = "Light shafts";
        auto pass = frame.beginPass(*scattering, descriptor);
        pass.draw(march);
    }

    auto& composite = *compositeProgram;
    composite.sceneImage = scene;
    composite.scatteringImage = *scattering;
    composite.texelSize = Vec4 {
        1.f / static_cast<float>(width), 1.f / static_cast<float>(height), 0.f, 0.f};
    composite.strength = Vec4 {std::max(settings.intensity, 0.f),
                               1.f / static_cast<float>(marchWidth),
                               1.f / static_cast<float>(marchHeight),
                               settings.smooth ? 1.f : 0.f};

    {
        auto descriptor = GPU::RenderPassDescriptor {};
        descriptor.label = "Light shaft composite";
        auto pass = frame.beginPass(*result, descriptor);
        pass.draw(composite);
    }

    ++frameIndex;
    hasResult = true;
    return true;
}

const GPU::Texture* LightShafts::getResult() const
{
    return hasResult && result.has_value() ? &*result : nullptr;
}

const GPU::Texture* LightShafts::getScattering() const
{
    return hasResult && scattering.has_value() ? &*scattering : nullptr;
}
} // namespace EACPModels::Blocks
