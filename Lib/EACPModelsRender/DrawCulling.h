#pragma once

#include "GpuModel.h"

#include <EACPModelsBlocks/Instances/InstanceLists.h>

#include <optional>

namespace EACPModels::Render
{
using GatheredTransforms = Blocks::GatheredInstances<Blocks::NoInstanceAttributes>;

// What a camera sees of the space worldMatrix places, near and far included,
// so a primitive's bounds and a node's instances are tested where they are.
Blocks::Frustum localFrustum(const Mat4& viewProjection, const Mat4& worldMatrix);

// Whether a primitive stays inside its bounds however it is posed. A skinned
// or morphed one may leave them, so it is never culled, nor is one without
// bounds.
bool staysInsideBounds(const GpuPrimitive& primitive, bool skinned);

// Whether a single draw may be seen: frustum is local to its world matrix.
bool isDrawInView(const Blocks::Frustum& frustum,
                  const GpuPrimitive& primitive,
                  bool skinned);

// Packs the batch's instances whose bounding spheres are in the frustum,
// which is local to the batch's node, in their order; all of them where the
// primitive does not stay inside its bounds.
void gatherInstancesInView(const Blocks::Frustum& frustum,
                           const GpuPrimitive& primitive,
                           bool skinned,
                           const InstanceBatch& batch,
                           GatheredTransforms& gathered);

// The instances of a draw left after culling. transforms holds them when
// some were culled; otherwise the draw reads its batch's own buffer.
struct VisibleInstances
{
    int count = 1;
    int culled = 0;
    std::optional<GPU::BufferRange> transforms;
};
} // namespace EACPModels::Render
