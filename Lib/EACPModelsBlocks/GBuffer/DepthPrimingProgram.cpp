#include "DepthPrimingProgram.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

DepthPrimingProgram::DepthPrimingProgram()
{
    compile();
    setVertices(fullscreenCorners);
}

void DepthPrimingProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = load(motionImage, toInt(fragmentCoordinate().xy()), 0);
    auto viewDepth = max(texel.z() * projectionTerms.z(), 1e-6f);
    auto depth = projectionTerms.y() / viewDepth - projectionTerms.x();
    auto farPlane = constant(1.f);

    setFragment(float4(constant(0.f), 0.f, 0.f, 0.f));
    setFragmentDepth(select(texel.w() > 0.5f, clamp(depth, 0.f, 1.f), farPlane));
}
} // namespace EACPModels::Blocks
