#include "Rehearsal.h"

#include "FightAssets.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace OverclockDemo
{
namespace
{
std::string namesOfTakes(const Model& library)
{
    auto names = std::string {};

    for (const auto& take: library.animations)
        names += "\n  " + take.name;

    return names;
}

std::optional<RehearsalPlan> planOfTakes()
{
    auto moves = FightAssets::moves();

    if (!moves.model)
    {
        eacp::Console::print("Overclock: the takes did not load");
        return {};
    }

    return RehearsalPlan {
        .library = std::make_shared<const Model>(std::move(*moves.model))};
}

// The middle of the two and how far apart they are, without their quick moves.
struct RehearsalSpread
{
    Vec3 middle {};
    float apart = 0.f;
};

RehearsalSpread spreadAt(const CapturedPair& pair, double seconds)
{
    constexpr auto samplesAside = 10;
    constexpr auto secondsAside = 1.0;

    auto spread = RehearsalSpread {};
    auto total = 0.f;

    for (int i = -samplesAside; i <= samplesAside; ++i)
    {
        auto aside = static_cast<float>(i) / (samplesAside + 1);
        auto weight = 1.f - std::abs(aside);
        auto then = seconds + secondsAside * static_cast<double>(aside);
        auto first = pair.placeOf(vesper, then);
        auto second = pair.placeOf(warden, then);
        spread.middle = spread.middle + lerp(first, second, 0.5f) * weight;
        spread.apart += length(second - first) * weight;
        total += weight;
    }

    return {.middle = spread.middle * (1.f / total), .apart = spread.apart / total};
}
} // namespace

std::optional<RehearsalPlan> planRehearsal(std::string_view takeNames, TakeSide side)
{
    auto names = eacp::Strings::split(takeNames, ',');

    if (names.size() > rehearserCount)
    {
        eacp::Console::print("Overclock: --rehearse wants one take or two");
        return {};
    }

    auto plan = planOfTakes();

    if (!plan)
        return {};

    plan->side = side;

    for (int i = 0; i < rehearserCount; ++i)
    {
        const auto& name = names[std::min(i, names.size() - 1)];
        plan->takes[i] = findAnimation(*plan->library, name);

        if (plan->takes[i] < 0)
        {
            eacp::Console::print("Overclock: there is no take \""
                                 + std::string {name}
                                 + "\". There are:" + namesOfTakes(*plan->library));
            return {};
        }
    }

    return plan;
}

std::optional<RehearsalPlan> planCapturedFight()
{
    auto plan = planOfTakes();

    if (plan)
        plan->isFight = true;

    return plan;
}

Rehearsal::Rehearsal(const RehearsalPlan& planToPlay,
                     const Model& fightModel,
                     const Vector<CharacterStart>& characters)
    : plan(planToPlay)
{
    auto opening = fightAt(0.0);

    for (int i = 0; i < rehearserCount; ++i)
    {
        const auto& mark = opening.characters[i].placement;
        rehearsers.add(Rehearser {
            .take = MotionTake {*plan.library, plan.takes[i]},
            .fit = BodyFit {*plan.library, fightModel, characters[i].firstNode},
            .mark = {.position = mark.position, .heading = mark.heading},
            .scale = mark.scale});
    }
}

Footing Rehearsal::footingOf(int fighter, double seconds) const
{
    const auto& [take, fit, mark, scale] = rehearsers[fighter];
    return travelledFrom(mark,
                         take.footingAt(0.f, plan.side),
                         take.footingAt(static_cast<float>(seconds), plan.side),
                         fit.getTravelScale() * scale);
}

CapturedMoment Rehearsal::momentOf(int fighter, double seconds) const
{
    const auto& rehearser = rehearsers[fighter];
    auto placement = placementOn(footingOf(fighter, seconds), rehearser.scale);
    placement.trail = clothTrail(
        [&](double then) { return footingOf(fighter, then).position; }, seconds);

    return {.placement = placement,
            .body = rehearser.take.at(static_cast<float>(seconds), plan.side).body};
}

CameraShot rehearsalShotAt(const CapturedPair& pair, double seconds)
{
    constexpr auto verticalFov = 0.6f;
    constexpr auto wideness = 16.f / 9.f;
    constexpr auto middleHeight = 0.95f;
    constexpr auto reachUp = 1.2f;
    constexpr auto reachAside = 1.1f;
    constexpr auto nearest = 0.08f;
    constexpr auto farthest = 400.f;

    auto spread = spreadAt(pair, seconds);
    auto target = spread.middle + Vec3 {0.f, middleHeight, 0.f};
    auto halfApart = 0.5f * spread.apart;
    auto lens = std::tan(0.5f * verticalFov);
    auto away =
        std::max(reachUp / lens, (halfApart + reachAside) / (lens * wideness))
        + 0.5f * halfApart;
    auto towardCamera = normalize(Vec3 {-0.87f, 0.1f, 0.5f});

    auto shot = CameraShot {};
    shot.camera = cameraLookingAt(
        target + towardCamera * away, target, verticalFov, nearest, farthest);
    shot.name = "Rehearsal";
    shot.index = 0;
    shot.focusDistance = away;
    return shot;
}
} // namespace OverclockDemo
