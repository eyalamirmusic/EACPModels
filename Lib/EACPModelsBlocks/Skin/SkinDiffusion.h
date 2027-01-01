#pragma once

#include "../Program/PipelinePrograms.h"
#include "../Shading/Skin.h"
#include "SkinDiffusionProgram.h"

#include <optional>

// Light spreading under the skin, in screen space: what makes skin look soft
// rather than painted. It blurs the diffuse light alone, before the albedo and
// the shine, along the rows and then the columns. With no pass open, after the
// pass that drew the light:
//
//   if (diffusion.render(frame, diffuseLight, albedo, projectionScale, settings))
//       // the scene is diffusion.getResult() times the albedo, plus the shine
//
// The blur has the same size in metres at any distance and resolution.
namespace EACPModels::Blocks
{
struct SkinDiffusionSettings final
{
    // How far each channel spreads next to the others. How far the widest one
    // goes is each pixel's own (see render).
    SkinProfile profile;

    // Taps in each of the two passes; an even count gets one more, and it stays
    // within 1 to maxSkinDiffusionSamples.
    int sampleCount = 17;

    // How far apart in view depth, in scatter radii, two points still share
    // their light.
    float depthSoftness = 2.f;
};

inline constexpr auto maxSkinDiffusionSamples = 65;

class SkinDiffusion final
{
public:
    // diffuseLight, RGBA16Float: light without albedo in rgb, view depth in
    // metres in alpha. albedo, the same size: the skin's scatter radius in
    // metres in alpha, that of the widest channel (SkinProfile's default has
    // 0.00367), and 0 where it is not skin; an 8-bit format is too coarse for
    // it. Its rgb is not read. projectionScale is the projection matrix's x and
    // y scale: 1 / (aspect tan(fov / 2)) and 1 / tan(fov / 2).
    //
    // The result is the spread light, with the depth still in alpha; pixels that
    // are not skin, or whose blur is under a pixel, keep their light. False,
    // with no result, when a target or program could not be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& diffuseLight,
                const GPU::Texture& albedo,
                Vec2 projectionScale,
                const SkinDiffusionSettings& settings);

    const GPU::Texture* getResult() const;

private:
    bool prepare(int width, int height, const SkinDiffusionSettings& settings);
    void prepareTaps(const SkinProfile& profile, int sampleCount);

    PipelinePrograms<SkinDiffusionProgram> program;
    std::optional<GPU::Texture> rows;
    std::optional<GPU::Texture> target;
    std::optional<GPU::Buffer> taps;
    SkinProfile tapsProfile;
    int tapsSampleCount = 0;
    int tapCount = 0;
    float tapReach = 0.f;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
