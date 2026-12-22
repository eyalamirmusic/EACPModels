#pragma once

#include "../Culling/Frustum.h"
#include "ShadowTargets.h"

#include <EACPModels/Shadows/ShadowMaths.h>

#include <optional>
#include <string_view>

namespace EACPModels::Blocks
{
// Runtime settings: the size and the number of spot lights rebuild the
// target, the bias the caster pipeline.
struct SpotShadowMapSettings final
{
    bool operator==(const SpotShadowMapSettings&) const = default;

    // Each spot light's map is size texels on a side, one layer of an array.
    int size = 1024;
    int numSpots = 1;

    float depthBiasConstant = 2.f;
    float depthBiasSlope = 2.5f;
};

struct SpotShadowFit final
{
    Mat4 viewProjection;
    // How wide one texel is in world units, per unit of distance from the
    // light along its axis: 2 tan(fov / 2) / size.
    float texelWorldSizePerDistance = 0.f;
    // The depth range the map was drawn over, which a soft shadow reads its
    // blockers' distances back through (SpotSoftShadow).
    ShadowDepthRange range;
};

// A spot light's perspective square over its cone (spotShadowFieldOfView),
// from range.nearPlane to range.farPlane (localShadowRange).
SpotShadowFit fitSpotShadow(const PunctualLight& spot,
                            const ShadowDepthRange& range,
                            int mapSize);

// Several spot lights' shadow maps, one depth layer each of a 2D array, as
// CascadedShadowMap keeps its cascades: each layer fitted to its light, drawn
// by its own caster pass (ShadowCasters) and sampled through
// sampleSpotShadow (LocalShadowReceivers.h).
class SpotShadowMaps final
{
public:
    explicit SpotShadowMaps(const SpotShadowMapSettings& settingsToUse = {});

    void setSettings(const SpotShadowMapSettings& settingsToUse);
    const SpotShadowMapSettings& getSettings() const { return settings; }

    // The spot light whose map is layer `spot`, 0 to settings.numSpots - 1.
    void
        fitSpot(int spot, const PunctualLight& light, const ShadowDepthRange& range);
    void setSpot(int spot, const SpotShadowFit& fit);

    int getNumSpots() const { return fits.size(); }
    const SpotShadowFit& getSpot(int spot) const { return fits[spot]; }

    // What a spot light's casters are culled with: the map's whole clip
    // volume, since the light is at its apex and nothing past the range casts.
    Frustum getCasterFrustum(int spot) const;

    // Made on first use: settings.numSpots layers (at least one) of
    // settings.size on a side.
    const GPU::Texture& getTarget();

    // Clears a spot light's depth layer and opens the pass its casters draw
    // into.
    GPU::RenderPass beginCasterPass(GPU::Frame& frame,
                                    int spot,
                                    std::string_view label = "spot shadow");

    GPU::RenderPipelineDescriptor makeCasterPipeline() const;

    // Bumped whenever the target or the caster pipeline changes.
    int getGeneration() const { return generation; }

private:
    int targetLayers() const;

    SpotShadowMapSettings settings;
    Vector<SpotShadowFit> fits;
    std::optional<GPU::Texture> target;
    int generation = 0;
};
} // namespace EACPModels::Blocks
