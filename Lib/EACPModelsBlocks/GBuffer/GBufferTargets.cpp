#include "GBufferTargets.h"

#include "../Textures/TargetSizes.h"

namespace EACPModels::Blocks
{
namespace
{
GPU::Texture
    makeTarget(int width, int height, bool withDepth, bool sampleableDepth = false)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = gBufferFormat;
    descriptor.renderTarget = true;
    descriptor.depth = withDepth;
    descriptor.sampleableDepth = sampleableDepth;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}
} // namespace

bool GBufferTargets::prepare(int width, int height, bool sampleableDepth)
{
    if (width <= 0 || height <= 0)
    {
        release();
        return false;
    }

    if (hasSize(surface, width, height) && hasSize(motion, width, height)
        && surface->hasSampleableDepth() == sampleableDepth)
        return true;

    surface = makeTarget(width, height, true, sampleableDepth);
    motion = makeTarget(width, height, false);

    if (!isValid())
    {
        release();
        return false;
    }

    return true;
}

void GBufferTargets::release()
{
    surface.reset();
    motion.reset();
    motionSnapshot.reset();
    surfaceSnapshot.reset();
    solidSnapshot.reset();
}

bool GBufferTargets::isValid() const
{
    return surface.has_value() && surface->isValid() && motion.has_value()
           && motion->isValid();
}

int GBufferTargets::getWidth() const
{
    return isValid() ? surface->width() : 0;
}

int GBufferTargets::getHeight() const
{
    return isValid() ? surface->height() : 0;
}

GPU::RenderPass GBufferTargets::beginPass(GPU::Frame& frame,
                                          std::string_view label) const
{
    return openPass(frame, label, true, GPU::DepthAction::Clear);
}

GPU::RenderPass GBufferTargets::beginResumablePass(GPU::Frame& frame,
                                                   std::string_view label) const
{
    return openPass(frame, label, true, GPU::DepthAction::Keep);
}

GPU::RenderPass GBufferTargets::resumePass(GPU::Frame& frame,
                                           std::string_view label) const
{
    return openPass(frame, label, false, GPU::DepthAction::Resume);
}

GPU::RenderPass GBufferTargets::openPass(GPU::Frame& frame,
                                         std::string_view label,
                                         bool clear,
                                         GPU::DepthAction depthAction) const
{
    auto targets = Array<GPU::ColorTarget, 2> {};
    targets[gBufferSurfaceTarget] = {&*surface, {0.f, 0.f, 0.f, 1.f}, clear};
    targets[gBufferMotionTarget] = {
        &*motion, {0.f, 0.f, gBufferClearedDepth, 0.f}, clear};

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = label;
    descriptor.depthAction = depthAction;

    if (depthAction == GPU::DepthAction::Clear && hasSampleableDepth())
        descriptor.depthAction = GPU::DepthAction::Keep;

    return frame.beginMultiTargetPass(
        Span<const GPU::ColorTarget>(targets.data(), targets.size()), descriptor);
}

bool GBufferTargets::copyInto(GPU::Frame& frame,
                              const GPU::Texture& source,
                              std::optional<GPU::Texture>& snapshot) const
{
    auto width = getWidth();
    auto height = getHeight();

    if (!hasSize(snapshot, width, height))
        snapshot = makeTarget(width, height, false);

    if (!snapshot->isValid())
    {
        snapshot.reset();
        return false;
    }

    frame.copy(source, *snapshot);
    return true;
}

bool GBufferTargets::snapshotMotion(GPU::Frame& frame)
{
    return isValid() && copyInto(frame, *motion, motionSnapshot);
}

bool GBufferTargets::snapshotLayer(GPU::Frame& frame)
{
    return isValid() && copyInto(frame, *surface, surfaceSnapshot)
           && copyInto(frame, *motion, motionSnapshot);
}

bool GBufferTargets::snapshotSolid(GPU::Frame& frame)
{
    return isValid() && copyInto(frame, *motion, solidSnapshot);
}

const GPU::Texture* GBufferTargets::getSolidSnapshot() const
{
    return solidSnapshot.has_value() ? &*solidSnapshot : nullptr;
}

const GPU::Texture* GBufferTargets::getMotionSnapshot() const
{
    return motionSnapshot.has_value() ? &*motionSnapshot : nullptr;
}

const GPU::Texture* GBufferTargets::getSurfaceSnapshot() const
{
    return surfaceSnapshot.has_value() ? &*surfaceSnapshot : nullptr;
}

GPU::RenderPipelineDescriptor GBufferTargets::makePipeline()
{
    auto format = GPU::pixelFormatFor(gBufferFormat);

    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = format;
    descriptor.sampleCount = 1;
    descriptor.depth = true;
    descriptor.depthCompare = GPU::DepthCompare::LessEqual;
    descriptor.depthWrite = true;
    auto motionTarget = GPU::ColorTargetState {};
    motionTarget.format = format;
    descriptor.extraColorTargets.add(motionTarget);
    return descriptor;
}

bool GBufferTargets::hasSampleableDepth() const
{
    return isValid() && surface->hasSampleableDepth();
}

const GPU::Texture* GBufferTargets::getSurface() const
{
    return isValid() ? &*surface : nullptr;
}

const GPU::Texture* GBufferTargets::getMotion() const
{
    return isValid() ? &*motion : nullptr;
}
} // namespace EACPModels::Blocks
