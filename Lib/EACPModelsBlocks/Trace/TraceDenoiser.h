#pragma once

#include "TraceTypes.h"

#include <optional>

// A traced signal's denoiser: temporal accumulation, then an edge-aware
// a-trous wavelet filter (5x5 B3-spline taps, the step doubling each pass),
// both steered by a guide of each pixel's normal and depth, and the result
// written to an RGBA16Float texture a composite samples.
//
// The signal is one float4 per pixel, pixel (x, y) at y * width + x, its w 0
// where nothing was sampled: such a pixel is left as it is and costs next to
// nothing, but its neighbours still blend it in. The guide
// is one float4 (normal, depth) per pixel, every guideStride records: 2 reads
// the closest hits of the primary rays (a TraceHit's first record) directly.
// A depth below zero is a pixel with nothing in it, which no neighbour is
// blended into. Given a G-buffer's motion target (GBufferTargets::getMotion,
// uv motion in xy), each pixel's history is read where its surface was last
// frame, so it survives the camera and objects moving; without one it is read
// in place. Either way it is rejected where the normal or depth it was
// gathered on differs, or where the surface came from off the screen.
namespace EACPModels::Blocks
{
struct TraceDenoiserSettings
{
    bool temporal = true;
    float maxHistory = 32.f;
    // A pixel keeps its history while its normal stays within this cosine and
    // its depth within this fraction.
    float historyNormal = 0.9f;
    float historyDepth = 0.05f;
    int iterations = 3;
    // The filter's edge stops: the power of the normals' cosine, the allowed
    // depth difference as a fraction of depth per pixel of step, and the
    // allowed luminance difference (narrowed as history grows).
    float normalPower = 64.f;
    float depthSigma = 0.02f;
    float luminanceSigma = 1.f;
    // Dims a sample brighter than all its neighbours to the brightest of
    // them before it joins the history (or, without temporal accumulation,
    // before the first filter pass): a lone ray that found a light, which
    // the history would keep for many frames and the luminance stop as a
    // speck.
    bool suppressFireflies = true;
    // Passes over a pixel whose signal is the same all around it. Worth its
    // test for visibility, which mostly is, and not for radiance.
    bool leavesFlat = false;
};

// Last frame's history and guide in, this frame's out: two buffers each,
// swapped every frame, since a pixel reads its history from where it moved
// from.
struct TemporalAccumulationKernel final : GPU::ComputeProgram
{
    TemporalAccumulationKernel();

    void define() override;

    GPU::Uniform<GPU::InputBuffer> signal;
    GPU::Uniform<GPU::InputBuffer> guide;
    GPU::Uniform<GPU::InputBuffer> previousHistory;
    GPU::Uniform<GPU::InputBuffer> previousGuide;
    GPU::Uniform<GPU::OutputBuffer> history;
    GPU::Uniform<GPU::OutputBuffer> historyGuide;
    GPU::Uniform<GPU::Texture2D> motion;
    GPU::Uniform<GPU::UInt> guideStride;
    // x: the longest history, y: the normal cosine, z: the depth fraction,
    // w: 1 to reproject through motion, 0 to read in place.
    GPU::Uniform<GPU::Float4> limits;
    // 1 to dim each incoming firefly to its brightest neighbour.
    GPU::Uniform<GPU::Float> suppressFireflies;

    EACP_SHADER(signal,
                guide,
                previousHistory,
                previousGuide,
                history,
                historyGuide,
                motion,
                guideStride,
                limits,
                suppressFireflies)
};

// One a-trous pass: source to target, taps step pixels apart. The source's
// w is the history length the luminance stop narrows with.
struct AtrousKernel final : GPU::ComputeProgram
{
    AtrousKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> source;
    GPU::Uniform<GPU::InputBuffer> guide;
    GPU::Uniform<GPU::OutputBuffer> target;
    GPU::Uniform<GPU::UInt> guideStride;
    GPU::Uniform<GPU::Int> step;
    // x: normal power, y: depth sigma, z: luminance sigma, w: 1 to dim
    // fireflies to their brightest neighbour first.
    GPU::Uniform<GPU::Float4> stops;
    GPU::Uniform<GPU::Float> leavesFlat;

    EACP_SHADER(source, guide, target, guideStride, step, stops, leavesFlat)
};

// A signal buffer into an RGBA16Float texture, pixel for pixel.
struct SignalToTextureKernel final : GPU::ComputeProgram
{
    SignalToTextureKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> source;
    GPU::Uniform<GPU::StorageTexture2D<GPU::TextureFormat::RGBA16Float>> target;

    EACP_SHADER(source, target)
};

// What a TraceDenoiser leaves its result in: result()'s texture costs a copy,
// which a caller reading resultBuffer() alone goes without.
enum class TraceDenoiserOutput
{
    BufferAndTexture,
    Buffer
};

// What a TraceDenoiser sized width x height allocates: two histories, two
// history guides and two scratch buffers of one float4 record per pixel, the
// half-float result texture where there is one, and a one-texel still motion
// texture.
std::int64_t traceDenoiserBytes(
    int width,
    int height,
    TraceDenoiserOutput output = TraceDenoiserOutput::BufferAndTexture);

class TraceDenoiser
{
public:
    TraceDenoiser();
    ~TraceDenoiser();
    TraceDenoiser(TraceDenoiser&&) noexcept;
    TraceDenoiser& operator=(TraceDenoiser&&) noexcept;

    // Sizes the history and the result, clearing the history when the size
    // changes. False without a device or when the kernels did not build.
    bool resize(int width,
                int height,
                TraceDenoiserOutput output = TraceDenoiserOutput::BufferAndTexture);

    // Forgets the history: the next frame starts accumulating afresh.
    void reset();

    // Whether any signal joined the history since resize or reset cleared it.
    bool hasHistory() const { return historyStarted; }

    // Records signal joining the history alone, unfiltered: several traced in
    // one frame gather there before that frame's denoise.
    void accumulate(GPU::ComputePass& pass,
                    const GPU::Buffer& signal,
                    const GPU::Buffer& guide,
                    int guideStride,
                    const TraceDenoiserSettings& settings = {},
                    const GPU::Texture* motion = nullptr);

    // Records the denoise of signal into the pass: result() and
    // resultBuffer() hold it once the pass has run. motion, when given, is a
    // G-buffer motion target the history is reprojected through, of any size
    // (it is read at each pixel's centre in uv).
    void denoise(GPU::ComputePass& pass,
                 const GPU::Buffer& signal,
                 const GPU::Buffer& guide,
                 int guideStride,
                 const TraceDenoiserSettings& settings = {},
                 const GPU::Texture* motion = nullptr);

    // Null where resize was asked for the buffer alone.
    const GPU::Texture* result() const;

    // The same pixels as float4 records.
    const GPU::Buffer* resultBuffer() const;

    int width() const { return currentWidth; }
    int height() const { return currentHeight; }

    // The bytes of the buffers and textures resize made, 0 before it.
    std::int64_t allocatedBytes() const;

private:
    bool prepareKernels();

    int currentWidth = 0;
    int currentHeight = 0;
    OwningPointer<TemporalAccumulationKernel> temporal;
    OwningPointer<AtrousKernel> atrous;
    OwningPointer<SignalToTextureKernel> toTexture;
    // Two of each once sized.
    Vector<GPU::Buffer> histories;
    Vector<GPU::Buffer> historyGuides;
    int latestHistory = 0;
    bool historyStarted = false;
    Vector<GPU::Buffer> scratch;
    std::optional<GPU::Texture> stillMotion;
    std::optional<GPU::Texture> texture;
    const GPU::Buffer* lastResult = nullptr;
};
} // namespace EACPModels::Blocks
