#pragma once

#include "DepthOfFieldPrograms.h"
#include "FocusMaths.h"

#include <optional>

// Depth of field for a game's own renderer: with no pass open, after the
// scene (and its temporal resolve, which the blur would otherwise smear):
//
//   if (dof.render(frame, hdrScene, *gBuffer.getMotion(), settings))
//       scene = dof.getResult();
//
// The blur is the circle of confusion of a thin lens (FocusMaths.h), read
// from the G-buffer's view depth, near and far in one gather.
namespace EACPModels::Blocks
{
class DepthOfField final
{
public:
    DepthOfField();
    ~DepthOfField();
    DepthOfField(DepthOfField&&) noexcept;
    DepthOfField& operator=(DepthOfField&&) noexcept;

    // Blurs scene (RGBA16Float) by the depth in motion (a G-buffer motion
    // target, any size) into the result, the scene's size. False, with no
    // result, while disabled or when the target or program could not be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const GPU::Texture& motion,
                const DepthOfFieldSettings& settings);

    const GPU::Texture* getResult() const;

private:
    OwningPointer<DepthOfFieldProgram> program;
    std::optional<GPU::Texture> target;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
