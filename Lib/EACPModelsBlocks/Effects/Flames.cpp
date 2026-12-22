#include "Flames.h"

#include "../Program/VectorPacking.h"
#include "EffectPrograms.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr EffectCornerVertex flameCorners[] = {
    {{-1.f, 0.f}}, {{1.f, 0.f}}, {{1.f, 1.f}}, {{-1.f, 1.f}}};
constexpr std::uint16_t flameIndices[] = {0, 1, 2, 0, 2, 3};

struct FlameSheet
{
    float across;
    float toward;
    float size;
    float seed;
};

// Behind, beside and in front of the middle, so a fire has some depth.
constexpr auto sheets = Array<FlameSheet, 3> {FlameSheet {0.28f, -0.3f, 0.8f, 0.31f},
                                              FlameSheet {-0.3f, 0.f, 0.86f, 0.57f},
                                              FlameSheet {0.f, 0.3f, 1.f, 0.f}};
} // namespace

float flameFlicker(float seconds, float seed)
{
    auto wave = [&](float rate, float phase)
    { return std::sin(seconds * rate + seed * phase); };
    return 1.f + 0.09f * wave(5.3f, 7.1f) + 0.07f * wave(11.9f, 3.7f)
           + 0.05f * wave(23.3f, 5.9f) * wave(3.1f, 2.3f);
}

Flames::Flames() = default;
Flames::~Flames() = default;

bool Flames::prepare(const RenderPipelineDescriptor& pipeline)
{
    if (noise.get() == nullptr)
        return false;

    return program.prepare(effectPipeline(pipeline),
                           [](FlameProgram& made)
                           {
                               made.setVertices(flameCorners);
                               made.setIndices(flameIndices);
                           });
}

void Flames::drawFires(RenderPass& pass, const Vec3& eye)
{
    for (const auto& fire: fires)
    {
        if (fire.strength <= 0.f)
            continue;

        auto toEye = eye - fire.foot;
        toEye.y = 0.f;
        toEye = normalize(toEye);
        auto side = Vec3 {toEye.z, 0.f, -toEye.x};

        for (const auto& sheet: sheets)
        {
            auto place =
                fire.foot
                + (side * sheet.across + toEye * sheet.toward) * fire.halfWidth;
            program->base = withW(place, std::min(fire.strength, 1.f));
            program->shape = Vec4 {fire.halfWidth * sheet.size,
                                   fire.height * sheet.size,
                                   fire.seed + sheet.seed,
                                   wind};
            pass.draw(*program);
        }
    }
}

void Flames::draw(RenderPass& pass, const SceneEffectView& view)
{
    if (!program.isReady() || fires.empty())
        return;

    program->effect.set(view, pass.targetWidth(), pass.targetHeight());
    program->effect.noise = *noise.get();
    program->look = Vec4 {radiance, 0.f, 0.f, 0.f};

    if (mirror)
    {
        program->reflection.mirror =
            Vec4 {1.f, mirror->level, mirror->roughness, 0.f};
        drawFires(pass, view.lighting.camera.eye);
    }

    program->reflection.mirror = Vec4 {};
    drawFires(pass, view.lighting.camera.eye);
}
} // namespace EACPModels::Blocks
