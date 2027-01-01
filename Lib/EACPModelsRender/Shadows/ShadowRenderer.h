#pragma once

#include "../GpuModel.h"
#include "../Shaders/ShaderFeatures.h"
#include "ShadowSettings.h"
#include "ShadowView.h"

#include <EACPModels/Lighting/Directions.h>
#include <EACPModels/Scene/SceneCamera.h>
#include <EACPModels/Shadows/ShadowMaths.h>
#include <EACPModelsBlocks/Shadows/CascadedShadowMap.h>
#include <EACPModelsBlocks/Shadows/PointShadowMap.h>
#include <EACPModelsBlocks/Shadows/SpotShadowMaps.h>
#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <optional>

namespace EACPModels::Render
{
struct PbrShader;
struct ShadowCasterShader;

// How many maps (a cascade, a spot light's layer or a cube face each) one frame
// drew or kept from the frame before, and what the drawn ones were made of.
// The culled counts are what ShadowSettings::cullCasters left out: added to
// draws and instances they give the counts without it.
struct ShadowDraws
{
    bool operator==(const ShadowDraws&) const = default;

    int mapsDrawn = 0;
    int mapsReused = 0;
    int draws = 0;
    int instances = 0;
    int culledDraws = 0;
    int culledInstances = 0;
};

// What one frame's shadow pass drew: each light's slot, the cascades, the spot
// projections and the point light's depth range.
struct ShadowFrame
{
    Vector<ShadowSlot> slots;
    Vector<ShadowCascade> cascades;
    Vector<Mat4> spotViewProjections;
    std::optional<ShadowDepthRange> pointRange;
    ShadowDraws counts;

    bool hasMaps() const { return counts.mapsDrawn + counts.mapsReused > 0; }
};

// Draws the shadow maps of a frame and hands them to the scene's draws, on
// the blocks' maps: the directional cascades, fitted to the scene's bounds,
// into a Blocks::CascadedShadowMap, each spot light into a layer of
// Blocks::SpotShadowMaps and one point light into a Blocks::PointShadowMap,
// every caster drawn through the blocks' caster pipeline (the settings'
// polygon offset and no culling, so a single-sided plane casts) with the
// deforming, alpha-tested ShadowCasterShader. Each map draws only the casters
// in its own volume, and is kept from the frame before while they and its
// light stay as they were (ShadowView).
class ShadowRenderer
{
public:
    ShadowRenderer();
    ~ShadowRenderer();
    ShadowRenderer(ShadowRenderer&&) noexcept;
    ShadowRenderer& operator=(ShadowRenderer&&) noexcept;

    // Before the pass that draws the scene. With shadows off, or no light
    // that casts, it draws nothing and the scene's draws read no map.
    void render(GPU::Frame& frame,
                const GpuModel& model,
                Span<const ShadowCaster> casters,
                const SceneCamera& camera,
                float aspectRatio,
                const ShadowSettings& settings);

    const ShadowFrame& lastFrame() const;

    // Draws every map anew in the next frame, after a cut.
    void forgetMaps();

    // Whether this frame's draws should read the maps (PbrFeatures::shadows).
    bool hasMaps() const;

    // The maps and the frame's records, or 1x1 lit stand-ins and the model's
    // fallback buffer when the frame drew none.
    void bind(PbrShader& shader, const GpuModel& model);

    // The cascades and the spot layers this frame drew, for a pass beside the
    // scene's draws that reads them (light shafts); null when not drawn.
    Blocks::CascadedShadowMap* drawnCascades();
    Blocks::SpotShadowMaps* drawnSpots();

    // Whether each caster program prepared so far came precompiled.
    struct Precompilation
    {
        ShadowCasterFeatures features;
        bool precompiled = false;
    };

    Vector<Precompilation> describePrecompilation() const;

private:
    struct CasterKey
    {
        GPU::PrimitiveTopology topology = GPU::PrimitiveTopology::Triangles;
        ShadowCasterFeatures features;
        Blocks::ShadowCasterBias bias;

        bool operator==(const CasterKey&) const = default;
    };

    struct CasterEntry
    {
        CasterKey key;
        OwningPointer<ShadowCasterShader> shader;
    };

    ShadowCasterShader& casterFor(const CasterKey& key);
    void ensureStandIns(GPU::Frame* frame);
    void drawCascades(GPU::Frame& frame,
                      const PunctualLight& sun,
                      const GpuModel& model,
                      Span<const ShadowCaster> casters,
                      const SceneCamera& camera,
                      float aspectRatio,
                      const ShadowSettings& settings);
    void drawSpots(GPU::Frame& frame,
                   int spotCount,
                   const GpuModel& model,
                   Span<const ShadowCaster> casters,
                   const ShadowSettings& settings);
    void drawPoint(GPU::Frame& frame,
                   const PunctualLight& point,
                   const GpuModel& model,
                   Span<const ShadowCaster> casters,
                   const ShadowSettings& settings);

    // Draws a map through the pass beginPass opens, or keeps it where nothing
    // it shows changed.
    template <typename BeginPass>
    void drawMap(ShadowView& view,
                 const ShadowViewVolume& volume,
                 const BeginPass& beginPass,
                 const GpuModel& model,
                 Span<const ShadowCaster> casters,
                 const ShadowSettings& settings);
    void drawCasters(GPU::RenderPass& pass,
                     const ShadowView& view,
                     const Mat4& viewProjection,
                     const GpuModel& model,
                     Span<const ShadowCaster> casters,
                     const ShadowSettings& settings);

    ShadowViewVolume cascadeVolume(const ShadowCascade& cascade,
                                   const GpuModel& model,
                                   const ShadowSettings& settings) const;
    bool holdsCascade(int index,
                      const ShadowCascade& fitted,
                      const PunctualLight& sun,
                      const GpuModel& model,
                      const ShadowSettings& settings) const;
    bool keepsFit(int index,
                  const ShadowCascade& fitted,
                  const PunctualLight& sun,
                  const GpuModel& model,
                  const ShadowSettings& settings) const;

    // ShadowSettings::windInterval.
    void holdWind(Vector<ShadowCaster>& casters, const ShadowSettings& settings);

    // How many of the point light's faces may be drawn this frame.
    int pointFacesDue(const PunctualLight& point,
                      const ShadowDepthRange& range,
                      const ShadowSettings& settings) const;
    void writeRecords(const ShadowSettings& settings,
                      const SceneCamera& camera,
                      const Vector<PunctualLight>& lights);

    // What a cascade was fitted to, apart from the camera.
    struct CascadeOrigin
    {
        bool operator==(const CascadeOrigin&) const = default;

        Vec3 sunDirection;
        Bounds sceneBounds;
    };

    // The wind the shadows last moved in, and how many frames have shown it.
    struct HeldWind
    {
        Blocks::WindValues wind;
        int frames = 0;
    };

    // The point light of the frame before.
    struct HeldPoint
    {
        Vec3 position;
        ShadowDepthRange range;
    };

    ShadowFrame frameDrawn;
    Vector<CasterEntry> casterShaders;
    Blocks::CascadedShadowMap cascadeMaps;
    Blocks::SpotShadowMaps spotMaps;
    Blocks::PointShadowMap pointMap;
    Array<ShadowView, maxShadowCascades> cascadeViews;
    Array<ShadowView, maxSpotShadows> spotViews;
    Array<ShadowView, cubeFaceCount> pointViews;
    Vector<ShadowCascade> heldCascades;
    Array<CascadeOrigin, maxShadowCascades> cascadeOrigins;
    Vec3 heldSunDirection;
    std::optional<HeldWind> heldWind;
    std::optional<HeldPoint> heldPoint;
    int nextPointFace = 0;
    std::uint64_t framesDrawn = 0;
    bool wasFrameValid = false;
    OwningPointer<GPU::StreamingBuffers> culledTransforms;
    Vector<Blocks::InstanceTransform> packedTransforms;
    std::optional<GPU::Texture> standInArray;
    std::optional<GPU::Texture> standInCube;
    bool standInsCleared = false;
    OwningPointer<GPU::StreamingBuffers> recordBuffers;
    std::optional<GPU::BufferRange> records;
};
} // namespace EACPModels::Render
