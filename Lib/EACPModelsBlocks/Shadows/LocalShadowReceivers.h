#pragma once

#include "PointShadowMap.h"
#include "ShadowReceiver.h"
#include "SpotShadowMaps.h"

#include <functional>

// Sampling a spot light's layer of SpotShadowMaps, or a PointShadowMap, from a
// program's fragment shader. A program keeps what the lookups read wherever
// it likes (uniforms, or a storage buffer of many lights' records) and hands
// it over as expressions.
namespace EACPModels::Blocks
{
struct SpotShadowLookup final
{
    const GPU::Uniform<GPU::TextureDepth2DArray>& maps;
    GPU::Int layer;
    // A point in the spot light's clip space (SpotShadowFit::viewProjection).
    std::function<GPU::Float4(const GPU::Float3& world)> clipOf;
    GPU::Float3 lightPosition;
    // The unit direction the light points along.
    GPU::Float3 lightAxis;
    GPU::Float texelWorldSizePerDistance;
    // In uv: how far the filter's taps spread.
    GPU::Float filterRadius;
    GPU::Float normalOffsetTexels;
};

// 1 where the spot light reaches `world`, 0 in full shadow, 1 behind the
// light. The lookup is offset along the unit `normal` by normalOffsetTexels
// texels as wide as they are at the receiver's distance, and filtered as a
// single map's (averageShadowComparisons).
GPU::Float sampleSpotShadow(ComposedProgram& program,
                            const SpotShadowLookup& lookup,
                            const ShadowFilterChoice& filter,
                            const GPU::Float3& world,
                            const GPU::Float3& normal);

// What a spot light's soft shadow adds to its lookup: the emitter's diameter
// in world units and the depth range its map was drawn with
// (SpotShadowFit::range).
struct SpotSoftShadow final
{
    GPU::Float lightSize;
    GPU::Float nearPlane;
    GPU::Float farPlane;
};

// The widest radius a soft spot shadow filters over, half its penumbra, and
// how far its blocker search reaches, in texels of the map.
inline constexpr float maxSoftShadowTexels = 24.f;

// How many depth planes each of the blocker search's taps is compared
// against, the receiver's own among them.
inline constexpr int softShadowSearchPlanes = 6;

// Percentage-closer soft shadows (Fernando, 2005) on a spot light's layer:
// nine gathers of the map around the receiver, within the reach of an emitter
// soft.lightSize across, find what stands between the two. Where one is
// blocked, comparing each with planes that close in on its blocker (a
// comparing map has no plain read) gives their mean distance and so the penumbra
// (softShadowPenumbraUv); half of it is the radius then filtered with Taps16,
// never less than lookup.filterRadius, which is also the radius where the
// search finds no blocker. Every comparison follows the plane `normal` gives
// the receiver, so a wide filter meets no shadow of its own. Offset,
// projected and lit behind the light as sampleSpotShadow is.
GPU::Float sampleSoftSpotShadow(ComposedProgram& program,
                                const SpotShadowLookup& lookup,
                                const SpotSoftShadow& soft,
                                const GPU::Float3& world,
                                const GPU::Float3& normal);

struct PointShadowLookup final
{
    const GPU::Uniform<GPU::TextureDepthCube>& map;
    GPU::Float3 lightPosition;
    // The depth range the faces were drawn with (PointShadowMap's).
    GPU::Float nearPlane;
    GPU::Float farPlane;
    // A texel's width per unit of distance along the major axis: 2 / size.
    GPU::Float texelWorldSizePerDistance;
    // How far apart the four taps are, in texels.
    GPU::Float filterSpacingTexels;
    GPU::Float normalOffsetTexels;
};

// 1 where the point light reaches `world`, 0 in full shadow: four diagonal
// taps around the direction from the light, each comparing the cube's depth
// with pointShadowDepth of the major axis's distance, offset along the unit
// `normal` as a spot's lookup is.
GPU::Float samplePointShadow(ComposedProgram& program,
                             const PointShadowLookup& lookup,
                             const GPU::Float3& world,
                             const GPU::Float3& normal);
} // namespace EACPModels::Blocks
