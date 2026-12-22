#include "LightningBolt.h"

#include "../Program/VectorPacking.h"
#include "EffectPrograms.h"

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr EffectCornerVertex boltCorners[] = {
    {{-1.f, 0.f}}, {{1.f, 0.f}}, {{1.f, 1.f}}, {{-1.f, 1.f}}};
constexpr std::uint16_t boltIndices[] = {0, 1, 2, 0, 2, 3};
} // namespace

LightningBolt::LightningBolt() = default;
LightningBolt::~LightningBolt() = default;

bool LightningBolt::prepare(const RenderPipelineDescriptor& pipeline)
{
    if (noise.get() == nullptr)
        return false;

    return program.prepare(effectPipeline(pipeline),
                           [](LightningBoltProgram& made)
                           {
                               made.setVertices(boltCorners);
                               made.setIndices(boltIndices);
                           });
}

void LightningBolt::draw(RenderPass& pass, const SceneEffectView& view)
{
    if (!program.isReady() || brightness <= 0.f)
        return;

    auto across = Vec3 {-toward.z, 0.f, toward.x};
    const auto& eye = view.lighting.camera.eye;
    auto foot = Vec3 {eye.x, 0.f, eye.z} + toward * distance;

    program->effect.set(view, pass.targetWidth(), pass.targetHeight());
    program->effect.noise = *noise.get();
    program->foot = withW(foot, height);
    program->right = withW(across, height);
    program->look =
        Vec4 {boltRadiance * brightness, cloudRadiance * brightness, seed, 0.f};
    pass.draw(*program);
}
} // namespace EACPModels::Blocks
