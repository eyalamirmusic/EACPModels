#pragma once

#include "../GBuffer/GBufferTargets.h"
#include "GlobalIllumination.h"
#include "HitShading.h"
#include "RayTracingTier.h"
#include "SurfaceRays.h"
#include "TraceDenoiser.h"
#include "TraceLights.h"
#include "TraceResolve.h"
#include "Tracer.h"

#include <optional>

// Ray-traced reflections, shadows, ambient occlusion and one-bounce global
// illumination from a G-buffer, assembled from the trace pieces: surface
// records from the G-buffer, rays from them, the tracer's hits, shading at the
// hits of reflection and global illumination rays, a denoiser per
// effect (reprojected through the G-buffer's motion), and the records a
// renderer's shader reads (TraceResolve.h's three per trace pixel). Each frame,
// after the G-buffer and before the pass that shades the scene:
//
//   traced.setScene(scene, materials);        // when the geometry changes
//   traced.updateInstances(instances);        // when only placements do
//   traced.setLights(lights);
//   traced.setEnvironment(environment);
//   traced.render(frame, gBuffer, TraceCamera::fromView(view, fov, aspect),
//                 settings);
//   // bind *traced.result(), sized traced.gridSize(), to the scene's shader
//
// Shadows go to the lights shadowLights() names, one channel each.
//
// A renderer that draws see-through surfaces (glass) over the opaque ones
// keeps two G-buffers: the opaque surfaces alone (render) and the front-most
// surfaces (renderOverlay, given the opaque motion target too). The overlay
// traces only where the front surface lies nearer than the opaque one, so what
// is seen through the glass keeps lighting of its own, and its records read as
// render's do.
namespace EACPModels::Blocks
{
// The instance mask bit shadow and occlusion rays look for. An instance whose
// mask leaves it out, such as glass the light passes through, is seen in
// reflections but neither shadows nor occludes.
inline constexpr std::uint32_t tracedOccluderMask = 0x01u;

struct TracedLightingSettings
{
    bool reflections = false;
    bool shadows = false;
    bool occlusion = false;
    bool globalIllumination = false;

    RayTracingTier tier = chooseRayTracingTier();

    // How far an occluding surface darkens a point, in world units.
    float occlusionRadius = 1.f;

    // How far away a surface may be and still bounce light onto a point, in
    // world units: past it a ray sees the environment, so indoors it should
    // span the room.
    float globalIlluminationReach = 20.f;

    // The brightest one global illumination ray may be, as a luminance in the
    // lights' units, so a lone ray that found a lamp leaves no speck; 0 leaves
    // them alone.
    float globalIlluminationClamp = 10.f;

    // Surfaces at most this rough reflect one mirror ray.
    float mirrorRoughness = 0.05f;

    // How far rays start off their surface: this, plus rayBiasPerDepth times
    // the view depth, along the normal.
    float rayBias = 1e-3f;
    float rayBiasPerDepth = 1.5e-3f;

    // Shadows and occlusion, bounded by one, and global illumination, whose
    // rays rarely find the light together (globalIlluminationClamp bounds
    // them), ignore suppressFireflies. Global illumination, the smoothest of
    // them, is given one pass more than the tier's denoiserIterations.
    TraceDenoiserSettings denoiser;

    bool anyEnabled() const
    {
        return reflections || shadows || occlusion || globalIllumination;
    }
};

// The settings as the tier allows them: occlusion and global illumination off
// where the tier traces none.
TracedLightingSettings
    tracedSettingsWithinTier(const TracedLightingSettings& settings);

// The bytes of each grid-sized buffer TracedLighting makes for a grid, 0 for
// one it does not make: the scratch both layers share, then one layer's own
// (its denoisers' together).
struct TracedLightingBufferBytes
{
    std::int64_t rays = 0;
    std::int64_t hits = 0;
    std::int64_t visibility = 0;
    std::int64_t radiance = 0;
    std::int64_t lightRays = 0;

    std::int64_t surfaces = 0;
    std::int64_t reflectionSignal = 0;
    std::int64_t shadowSignal = 0;
    std::int64_t occlusionSignal = 0;
    std::int64_t bouncedSignal = 0;
    std::int64_t traced = 0;
    std::int64_t denoisers = 0;

    // Where the tier's softLightingScale gives occlusion and global
    // illumination a coarser grid: its surfaces and the signals denoised on
    // it, which occlusionSignal and bouncedSignal are then upsampled from.
    std::int64_t softSurfaces = 0;
    std::int64_t softOcclusionSignal = 0;
    std::int64_t softBouncedSignal = 0;

    std::int64_t scratch() const;
    std::int64_t layer() const;
};

TracedLightingBufferBytes
    tracedLightingBufferBytes(const TraceGridSize& grid,
                              const TracedLightingSettings& settings);

// Everything TracedLighting allocates per trace grid for these settings: the
// shared scratch, the opaque layer and, with reflections on, the overlay
// layer renderOverlay adds at the tier's overlayScale (counted whether or not
// a scene has see-through surfaces). The scene's geometry and materials are not included.
std::int64_t tracedLightingBytes(const TraceGridSize& grid,
                                 const TracedLightingSettings& settings);

// The grid a width x height G-buffer's lighting is composed at, of which the
// overlay and the soft effects take overlayGrid and softLightingGrid: the
// tier's scale, fitted to one binding's limit and, for a budgeted tier, shrunk until
// tracedLightingBytes fits its budget. Empty (no tracing) where a budgeted
// grid would fall under minimumBudgetedTracePixels.
TraceGridSize tracedLightingGrid(int width,
                                 int height,
                                 const TracedLightingSettings& settings);

class TracedLighting
{
public:
    TracedLighting();
    ~TracedLighting();
    TracedLighting(TracedLighting&&) noexcept;
    TracedLighting& operator=(TracedLighting&&) noexcept;

    // The geometry and each instance's material (by TraceInstance::id).
    bool setScene(const TraceScene& scene, Span<const TraceMaterial> materials);

    // The same materials with other colours or emission, such as a lamp
    // dimming: uploaded where any changed, so it may be called every frame.
    // Ignored unless there are as many as setScene had.
    void updateMaterials(Span<const TraceMaterial> materials);

    // The scene's instances moved: refitted, not rebuilt.
    bool updateInstances(Span<const TraceInstance> instances);

    bool hasScene() const;

    void setLights(Span<const PunctualLight> lights);

    void setEnvironment(const TraceEnvironment& environment);

    // Traces what the settings ask for over the G-buffer's surfaces at the
    // tier's resolution, in compute passes of its own. False, leaving no
    // result, with nothing enabled, no scene, no device or no G-buffer.
    bool render(GPU::Frame& frame,
                const GBufferTargets& gBuffer,
                const TraceCamera& camera,
                const TracedLightingSettings& settings);

    // The same from the G-buffer's two textures.
    bool render(GPU::Frame& frame,
                const GPU::Texture& surface,
                const GPU::Texture& motion,
                const TraceCamera& camera,
                const TracedLightingSettings& settings);

    // Reflections alone (settings' other effects ignored) over the front
    // surfaces lying nearer than the opaque ones behindMotion holds, on the
    // tier's overlayGrid; inactive elsewhere. False, leaving no overlay
    // result, as render, or when settings.reflections is off.
    bool renderOverlay(GPU::Frame& frame,
                       const GPU::Texture& frontSurface,
                       const GPU::Texture& frontMotion,
                       const GPU::Texture& behindMotion,
                       const TraceCamera& camera,
                       const TracedLightingSettings& settings);

    // The last render's records (tracedLightingRecordCount per trace pixel),
    // null before one.
    const GPU::Buffer* result() const;
    TraceGridSize gridSize() const;

    // The same for the last renderOverlay: neutral records where it was
    // inactive.
    const GPU::Buffer* overlayResult() const;
    TraceGridSize overlayGridSize() const;
    const GPU::Buffer* overlaySurfaceRecords() const;
    const TraceDenoiser& overlayDenoiser() const;

    // Which light each shadow channel holds, -1 for none, as setLights chose
    // them (chooseTracedShadowLights).
    const Array<int, maxTracedShadowLights>& shadowLights() const;

    // The surface records the last render traced from.
    const GPU::Buffer* surfaceRecords() const;

    // The denoised signals of the last render, null for an effect that was
    // off: the mean reflected radiance, the three lights' visibility, the
    // occlusion, the bounced irradiance over pi (the last two on the tier's
    // softLightingGrid). Read resultBuffer(): they make no result() texture.
    const TraceDenoiser& reflectionDenoiser() const;
    const TraceDenoiser& shadowDenoiser() const;
    const TraceDenoiser& occlusionDenoiser() const;
    const TraceDenoiser& globalIlluminationDenoiser() const;

    // Forgets the denoisers' histories and restarts the rays' noise sequence,
    // for a cut, so the frames after one repeat as the jitter's do.
    void resetHistory();

    int frameIndex() const { return opaque.frameCount; }

    // The bytes of the grid-sized buffers made so far, the quantity
    // tracedLightingBytes estimates.
    std::int64_t gridBufferBytes() const;

private:
    struct Kernels;

    struct Layer
    {
        void reset();

        TraceGridSize grid;
        std::optional<GPU::Buffer> surfaces;
        std::optional<GPU::Buffer> reflectionSignal;
        std::optional<GPU::Buffer> shadowSignal;
        std::optional<GPU::Buffer> occlusionSignal;
        std::optional<GPU::Buffer> bouncedSignal;
        std::optional<GPU::Buffer> traced;
        TraceGridSize softGrid;
        std::optional<GPU::Buffer> softSurfaces;
        std::optional<GPU::Buffer> softOcclusionSignal;
        std::optional<GPU::Buffer> softBouncedSignal;
        TraceDenoiser reflectionFilter;
        TraceDenoiser shadowFilter;
        TraceDenoiser occlusionFilter;
        TraceDenoiser bouncedFilter;
        bool hasResult = false;
        int frameCount = 0;

        bool upsamplesSoftLighting() const { return softGrid != grid; }
    };

    // What an effect is traced over: a grid, its surfaces, and the signal its
    // samples resolve to.
    struct TraceTarget
    {
        TraceGridSize grid;
        const GPU::Buffer& surfaces;
        GPU::Buffer& signal;
    };

    bool canTrace(const TracedLightingSettings& settings) const;
    bool prepare(Layer& layer,
                 const TraceGridSize& size,
                 const TracedLightingSettings& settings);
    void traceLayer(GPU::Frame& frame,
                    Layer& layer,
                    std::string_view name,
                    const GPU::Texture& motionImage,
                    const TraceCamera& camera,
                    const TracedLightingSettings& settings);
    // Up to the resolved signal, leaving it to be denoised.
    void traceGlobalIllumination(GPU::ComputePass& pass,
                                 const Layer& layer,
                                 const TraceTarget& target,
                                 const TracedLightingSettings& settings);

    // A soft effect's denoised signal at the layer's grid.
    const GPU::Buffer& upsampledSoftSignal(GPU::ComputePass& pass,
                                           Layer& layer,
                                           const TraceDenoiser& filter,
                                           GPU::Buffer& signal,
                                           const Vec4& nothingNear);

    struct BoundEnvironment
    {
        const GPU::Texture& cube;
        Vec4 tintAndMaxLevel;
    };

    BoundEnvironment boundEnvironment() const;
    void sizedBuffer(std::optional<GPU::Buffer>& buffer, std::int64_t bytes);
    void reportBudgetedGrid(const TraceGridSize& size,
                            const TracedLightingSettings& settings);

    OwningPointer<Tracer> tracer;
    OwningPointer<Kernels> kernels;
    bool sceneSet = false;
    int materialCount = 0;
    Vector<TraceMaterial> currentMaterials;
    int lightCount = 0;
    Array<int, maxTracedShadowLights> shadowChannels {-1, -1, -1};
    TraceEnvironment environment;

    // One buffer per frame in flight, so a lamp that changes every frame never
    // waits for the GPU to finish with the last frame's.
    GPU::RetainedInstances<Vec4> materials;
    const GPU::Buffer* boundMaterials = nullptr;
    std::optional<GPU::Buffer> lights;
    std::optional<GPU::Buffer> rays;
    std::optional<GPU::Buffer> hits;
    std::optional<GPU::Buffer> visibility;
    std::optional<GPU::Buffer> radiance;
    std::optional<GPU::Buffer> lightRays;
    std::optional<GPU::Texture> fallbackCube;

    Layer opaque;
    Layer overlay;
};
} // namespace EACPModels::Blocks
