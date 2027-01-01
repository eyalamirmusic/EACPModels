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
// Where DepthOfField finds the view depth: in a G-buffer's motion target, or as
// TemporalAntialiasing's history has it (TemporalSettings::keptDepth). Read by
// the frame's own depth, a dithered surface's pattern would come back through the
// blur, which the resolve had just taken away.
enum class FocusDepth
{
    Motion,
    TemporalHistory
};

class DepthOfField final
{
public:
    DepthOfField();
    ~DepthOfField();
    DepthOfField(DepthOfField&&) noexcept;
    DepthOfField& operator=(DepthOfField&&) noexcept;

    // Blurs scene (RGBA16Float) by the depth in depthImage (any size, holding it
    // as focusDepth says) into the result, the scene's size. False, with no
    // result, while disabled or when the target or program could not be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const GPU::Texture& depthImage,
                const DepthOfFieldSettings& settings,
                FocusDepth focusDepth = FocusDepth::Motion);

    const GPU::Texture* getResult() const;

private:
    OwningPointer<DepthOfFieldProgram> program;
    std::optional<GPU::Texture> target;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
