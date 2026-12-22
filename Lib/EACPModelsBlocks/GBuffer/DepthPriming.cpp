#include "DepthPriming.h"

namespace EACPModels::Blocks
{
bool DepthPriming::worksWith(const Mat4& projection)
{
    return projection.at(2, 3) == -1.f && projection.at(3, 3) == 0.f
           && projection.at(3, 2) < 0.f;
}

bool DepthPriming::draw(GPU::RenderPass& pass,
                        const GPU::Texture& motion,
                        const Mat4& projection,
                        GPU::PixelFormat colourFormat)
{
    if (!motion.isValid() || !worksWith(projection)
        || motion.width() != pass.targetWidth()
        || motion.height() != pass.targetHeight())
        return false;

    if (!program || preparedFormat != colourFormat)
    {
        program = makeOwned<DepthPrimingProgram>();
        preparedFormat = colourFormat;

        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = colourFormat;
        descriptor.colorWriteMask = GPU::ColorWriteMask::none();
        descriptor.depth = true;
        descriptor.depthCompare = GPU::DepthCompare::Always;
        program->prepare(descriptor);
    }

    if (!program->pipeline().isValid())
        return false;

    program->motionImage = motion;
    program->projectionTerms =
        Vec4 {projection.at(2, 2), projection.at(3, 2), 1.f + viewDepthMargin, 0.f};
    pass.draw(*program);
    return true;
}
} // namespace EACPModels::Blocks
