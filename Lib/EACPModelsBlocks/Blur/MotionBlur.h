#pragma once

#include "MotionBlurMaths.h"
#include "MotionBlurPrograms.h"

#include <optional>

// Camera and object motion blur for a game's own renderer: with no pass
// open, after the scene's temporal resolve (whose history would otherwise
// smear the streaks again) and before the tone curve, so bright highlights
// streak at their full brightness:
//
//   if (blur.render(frame, hdrScene, *gBuffer.getMotion(), settings))
//       scene = blur.getResult();
//
// Three passes: the longest streak in each tile of the image, by rows and then
// by tiles, and a gather along the longest streak around each pixel
// (MotionBlurPrograms.h).
namespace EACPModels::Blocks
{
class MotionBlur final
{
public:
    MotionBlur();
    ~MotionBlur();
    MotionBlur(MotionBlur&&) noexcept;
    MotionBlur& operator=(MotionBlur&&) noexcept;

    // Blurs scene (RGBA16Float) along the motion in motion (a G-buffer
    // motion target, any size) into the result, the scene's size. False,
    // with no result, while disabled or when a target or program could not
    // be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const GPU::Texture& motion,
                const MotionBlurSettings& settings);

    const GPU::Texture* getResult() const;

    // The longest streak of each tile, after a render.
    const GPU::Texture* getTiles() const;

private:
    bool prepare(int width, int height, int tileSize);

    OwningPointer<MotionBlurRowProgram> rowProgram;
    OwningPointer<MotionBlurTileProgram> tileProgram;
    OwningPointer<MotionBlurProgram> gatherProgram;
    std::optional<GPU::Texture> rowTarget;
    std::optional<GPU::Texture> tileTarget;
    std::optional<GPU::Texture> target;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
