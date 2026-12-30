#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
bool isCloseTo(float a, float b, float tolerance = 1e-4f)
{
    return std::abs(a - b) < tolerance;
}

MotionTrack<float> blowTrack()
{
    auto track = MotionTrack<float> {0.f};
    track.add(1.0, 2.f, 1.f).strike(1.5, 5.f).add(2.5, 1.f);
    return track;
}

Footing alongX(double seconds)
{
    return {.position = {static_cast<float>(seconds), 0.f, 0.f}, .heading = 0.5f};
}
} // namespace

auto tTrackPassesKeys = test("MotionKeys/passesThroughEveryKey") = []
{
    auto track = blowTrack();
    check(isCloseTo(track.at(0.0), 0.f));
    check(isCloseTo(track.at(1.0), 2.f));
    check(isCloseTo(track.at(1.5), 5.f));
    check(isCloseTo(track.at(2.5), 1.f));
};

auto tTrackHolds = test("MotionKeys/holdsTheEndsOutsideTheKeys") = []
{
    auto track = blowTrack();
    check(isCloseTo(track.at(-3.0), 0.f));
    check(isCloseTo(track.at(9.0), 1.f));
    check(isCloseTo(MotionTrack<float> {}.at(1.0), 0.f));
};

auto tTrackWeights = test("MotionKeys/weightsAddUpToOne") = []
{
    auto passages = Vector<KeyPassage> {
        {.time = 0.0}, {.time = 0.4, .flow = 1.f}, {.time = 0.6, .strike = 2.f}};

    for (auto time: {-1.0, 0.1, 0.39, 0.45, 0.59, 0.7})
    {
        auto mix = mixKeysAt({passages.data(), passages.size()}, time);
        auto total = 0.f;

        for (auto weight: mix.weights)
            total += weight;

        check(isCloseTo(total, 1.f));
    }
};

auto tTrackFlows = test("MotionKeys/keepsItsSpeedThroughAFlowingKey") = []
{
    auto track = blowTrack();
    auto before = (track.at(1.0) - track.at(0.999)) / 0.001f;
    auto after = (track.at(1.001) - track.at(1.0)) / 0.001f;
    check(isCloseTo(before, after, 0.1f));
    check(before > 1.f);
};

auto tTrackStrikes = test("MotionKeys/arrivesFastAndStopsAtAStrike") = []
{
    auto track = blowTrack();
    auto before = (track.at(1.5) - track.at(1.499)) / 0.001f;
    auto after = (track.at(1.501) - track.at(1.5)) / 0.001f;
    check(before > 6.f);
    check(std::abs(after) < 0.1f);
};

auto tArc = test("MotionKeys/arcsBetweenItsEndsUnderGravity") = []
{
    auto from = Vec3 {0.f, 1.f, 0.f};
    auto to = Vec3 {-4.f, 3.f, 2.f};
    check(near(ballisticArc(from, to, 1.2f, 0.f), from, 1e-5f));
    check(near(ballisticArc(from, to, 1.2f, 1.2f), to, 1e-4f));

    auto at = [&](float into) { return ballisticArc(from, to, 1.2f, into).y; };
    auto bend = (at(0.7f) - 2.f * at(0.6f) + at(0.5f)) / 0.01f;
    check(isCloseTo(bend, -9.81f, 0.01f));
};

auto tTrail = test("MotionKeys/trailsWhatMovesAndHangsBelowWhatRests") = []
{
    auto still = [](double) { return Vec3 {1.f, 2.f, 3.f}; };
    check(near(trailBehind(still, 5.0), {}, 1e-4f));

    auto moving = [](double time)
    { return Vec3 {static_cast<float>(time), 0.f, 0.f}; };
    check(trailBehind(moving, 5.0).x < -0.02f);
};

auto tFootStands = test("Footwork/standsStillBetweenSteps") = []
{
    auto steps =
        Vector<FootStep> {{.start = 1.0, .end = 1.3}, {.start = 2.0, .end = 2.3}};
    auto home = Vec3 {0.2f, 0.f, 0.3f};
    auto at = [&](double time)
    { return plantFootAt(alongX, home, steps, 0.0, time); };

    check(near(at(0.9).footing.position, at(0.1).footing.position, 1e-6f));
    check(near(at(1.3).footing.position, at(1.9).footing.position, 1e-6f));
    check(near(at(1.9).footing.position, alongX(1.42).toWorld(home), 1e-5f));
    check(at(1.5).swing == 0.f);
    check(at(1.15).swing > 0.99f);
    check(at(1.15).footing.position.y > 0.06f);
};

auto tFootJoins = test("Footwork/leavesAndLandsWithoutAJump") = []
{
    auto steps = Vector<FootStep> {{.start = 1.0, .end = 1.3}};
    auto at = [&](double time)
    { return plantFootAt(alongX, {}, steps, 0.0, time).footing.position; };

    check(near(at(0.99999), at(1.00001), 1e-3f));
    check(near(at(1.29999), at(1.30001), 1e-3f));
};

auto tFootingRound = test("Footwork/goesToTheWorldAndBack") = []
{
    auto footing = Footing {.position = {1.f, 2.f, 3.f}, .heading = 0.8f};
    auto point = Vec3 {0.3f, 0.1f, -0.7f};
    check(near(footing.toLocal(footing.toWorld(point)), point, 1e-5f));
};

auto tEvenSteps = test("Footwork/stepsEvenlyWithinTheTime") = []
{
    auto steps = evenSteps(1.0, 2.0, 0.4, 0.25);
    check(steps.size() == 2);
    check(steps[1].start > 1.39 && steps[1].end < 1.66);
    check(evenSteps(0.0, 1.0, 0.0, 0.2).empty());
};
