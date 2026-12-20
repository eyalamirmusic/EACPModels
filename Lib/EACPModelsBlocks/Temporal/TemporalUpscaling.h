#pragma once

#include "TemporalJitter.h"

#include <eacp/GPU/Upscaling/TemporalUpscaler.h>

#include <optional>

// Rendering at a lower resolution and rebuilding the output's from jittered
// frames over time, through eacp's GPU::TemporalUpscaler (the platform's,
// MetalFX on Apple, or eacp's compute fallback). It takes the place of
// TemporalAntialiasing, which it also does. Each frame, before the scene:
//
//   auto input = getUpscaleInputSize(output, renderScale);
//   auto jitter = upscaling.beginFrame(input, output, settings);
//   auto projection = getJitteredProjection(camera, jitter, input.width,
//                                           input.height);
//
// the G-buffer at the input size (GBufferTargets, prepared with sampleable
// depth, its motion through the projection without the jitter) and the scene
// drawn there through that projection, then, with no pass open:
//
//   if (upscaling.upscale(frame, hdrScene, *gBuffer.getSurface(),
//                         *gBuffer.getMotion()))
//       present(*upscaling.getResult());
//
// A cut, a teleport or a new scene calls resetHistory().
namespace EACPModels::Blocks
{
struct UpscaleSize final
{
    bool operator==(const UpscaleSize&) const = default;

    int width = 0;
    int height = 0;
};

struct UpscalingSettings final
{
    bool operator==(const UpscalingSettings&) const = default;

    // Off keeps no upscaler, no targets and no history, and gives no jitter.
    bool enabled = false;

    // The format of the scene colour upscale() is handed.
    GPU::TextureFormat colourFormat = GPU::TextureFormat::RGBA16Float;

    // Whether the depth is reversed: near at 1, far at 0.
    bool reversedDepth = false;
};

inline constexpr auto minimumRenderScale = 0.25f;
inline constexpr auto maximumRenderScale = 1.f;

// The scale clamped to [minimumRenderScale, maximumRenderScale]; a scale
// that is not a number is the maximum.
float clampRenderScale(float renderScale);

// The input size for an output size at a render scale (clamped), each side
// rounded and at least a pixel. Empty for an empty output.
UpscaleSize getUpscaleInputSize(const UpscaleSize& output, float renderScale);

// About 2560 x 1440: what a full-quality frame can draw at full scale.
inline constexpr auto defaultRenderPixelBudget = 2560.0 * 1440.0;

// The render scale (clamped) whose input holds about budgetPixels pixels for
// an outputWidth x outputHeight output: 1 when the output fits the budget.
float getRenderScaleForPixelBudget(int outputWidth,
                                   int outputHeight,
                                   double budgetPixels = defaultRenderPixelBudget);

class TemporalUpscaling final
{
public:
    TemporalUpscaling();
    ~TemporalUpscaling();
    TemporalUpscaling(TemporalUpscaling&&) noexcept;
    TemporalUpscaling& operator=(TemporalUpscaling&&) noexcept;

    // Starts a frame drawn at input and shown at output, and gives its jitter
    // in input pixels (x right, y down) from eacp's sequence for that ratio;
    // zero, with the upscaler, targets and history dropped, while the
    // settings are disabled or a size is empty. New sizes or settings make
    // the upscaler again and start the history again.
    Vec2 beginFrame(const UpscaleSize& input,
                    const UpscaleSize& output,
                    const UpscalingSettings& settings);

    // The jitter beginFrame gave.
    Vec2 getJitter() const;

    // Frames begun since the history last started.
    int getFrameIndex() const;

    // Jitter positions before the sequence repeats at these sizes.
    int getPhaseCount() const;

    UpscaleSize getInputSize() const;
    UpscaleSize getOutputSize() const;

    // Rebuilds the output from colour (the jittered scene at the input size,
    // in the settings' format, already multiplied by preExposure), the depth
    // of depthTarget (an input-sized target made with sampleable depth whose
    // pass kept it) and motion (a G-buffer motion target at the input size),
    // and the history. Call with no pass open. False, with no result, while
    // disabled, when a texture is missing or the wrong size, or the upscaler
    // or a target could not be made.
    bool upscale(GPU::Frame& frame,
                 const GPU::Texture& colour,
                 const GPU::Texture& depthTarget,
                 const GPU::Texture& motion,
                 float preExposure = 1.f);

    // The last upscale's output, RGBA16Float at the output size; null
    // without one.
    const GPU::Texture* getResult() const;

    // Whether the platform's upscaler runs rather than eacp's fallback; false
    // without an upscaler.
    bool isNative() const;

    // The next upscale starts from the current frame alone.
    void resetHistory();

private:
    bool prepare(GPU::TextureFormat motionFormat);

    std::optional<GPU::TemporalUpscaler> upscaler;
    std::optional<GPU::Texture> output;
    UpscaleSize inputSize;
    UpscaleSize outputSize;
    UpscalingSettings current;
    int frameIndex = 0;
    int phaseCount = 1;
    bool historyValid = false;
    bool hasResult = false;
    Vec2 jitter;
};
} // namespace EACPModels::Blocks
