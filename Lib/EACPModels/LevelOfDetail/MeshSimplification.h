#pragma once

#include "../Model/Model.h"

namespace EACPModels
{
struct SimplificationSettings
{
    // The largest deviation allowed, as a share of the mesh's extent. A
    // simplification stops there even above the triangles it was asked for.
    float maximumError = 0.05f;

    // Keeps the vertices on open edges where they are, so a mesh keeps its
    // outline and pieces that meet at a seam still meet.
    bool lockBorder = true;

    float normalWeight = 0.5f;
    float textureCoordinateWeight = 1.f;
    float colourWeight = 0.5f;
};

// A triangle primitive reduced towards `detailShare` (0 to 1) of its triangles
// by meshoptimizer's attribute-aware simplifier, its unused vertices and their
// morph target deltas dropped and its bounds measured again. Points, lines and
// primitives with too few triangles come back unchanged.
Primitive simplifyPrimitive(const Primitive& primitive,
                            float detailShare,
                            const SimplificationSettings& settings = {});

// A coarser way to draw a primitive's own vertices.
struct CoarserIndices
{
    Vector<std::uint32_t> indices;

    // The furthest it strays from the primitive's surface, in the mesh's units.
    float error = 0.f;
};

// A triangle primitive at each of detailShares (0 to 1, finest first) that
// leaves out at least a fifth of the triangles of the one before it: only new
// indices, so every level is drawn from one vertex buffer.
Vector<CoarserIndices>
    makeCoarserIndices(const Primitive& primitive,
                       Span<const float> detailShares,
                       const SimplificationSettings& settings = {});

Mesh simplifyMesh(const Mesh& mesh,
                  float detailShare,
                  const SimplificationSettings& settings = {});

// For every scene node with a mesh and no chain of its own, a chain of
// simplified meshes, one per share in `detailShares` that has fewer triangles
// than the level before it. The meshes are added to model.meshes (once for a
// mesh several nodes share) and each level gets a node outside the scene.
void generateLevelsOfDetail(Model& model,
                            Span<const float> detailShares,
                            const SimplificationSettings& settings = {});
} // namespace EACPModels
