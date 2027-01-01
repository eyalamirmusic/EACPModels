#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;

namespace
{
constexpr auto gazeDegree = 0.01745329f;
constexpr auto gazeFrame = 1.f / 120.f;
constexpr auto gazeForward = Vec3 {0.f, 0.f, 1.f};

// Bones that point every which way, as exported ones do.
Model gazerModel()
{
    auto model = Model {};
    auto places = Vector<Vec3> {};
    auto turns = Vector<Quat> {};

    auto add = [&](std::string_view name, int parent, const Vec3& place, float turn)
    {
        auto rotation =
            Quat::fromAxisAngle(normalize(Vec3 {1.f, 0.4f, -0.3f}), turn);
        auto node = Node {};
        node.name = name;
        node.parent = parent;

        auto isRoot = parent < 0;
        auto above = isRoot ? Quat {} : turns[parent].inverse();
        auto from = isRoot ? Vec3 {} : places[parent];
        node.local.translation = above * (place - from);
        node.local.rotation = normalize(above * rotation);

        places.add(place);
        turns.add(rotation);
        model.nodes.add(node);
        auto index = model.nodes.size() - 1;

        if (!isRoot)
            model.nodes[parent].children.add(index);

        return index;
    };

    auto pelvis = add("pelvis", -1, {0.f, 1.f, 0.f}, 0.3f);
    auto lower = add("spine_01", pelvis, {0.f, 1.1f, 0.f}, 0.7f);
    auto middle = add("spine_02", lower, {0.f, 1.2f, 0.f}, 1.2f);
    auto upper = add("spine_03", middle, {0.f, 1.35f, 0.f}, 0.5f);
    auto neck = add("neck_01", upper, {0.f, 1.5f, 0.f}, 0.9f);
    auto head = add("head", neck, {0.f, 1.6f, 0.02f}, 1.4f);
    add("eye_l", head, {0.032f, 1.68f, 0.1f}, 2.1f);
    add("eye_r", head, {-0.032f, 1.68f, 0.1f}, -1.3f);

    auto face = add("face", head, {0.f, 1.6f, 0.02f}, 0.f);
    auto primitive = Primitive {};
    primitive.morphTargets.resize(3);

    auto mesh = Mesh {};
    mesh.primitives.add(primitive);
    mesh.extras = parseExtras(
        R"({"targetNames": ["smile", "eyeBlinkLeft", "eyeBlinkRight"]})");
    model.meshes.add(mesh);
    model.nodes[face].meshIndex = 0;
    return model;
}

const Model& gazer()
{
    static const auto model = gazerModel();
    return model;
}

int gazerNode(std::string_view name)
{
    for (int i = 0; i < gazer().nodes.size(); ++i)
    {
        if (gazer().nodes[i].name == name)
            return i;
    }

    return -1;
}

Model gazerWithout(std::initializer_list<std::string_view> missing)
{
    auto model = gazer();
    for (auto name: missing)
        model.nodes[gazerNode(name)].name = "other";
    return model;
}

Vec3 gazerPlace(const Pose& pose, std::string_view name)
{
    auto shaped = pose;
    return PoseShaper {gazer(), shaped}.positionOf(gazerNode(name));
}

Vec3 facingWay(const Pose& pose, std::string_view name)
{
    auto shaped = pose;
    auto rest = restPose(gazer());
    auto node = gazerNode(name);
    auto restTurn = PoseShaper {gazer(), rest}.rotationOf(node);
    auto turn = PoseShaper {gazer(), shaped}.rotationOf(node);
    return turn * (restTurn.inverse() * gazeForward);
}

float angleBetweenWays(const Vec3& a, const Vec3& b)
{
    return std::atan2(length(cross(a, b)), dot(a, b));
}

float missOf(const Pose& pose, std::string_view eye, const Vec3& target)
{
    return angleBetweenWays(facingWay(pose, eye), target - gazerPlace(pose, eye));
}

float headTurned(const Pose& pose)
{
    return angleBetweenWays(facingWay(pose, "head"), gazeForward);
}

// From between the eyes of the model at rest.
Vec3 targetAt(float degreesLeft, float degreesUp, float distance)
{
    auto left = degreesLeft * gazeDegree;
    auto up = degreesUp * gazeDegree;
    return Vec3 {0.f, 1.68f, 0.1f}
           + Vec3 {std::sin(left) * std::cos(up),
                   std::sin(up),
                   std::cos(left) * std::cos(up)}
                 * distance;
}

void advanceGaze(LivingGaze& gaze, float seconds, float framesPerSecond = 120.f)
{
    auto rest = restPose(gazer());
    auto frames = static_cast<int>(std::lround(seconds * framesPerSecond));
    for (int i = 0; i < frames; ++i)
        gaze.advance(1.f / framesPerSecond, rest);
}

Pose gazing(const LivingGaze& gaze)
{
    auto pose = restPose(gazer());
    gaze.applyTo(pose);
    return pose;
}

float largestTurnBetween(const Pose& a, const Pose& b)
{
    auto largest = 0.f;
    for (auto name: {"eye_l", "eye_r", "head", "neck_01", "spine_03"})
        largest = std::max(largest,
                           angleBetweenWays(facingWay(a, name), facingWay(b, name)));
    return largest;
}

bool isUnchanged(const Pose& a, const Pose& b)
{
    for (int i = 0; i < a.locals.size(); ++i)
    {
        if (a.locals[i].rotation != b.locals[i].rotation
            || a.locals[i].translation != b.locals[i].translation)
            return false;
    }

    return a.locals.size() == b.locals.size();
}

LivingGazeSettings steadyGaze()
{
    return {.glanceSideways = 0.f, .glanceUpDown = 0.f, .blinksPerMinute = 0.f};
}

struct CountedBlinks
{
    Vector<float> starts;
    bool alwaysReopened = true;
};

CountedBlinks countBlinks(LivingGaze& gaze, float seconds)
{
    constexpr auto frame = 1.f / 60.f;
    constexpr auto longestShut = 0.3f;

    auto result = CountedBlinks {};
    auto rest = restPose(gazer());
    auto wasShut = false;
    auto shutFor = 0.f;
    auto frames = static_cast<int>(seconds / frame);

    for (int i = 0; i < frames; ++i)
    {
        gaze.advance(frame, rest);
        auto pose = rest;
        auto face = gaze.applyTo(pose);
        auto left = face.of(FaceShape::EyeBlinkLeft);
        auto right = face.of(FaceShape::EyeBlinkRight);
        auto isShut = left > 0.5f || right > 0.5f;

        if (isShut && !wasShut)
            result.starts.add(static_cast<float>(i) * frame);

        shutFor = isShut ? shutFor + frame : 0.f;
        result.alwaysReopened = result.alwaysReopened && shutFor < longestShut;
        wasShut = isShut;
    }

    return result;
}
} // namespace

auto tGazeEyesFirst = test("LivingGaze/eyesArriveBeforeTheHead") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 1};
    auto target = targetAt(28.f, 0.f, 3.f);
    advanceGaze(gaze, 1.f);
    gaze.lookAt(target);
    advanceGaze(gaze, 0.1f);

    auto early = gazing(gaze);
    check(missOf(early, "eye_l", target) < gazeDegree);
    check(missOf(early, "eye_r", target) < gazeDegree);
    check(headTurned(early) < 2.f * gazeDegree);

    advanceGaze(gaze, 2.f);
    check(headTurned(gazing(gaze)) > 8.f * gazeDegree);
};

auto tGazeStaysOn = test("LivingGaze/eyesStayOnTargetWhileHeadCatchesUp") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 2};
    auto target = targetAt(28.f, 8.f, 2.f);
    gaze.lookAt(target);
    advanceGaze(gaze, 0.1f);

    for (int i = 0; i < 240; ++i)
    {
        advanceGaze(gaze, gazeFrame);
        auto pose = gazing(gaze);
        check(missOf(pose, "eye_l", target) < gazeDegree);
        check(missOf(pose, "eye_r", target) < gazeDegree);
    }
};

auto tGazeSettles = test("LivingGaze/settledEyesPointAtTheTarget") = []
{
    auto targets = Array<Vec3, 5> {targetAt(70.f, 10.f, 2.f),
                                   targetAt(-85.f, 0.f, 4.f),
                                   targetAt(20.f, 40.f, 1.f),
                                   targetAt(-30.f, -45.f, 1.f),
                                   targetAt(5.f, -10.f, 0.4f)};

    for (const auto& target: targets)
    {
        auto gaze = LivingGaze {gazer(), {}, 3};
        gaze.lookAt(target);
        advanceGaze(gaze, 3.f);

        for (int i = 0; i < 20; ++i)
        {
            advanceGaze(gaze, 0.1f);
            auto pose = gazing(gaze);
            check(missOf(pose, "eye_l", target) < gazeDegree);
            check(missOf(pose, "eye_r", target) < gazeDegree);
        }
    }
};

auto tGazePlacement = test("LivingGaze/targetIsInTheWorld") = []
{
    auto placement = Mat4::translation({5.f, 1.f, -2.f}) * Mat4::rotationY(1.2f);
    auto target = targetAt(-40.f, 5.f, 2.f);
    auto gaze = LivingGaze {gazer(), steadyGaze(), 4};
    gaze.lookAt(transformPoint(placement, target));

    auto rest = restPose(gazer());
    for (int i = 0; i < 360; ++i)
        gaze.advance(gazeFrame, rest, placement);

    check(missOf(gazing(gaze), "eye_l", target) < gazeDegree);
};

auto tGazeConverges = test("LivingGaze/eyesConvergeOnNearTargets") = []
{
    auto convergence = [](float distance)
    {
        auto gaze = LivingGaze {gazer(), steadyGaze(), 5};
        gaze.lookAt(targetAt(0.f, 0.f, distance));
        advanceGaze(gaze, 2.f);
        auto pose = gazing(gaze);
        auto left = facingWay(pose, "eye_l");
        auto right = facingWay(pose, "eye_r");
        check(left.x < right.x);
        return angleBetweenWays(left, right);
    };

    check(convergence(0.25f) > 12.f * gazeDegree);
    check(convergence(20.f) < 0.5f * gazeDegree);
};

auto tGazeEyeLimits = test("LivingGaze/eyesKeepWithinTheirLimits") = []
{
    auto settings = LivingGazeSettings {};
    auto margin = 0.002f;

    for (auto degrees: {-170.f, -110.f, -60.f, 60.f, 110.f, 170.f})
    {
        auto gaze = LivingGaze {gazer(), settings, 6};
        gaze.lookAt(targetAt(degrees, 30.f, 1.5f));

        for (int i = 0; i < 120; ++i)
        {
            advanceGaze(gaze, gazeFrame * 2.f);
            auto pose = gazing(gaze);
            auto shaper = PoseShaper {gazer(), pose};
            auto rest = restPose(gazer());
            auto head = gazerNode("head");
            auto turn = shaper.rotationOf(head)
                        * PoseShaper {gazer(), rest}.rotationOf(head).inverse();

            for (auto name: {"eye_l", "eye_r"})
            {
                auto way = turn.inverse() * facingWay(pose, name);
                auto left = std::atan2(way.x, way.z);
                auto up = std::asin(std::clamp(way.y, -1.f, 1.f));
                check(std::abs(left) <= settings.eyeLimits.sideways + margin);
                check(up <= settings.eyeLimits.up + margin);
                check(up >= -settings.eyeLimits.down - margin);
            }
        }
    }
};

auto tGazeHeadRest = test("LivingGaze/headTakesWhatTheEyesCannot") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 7};
    gaze.lookAt(targetAt(80.f, 0.f, 3.f));
    advanceGaze(gaze, 3.f);

    auto pose = gazing(gaze);
    auto neck = angleBetweenWays(facingWay(pose, "neck_01"), gazeForward);
    auto chest = angleBetweenWays(facingWay(pose, "spine_03"), gazeForward);
    check(headTurned(pose) > 50.f * gazeDegree);
    check(neck > 10.f * gazeDegree && neck < headTurned(pose));
    check(chest > 3.f * gazeDegree && chest < neck);
};

auto tGazeSmallShift = test("LivingGaze/smallShiftLeavesTheHeadStill") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 8};
    gaze.lookAt(targetAt(0.f, 0.f, 3.f));
    advanceGaze(gaze, 1.f);

    auto target = targetAt(7.f, 0.f, 3.f);
    gaze.lookAt(target);
    advanceGaze(gaze, 2.f);

    auto pose = gazing(gaze);
    check(headTurned(pose) < 0.5f * gazeDegree);
    check(missOf(pose, "eye_l", target) < gazeDegree);
};

auto tGazeFixation = test("LivingGaze/restingEyesAreNeverQuiteStill") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 9};
    auto target = targetAt(0.f, 0.f, 3.f);
    gaze.lookAt(target);
    advanceGaze(gaze, 2.f);

    auto before = gazing(gaze);
    auto moved = 0.f;
    for (int i = 0; i < 20; ++i)
    {
        advanceGaze(gaze, 0.25f);
        moved = std::max(moved, largestTurnBetween(before, gazing(gaze)));
    }

    check(moved > 0.05f * gazeDegree);
    check(moved < gazeDegree);
};

auto tGazeWanders = test("LivingGaze/looksAboutWithoutATarget") = []
{
    auto gaze = LivingGaze {gazer(), {}, 10};
    auto leftmost = 0.f;
    auto rightmost = 0.f;

    for (int i = 0; i < 300; ++i)
    {
        advanceGaze(gaze, 0.1f);
        auto pose = gazing(gaze);
        auto way = facingWay(pose, "eye_l");
        leftmost = std::max(leftmost, way.x);
        rightmost = std::min(rightmost, way.x);
        check(angleBetweenWays(way, gazeForward) < 12.f * gazeDegree);
        check(headTurned(pose) < 4.f * gazeDegree);
    }

    check(leftmost > 2.f * gazeDegree);
    check(rightmost < -2.f * gazeDegree);
};

auto tGazeBlinks = test("LivingGaze/blinksAtAnIrregularRestingRate") = []
{
    for (auto seed: {1, 2, 3})
    {
        auto gaze = LivingGaze {gazer(), {}, static_cast<std::uint64_t>(seed)};
        gaze.lookAt(targetAt(0.f, 0.f, 3.f));
        auto blinks = countBlinks(gaze, 600.f);
        auto perMinute = static_cast<float>(blinks.starts.size()) / 10.f;

        check(perMinute > 11.f && perMinute < 19.f, std::to_string(perMinute));
        check(blinks.alwaysReopened);

        auto shortest = 1000.f;
        auto longest = 0.f;
        for (int i = 1; i < blinks.starts.size(); ++i)
        {
            auto gap = blinks.starts[i] - blinks.starts[i - 1];
            shortest = std::min(shortest, gap);
            longest = std::max(longest, gap);
        }

        check(shortest < 0.6f);
        check(longest > 7.f);
    }
};

auto tGazeBlinkShape = test("LivingGaze/blinkClosesFasterThanItOpens") = []
{
    auto settings = LivingGazeSettings {};
    settings.doubleBlinkChance = 0.f;
    auto gaze = LivingGaze {gazer(), settings, 11};
    auto rest = restPose(gazer());
    auto closing = 0;
    auto opening = 0;
    auto before = 0.f;
    auto most = 0.f;

    for (int i = 0; i < 60 * 120; ++i)
    {
        gaze.advance(gazeFrame, rest);
        auto now = gaze.getBlink();
        closing += now > before ? 1 : 0;
        opening += now < before ? 1 : 0;
        most = std::max(most, now);
        before = now;
    }

    check(most == 1.f);
    check(closing > 0);
    check(opening > closing * 3 / 2);
};

auto tGazeShiftBlinks = test("LivingGaze/largeShiftsBringBlinks") = []
{
    auto blinksWithShifts = [](float degrees)
    {
        auto settings = LivingGazeSettings {};
        settings.blinksPerMinute = 0.f;
        auto gaze = LivingGaze {gazer(), settings, 12};
        auto blinks = 0;

        for (int i = 0; i < 60; ++i)
        {
            gaze.lookAt(targetAt(i % 2 == 0 ? degrees : -degrees, 0.f, 3.f));
            advanceGaze(gaze, 0.09f);
            blinks += gaze.getBlink() > 0.5f ? 1 : 0;
            advanceGaze(gaze, 0.91f);
            check(gaze.getBlink() == 0.f);
        }

        return blinks;
    };

    check(blinksWithShifts(8.f) == 0);
    auto blinks = blinksWithShifts(50.f);
    check(blinks > 20 && blinks < 52, std::to_string(blinks));
};

auto tGazeLids = test("LivingGaze/lidsFollowTheEyes") = []
{
    auto faceAt = [](float degreesLeft, float degreesUp)
    {
        auto gaze = LivingGaze {gazer(), steadyGaze(), 13};
        gaze.lookAt(targetAt(degreesLeft, degreesUp, 3.f));
        advanceGaze(gaze, 0.15f);
        auto pose = restPose(gazer());
        return gaze.applyTo(pose);
    };

    using enum FaceShape;

    auto down = faceAt(0.f, -20.f);
    check(down.of(EyeBlinkLeft) > 0.15f && down.of(EyeBlinkLeft) < 0.5f);
    check(down.of(EyeLookDownLeft) > 0.4f && down.of(EyeLookUpLeft) == 0.f);

    auto up = faceAt(0.f, 20.f);
    check(up.of(EyeBlinkRight) == 0.f && up.of(EyeWideRight) > 0.1f);
    check(up.of(EyeLookUpRight) > 0.5f);

    auto left = faceAt(20.f, 0.f);
    check(left.of(EyeLookOutLeft) > 0.3f && left.of(EyeLookInRight) > 0.3f);
    check(left.of(EyeLookInLeft) == 0.f && left.of(EyeLookOutRight) == 0.f);
};

auto tGazeSeed = test("LivingGaze/sameSeedGivesTheSameLooks") = []
{
    auto run = [](std::uint64_t seed)
    {
        auto gaze = LivingGaze {gazer(), {}, seed};
        advanceGaze(gaze, 4.f);
        gaze.lookAt(targetAt(50.f, 10.f, 2.f));
        advanceGaze(gaze, 1.f);
        gaze.lookAround();
        advanceGaze(gaze, 4.f);
        return gazing(gaze);
    };

    check(isUnchanged(run(14), run(14)));
    check(!isUnchanged(run(14), run(15)));
};

auto tGazeFrameRate = test("LivingGaze/looksTheSameAtAnyFrameRate") = []
{
    constexpr auto tolerance = 0.5f * gazeDegree;

    auto slow = LivingGaze {gazer(), {}, 16};
    auto fast = LivingGaze {gazer(), {}, 16};
    auto targets = Array<Vec3, 4> {targetAt(50.f, 10.f, 2.f),
                                   targetAt(-70.f, -10.f, 1.f),
                                   targetAt(-40.f, 20.f, 3.f),
                                   targetAt(15.f, 0.f, 0.5f)};

    for (int i = 0; i < 600; ++i)
    {
        if (i % 50 == 0)
        {
            auto next = i / 50 % 5;
            for (auto* gaze: {&slow, &fast})
            {
                if (next < 4)
                    gaze->lookAt(targets[next]);
                else
                    gaze->lookAround();
            }
        }

        advanceGaze(slow, 1.f / 30.f, 30.f);
        advanceGaze(fast, 1.f / 30.f, 120.f);
        check(largestTurnBetween(gazing(slow), gazing(fast)) < tolerance);
        check(std::abs(slow.getBlink() - fast.getBlink()) < 0.01f);
    }
};

auto tGazeNoJump = test("LivingGaze/changingTargetOnTheWayDoesNotJump") = []
{
    constexpr auto shortFrame = 1.f / 2000.f;
    constexpr auto mostPerFrame = 1.f * gazeDegree;

    auto rest = restPose(gazer());
    auto gaze = LivingGaze {gazer(), {}, 17};
    auto targets = Array<Vec3, 3> {targetAt(60.f, 10.f, 1.f),
                                   targetAt(-50.f, -20.f, 0.3f),
                                   targetAt(140.f, 0.f, 2.f)};
    auto before = gazing(gaze);

    for (int i = 0; i < 2400; ++i)
    {
        if (i % 61 == 0)
        {
            auto next = i / 61 % 4;
            if (next < 3)
                gaze.lookAt(targets[next]);
            else
                gaze.lookAround();
        }

        gaze.advance(shortFrame, rest);
        auto now = gazing(gaze);
        auto head =
            angleBetweenWays(facingWay(before, "head"), facingWay(now, "head"));
        check(largestTurnBetween(before, now) < mostPerFrame);
        check(head < 0.3f * gazeDegree);
        before = now;
    }
};

auto tGazeAmount = test("LivingGaze/amountGoesFromNothingToAll") = []
{
    auto gaze = LivingGaze {gazer(), steadyGaze(), 18};
    gaze.lookAt(targetAt(60.f, 0.f, 3.f));
    advanceGaze(gaze, 2.f);
    auto whole = headTurned(gazing(gaze));

    gaze.setAmount(0.5f);
    auto half = headTurned(gazing(gaze));
    check(half > 0.4f * whole && half < 0.6f * whole);

    gaze.setAmount(0.f);
    auto pose = restPose(gazer());
    auto face = gaze.applyTo(pose);
    check(isUnchanged(pose, restPose(gazer())));
    check(std::ranges::all_of(face.weights, [](float w) { return w == 0.f; }));
};

auto tGazeMissing = test("LivingGaze/missingJointsAreLeftOut") = []
{
    auto check = [](std::initializer_list<std::string_view> missing)
    {
        auto model = gazerWithout(missing);
        auto gaze = LivingGaze {model, {}, 19};
        auto pose = restPose(model);

        for (auto degrees: {60.f, -20.f})
        {
            gaze.lookAt(targetAt(degrees, 5.f, 1.f));

            for (int i = 0; i < 60; ++i)
            {
                gaze.advance(1.f / 60.f, restPose(model));
                pose = restPose(model);
                auto face = gaze.applyTo(pose);

                for (const auto& local: pose.locals)
                    nano::check(std::isfinite(local.rotation.w)
                                && std::isfinite(local.rotation.x));
                for (auto weight: face.weights)
                    nano::check(weight >= 0.f && weight <= 1.f);
            }
        }

        for (auto name: missing)
        {
            auto node = gazerNode(name);
            nano::check(pose.locals[node].rotation
                        == model.nodes[node].local.rotation);
        }
    };

    check({"eye_l"});
    check({"eye_l", "eye_r"});
    check({"head"});
    check({"neck_01", "spine_03"});
    check({"pelvis",
           "spine_01",
           "spine_02",
           "spine_03",
           "neck_01",
           "head",
           "eye_l",
           "eye_r"});

    auto empty = Model {};
    auto pose = Pose {};
    auto gaze = LivingGaze {empty};
    gaze.advance(0.1f, pose);
    gaze.applyTo(pose);
    nano::check(pose.locals.empty());
};

auto tGazeMorphs = test("LivingGaze/weightsGoToTheMorphsOfThatName") = []
{
    auto face = FaceWeights {};
    face.of(FaceShape::EyeBlinkLeft) = 0.5f;
    face.of(FaceShape::EyeLookUpLeft) = 1.f;

    auto node = gazerNode("face");
    auto pose = restPose(gazer());
    pose.weights[node] = {0.3f, 0.5f};
    auto morphs = FaceMorphs {gazer()};
    check(!morphs.empty());
    morphs.addTo(pose, face);

    auto weights = morphWeights(gazer(), pose, node);
    check(weights[0] == 0.3f);
    check(std::abs(weights[1] - 0.75f) < 1e-6f);
    check(weights[2] == 0.f);

    auto plain = gazer();
    plain.meshes[0].extras = {};
    auto none = FaceMorphs {plain};
    check(none.empty());

    auto untouched = restPose(plain);
    none.addTo(untouched, face);
    check(untouched.weights == restPose(plain).weights);
    check(FaceMorphs {Model {}}.empty());
};
