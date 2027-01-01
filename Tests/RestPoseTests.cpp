#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

using namespace nano;
using namespace EACPModels;
using TestHelpers::near;

namespace
{
constexpr auto fingersPerHand = 3;
constexpr auto restPoseNodes = bodyJointCount + 2 * fingersPerHand;

float radians(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.f;
}

// Angles in degrees, of the left side; the right is its mirror image.
struct Stance
{
    std::string name = "T";
    float armsDown = 0.f;
    float armsAhead = 0.f;
    float armRoll = 0.f;
    float elbow = 0.f;
    // Of the hand about the forearm.
    float palm = 0.f;
    float legsApart = 0.f;
    float legRoll = 0.f;
    float knee = 0.f;
    float toesDown = 0.f;
    float toesOut = 0.f;
    float headTurn = 0.f;
};

struct StandIn
{
    float scale = 1.f;
    bool hasFingers = true;
};

using BodyTurns = Array<Quat, bodyJointCount>;

const Stance& tPose()
{
    static const auto stance = Stance {};
    return stance;
}

Vector<Stance> restStances()
{
    return {{.name = "straight A", .armsDown = 45.f, .legsApart = 8.f},
            {.name = "palms to the thighs", .armsDown = 50.f, .palm = 70.f},
            {.name = "bent A",
             .armsDown = 48.f,
             .elbow = 40.f,
             .palm = 30.f,
             .legsApart = 6.f},
            {.name = "rolled arms",
             .armsDown = 40.f,
             .armRoll = 30.f,
             .elbow = 45.f,
             .palm = -20.f},
            {.name = "hanging feet", .armsDown = 80.f, .toesDown = 35.f},
            {.name = "bent knees",
             .armsDown = 30.f,
             .elbow = 35.f,
             .legsApart = 12.f,
             .knee = 40.f,
             .toesDown = 10.f,
             .toesOut = 25.f}};
}

Vector<Stance> performances()
{
    return {{.name = "raised arms",
             .armsDown = -70.f,
             .armsAhead = 20.f,
             .elbow = 20.f,
             .palm = 40.f,
             .headTurn = 30.f},
            {.name = "bent elbows",
             .armsDown = 60.f,
             .armsAhead = 35.f,
             .armRoll = -40.f,
             .elbow = 110.f,
             .palm = -50.f,
             .headTurn = -60.f},
            {.name = "a step",
             .armsDown = 75.f,
             .armsAhead = -15.f,
             .elbow = 25.f,
             .legsApart = 5.f,
             .legRoll = 15.f,
             .knee = 35.f,
             .toesDown = 20.f,
             .toesOut = 10.f}};
}

// How far each joint is turned from where it stands in a T-pose.
BodyTurns turnsOf(const Stance& stance)
{
    using enum BodyJoint;

    auto turns = BodyTurns {};
    auto right = Vec3 {1.f, 0.f, 0.f};
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto ahead = Vec3 {0.f, 0.f, 1.f};
    auto turnAbout = [](const Vec3& axis, float degrees)
    { return Quat::fromAxisAngle(axis, radians(degrees)); };
    auto of = [&](BodyJoint joint) -> Quat&
    { return turns[static_cast<int>(joint)]; };

    of(Head) = turnAbout(up, stance.headTurn);
    of(LeftUpperArm) = turnAbout(up, -stance.armsAhead)
                       * turnAbout(ahead, -stance.armsDown)
                       * turnAbout(right, stance.armRoll);
    of(LeftLowerArm) = of(LeftUpperArm) * turnAbout(up, -stance.elbow);
    of(LeftHand) = of(LeftLowerArm) * turnAbout(right, stance.palm);
    of(LeftThigh) =
        turnAbout(ahead, stance.legsApart) * turnAbout(up, stance.legRoll);
    of(LeftCalf) = of(LeftThigh) * turnAbout(right, stance.knee);
    of(LeftFoot) = turnAbout(up, stance.toesOut) * turnAbout(right, stance.toesDown);

    auto left = BodyPose {.turns = turns};
    auto swapped = mirrored(left);

    for (auto joint: bodyJoints())
    {
        if (mirrored(joint) < joint)
            turns[static_cast<int>(joint)] = swapped.turnOf(joint);
    }

    return turns;
}

Vec3 tPosePlaceOf(BodyJoint joint)
{
    using enum BodyJoint;

    auto isRight = mirrored(joint) < joint;
    auto place = Vec3 {};

    switch (isRight ? mirrored(joint) : joint)
    {
        case Pelvis:
            place = {0.f, 0.97f, 0.f};
            break;
        case LowerSpine:
            place = {0.f, 1.07f, -0.01f};
            break;
        case MiddleSpine:
            place = {0.f, 1.2f, -0.01f};
            break;
        case UpperSpine:
            place = {0.f, 1.32f, 0.f};
            break;
        case Neck:
            place = {0.f, 1.5f, 0.02f};
            break;
        case Head:
            place = {0.f, 1.6f, 0.05f};
            break;
        case LeftClavicle:
            place = {0.03f, 1.44f, 0.f};
            break;
        case LeftUpperArm:
            place = {0.18f, 1.44f, 0.f};
            break;
        case LeftLowerArm:
            place = {0.45f, 1.44f, 0.f};
            break;
        case LeftHand:
            place = {0.7f, 1.44f, 0.f};
            break;
        case LeftThigh:
            place = {0.1f, 0.92f, 0.f};
            break;
        case LeftCalf:
            place = {0.1f, 0.5f, 0.f};
            break;
        case LeftFoot:
            place = {0.1f, 0.08f, 0.f};
            break;
        default:
            place = {0.1f, 0.02f, 0.13f};
            break;
    }

    return isRight ? Vec3 {-place.x, place.y, place.z} : place;
}

// From the wrist, in a T-pose: the index finger, the middle and the little one.
Vec3 fingerOffset(int finger, bool isRight)
{
    auto ahead = 0.03f * static_cast<float>(1 - finger);
    return {isRight ? -0.09f : 0.09f, 0.f, ahead};
}

Quat ownAxesOf(int node, const StandIn& who)
{
    auto index = static_cast<float>(node);
    return Quat::fromAxisAngle({0.3f, 1.f - 0.1f * index, 0.5f},
                               1.1f * index + who.scale);
}

struct WorldJoints
{
    Array<Vec3, restPoseNodes> places;
    Array<Quat, restPoseNodes> turns;
};

BodyJoint handOfFinger(int finger)
{
    return finger < fingersPerHand ? BodyJoint::LeftHand : BodyJoint::RightHand;
}

// Where a body of these turns has its joints, on a pelvis that stays in place.
WorldJoints worldOf(const BodyTurns& turns)
{
    auto world = WorldJoints {};

    for (auto joint: bodyJoints())
    {
        auto index = static_cast<int>(joint);
        world.turns[index] = turns[index];
        world.places[index] = tPosePlaceOf(joint);

        if (auto parent = parentOf(joint))
        {
            auto above = static_cast<int>(*parent);
            world.places[index] =
                world.places[above]
                + turns[above] * (tPosePlaceOf(joint) - tPosePlaceOf(*parent));
        }
    }

    for (int finger = 0; finger < 2 * fingersPerHand; ++finger)
    {
        auto hand = handOfFinger(finger);
        auto index = static_cast<int>(hand);
        auto offset =
            fingerOffset(finger % fingersPerHand, hand == BodyJoint::RightHand);
        world.turns[bodyJointCount + finger] = turns[index];
        world.places[bodyJointCount + finger] =
            world.places[index] + turns[index] * offset;
    }

    return world;
}

std::string fingerNameOf(int finger)
{
    constexpr auto names = Array<const char*, 3> {"index", "middle", "pinky"};
    return std::string {names[finger % fingersPerHand]}
           + (finger < fingersPerHand ? "_01_l" : "_01_r");
}

Model standIn(const Stance& stance, const StandIn& who = {})
{
    auto world = worldOf(turnsOf(stance));
    auto model = Model {};

    for (int i = 0; i < restPoseNodes; ++i)
    {
        auto isFinger = i >= bodyJointCount;
        auto joint = static_cast<BodyJoint>(i);
        auto parent = isFinger ? std::optional {handOfFinger(i - bodyJointCount)}
                               : parentOf(joint);
        auto node = Node {};
        node.name = isFinger ? fingerNameOf(i - bodyJointCount)
                             : std::string {nodeNameOf(joint)};

        if (isFinger && !who.hasFingers)
            node.name = "bone";

        auto rotation = world.turns[i] * ownAxesOf(i, who);
        node.local.translation = world.places[i] * who.scale;
        node.local.rotation = rotation;

        if (parent)
        {
            auto above = static_cast<int>(*parent);
            auto back = (world.turns[above] * ownAxesOf(above, who)).inverse();
            node.parent = above;
            node.local.translation =
                back * ((world.places[i] - world.places[above]) * who.scale);
            node.local.rotation = normalize(back * rotation);
            model.nodes[above].children.add(i);
        }

        model.nodes.add(node);
    }

    model.scenes.add(Scene {.roots = {0}});
    return model;
}

// The take of a performer who rests in one stance and now stands in another.
BodyPose performedFrom(const Stance& rest, const BodyTurns& performed)
{
    auto resting = turnsOf(rest);
    auto body = BodyPose {.pelvis = tPosePlaceOf(BodyJoint::Pelvis)};

    for (int i = 0; i < bodyJointCount; ++i)
        body.turns[i] = performed[i] * resting[i].inverse();

    return body;
}

float degreesBetween(const Quat& a, const Quat& b)
{
    auto between = a.inverse() * b;
    return 2.f * std::atan2(length(between.xyz()), std::abs(between.w)) * 180.f
           / std::numbers::pi_v<float>;
}

WorldJoints writtenTo(const Model& target,
                      const BodyFit& fit,
                      const BodyPose& body,
                      const StandIn& who)
{
    auto pose = restPose(target);
    fit.write(pose, body, {});
    auto shaper = PoseShaper {target, pose};
    auto world = WorldJoints {};

    for (int i = 0; i < restPoseNodes; ++i)
    {
        world.places[i] = shaper.positionOf(i) / who.scale;
        world.turns[i] = shaper.rotationOf(i) * ownAxesOf(i, who).inverse();
    }

    return world;
}

struct FitErrors
{
    void add(const WorldJoints& got, const WorldJoints& wanted)
    {
        // The height of the pelvis follows the ankles, which feet of another rest
        // pose have elsewhere.
        auto by = wanted.places[0] - got.places[0];

        for (int i = 0; i < restPoseNodes; ++i)
        {
            auto turned = degreesBetween(got.turns[i], wanted.turns[i]);
            auto away = length(got.places[i] + by - wanted.places[i]);

            if (turned > degrees)
            {
                degrees = turned;
                mostTurned = i;
            }

            if (away > metres)
            {
                metres = away;
                furthest = i;
            }
        }
    }

    std::string text() const
    {
        return std::to_string(degrees) + " degrees at " + nameOf(mostTurned) + ", "
               + std::to_string(metres) + " m at " + nameOf(furthest);
    }

    static std::string nameOf(int node)
    {
        return node < bodyJointCount
                   ? std::string {nodeNameOf(static_cast<BodyJoint>(node))}
                   : fingerNameOf(node - bodyJointCount);
    }

    float degrees = 0.f;
    float metres = 0.f;
    int mostTurned = 0;
    int furthest = 0;
};

void checkFits(const Stance& sourceRest,
               const Stance& targetRest,
               const StandIn& who = {})
{
    auto source = standIn(sourceRest);
    auto target = standIn(targetRest, who);
    auto fit = BodyFit {source, target};
    auto errors = FitErrors {};

    for (const auto& performance: performances())
    {
        auto turns = turnsOf(performance);
        errors.add(writtenTo(target, fit, performedFrom(sourceRest, turns), who),
                   worldOf(turns));
    }

    auto what = sourceRest.name + " to " + targetRest.name + ": " + errors.text();
    check(errors.degrees < 0.5f, what);
    check(errors.metres < 1e-3f, what);
}

Quat writtenTurnOf(const Stance& sourceRest,
                   const Stance& targetRest,
                   const Stance& performance,
                   BodyJoint joint)
{
    auto source = standIn(sourceRest);
    auto target = standIn(targetRest);
    auto body = performedFrom(sourceRest, turnsOf(performance));
    return writtenTo(target, BodyFit {source, target}, body, {})
        .turns[static_cast<int>(joint)];
}

const Stance& bentAPose()
{
    static const auto stances = restStances();
    return stances[2];
}
} // namespace

auto tRestPoseFromT = test("RestPose/fromTPoseToOthers") = []
{
    for (const auto& stance: restStances())
        checkFits(tPose(), stance);
};

auto tRestPoseToT = test("RestPose/fromOthersToTPose") = []
{
    for (const auto& stance: restStances())
        checkFits(stance, tPose());
};

auto tRestPoseApart = test("RestPose/betweenOthers") = []
{
    auto stances = restStances();

    for (int i = 0; i < stances.size(); ++i)
        checkFits(stances[i], stances[(i + 1) % stances.size()]);
};

auto tRestPoseSame = test("RestPose/sameRestIsUnchanged") = []
{
    auto stances = restStances();
    stances.add(tPose());

    for (const auto& stance: stances)
    {
        auto model = standIn(stance);
        auto fit = BodyFit {model, model};
        auto turns = turnsOf(performances()[1]);
        auto errors = FitErrors {};
        errors.add(writtenTo(model, fit, performedFrom(stance, turns), {}),
                   worldOf(turns));
        check(errors.degrees < 0.1f, stance.name + ": " + errors.text());
        check(errors.metres < 1e-4f, stance.name + ": " + errors.text());
    }
};

auto tRestPoseRoll = test("RestPose/rollsArriveAsPerformed") = []
{
    auto plain = Stance {.armsDown = 30.f, .elbow = 50.f};
    auto turned = plain;
    turned.palm = 50.f;
    turned.headTurn = 65.f;
    turned.legRoll = 25.f;
    turned.armRoll = 35.f;

    auto checkRoll = [&](BodyJoint joint)
    {
        auto index = static_cast<int>(joint);
        auto before = turnsOf(plain)[index];
        auto after = turnsOf(turned)[index];

        for (const auto& target: restStances())
        {
            auto got = writtenTurnOf(tPose(), target, turned, joint)
                       * writtenTurnOf(tPose(), target, plain, joint).inverse();
            auto wrongBy = degreesBetween(got, after * before.inverse());
            check(wrongBy < 0.1f,
                  target.name + " " + std::string {nodeNameOf(joint)} + ": "
                      + std::to_string(wrongBy));
        }
    };

    for (auto joint: {BodyJoint::Head,
                      BodyJoint::LeftUpperArm,
                      BodyJoint::LeftLowerArm,
                      BodyJoint::RightHand,
                      BodyJoint::LeftThigh})
        checkRoll(joint);
};

auto tRestPoseStraight = test("RestPose/noJumpAsAnArmPassesStraight") = []
{
    constexpr auto step = 0.5f;

    auto elbowAt = [](float elbow)
    { return Stance {.armsDown = 20.f, .armsAhead = 30.f, .elbow = elbow}; };

    for (auto elbow = -10.f; elbow < 30.f; elbow += step)
    {
        for (auto joint: {BodyJoint::LeftUpperArm, BodyJoint::LeftLowerArm})
        {
            auto turned = degreesBetween(
                writtenTurnOf(tPose(), bentAPose(), elbowAt(elbow), joint),
                writtenTurnOf(tPose(), bentAPose(), elbowAt(elbow + step), joint));
            check(turned < step * 1.1f, std::to_string(turned));
        }
    }
};

auto tRestPoseRestStraight = test("RestPose/noJumpFromStraightRestToBent") = []
{
    constexpr auto step = 0.25f;

    auto restAt = [](float bend)
    {
        return Stance {.armsDown = 45.f,
                       .armRoll = 50.f,
                       .elbow = bend,
                       .legRoll = 40.f,
                       .knee = bend};
    };

    for (auto bend = -10.f; bend < 60.f; bend += step)
    {
        for (auto joint: {BodyJoint::LeftUpperArm,
                          BodyJoint::LeftLowerArm,
                          BodyJoint::RightThigh,
                          BodyJoint::RightCalf})
        {
            auto turned = degreesBetween(
                writtenTurnOf(tPose(), restAt(bend), tPose(), joint),
                writtenTurnOf(tPose(), restAt(bend + step), tPose(), joint));
            check(turned < 2.f,
                  std::to_string(bend) + ": " + std::to_string(turned));
        }
    }
};

auto tRestPoseCentimetres = test("RestPose/centimetres") = []
{
    constexpr auto scale = 100.f;

    checkFits(tPose(), bentAPose(), {.scale = scale});

    auto source = standIn(tPose());
    auto metres = standIn(bentAPose());
    auto centimetres = standIn(bentAPose(), {.scale = scale});
    auto small = BodyFit {source, metres}.knucklesOf(BodyLimb::LeftHand);
    auto large = BodyFit {source, centimetres}.knucklesOf(BodyLimb::LeftHand);
    check(length(small.offset) > 0.06f && length(small.offset) < 0.1f);
    check(near(large.offset / scale, small.offset, 1e-4f),
          std::to_string(length(large.offset)));
};

auto tRestPoseFingerless = test("RestPose/handsWithoutFingersFollowTheForearm") = []
{
    auto straight = Stance {.name = "straight A", .armsDown = 45.f};
    checkFits(tPose(), straight, {.hasFingers = false});
    checkFits(tPose(), {.armsDown = 45.f, .elbow = 40.f}, {.hasFingers = false});
};
