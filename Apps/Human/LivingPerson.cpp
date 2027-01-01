#include "LivingPerson.h"

#include <algorithm>

namespace HumanDemo
{
namespace
{
constexpr auto personSeed = 7;
} // namespace

LivingPerson::LivingPerson(const Model& stage, const Model& moves, int firstNode)
    : performer(stage, moves, {}, personSeed, firstNode)
    , fades {LayerFade {&LifeLayers::breathing, &HumanPerformer::setBreathingAmount},
             LayerFade {&LifeLayers::gaze, &HumanPerformer::setGazeAmount},
             LayerFade {&LifeLayers::hands, &HumanPerformer::setHandAmount},
             LayerFade {&LifeLayers::hair, &HumanPerformer::setHairAmount}}
{
    for (const auto& cue: humanSequence())
        if (!cue.clip.empty())
            performer.prepare(cue.clip, cue.play.loop);

    restart();
}

void LivingPerson::setLayers(const LifeLayers& layersToUse)
{
    layers = layersToUse;
}

void LivingPerson::restart()
{
    nextCue = 0;
    time = 0.f;
    clip = {};

    for (auto& fade: fades)
        fade.amount.settle(layers.*fade.layer ? 1.f : 0.f);

    fadeLayers(0.f);
    runCues();
    performer.placeAt(startingPlace());
}

void LivingPerson::advance(float deltaSeconds, const Vec3& cameraEye)
{
    for (auto left = deltaSeconds; left > 0.f;)
    {
        auto step = std::min(left, secondsToNextEvent());
        left -= step;
        time += step;
        look(cameraEye);
        fadeLayers(step);
        performer.advance(step);
        runCues();

        if (time >= sequenceSeconds())
            startOver();
    }
}

float LivingPerson::secondsToNextEvent() const
{
    constexpr auto shortestStep = 0.0001f;
    const auto& cues = humanSequence();
    auto next = nextCue < cues.size() ? cues[nextCue].at : sequenceSeconds();
    return std::max(next - time, shortestStep);
}

void LivingPerson::startOver()
{
    auto end = performer.getRoot();
    loopGap = Footing {.position = end.position - startingPlace().position,
                       .heading = end.heading - startingPlace().heading};
    restart();
}

void LivingPerson::fadeLayers(float deltaSeconds)
{
    constexpr auto fadeSeconds = 0.4f;

    for (auto& fade: fades)
    {
        fade.amount.step(layers.*fade.layer ? 1.f : 0.f, fadeSeconds, deltaSeconds);
        (performer.*fade.setAmount)(std::clamp(fade.amount.value, 0.f, 1.f));
    }
}

void LivingPerson::runCues()
{
    const auto& cues = humanSequence();

    for (; nextCue < cues.size() && cues[nextCue].at <= time; ++nextCue)
        follow(cues[nextCue]);
}

void LivingPerson::follow(const Cue& cue)
{
    if (!cue.clip.empty() && cue.clip != clip)
    {
        clip = cue.clip;
        performer.play(clip, cue.play);
    }

    if (cue.hands)
        performer.setHandShape(*cue.hands);

    if (cue.shot)
        shot = *cue.shot;

    if (!cue.gaze)
        return;

    gaze = *cue.gaze;

    if (gaze.kind == GazeTarget::Kind::Place)
        performer.lookAt(performer.getRoot().toWorld(gaze.place));
    else if (gaze.kind == GazeTarget::Kind::Around)
        performer.lookAround();
}

void LivingPerson::look(const Vec3& cameraEye)
{
    if (gaze.kind == GazeTarget::Kind::Camera)
        performer.lookAt(cameraEye);
}

Pose LivingPerson::pose() const
{
    return performer.getPlacedPose();
}
} // namespace HumanDemo
