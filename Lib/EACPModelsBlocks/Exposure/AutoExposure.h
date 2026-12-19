#pragma once

#include "ExposurePrograms.h"
#include "ExposureSettings.h"
#include "ExposureUniforms.h"

// Auto-exposure for a game's own renderer, all on the GPU with nothing read
// back: the HDR scene's mean log2 luminance, measured into a 64 x 64 level
// and halved down to 1 x 1, then eased from last frame's into a 1 x 1
// R32Float the present program reads (ExposureUniforms).
//
//   autoExposure.render(frame, hdrTarget, settings);  // no pass open
//   autoExposure.setUniforms(present.exposure, manualExposure, hdrTarget,
//                            settings);
//
// Each frame, after the scene is drawn into its target (an RGBA16Float
// render target, read resolved when multisampled) and before the present
// pass. Disabled settings draw nothing and keep no targets.
namespace EACPModels::Blocks
{
// The size of the first level the scene is measured into.
inline constexpr auto luminanceMeasureSize = 64;

class AutoExposure final
{
public:
    AutoExposure();
    ~AutoExposure();
    AutoExposure(AutoExposure&&) noexcept;
    AutoExposure& operator=(AutoExposure&&) noexcept;

    // Measures scene and adapts. False, with no result, when the settings are
    // disabled, the scene is empty or a target or program could not be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const AutoExposureSettings& settings);

    bool hasResult() const;

    // The adapted log2 luminance, 1 x 1 R32Float; null without a result.
    const GPU::Texture* getResult() const;

    // The levels measured into, the first luminanceMeasureSize square.
    int getNumLevels() const;

    // The exposure a present program reads: manual * key / the adapted
    // luminance with a result, manual alone (fallback bound in its place)
    // without one.
    void setUniforms(ExposureUniforms& uniforms,
                     float manualExposure,
                     const GPU::Texture& fallback,
                     const AutoExposureSettings& settings) const;

    // The next render takes the measured luminance as it is, without easing.
    void resetHistory();

private:
    bool prepare();
    void measure(GPU::Frame& frame,
                 const GPU::Texture& scene,
                 const AutoExposureSettings& settings);
    void adapt(GPU::Frame& frame, const AutoExposureSettings& settings);

    Vector<GPU::Texture> levels;
    Vector<GPU::Texture> adapted;
    OwningPointer<LuminanceMeasureProgram> measureProgram;
    OwningPointer<LuminanceReduceProgram> reduceProgram;
    OwningPointer<ExposureAdaptProgram> adaptProgram;
    int latest = -1;
    bool historyValid = false;
    bool rendered = false;
};
} // namespace EACPModels::Blocks
