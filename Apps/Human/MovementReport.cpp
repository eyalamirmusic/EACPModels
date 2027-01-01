#include "MovementReport.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>

#include <cmath>
#include <numbers>

namespace HumanDemo
{
namespace
{
constexpr auto reportStep = 1.f / 60.f;
constexpr auto toDegrees = 180.f / std::numbers::pi_v<float>;

std::string_view sideOf(int leg)
{
    return leg == 0 ? "l" : "r";
}

void printFindings(const LegFindings& found)
{
    if (const auto& jerk = found.jerk)
        Console::print(Strings::format(
            "  calf_{} jerks at {:.2f} s: bent {:.0f} degrees, {:.0f} to {:.0f} "
            "degrees a second",
            sideOf(jerk->leg),
            jerk->time,
            jerk->bend * toDegrees,
            jerk->speedBefore * toDegrees,
            jerk->speedAfter * toDegrees));

    if (const auto& slide = found.slide)
        Console::print(Strings::format(
            "  ball_{} slid {:.1f} cm while planted, {:.2f} to {:.2f} s",
            sideOf(slide->leg),
            slide->distance * 100.f,
            slide->landedAt,
            slide->leftAt));
}
} // namespace

void reportMovement(HumanView& view)
{
    view.goTo(0.f);

    auto rig = makeBodyRig(view.stage.getModel());
    auto legs = Array<LegMotionCheck, 2> {LegMotionCheck {0}, LegMotionCheck {1}};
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
            if (auto places = legPlaces(rig, view.stage.nodeWorlds(), leg))
                printFindings(legs[leg].watch(
                    *places, performer.isPlanted(leg), time, reportStep));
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
