#include "PointShadowMap.h"

#include <algorithm>

namespace EACPModels::Blocks
{
PointShadowMap::PointShadowMap(const PointShadowMapSettings& settingsToUse)
    : settings(settingsToUse)
{
}

void PointShadowMap::setSettings(const PointShadowMapSettings& settingsToUse)
{
    if (settings.size != settingsToUse.size)
    {
        target.reset();
        ++generation;
    }
    else if (settings != settingsToUse)
    {
        ++generation;
    }

    settings = settingsToUse;
}

void PointShadowMap::fitAround(const Vec3& lightPosition,
                               const ShadowDepthRange& range)
{
    position = lightPosition;
    depthRange = range;
}

Mat4 PointShadowMap::getFaceViewProjection(int face) const
{
    return pointShadowFaceViewProjection(position, face, depthRange);
}

Frustum PointShadowMap::getCasterFrustum(int face) const
{
    return Frustum::fromViewProjection(getFaceViewProjection(face),
                                       FrustumPlanes::SidesNearAndFar);
}

const GPU::Texture& PointShadowMap::getTarget()
{
    if (!target.has_value())
        target = makeShadowTarget(
            {.size = std::max(settings.size, 1), .kind = GPU::TextureType::Cube});

    return *target;
}

GPU::RenderPass PointShadowMap::beginCasterPass(GPU::Frame& frame,
                                                int face,
                                                std::string_view label)
{
    return beginShadowCasterPass(
        frame, getTarget(), std::clamp(face, 0, cubeFaceCount - 1), label);
}

GPU::RenderPipelineDescriptor PointShadowMap::makeCasterPipeline() const
{
    return makeShadowCasterPipeline(
        {.constant = settings.depthBiasConstant, .slope = settings.depthBiasSlope});
}
} // namespace EACPModels::Blocks
