#include "HandLife.h"

#include "BoneTurns.h"
#include "HumanoidBones.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace EACPModels
{
namespace
{
constexpr auto handThumb = 0;
constexpr auto handSideTurn = 3;
constexpr auto shortestFingerBone = 1e-4f;

// Each finger's share of a bend, joint by joint.
constexpr float bendShares[] = {1.f, 0.8f, 0.5f};

std::string fingerJointName(int finger, int joint, HandSide side)
{
    constexpr std::string_view names[] = {
        "thumb", "index", "middle", "ring", "pinky"};
    return std::string {names[finger]} + "_0" + std::to_string(joint + 1)
           + (side == HandSide::Left ? "_l" : "_r");
}

int fingerNodeNamed(const Model& model, int firstNode, std::string_view name)
{
    for (int i = std::max(firstNode, 0); i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name == name)
            return i;
    }

    return -1;
}

// A joint at the fingertip, which some rigs add below the last one of the finger
// and name after it.
int fingertipBelow(const Model& model, int lastJoint, int finger)
{
    auto stem = fingerJointName(finger, 0, HandSide::Left);
    stem.resize(stem.size() - std::string_view {"01_l"}.size());

    for (auto child: model.nodes[lastJoint].children)
    {
        if (model.nodes[child].name.starts_with(stem))
            return child;
    }

    return -1;
}

float angleRoundAxis(const Vec3& axis, const Vec3& from, const Vec3& to)
{
    return std::atan2(dot(cross(from, to), axis), dot(from, to));
}

Quat sidewaysAndBent(const Vec3& sideAxis, float side, const Vec3& axis, float bend)
{
    return Quat::fromAxisAngle(sideAxis, side) * Quat::fromAxisAngle(axis, bend);
}

// A hand as it lies in rest, all directions square to each other.
struct RestingPalm
{
    Vec3 ahead {};
    Vec3 thumbSide {};
    Vec3 palm {};
};

// Seen along the fingers of a left hand with its palm down, the thumb is on the
// right. That tells the palm from the back, however the hand is held.
std::optional<RestingPalm> restingPalm(const Vec3& wrist,
                                       const Vec3& nearThumb,
                                       const Vec3& farFromThumb,
                                       HandSide side)
{
    auto across = cross(nearThumb - wrist, farFromThumb - wrist);
    auto ahead = (nearThumb + farFromThumb) * 0.5f - wrist;
    constexpr auto smallest = shortestFingerBone * shortestFingerBone;

    if (length(across) < smallest || length(ahead) < shortestFingerBone)
        return {};

    auto result = RestingPalm {};
    result.palm = normalize(across) * (side == HandSide::Left ? -1.f : 1.f);
    result.ahead = normalize(ahead);
    result.thumbSide = acrossOr(nearThumb - farFromThumb, result.ahead);
    return result;
}
} // namespace

void HandLife::Motion::setOff(const Angles& angles, double at)
{
    next = angles;

    // A shape that changes every frame must not hold the finger back for ever.
    if (!start)
        start = at;
}

void HandLife::Motion::advance(double from, float seconds, float smoothTime)
{
    auto step = [&](float duration)
    {
        for (int i = 0; i < springs.size(); ++i)
            springs[i].step(target[i], smoothTime, duration);
    };

    if (!start || *start >= from + seconds)
    {
        step(seconds);
        return;
    }

    auto before = static_cast<float>(std::max(*start - from, 0.0));
    step(before);
    target = next;
    start.reset();
    step(seconds - before);
}

void HandLife::Motion::settle()
{
    if (start)
        target = next;

    start.reset();

    for (int i = 0; i < springs.size(); ++i)
        springs[i].settle(target[i]);
}

HandLife::HandAngles HandLife::anglesOf(const HandShape& shape)
{
    auto result = HandAngles {};
    auto& thumb = result[handThumb];
    thumb[0] = shape.thumb.opposed;
    thumb[1] = shape.thumb.middle;
    thumb[2] = shape.thumb.tip;
    thumb[handSideTurn] = shape.thumb.out;

    auto put = [&](int finger, const FingerShape& from)
    {
        auto& angles = result[finger];
        angles[0] = from.knuckle;
        angles[1] = from.middle;
        angles[2] = from.tip;
        angles[handSideTurn] = from.spread;
    };

    put(1, shape.index);
    put(2, shape.middle);
    put(3, shape.ring);
    put(4, shape.little);
    return result;
}

HandLife::HandLife(const Model& modelToMove,
                   const HandLifeSettings& settingsToUse,
                   std::uint64_t seed,
                   int firstNode)
    : model(&modelToMove)
    , settings(settingsToUse)
{
    auto pose = restPose(modelToMove);
    auto rest = PoseShaper {modelToMove, pose};
    auto bones = findHumanoidBones(modelToMove, firstNode);

    for (auto side: {HandSide::Left, HandSide::Right})
    {
        auto& hand = handOn(side);
        hand = makeHand(rest, bones, side, firstNode);
        addDifferences(hand, side, seed);
    }

    setShape(relaxedHand());
    settle();
}

HandLife::Hand HandLife::makeHand(const PoseShaper& rest,
                                  const HumanoidBones& bones,
                                  HandSide side,
                                  int firstNode) const
{
    auto isLeft = side == HandSide::Left;

    auto hand = Hand {};
    auto wristNode =
        bones.nodeOf(isLeft ? BodyJoint::LeftHand : BodyJoint::RightHand);

    if (wristNode < 0)
        return hand;

    auto nodes = Array<Array<int, jointCount>, fingerCount> {};
    auto present = Vector<int> {};

    for (int i = 0; i < fingerCount; ++i)
    {
        auto isWhole = true;

        for (int j = 0; j < jointCount; ++j)
        {
            auto name = fingerJointName(i, j, side);
            nodes[i][j] = isWhole ? fingerNodeNamed(*model, firstNode, name) : -1;
            isWhole = nodes[i][j] >= 0;
        }

        if (nodes[i][0] >= 0)
            present.add(i);
    }

    // The thumb lies outside the palm's plane, so it only helps out.
    if (present.size() > 2 && present[0] == handThumb)
        present.removeAt(0);

    if (present.size() < 2)
        return hand;

    auto wrist = rest.positionOf(wristNode);
    auto palm = restingPalm(wrist,
                            rest.positionOf(nodes[present[0]][0]),
                            rest.positionOf(nodes[present.back()][0]),
                            side);

    if (!palm)
        return hand;

    hand.node = wristNode;
    hand.shoulder =
        bones.nodeOf(isLeft ? BodyJoint::LeftUpperArm : BodyJoint::RightUpperArm);

    auto intoHand = rest.rotationOf(wristNode).inverse();
    hand.palm = intoHand * palm->palm;
    hand.thumbSide = intoHand * palm->thumbSide;

    auto bendAxis = cross(palm->ahead, palm->palm);
    auto sideAxis = cross(palm->ahead, palm->thumbSide);

    for (int i = 0; i < fingerCount; ++i)
    {
        if (nodes[i][0] < 0)
            continue;

        auto& finger = hand.fingers[i];

        auto directionFrom = [&](int joint, const Vec3& otherwise)
        {
            auto isLast = joint + 1 == jointCount;
            auto next = isLast ? fingertipBelow(*model, nodes[i][joint], i)
                               : nodes[i][joint + 1];

            if (next < 0)
                return otherwise;

            auto bone = rest.positionOf(next) - rest.positionOf(nodes[i][joint]);
            return length(bone) > shortestFingerBone ? normalize(bone) : otherwise;
        };

        auto straightOn = acrossOr(palm->ahead, palm->palm);
        auto along = directionFrom(0, straightOn);
        auto side0 =
            std::atan2(dot(along, palm->thumbSide), dot(along, palm->ahead));
        auto bend0 = std::asin(std::clamp(dot(along, palm->palm), -1.f, 1.f));

        auto intoFirst = rest.rotationOf(nodes[i][0]).inverse();
        finger.sideAxis = intoFirst * sideAxis;
        finger.restSide = side0;
        finger.joints[0] = {.node = nodes[i][0],
                            .rest = model->nodes[nodes[i][0]].local.rotation,
                            .bendAxis = intoFirst * bendAxis,
                            .restBend = bend0};

        // The thumb closes across the hand, the other fingers onto the palm.
        auto axis =
            i == handThumb
                ? cross(along, acrossOr(palm->ahead * 0.4f - palm->thumbSide, along))
                : Quat::fromAxisAngle(sideAxis, side0) * bendAxis;

        for (int j = 1; j < jointCount && nodes[i][j] >= 0; ++j)
        {
            auto next = directionFrom(j, along);
            finger.joints[j] = {.node = nodes[i][j],
                                .rest = model->nodes[nodes[i][j]].local.rotation,
                                .bendAxis =
                                    rest.rotationOf(nodes[i][j]).inverse() * axis,
                                .restBend = angleRoundAxis(axis, along, next)};
            along = next;
        }
    }

    return hand;
}

void HandLife::addDifferences(Hand& hand, HandSide side, std::uint64_t seed) const
{
    auto isLeft = side == HandSide::Left;
    auto favoursLeft = SmoothNoise {seed, 1}.valueAt(0) > 0.f;
    auto ofHand =
        0.5f * settings.handDifference * (isLeft == favoursLeft ? 1.f : -1.f);
    auto ofFingers = SmoothNoise {seed, isLeft ? 2u : 3u};

    for (int i = 0; i < fingerCount; ++i)
    {
        auto& finger = hand.fingers[i];
        auto channel =
            static_cast<std::uint64_t>(10 + (isLeft ? 0 : fingerCount) + i);

        finger.difference =
            ofHand + settings.fingerDifference * ofFingers.valueAt(i);
        finger.bendDrift = SmoothNoise {seed, channel};
        finger.sideDrift = SmoothNoise {seed, channel + 2 * fingerCount};
    }
}

void HandLife::setShape(HandSide side, const HandShape& shape)
{
    auto& hand = handOn(side);

    if (hand.shape == shape)
        return;

    hand.shape = shape;
    auto angles = anglesOf(shape);

    for (int i = 0; i < fingerCount; ++i)
    {
        auto place = i == handThumb ? 2 : i - 1;
        auto lag = static_cast<double>(std::max(settings.fingerLag, 0.f)) * place;
        hand.motions[i].setOff(angles[i], time + lag);
    }
}

void HandLife::setShape(const HandShape& shape)
{
    setShape(HandSide::Left, shape);
    setShape(HandSide::Right, shape);
}

void HandLife::settle()
{
    for (auto& hand: hands)
    {
        for (auto& motion: hand.motions)
            motion.settle();

        hand.looseness.settle(hand.shape.looseness);
    }
}

void HandLife::setAmount(HandSide side, float amountToUse)
{
    handOn(side).amount = std::clamp(amountToUse, 0.f, 1.f);
}

void HandLife::setAmount(float amountToUse)
{
    setAmount(HandSide::Left, amountToUse);
    setAmount(HandSide::Right, amountToUse);
}

void HandLife::advance(float deltaSeconds, const Pose& pose)
{
    if (deltaSeconds <= 0.f)
        return;

    auto incoming = pose;
    auto shaper = PoseShaper {*model, incoming};
    auto canFeel = pose.locals.size() >= model->nodes.size();

    for (auto& hand: hands)
    {
        for (auto& motion: hand.motions)
            motion.advance(time, deltaSeconds, settings.shapeSeconds);

        hand.looseness.step(
            hand.shape.looseness, settings.shapeSeconds, deltaSeconds);

        if (canFeel && hand.node >= 0)
            feelSwing(hand, deltaSeconds, shaper);
    }

    time += deltaSeconds;
}

// The fingers stay behind when the hand moves, so they open as it goes towards its
// palm, and close a little as it goes towards its thumb.
void HandLife::feelSwing(Hand& hand,
                         float deltaSeconds,
                         const PoseShaper& shaper) const
{
    constexpr auto fastestSwing = 15.f;
    constexpr auto thumbwardShare = 0.5f;

    auto place = shaper.positionOf(hand.node);

    if (hand.shoulder >= 0)
        place = place - shaper.positionOf(hand.shoulder);

    auto speed = hand.place ? (place - *hand.place) * (1.f / deltaSeconds) : Vec3 {};
    hand.place = place;

    // Nothing but a cut in the motion is this fast.
    if (length(speed) > fastestSwing)
        speed = {};

    hand.velocity[0].step(speed.x, settings.swingSeconds, deltaSeconds);
    hand.velocity[1].step(speed.y, settings.swingSeconds, deltaSeconds);
    hand.velocity[2].step(speed.z, settings.swingSeconds, deltaSeconds);

    auto felt = shaper.rotationOf(hand.node).inverse()
                * Vec3 {hand.velocity[0].value,
                        hand.velocity[1].value,
                        hand.velocity[2].value};
    auto closing = thumbwardShare * dot(felt, hand.thumbSide) - dot(felt, hand.palm);
    auto limit = std::max(settings.swingLimit, 1e-6f);
    hand.give = limit * std::tanh(closing * settings.swingGive / limit);
}

HandLife::Angles HandLife::livingAngles(const Hand& hand, int finger) const
{
    constexpr auto sideDriftShare = 0.3f;
    constexpr auto thumbShare = 0.5f;

    auto isThumb = finger == handThumb;
    auto at = time / std::max(settings.driftInterval, 0.1f);
    auto loose = std::clamp(hand.looseness.value, 0.f, 1.f);
    auto bendDrift = settings.drift * hand.fingers[finger].bendDrift.at(at);
    auto sideDrift = settings.drift * sideDriftShare
                     * hand.fingers[finger].sideDrift.at(at * 0.8);
    auto moved = loose * (isThumb ? thumbShare : 1.f) * (bendDrift + hand.give);

    auto result = Angles {};
    result[handSideTurn] =
        hand.motions[finger].springs[handSideTurn].value + loose * sideDrift;

    auto bendScale = 1.f + loose * hand.fingers[finger].difference;

    for (int i = 0; i < jointCount; ++i)
    {
        auto bend = hand.motions[finger].springs[i].value * bendScale
                    + moved * bendShares[i];
        auto isHinge = !isThumb || i > 0;
        result[i] =
            isHinge ? std::max(bend, -std::max(settings.furthestBack, 0.f)) : bend;
    }

    return result;
}

void HandLife::applyTo(Pose& pose) const
{
    if (pose.locals.size() < model->nodes.size())
        return;

    for (auto& hand: hands)
    {
        if (hand.node < 0 || hand.amount <= 0.f)
            continue;

        for (int i = 0; i < fingerCount; ++i)
            shapeFinger(pose, hand.fingers[i], livingAngles(hand, i), hand.amount);
    }
}

void HandLife::shapeFinger(Pose& pose,
                           const Finger& finger,
                           const Angles& angles,
                           float amount) const
{
    for (int i = 0; i < jointCount && finger.has(i); ++i)
    {
        auto& joint = finger.joints[i];
        auto turn = Quat::fromAxisAngle(joint.bendAxis, angles[i] - joint.restBend);

        if (i == 0)
            turn =
                sidewaysAndBent(
                    finger.sideAxis, angles[handSideTurn], joint.bendAxis, angles[0])
                * sidewaysAndBent(finger.sideAxis,
                                  finger.restSide,
                                  joint.bendAxis,
                                  joint.restBend)
                      .inverse();

        auto shaped = normalize(joint.rest * turn);
        auto& rotation = pose.locals[joint.node].rotation;
        rotation = amount < 1.f ? slerp(rotation, shaped, amount) : shaped;
    }
}
} // namespace EACPModels
