#pragma once

#include "CubePrefilter.h"

#include <EACPModels/Maths/Bounds.h>
#include <EACPModels/Scene/SceneCamera.h>
#include <eacp/Graphics/Graphics.h>

#include <cstdint>
#include <functional>

namespace EACPModels::Render
{
namespace Graphics = eacp::Graphics;

struct ReflectionProbeSettings
{
    // Where the scene is seen from, best clear of furniture and near the
    // room's middle.
    Vec3 position;

    // The walls the reflections are projected onto; empty leaves them
    // infinitely far away.
    Bounds roomBounds;

    // The cube's face size and levels, as CubePrefilterSettings'.
    int size = 256;
    int levels = 6;

    float nearPlane = 0.05f;
    float farPlane = 100.f;

    // Dims what is brighter than this to it, as linear radiance, so a small
    // light or highlight does not sparkle in rough reflections; 0 for no limit.
    float radianceClamp = 0.f;

    bool operator==(const ReflectionProbeSettings&) const = default;
};

// The scene around a point, drawn into a cube and prefiltered as an
// environment's is (CubePrefilter), for a room to reflect itself rather than
// the sky.
//
// It is captured on request alone: first when made, then after
// requestCapture(), another model or a rebuilt GPU device. Renderer captures
// the one setReflectionProbe gives it; a game with a renderer of its own calls
// capture() when needsCapture().
class ReflectionProbe
{
public:
    // Draws the scene into the open pass, on an RGBA16Float target with depth
    // and this many samples, as linear radiance.
    using DrawScene = std::function<void(
        GPU::RenderPass& pass, const SceneCamera& camera, int sampleCount)>;

    explicit ReflectionProbe(const ReflectionProbeSettings& settings = {});
    ReflectionProbe(ReflectionProbe&&) noexcept;
    ReflectionProbe& operator=(ReflectionProbe&&) noexcept;
    ~ReflectionProbe();

    const ReflectionProbeSettings& getSettings() const;

    void requestCapture();

    // modelUpload is GpuModel::uploadId. While pipelines the last capture
    // needed are still building (GPU::AsyncPipelines), its answer waits for
    // them.
    bool needsCapture(std::uint64_t modelUpload) const;

    // Draws and prefilters the six faces, with no pass open. isReady() is
    // false while drawScene runs, so a scene that binds the probe only when
    // ready never reflects its own capture.
    void capture(GPU::Frame& frame,
                 std::uint64_t modelUpload,
                 int sampleCount,
                 const Graphics::Color& clearColour,
                 const DrawScene& drawScene);

    // As DrawScene; false when it left something out for a later frame to draw.
    using DrawScenePart = std::function<bool(
        GPU::RenderPass& pass, const SceneCamera& camera, int sampleCount)>;

    // capture() a step a call, for a view that draws something else meanwhile:
    // a face, or a level of the prefilter. Call it once a frame, inside a
    // GPU::AsyncPipelines::Scope, while needsCapture(); isReady() from the last
    // step on. A step whose pipelines are still building, or whose scene was
    // not all drawn, is taken again. Another model starts it over.
    void captureStep(GPU::Frame& frame,
                     std::uint64_t modelUpload,
                     int sampleCount,
                     const Graphics::Color& clearColour,
                     const DrawScenePart& drawScene);

    // Whether the next captureStep() draws the scene, not the prefilter.
    bool nextStepDrawsScene(std::uint64_t modelUpload) const;

    // Frees what only the capture needed. Call it once the frame that
    // captured has run; it does nothing the rest of the time. A capture by
    // steps that has not finished is given up, and starts over when next asked.
    void releaseCaptureTargets();
    bool holdsCaptureTargets() const;

    // Whether the cube holds a finished capture.
    bool isReady() const;

    // Only when isReady(). Level m holds perceptual roughness m / maxLevel().
    const GPU::Texture& specularCube() const;
    float maxLevel() const;

    // The captures drawn so far, unfinished ones too.
    int captureCount() const;

private:
    struct State;

    OwningPointer<State> state;
};

// The camera that draws a cube face, whose picture is the face mirrored left
// to right.
SceneCamera probeFaceCamera(const ReflectionProbeSettings& settings, int face);
} // namespace EACPModels::Render
