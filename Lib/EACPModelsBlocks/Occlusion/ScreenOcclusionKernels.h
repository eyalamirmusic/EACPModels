#pragma once

#include "../Trace/TraceSurfaces.h"

// The passes of ScreenOcclusion, each dispatched over its grid. The surfaces
// are TraceSurfaces.h's records, as GBufferSurfaceKernel writes them.
namespace EACPModels::Blocks
{
// How much of the light around each pixel the surfaces near it on the screen
// leave, 0 to 1, ambient in x and direct in y: their rise over the pixel's own
// plane, fading out at the radius, so a surface far in front of another never
// darkens it.
struct ScreenOcclusionKernel final : GPU::ComputeProgram
{
    ScreenOcclusionKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::OutputBuffer> occlusion;
    // The radius, the intensity, the contact distance and the contact's
    // intensity.
    GPU::Uniform<GPU::Float4> reach;
    // x: the pixels a world unit covers one unit away; y: the most pixels the
    // radius may cover; z: the contact's intensity on direct light.
    GPU::Uniform<GPU::Float4> lens;

    EACP_SHADER(surfaces, occlusion, reach, lens)

private:
    GPU::Float occludedWithin(const GPU::Float& radius,
                              const GPU::Float& pixels,
                              int samples);
};

// A blur along one axis that keeps to each pixel's own plane.
struct OcclusionBlurKernel : GPU::ComputeProgram
{
    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::InputBuffer> occlusion;

protected:
    GPU::Float2 blurredAlong(float across, float down);
};

// The blur along the rows.
struct ScreenOcclusionBlurKernel final : OcclusionBlurKernel
{
    ScreenOcclusionBlurKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::OutputBuffer> blurred;

    EACP_SHADER(surfaces, occlusion, blurred)
};

// The same blur down the columns, into the record sampleScreenOcclusion reads:
// the ambient light left in x, the direct light left in y, and the view depth,
// -1 where nothing was drawn, in z.
struct ScreenOcclusionComposeKernel final : OcclusionBlurKernel
{
    ScreenOcclusionComposeKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::OutputBuffer> records;

    EACP_SHADER(surfaces, occlusion, records)
};
} // namespace EACPModels::Blocks
