#include "CircuitWorld.h"

#include "../Program/VectorPacking.h"
#include "CircuitWorldProgram.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto smallestLength = 1e-3f;

float frontWidthOf(const CircuitWorldSettings& settings)
{
    return std::max(settings.wipeFrontWidth, smallestLength);
}
} // namespace

float CircuitWorldSettings::coveringRadius(const Vec3& eye) const
{
    constexpr auto margin = 1.001f;
    return (length(eye - wipeCentre) + skyDistance) * margin + frontWidthOf(*this);
}

float CircuitWorldSettings::pulseTurns() const
{
    if (pulsePeriod <= 0.f)
        return 0.f;

    auto share = std::fmod(timeSeconds, pulsePeriod) / pulsePeriod;
    return share * static_cast<float>(pulsesPerPeriod);
}

CircuitWorld::CircuitWorld(const CircuitWorldSettings& settingsToUse)
    : settings(settingsToUse)
{
}

CircuitWorld::~CircuitWorld() = default;

bool CircuitWorld::prepare(const GPU::RenderPipelineDescriptor& pipeline)
{
    return program.prepare(effectPipeline(pipeline), [](CircuitWorldProgram&) {});
}

void CircuitWorld::draw(GPU::RenderPass& pass, const SceneEffectView& view)
{
    auto isHidden = settings.wipeRadius <= 0.f && !settings.wipeInverted;

    if (!program.isReady() || isHidden)
        return;

    const auto& camera = view.lighting.camera;
    auto across = 1.f / static_cast<float>(std::max(pass.targetWidth(), 1));
    auto down = 1.f / static_cast<float>(std::max(pass.targetHeight(), 1));

    program->sceneImage = *view.scene;
    program->sceneMotion = *view.lighting.sceneDepth.viewDepth;
    program->eye = withW(camera.eye, std::max(settings.skyDistance, smallestLength));
    program->forward = withW(camera.forward, across);
    program->right = withW(camera.right, down);
    program->up = withW(camera.up, 0.f);
    program->wipe = withW(settings.wipeCentre, std::max(settings.wipeRadius, 0.f));
    program->wipeShape = Vec4 {frontWidthOf(settings),
                               settings.wipeInverted ? 1.f : 0.f,
                               settings.wipeFrontBrightness,
                               settings.contourFloor};
    program->lineLook = withW(settings.lineColour, settings.intensity);
    program->accentLook = withW(settings.accentColour, settings.lineWidth);
    program->baseLook = withW(settings.baseColour, settings.surfaceShading);
    program->traces = Vec4 {1.f / std::max(settings.traceScale, smallestLength),
                            std::max(settings.fadeDistance, smallestLength),
                            settings.pulseTurns(),
                            settings.pulseBrightness};
    program->focus =
        withW(settings.focusCentre, std::max(settings.focusRadius, 0.f));

    auto members = program->tints();
    static_assert(std::tuple_size_v<decltype(members)>
                  == CircuitWorldSettings::maxTints);

    for (int i = 0; i < CircuitWorldSettings::maxTints; ++i)
    {
        auto tint = i < settings.tints.size() ? settings.tints[i]
                                              : CircuitTint {.radius = 0.f};
        members[i].from = withW(tint.from, std::max(tint.radius, 0.f));
        members[i].to = withW(tint.to, 0.f);
        members[i].look = withW(tint.colour, tint.brightness);
    }

    pass.draw(*program);
}
} // namespace EACPModels::Blocks
