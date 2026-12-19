#pragma once

#include "../GpuModel.h"
#include "../Shaders/ShaderFeatures.h"
#include "ShadowSettings.h"

#include <EACPModels/Scene/SceneCamera.h>
#include <EACPModels/Shadows/ShadowMaths.h>
#include <EACPModelsBlocks/Shadows/CascadedShadowMap.h>
#include <EACPModelsBlocks/Shadows/PointShadowMap.h>
#include <EACPModelsBlocks/Shadows/SpotShadowMaps.h>
#include <eacp/GPU/GPU.h>

#include <optional>

namespace EACPModels::Render
{
struct PbrShader;
struct ShadowCasterShader;

// One primitive drawn into the shadow maps: where it is this frame and how it
// deforms. Blended materials cast no shadow, and the renderer leaves them out.
struct ShadowCaster
{
    const GpuPrimitive* primitive = nullptr;
    const GpuMaterial* material = nullptr;
    Mat4 worldMatrix;
    std::optional<GPU::BufferRange> jointPalette;
    Span<const float> morphWeights;

    // An instanced node's batch, drawn at worldMatrix by one instanced draw;
    // null for a single draw.
    const InstanceBatch* instances = nullptr;
};

// What one frame's shadow pass drew: each light's slot, the cascades, the spot
// projections and the point light's depth range.
struct ShadowFrame
{
    Vector<ShadowSlot> slots;
    Vector<ShadowCascade> cascades;
    Vector<Mat4> spotViewProjections;
    std::optional<ShadowDepthRange> pointRange;
    int mapPasses = 0;
    int casterDraws = 0;

    bool hasMaps() const { return mapPasses > 0; }
};

// Draws the shadow maps of a frame and hands them to the scene's draws, on
// the blocks' maps: the directional cascades, fitted to the scene's bounds,
// into a Blocks::CascadedShadowMap, each spot light into a layer of
// Blocks::SpotShadowMaps and one point light into a Blocks::PointShadowMap,
// every caster drawn through the blocks' caster pipeline (the settings'
// polygon offset and no culling, so a single-sided plane casts) with the
// deforming, alpha-tested ShadowCasterShader.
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

    // Whether this frame's draws should read the maps (PbrFeatures::shadows).
    bool hasMaps() const;

    // The maps and the frame's records, or 1x1 lit stand-ins and the model's
    // fallback buffer when the frame drew none.
    void bind(PbrShader& shader, const GpuModel& model);

    // The cascades and the spot layers this frame drew, for a pass beside the
    // scene's draws that reads them (light shafts); null when not drawn.
    Blocks::CascadedShadowMap* drawnCascades();
    Blocks::SpotShadowMaps* drawnSpots();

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
    void drawCasters(GPU::RenderPass& pass,
                     const Mat4& viewProjection,
                     const GpuModel& model,
                     Span<const ShadowCaster> casters,
                     const ShadowSettings& settings);
    void writeRecords(const ShadowSettings& settings,
                      const SceneCamera& camera,
                      const Vector<PunctualLight>& lights);

    ShadowFrame frameDrawn;
    Vector<CasterEntry> casterShaders;
    Blocks::CascadedShadowMap cascadeMaps;
    Blocks::SpotShadowMaps spotMaps;
    Blocks::PointShadowMap pointMap;
    std::optional<GPU::Texture> standInArray;
    std::optional<GPU::Texture> standInCube;
    bool standInsCleared = false;
    OwningPointer<GPU::StreamingBuffers> recordBuffers;
    std::optional<GPU::BufferRange> records;
};
} // namespace EACPModels::Render
