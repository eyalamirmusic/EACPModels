#pragma once

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
// Burley's normalized diffusion for one colour channel, for float and for a
// shader's scalar alike: the unqualified calls find the standard functions for
// one and the shader's for the other. Distances share any one unit.

inline constexpr auto burleyShortestShape = 1e-6f;
inline constexpr auto burleyNearestRatio = 1e-3f;

// Christensen and Burley's fit of the shape distance d to the diffuse mean free
// path along the surface and the albedo it was measured with.
inline float burleyShapeDistance(float scatterRadius, float surfaceAlbedo)
{
    auto offset = surfaceAlbedo - 0.33f;
    auto scale = 3.5f + 100.f * offset * offset * offset * offset;
    return std::max(scatterRadius / scale, burleyShortestShape);
}

// R(r) = (exp(-r / d) + exp(-r / 3d)) / (8 pi d r), which integrates to 1 over
// the plane. Nearer than burleyNearestRatio of d it stays at its value there.
template <typename Scalar>
Scalar burleyDiffusion(const Scalar& distance, const Scalar& shapeDistance)
{
    using std::exp;
    using std::max;

    auto shape = max(shapeDistance, burleyShortestShape);
    auto ratio = max(distance / shape, burleyNearestRatio);
    auto falloff = exp(-ratio) + exp(-ratio / 3.f);
    return falloff / (shape * shape * ratio * (8.f * eacp::Maths::pi));
}
} // namespace EACPModels
