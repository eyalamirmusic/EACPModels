#pragma once

#include "GpuModel.h"

#include <EACPModelsBlocks/Instances/InstanceLists.h>

#include <optional>

namespace EACPModels::Render
{
using GatheredTransforms = Blocks::GatheredInstances<Blocks::NoInstanceAttributes>;

// What a view sees of the space worldMatrix places, near and far included
// unless planes leaves them out, so a primitive's bounds and a node's
// instances are tested where they are.
Blocks::Frustum localFrustum(
    const Mat4& viewProjection,
    const Mat4& worldMatrix,
    Blocks::FrustumPlanes planes = Blocks::FrustumPlanes::SidesNearAndFar);

// The longest that a shift of worldReach, any way in the world, can be in the
// space worldMatrix places.
float localReachOf(const Mat4& worldMatrix, float worldReach);

// Whether a primitive stays inside its bounds however it is posed. A skinned
// or morphed one may leave them, so it is never culled, nor is one without
// bounds.
bool staysInsideBounds(const GpuPrimitive& primitive, bool skinned);

// Whether a single draw may be seen: frustum is local to its world matrix, and
// so is reach, how far its vertices may be moved out of its bounds.
bool isDrawInView(const Blocks::Frustum& frustum,
                  const GpuPrimitive& primitive,
                  bool skinned,
                  float reach = 0.f);

// An animation hides a node by scaling it to 1e-4 or less. At that scale
// anything up to about three metres across is under half a millimetre, which
// no pass can show. Both limits have to hold: a model converted from
// millimetres (0.001) keeps its smallest parts by its scale, and a huge or
// micron-authored one stays by its size.
inline constexpr auto vanishedScale = 5e-4f;
inline constexpr auto vanishedSize = 5e-4f;

// Whether a draw has shrunk to nothing, so every pass leaves it out: all three
// axes, so a flattened one stays. A batch vanishes when all its instances do.
// What may leave its bounds never does; a skinned primitive's joints place it
// whatever its node's scale.
bool isVanished(const GpuPrimitive& primitive,
                bool skinned,
                const Mat4& worldMatrix,
                const InstanceBatch* batch = nullptr);

// Packs the batch's instances whose bounding spheres, reach added, are in the
// frustum, which is local to the batch's node, in their order; all of them
// where the primitive does not stay inside its bounds.
void gatherInstancesInView(const Blocks::Frustum& frustum,
                           const GpuPrimitive& primitive,
                           bool skinned,
                           const InstanceBatch& batch,
                           GatheredTransforms& gathered,
                           float reach = 0.f);

// The instances of a draw left after culling. transforms holds them when
// some were culled; otherwise the draw reads its batch's own buffer.
struct VisibleInstances
{
    bool any() const { return count > 0; }

    int count = 1;
    int culled = 0;
    std::optional<GPU::BufferRange> transforms;
};
} // namespace EACPModels::Render
