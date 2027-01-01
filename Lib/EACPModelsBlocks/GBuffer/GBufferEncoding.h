#pragma once

#include "../Program/ComposedProgram.h"

// What a thin G-buffer prepass writes, from a game's own program's define():
//
//   auto texels = makeGBufferTexels(worldNormal, roughness,
//                                   varying(currentClip), varying(previousClip));
//   writeGBufferTexels(*this, texels);
//
// currentClip and previousClip are the point's clip positions this frame and
// last, both through the projection without its jitter, so a still scene
// reads no motion; the position the program sets is through the jittered
// one, as the scene pass's. Header-only, for the shader tool.
namespace EACPModels::Blocks
{
// Target 0 of GBufferTargets: the world normal in xyz (zero where nothing was
// drawn) and the perceptual roughness in w.
inline constexpr auto gBufferSurfaceTarget = 0;

// Target 1: the motion in uv in xy (getMotionInUv: this frame's position
// minus last frame's, x right and y down), the view depth (the clip w, which
// for a perspective projection is the distance along the view axis) in z,
// and 1 in w where something was drawn, up to 2 where the temporal resolve
// should lean less on its history (withResponsiveness), or ditheredCoverage.
inline constexpr auto gBufferMotionTarget = 1;

// What the motion target is cleared to: no motion, and a depth past anything
// drawn, so the resolve's search for the nearest neighbour passes over it.
inline constexpr auto gBufferClearedDepth = 60000.f;

struct GBufferTexels final
{
    GPU::Float4 surface;
    GPU::Float4 motion;
};

// getMotionInUv, in a shader.
inline GPU::Float2 motionInUv(const GPU::Float4& currentClip,
                              const GPU::Float4& previousClip)
{
    using namespace eacp::GPU;

    auto current = currentClip.xy() / currentClip.w();
    auto previous = previousClip.xy() / previousClip.w();
    auto moved = current - previous;
    return float2(moved.x() * 0.5f, moved.y() * -0.5f);
}

inline GBufferTexels makeGBufferTexels(const GPU::Float3& worldNormal,
                                       const GPU::Float& roughness,
                                       const GPU::Float4& currentClip,
                                       const GPU::Float4& previousClip)
{
    using namespace eacp::GPU;

    auto unit = normalize(worldNormal);
    return {float4(unit, roughness),
            float4(motionInUv(currentClip, previousClip), currentClip.w(), 1.f)};
}

// The motion texel of a surface whose look changes apart from its own motion,
// as moving water's does: 0 trusts the history as any surface, 1 as little as
// TemporalResolveProgram goes. Otherwise the texel reads as drawn all the same.
inline GPU::Float4 withResponsiveness(const GPU::Float4& motion,
                                      const GPU::Float& responsiveness)
{
    using namespace eacp::GPU;
    return float4(motion.xyz(), 1.f + clamp(responsiveness, 0.f, 1.f));
}

// The w of a surface cut out by thresholds that change every frame, as hashed
// hair is (hairResolvedAlphaThreshold): the temporal resolve averages it over
// more frames, or the thresholds' pattern would show.
inline constexpr auto ditheredCoverage = 0.75f;

inline GPU::Bool hasDitheredCoverage(const GPU::Float4& motion)
{
    using namespace eacp::GPU;
    return abs(motion.w() - ditheredCoverage) < 0.125f;
}

template <typename Program>
void writeGBufferTexels(Program& program, const GBufferTexels& texels)
{
    program.setFragment(gBufferSurfaceTarget, texels.surface);
    program.setFragment(gBufferMotionTarget, texels.motion);
}
} // namespace EACPModels::Blocks
