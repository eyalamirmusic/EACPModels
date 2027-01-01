#pragma once

#include <EACPModels/Model/Mesh.h>

namespace EACPModels::Render
{
// For a primitive of eye material, the sine of the angle at each vertex between
// its normal and the way its eye looks: the normal where the iris has its
// centre, at texture coordinate (0.5, 0.5), on the nearest such vertex where
// several eyes share the mesh. Held at 1 on an eye's far side. All 0, each
// point looking along its own normal, where no vertex is at an iris's centre,
// as on a flat card.
Vector<float> eyeTilts(const Primitive& primitive);
} // namespace EACPModels::Render
