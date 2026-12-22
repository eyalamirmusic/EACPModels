#include "SpotShadowMaps.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
int countOf(const SpotShadowMapSettings& settings)
{
    return std::max(settings.numSpots, 0);
}

bool changesTarget(const SpotShadowMapSettings& before,
                   const SpotShadowMapSettings& after)
{
    return before.size != after.size
           || std::max(countOf(before), 1) != std::max(countOf(after), 1);
}

bool changesCasterPipeline(const SpotShadowMapSettings& before,
                           const SpotShadowMapSettings& after)
{
    return before.depthBiasConstant != after.depthBiasConstant
           || before.depthBiasSlope != after.depthBiasSlope;
}
} // namespace

SpotShadowFit fitSpotShadow(const PunctualLight& spot,
                            const ShadowDepthRange& range,
                            int mapSize)
{
    auto halfAngle = spotShadowFieldOfView(spot) * 0.5f;
    auto size = static_cast<float>(std::max(mapSize, 1));
    return {spotShadowViewProjection(spot, range),
            2.f * std::tan(halfAngle) / size,
            range};
}

SpotShadowMaps::SpotShadowMaps(const SpotShadowMapSettings& settingsToUse)
    : settings(settingsToUse)
{
    fits.resize(countOf(settings));
}

void SpotShadowMaps::setSettings(const SpotShadowMapSettings& settingsToUse)
{
    if (changesTarget(settings, settingsToUse))
    {
        target.reset();
        ++generation;
    }
    else if (changesCasterPipeline(settings, settingsToUse))
    {
        ++generation;
    }

    settings = settingsToUse;
    fits.resize(countOf(settings));
}

void SpotShadowMaps::fitSpot(int spot,
                             const PunctualLight& light,
                             const ShadowDepthRange& range)
{
    setSpot(spot, fitSpotShadow(light, range, settings.size));
}

void SpotShadowMaps::setSpot(int spot, const SpotShadowFit& fit)
{
    if (spot >= 0 && spot < fits.size())
        fits[spot] = fit;
}

Frustum SpotShadowMaps::getCasterFrustum(int spot) const
{
    return Frustum::fromViewProjection(fits[spot].viewProjection,
                                       FrustumPlanes::SidesNearAndFar);
}

int SpotShadowMaps::targetLayers() const
{
    return std::max(countOf(settings), 1);
}

const GPU::Texture& SpotShadowMaps::getTarget()
{
    if (!target.has_value())
        target = makeShadowTarget({.size = std::max(settings.size, 1),
                                   .kind = GPU::TextureType::TwoDArray,
                                   .layers = targetLayers()});

    return *target;
}

GPU::RenderPass SpotShadowMaps::beginCasterPass(GPU::Frame& frame,
                                                int spot,
                                                std::string_view label)
{
    return beginShadowCasterPass(
        frame, getTarget(), std::clamp(spot, 0, targetLayers() - 1), label);
}

GPU::RenderPipelineDescriptor SpotShadowMaps::makeCasterPipeline() const
{
    return makeShadowCasterPipeline(
        {.constant = settings.depthBiasConstant, .slope = settings.depthBiasSlope});
}
} // namespace EACPModels::Blocks
