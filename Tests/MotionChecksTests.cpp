#include "TestHelpers.h"

#include <cmath>
#include <functional>

using namespace nano;
using namespace EACPModels;
using TestHelpers::near;

namespace
{
constexpr auto checkedDegree = std::numbers::pi_v<float> / 180.f;
constexpr auto checkedStep = 1.f / 60.f;

struct LegMoment
{
    float bend = 0.f;
    Vec3 ball {};
    bool isPlanted = false;
};

using LegMotion = std::function<LegMoment(float)>;

struct LegReport
{
    Vector<FootSlide> slides;
    Vector<KneeJerk> jerks;
};

LegPlaces legWith(const LegMoment& moment)
{
    auto shin = Vec3 {0.f, -std::cos(moment.bend), -std::sin(moment.bend)};
    auto knee = Vec3 {0.f, 0.5f, 0.f};

    return {.hip = {0.f, 1.f, 0.f},
            .knee = knee,
            .ankle = knee + shin * 0.4f,
            .ball = moment.ball};
}

LegReport watchLeg(const LegMotion& motion, float seconds, float step = checkedStep)
{
    auto check = LegMotionCheck {1};
    auto report = LegReport {};
    auto steps = static_cast<int>(std::lround(seconds / step));

    for (int i = 0; i <= steps; ++i)
    {
        auto time = static_cast<float>(i) * step;
        auto moment = motion(time);
        auto found = check.watch(legWith(moment), moment.isPlanted, time, step);

        if (found.slide)
            report.slides.add(*found.slide);

        if (found.jerk)
            report.jerks.add(*found.jerk);
    }

    if (auto slide = check.finish())
        report.slides.add(*slide);

    return report;
}

// Planted from 0.5 s to 1.5 s, and 6 cm along by the end of that.
LegMoment slidingFoot(float time)
{
    auto isPlanted = time > 0.495f && time < 1.495f;
    auto along = std::clamp((time - 0.5f) / 0.9f, 0.f, 1.f);
    return {.ball = {0.036f * along, 0.f, 0.048f * along}, .isPlanted = isPlanted};
}

// Peaks at some 400 degrees a second, as in a walk.
LegMoment walkingKnee(float time)
{
    auto swing = 1.f - std::cos(time * 2.f * std::numbers::pi_v<float> * 2.f);
    return {.bend = (5.f + 32.f * swing) * checkedDegree};
}

// Still until 1 s, and at once at 600 degrees a second from there.
LegMoment jerkingKnee(float time)
{
    return {.bend = (10.f + 600.f * std::max(time - 1.f, 0.f)) * checkedDegree};
}
} // namespace

auto tStillFoot = test("MotionChecks/aStillPlantedFootIsFine") = []
{
    auto report = watchLeg(
        [](float time)
        { return LegMoment {.ball = {0.2f, 0.f, 0.3f}, .isPlanted = time < 0.8f}; },
        1.f);

    check(report.slides.empty());
    check(report.jerks.empty());
};

auto tSlidingFoot = test("MotionChecks/aSlideTellsHowFarAndForHowLong") = []
{
    auto report = watchLeg(slidingFoot, 2.f);

    check(report.slides.size() == 1);

    if (report.slides.empty())
        return;

    const auto& slide = report.slides[0];
    check(slide.leg == 1);
    check(near(slide.distance, 0.06f, 1e-4f));
    check(near(slide.landedAt, 0.5f, 1e-3f));
    check(near(slide.leftAt, 1.5f, 1e-3f));
    check(near(slide.getLength(), 1.f, 1e-3f));
};

auto tSlideAtEnd = test("MotionChecks/aSlideIsToldWhenTheMotionEndsInIt") = []
{
    auto report = watchLeg(slidingFoot, 1.45f);

    check(report.slides.size() == 1);

    if (!report.slides.empty())
        check(near(report.slides[0].leftAt, 1.45f, 1e-3f));
};

auto tSlideLimit = test("MotionChecks/aSlideWithinTheLimitIsFine") = []
{
    auto left = LegMotionCheck {0, {.slide = 0.05f}};
    auto at = [](float x) { return legWith({.ball = {x, 0.f, 0.f}}); };

    left.watch(at(0.f), true, 0.f, checkedStep);
    left.watch(at(0.04f), true, checkedStep, checkedStep);
    check(!left.finish());
};

auto tFootInAir = test("MotionChecks/aFootInTheAirMayMove") = []
{
    auto report = watchLeg(
        [](float time) { return LegMoment {.ball = {0.f, 0.1f, time}}; }, 1.f);

    check(report.slides.empty());
};

auto tWalkingKnee = test("MotionChecks/aWalkingKneeIsFine") = []
{
    for (auto step: {1.f / 30.f, checkedStep, 1.f / 144.f, 1.f / 240.f})
        check(watchLeg(walkingKnee, 2.f, step).jerks.empty());
};

auto tJerkingKnee = test("MotionChecks/aSuddenBendIsToldWhereItHappens") = []
{
    auto report = watchLeg(jerkingKnee, 1.2f);

    check(!report.jerks.empty());

    if (report.jerks.empty())
        return;

    const auto& jerk = report.jerks[0];
    check(jerk.leg == 1);
    check(near(jerk.time, 1.f, 1.5f * checkedStep));
    check(near(jerk.bend, 20.f * checkedDegree, 0.5f * checkedDegree));
    check(near(jerk.speedBefore, 0.f, 5.f * checkedDegree));
    check(near(jerk.speedAfter, 600.f * checkedDegree, 5.f * checkedDegree));
};

auto tStepLength = test("MotionChecks/theStepLengthHardlyMatters") = []
{
    for (auto step: {1.f / 50.f, 1.f / 100.f, 1.f / 120.f, 1.f / 240.f})
    {
        auto slides = watchLeg(slidingFoot, 2.f, step).slides;
        check(slides.size() == 1);

        if (!slides.empty())
        {
            check(near(slides[0].distance, 0.06f, 1e-3f));
            check(near(slides[0].getLength(), 1.f, 1.5f * step));
        }

        auto jerks = watchLeg(jerkingKnee, 1.2f, step).jerks;
        check(!jerks.empty());

        if (!jerks.empty())
            check(near(jerks[0].time, 1.f, 0.035f));
    }
};

auto tLegPlaces = test("MotionChecks/aModelsLegsAreFoundByItsRig") = []
{
    auto model = Model {};
    auto worlds = Vector<Mat4> {};

    for (auto joint: {BodyJoint::RightThigh,
                      BodyJoint::RightCalf,
                      BodyJoint::RightFoot,
                      BodyJoint::RightBall})
    {
        auto node = Node {};
        node.name = nodeNameOf(joint);
        model.nodes.add(node);

        auto height = static_cast<float>(4 - model.nodes.size());
        worlds.add(Mat4::translation({1.f, height, 2.f}));
    }

    auto rig = makeBodyRig(model);
    auto right = legPlaces(rig, worlds, 1);

    check(!legPlaces(rig, worlds, 0));
    check(right.has_value());

    if (right)
    {
        check(near(right->hip, {1.f, 3.f, 2.f}));
        check(near(right->knee, {1.f, 2.f, 2.f}));
        check(near(right->ankle, {1.f, 1.f, 2.f}));
        check(near(right->ball, {1.f, 0.f, 2.f}));
    }
};
