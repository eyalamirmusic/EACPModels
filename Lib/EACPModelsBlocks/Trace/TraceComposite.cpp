#include "TraceComposite.h"

namespace EACPModels::Blocks
{
GPU::Float3 composeTraced(TraceCompositeUniforms& traced,
                          const GPU::Float3& scene,
                          const GPU::Float2& uv)
{
    using namespace eacp::GPU;

    auto signal = sample(traced.signal, uv, 0.f).xyz();
    auto multiply = traced.strengths.x();
    auto add = traced.strengths.y();
    auto shade = (signal - 1.f) * multiply + 1.f;
    return scene * shade + signal * add;
}

void TraceCompositeKernel::define()
{
    using namespace eacp::GPU;

    auto p = threadId2();
    auto size = float2(toFloat(gridWidth()), toFloat(gridHeight()));
    auto uv = (float2(toFloat(p.x()), toFloat(p.y())) + 0.5f) / size;
    auto colour = fetch(scene, toInt(p));
    write(target, p, float4(composeTraced(traced, colour.xyz(), uv), colour.w()));
}
} // namespace EACPModels::Blocks
