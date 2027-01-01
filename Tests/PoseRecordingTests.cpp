#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto recordedRate = 60.f;
constexpr auto recordedNodeCount = 5;
constexpr auto unrecordedNode = 4;

double degreesBetween(const Quat& a, const Quat& b)
{
    auto lengthOf = [](double x, double y, double z, double w)
    { return std::sqrt(x * x + y * y + z * z + w * w); };

    auto sign = dot(a, b) < 0.f ? -1.0 : 1.0;
    auto apart = lengthOf(
        a.x - sign * b.x, a.y - sign * b.y, a.z - sign * b.z, a.w - sign * b.w);
    return eacp::Maths::degrees(4.0 * std::asin(std::min(apart * 0.5, 1.0)));
}

Quat recordedTurn(int node, float seconds)
{
    auto axis = normalize(
        Vec3 {std::sin(1.7f * node), std::cos(2.3f * node), std::sin(0.9f + node)});
    return Quat::fromAxisAngle(axis, 3.f * std::sin(seconds * 2.f + node));
}

Pose recordedPose(float seconds)
{
    auto pose = Pose {};

    for (int i = 0; i < recordedNodeCount; ++i)
    {
        pose.locals.add({.translation = {seconds, static_cast<float>(i), 0.3f},
                         .rotation = recordedTurn(i, seconds),
                         .scale = {1.f + seconds, 1.f, 1.f}});
        pose.weights.add(Vector<float> {});
    }

    pose.weights[2] = {seconds * 0.1f, 1.f - seconds * 0.1f};
    return pose;
}

RecordedNodes recordedNodes()
{
    return {.rotations = {0, 1, 3},
            .translations = {0, 1},
            .scales = {0},
            .morphs = {{.node = 2, .weightCount = 2}}};
}

PoseRecording recordingOf(int frames)
{
    auto recording = PoseRecording {recordedNodes(), recordedRate};

    for (int i = 0; i < frames; ++i)
        recording.add(recordedPose(static_cast<float>(recording.getSecondsOf(i))));

    return recording;
}

Pose playedOver(const PoseRecording& recording,
                double seconds,
                const std::optional<double>& loopSeconds = {})
{
    auto pose = recordedPose(9.f);
    recording.playInto(pose, seconds, loopSeconds);
    return pose;
}
} // namespace

auto tPackedRotationError = test("PoseRecording/packsRotationsClosely") = []
{
    auto worst = 0.0;

    for (int i = 0; i < 20000; ++i)
    {
        auto part = [i](float speed)
        { return std::sin(speed * static_cast<float>(i) + speed); };
        auto rotation =
            normalize(Quat {part(0.71f), part(1.13f), part(1.87f), part(2.41f)});
        auto unpacked = PackedRotation::pack(rotation).unpack();
        worst = std::max(worst, degreesBetween(rotation, unpacked));
    }

    check(worst < 0.015);
    check(PackedRotation::pack({}).unpack() == Quat {});
};

auto tRecordedFrames = test("PoseRecording/playsFramesAsRecorded") = []
{
    constexpr auto frames = 200;
    auto recording = recordingOf(frames);
    check(recording.getFrameCount() == frames);

    for (int i = 0; i < frames; ++i)
    {
        auto seconds = recording.getSecondsOf(i);
        auto recorded = recordedPose(static_cast<float>(seconds));
        auto played = playedOver(recording, seconds);

        for (auto node: {0, 1, 3})
            check(degreesBetween(recorded.locals[node].rotation,
                                 played.locals[node].rotation)
                  < 0.02);

        for (auto node: {0, 1})
            check(near(recorded.locals[node].translation,
                       played.locals[node].translation));

        check(near(recorded.locals[0].scale, played.locals[0].scale));
        check(near(recorded.weights[2][0], played.weights[2][0]));
        check(near(recorded.weights[2][1], played.weights[2][1]));
    }
};

auto tRecordedBetween = test("PoseRecording/blendsBetweenFrames") = []
{
    auto turn = [](float degrees)
    {
        return Quat::fromAxisAngle({0.f, 1.f, 0.f},
                                   degrees * std::numbers::pi_v<float> / 180.f);
    };

    auto recording =
        PoseRecording {{.rotations = {0}, .translations = {0}}, recordedRate};
    auto pose = Pose {.locals = {TRS {}}, .weights = {{}}};
    pose.locals[0].rotation = turn(170.f);
    recording.add(pose);
    pose.locals[0].rotation = turn(-170.f);
    pose.locals[0].translation = {4.f, 0.f, 0.f};
    recording.add(pose);

    recording.playInto(pose, 0.25 / recordedRate);
    check(degreesBetween(pose.locals[0].rotation, turn(175.f)) < 0.02);
    check(near(pose.locals[0].translation, {1.f, 0.f, 0.f}));
};

auto tRecordedEnds = test("PoseRecording/holdsItsEnds") = []
{
    auto recording = recordingOf(10);
    auto last = playedOver(recording, recording.getSecondsOf(9));
    auto first = playedOver(recording, 0.0);

    check(playedOver(recording, 5.0).locals[1].rotation == last.locals[1].rotation);
    check(near(playedOver(recording, 5.0).locals[1].translation,
               last.locals[1].translation));
    check(near(playedOver(recording, -5.0).locals[1].translation,
               first.locals[1].translation));
};

auto tRecordedLoop = test("PoseRecording/loops") = []
{
    constexpr auto frames = 30;
    constexpr auto loop = frames / static_cast<double>(recordedRate);
    auto recording = recordingOf(frames);

    auto placeAt = [&](double seconds)
    { return playedOver(recording, seconds, loop).locals[0].translation.x; };

    auto lastFrame = recording.getSecondsOf(frames - 1);
    auto last = static_cast<float>(lastFrame);
    auto halfFrame = 0.5 / recordedRate;

    check(near(placeAt(0.1), 0.1f));
    check(near(placeAt(0.1 + loop), 0.1f));
    check(near(placeAt(0.1 - loop), 0.1f));
    check(near(placeAt(lastFrame), last));
    check(near(placeAt(lastFrame + halfFrame), last * 0.5f, 1e-4f));
    check(near(placeAt(loop * 3.0), 0.f, 1e-4f));
};

auto tRecordedShortOfLoop = test("PoseRecording/holdsUntilTheLoopEnds") = []
{
    auto recording = recordingOf(10);
    auto last = static_cast<float>(recording.getSecondsOf(9));

    auto placeAt = [&](double seconds)
    { return playedOver(recording, seconds, 1.0).locals[0].translation.x; };

    check(near(placeAt(0.5), last));
    check(near(placeAt(1.0 - 0.5 / recordedRate), last * 0.5f, 1e-4f));
};

auto tRecordedUntouched = test("PoseRecording/leavesOtherNodesAlone") = []
{
    auto recording = recordingOf(10);
    auto before = recordedPose(9.f);
    auto after = playedOver(recording, 0.05);

    check(after.locals[unrecordedNode].rotation
          == before.locals[unrecordedNode].rotation);
    check(after.locals[2].rotation == before.locals[2].rotation);
    check(after.locals[3].translation == before.locals[3].translation);
    check(after.locals[1].scale == before.locals[1].scale);
    check(after.weights[0].empty());

    auto untouched = recordedPose(9.f);
    PoseRecording {recordedNodes(), recordedRate}.playInto(untouched, 0.0);
    check(untouched.locals[0].rotation == before.locals[0].rotation);
};

auto tRecordedSize = test("PoseRecording/isCompact") = []
{
    auto recording = recordingOf(100);
    constexpr auto turns = 3 * 6;
    constexpr auto vectors = 3 * 12;
    constexpr auto weights = 2 * 4;

    check(recording.getBytesPerFrame() == turns + vectors + weights);
    check(recording.getBytes() == 100 * recording.getBytesPerFrame());
};

auto tRecordedSame = test("PoseRecording/tellsWhetherFramesAreTheSame") = []
{
    auto recording = recordingOf(20);
    check(recording.hasSameFramesAs(recordingOf(20)));
    check(!recording.hasSameFramesAs(recordingOf(19)));

    auto other = recordingOf(19);
    other.add(recordedPose(7.f));
    check(!recording.hasSameFramesAs(other));
};
