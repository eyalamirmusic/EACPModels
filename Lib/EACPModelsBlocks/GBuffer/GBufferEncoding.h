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
// and 1 in w where something was drawn.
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

template <typename Program>
void writeGBufferTexels(Program& program, const GBufferTexels& texels)
{
    program.setFragment(gBufferSurfaceTarget, texels.surface);
    program.setFragment(gBufferMotionTarget, texels.motion);
}
} // namespace EACPModels::Blocks
