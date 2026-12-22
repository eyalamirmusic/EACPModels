#pragma once

#include "../Lens/LensStreakProgram.h"
#include "BloomChain.h"
#include "BloomComposite.h"
#include "BloomPrograms.h"

// Bloom for a game's own renderer: a chain of RGBA16Float levels it owns,
// filled by its own passes from the HDR scene, then added to the scene by
// the game's present program (BloomCompositeUniforms) or
// BloomCompositeProgram.
//
//   bloom.render(frame, hdrTarget, settings);         // no pass open
//   if (bloom.hasResult())
//       bloom.setComposite(present.bloom, settings.intensity);
//
// Each frame, after the pass that drew the scene into its target (an
// RGBA16Float render target, read resolved when multisampled) and before the
// pass that presents it. Disabled settings draw nothing and keep no targets.
namespace EACPModels::Blocks
{
class Bloom final
{
public:
    Bloom();
    ~Bloom();
    Bloom(Bloom&&) noexcept;
    Bloom& operator=(Bloom&&) noexcept;

    // Records the downsample passes from scene and the upsample passes back
    // up to the first level. False, with no result, when the settings are
    // disabled, the scene is empty or a target or program could not be made.
    // The streaks are drawn between the two, from the bright pass into the
    // second level, so the way up softens them and adds them to the glow.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const BloomSettings& settings,
                const LensStreakSettings& streaks = {});

    bool hasResult() const;

    // The first level after the upsample: every level's glow summed, at half
    // the scene's size. Null without a result.
    const GPU::Texture* getResult() const;

    // 1 over the levels summed into the result, so it averages them.
    float getResultScale() const;

    int getNumLevels() const;
    const Vector<BloomLevelSize>& getLevelSizes() const;

    // Points a composite at the result, for a target the scene's size; the
    // result has to outlive the frame's draws. Does nothing without a result,
    // so a frame without bloom presents through a program without it.
    void setComposite(BloomCompositeUniforms& composite, float intensity) const;

private:
    bool prepare(int width, int height, int mipCount);
    void downsampleChain(GPU::Frame& frame,
                         const GPU::Texture& scene,
                         const BloomSettings& settings);
    void upsampleChain(GPU::Frame& frame, const BloomSettings& settings);
    void drawStreaks(GPU::Frame& frame, const LensStreakSettings& settings);

    Vector<BloomLevelSize> sizes;
    Vector<GPU::Texture> levels;
    int sceneWidth = 0;
    int sceneHeight = 0;
    bool rendered = false;
    OwningPointer<BloomDownsampleProgram> downsample;
    OwningPointer<BloomUpsampleProgram> upsample;
    OwningPointer<LensStreakProgram> streakLines;
};
} // namespace EACPModels::Blocks
