#include "MovementReport.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace HumanDemo
{
namespace
{
constexpr auto reportStep = 1.f / 60.f;
constexpr auto toDegrees = 180.f / std::numbers::pi_v<float>;

// One leg, watched from step to step.
struct WatchedLeg
{
    void watch(const Model& model, Span<const Mat4> worlds, bool planted, float time)
    {
        auto place = [&](int node)
        { return transformPoint(worlds[findNode(model, names[node])], {}); };

        auto thigh = place(0);
        auto knee = place(1);
        auto ankle = place(2);
        auto ball = place(3);

        watchKnee(normalize(knee - thigh), normalize(ankle - knee), time);

        if (planted && !wasPlanted)
        {
            landedAt = ball;
            landedTime = time;
            slide = 0.f;
        }

        if (planted)
            slide = std::max(slide,
                             std::hypot(ball.x - landedAt.x, ball.z - landedAt.z));

        if (!planted && wasPlanted && slide > 0.01f)
            Console::print(Strings::format(
                "  {} slid {:.1f} cm while planted, {:.2f} to {:.2f} s",
                names[3],
                slide * 100.f,
                landedTime,
                time));

        wasPlanted = planted;
    }

    // A walking knee peaks at about 400 degrees a second, and its speed changes
    // by less than about 12000 degrees a second squared.
    void watchKnee(const Vec3& thigh, const Vec3& shin, float time)
    {
        auto bend = toDegrees * std::acos(std::clamp(dot(thigh, shin), -1.f, 1.f));
        auto speed = (bend - lastBend) / reportStep;
        auto change = (speed - lastSpeed) / reportStep;

        if (steps++ > 2 && std::abs(change) > 15000.f)
            Console::print(Strings::format(
                "  {} jerks at {:.2f} s: bent {:.0f} degrees, {:.0f} to {:.0f} "
                "degrees a second",
                names[1],
                time,
                bend,
                lastSpeed,
                speed));

        lastBend = bend;
        lastSpeed = speed;
    }

    Array<const char*, 4> names;
    int steps = 0;
    float lastBend = 0.f;
    float lastSpeed = 0.f;
    bool wasPlanted = false;
    Vec3 landedAt {};
    float landedTime = 0.f;
    float slide = 0.f;
};
} // namespace

void reportMovement(HumanView& view)
{
    view.goTo(0.f);

    auto legs = Array<WatchedLeg, 2> {
        WatchedLeg {.names = {"thigh_l", "calf_l", "foot_l", "ball_l"}},
        WatchedLeg {.names = {"thigh_r", "calf_r", "foot_r", "ball_r"}}};
    const auto& cues = humanSequence();
    auto cue = 0;
    auto step = Threads::FrameTime {};
    step.delta = reportStep;

    auto printPlace = [&](std::string_view clip)
    {
        const auto& performer = view.person->getPerformer();
        const auto& root = performer.getRoot();
        Console::print(Strings::format(
            "{:5.1f} s {:16} x {:.2f} z {:.2f} heading {:.0f} clip at {:.2f} s",
            view.person->getTime(),
            clip,
            root.position.x,
            root.position.z,
            root.heading * toDegrees,
            performer.getClipTime()));
    };

    for (int i = 1; !view.person->getLoopGap(); ++i)
    {
        view.update(step);
        auto time = view.person->getTime();
        const auto& performer = view.person->getPerformer();

        for (; cue < cues.size() && cues[cue].at <= time; ++cue)
            printPlace(cues[cue].clip);

        if (i % 30 == 0 && performer.getSpeed() > 0.1f)
            printPlace("");

        for (int leg = 0; leg < 2; ++leg)
            legs[leg].watch(view.stage.getModel(),
                            view.stage.nodeWorlds(),
                            performer.isPlanted(leg),
                            time);
    }

    if (auto gap = view.person->getLoopGap())
        Console::print(
            Strings::format("The loop ends x {:.3f} z {:.3f} m and {:.1f} degrees "
                            "from where it starts",
                            gap->position.x,
                            gap->position.z,
                            std::remainder(gap->heading * toDegrees, 360.f)));
}
} // namespace HumanDemo
