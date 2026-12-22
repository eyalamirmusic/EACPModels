#include "PipelinePrograms.h"

#include <algorithm>
#include <tuple>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

auto fieldsOf(const BlendState& blend)
{
    return std::tie(blend.enabled,
                    blend.sourceColor,
                    blend.destinationColor,
                    blend.colorOperation,
                    blend.sourceAlpha,
                    blend.destinationAlpha,
                    blend.alphaOperation);
}

auto fieldsOf(const ColorWriteMask& mask)
{
    return std::tie(mask.red, mask.green, mask.blue, mask.alpha);
}

auto fieldsOf(const DepthBias& bias)
{
    return std::tie(bias.constant, bias.slopeScale, bias.clamp);
}

auto fieldsOf(const StencilFace& face)
{
    return std::tie(face.compare, face.stencilFail, face.depthFail, face.pass);
}

auto plainFieldsOf(const RenderPipelineDescriptor& pipeline)
{
    return std::tie(pipeline.topology,
                    pipeline.sampleCount,
                    pipeline.depth,
                    pipeline.depthCompare,
                    pipeline.depthWrite,
                    pipeline.cullMode,
                    pipeline.frontFace,
                    pipeline.stencil,
                    pipeline.stencilReadMask,
                    pipeline.stencilWriteMask);
}

bool sameTarget(const ColorTargetState& first, const ColorTargetState& second)
{
    auto firstBlend = resolvedBlend(first);
    auto secondBlend = resolvedBlend(second);
    return first.format == second.format
           && fieldsOf(firstBlend) == fieldsOf(secondBlend)
           && fieldsOf(first.writeMask) == fieldsOf(second.writeMask);
}

bool sameTargets(const RenderPipelineDescriptor& first,
                 const RenderPipelineDescriptor& second)
{
    if (first.colorTargetCount() != second.colorTargetCount())
        return false;

    for (int index = 0; index < first.colorTargetCount(); ++index)
        if (!sameTarget(first.colorTarget(index), second.colorTarget(index)))
            return false;

    return true;
}
} // namespace

bool describeSamePipeline(const RenderPipelineDescriptor& first,
                          const RenderPipelineDescriptor& second)
{
    return plainFieldsOf(first) == plainFieldsOf(second)
           && fieldsOf(first.depthBias) == fieldsOf(second.depthBias)
           && fieldsOf(first.stencilFront) == fieldsOf(second.stencilFront)
           && fieldsOf(first.stencilBack) == fieldsOf(second.stencilBack)
           && sameTargets(first, second);
}
} // namespace EACPModels::Blocks
