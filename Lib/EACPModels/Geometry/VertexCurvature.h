#pragma once

#include "../Model/Model.h"

namespace EACPModels
{
// The surface's mean curvature at each vertex of a triangle primitive, in one
// over its units: 1 / radius on a ball, 0 on a plane and below 0 in a hollow.
// It is how the normals turn along the edges around the vertex, averaged with
// the vertices next to it, so that shading reads no single triangle's shape.
// Vertices split at a seam count as one. All 0 for points and lines.
Vector<float> vertexCurvatures(const Primitive& primitive, int smoothingPasses = 2);
} // namespace EACPModels
