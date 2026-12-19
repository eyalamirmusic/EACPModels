#pragma once

#include "../Program/ComposedProgram.h"

// Colour grading on the display-referred colour, after the tone curve and
// its encode: contrast about mid grey, saturation about the luma, then the
// lift, gamma and gain of a colourist's three wheels, per channel:
//
//   graded = (gain * (c + lift * (1 - c))) ^ (1 / gamma)
//
// so lift moves the blacks and barely the whites, gain the whites and not
// the blacks, and gamma the mid-tones with both ends held. From a present or
// tonemap program's define():
//
//   ColourGradingUniforms grading;                    // a program member
//   grading.visit(visitor);                           // in reflectMembers
//   auto graded = applyColourGrading(grading, mapped); // define()
//   grading.set(settings);                            // each frame
//
// Disabled settings leave the colour exactly as it was. Header-only but for
// the CPU reference, as the shader tool builds the programs that hold one
// without linking this library.
namespace EACPModels::Blocks
{
struct ColourGradingSettings final
{
    bool operator==(const ColourGradingSettings&) const = default;

    bool enabled = false;

    Vec3 lift {0.f, 0.f, 0.f};
    Vec3 gamma {1.f, 1.f, 1.f};
    Vec3 gain {1.f, 1.f, 1.f};

    // 0 grey, 1 as it was, above 1 more vivid.
    float saturation = 1.f;

    // About 0.5: 1 as it was, above 1 harder.
    float contrast = 1.f;
};

// The CPU reference of applyColourGrading: what a display colour becomes.
Vec3 gradeColour(const Vec3& colour, const ColourGradingSettings& settings);

struct ColourGradingUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksGradingLift", lift);
        visitor("blocksGradingGamma", inverseGamma);
        visitor("blocksGradingGain", gain);
    }

    void set(const ColourGradingSettings& settings)
    {
        auto inverse = [](float value)
        { return 1.f / (value > 1e-4f ? value : 1e-4f); };
        lift = Vec4 {settings.lift.x,
                     settings.lift.y,
                     settings.lift.z,
                     settings.enabled ? 1.f : 0.f};
        inverseGamma = Vec4 {inverse(settings.gamma.x),
                             inverse(settings.gamma.y),
                             inverse(settings.gamma.z),
                             settings.saturation};
        gain = Vec4 {
            settings.gain.x, settings.gain.y, settings.gain.z, settings.contrast};
    }

    // xyz the lift, w 1 when grading is on.
    GPU::Uniform<GPU::Float4> lift;
    // xyz 1 / gamma, w the saturation.
    GPU::Uniform<GPU::Float4> inverseGamma;
    // xyz the gain, w the contrast.
    GPU::Uniform<GPU::Float4> gain;
};

inline GPU::Float3 applyColourGrading(ColourGradingUniforms& grading,
                                      const GPU::Float3& colour)
{
    using namespace eacp::GPU;

    auto contrasted = (colour - 0.5f) * grading.gain.w() + 0.5f;
    auto luma = contrasted.x() * 0.2126f + contrasted.y() * 0.7152f
                + contrasted.z() * 0.0722f;
    auto saturated = (contrasted - luma) * grading.inverseGamma.w() + luma;
    auto clamped = clamp(saturated, 0.f, 1.f);
    auto lifted = clamped + grading.lift.xyz() * (1.f - clamped);
    auto gained = max(lifted * grading.gain.xyz(), 0.f);
    auto graded = clamp(pow(gained, grading.inverseGamma.xyz()), 0.f, 1.f);
    return select(grading.lift.w() > 0.5f, graded, colour);
}
} // namespace EACPModels::Blocks
