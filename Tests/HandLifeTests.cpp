#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>

using namespace nano;
using namespace EACPModels;
using TestHelpers::hasSameTurns;

namespace
{
constexpr auto handFrame = 1.f / 60.f;
constexpr auto fullTurn = 6.2831853f;

const Array<std::string, 4> longFingers {"index", "middle", "ring", "pinky"};

// Arms out to the sides and palms down, the left one towards +x, all of it turned
// by `held`. Rolled bones each have local axes of their own.
struct HandRig
{
    explicit HandRig(bool rolledToUse = false, const Quat& heldToUse = {})
        : rolled(rolledToUse)
        , held(heldToUse)
    {
        add("root", -1, {0.f, 1.f, 0.f});

        for (auto side: {1.f, -1.f})
            addArm(side);
    }

    int add(const std::string& name, int parent, const Vec3& unturned)
    {
        auto index = model.nodes.size();
        auto place = held * unturned;
        auto roll = static_cast<float>(index);
        auto rotation =
            rolled ? normalize(Quat::fromAxisAngle(
                         normalize(Vec3 {std::sin(roll), 0.4f, std::cos(roll)}),
                         1.7f * roll))
                   : Quat {};

        auto node = Node {};
        node.name = name;
        node.parent = parent;
        node.local.rotation = rotation;
        node.local.translation = place;

        if (parent >= 0)
        {
            auto intoParent = rotations[parent].inverse();
            node.local.rotation = normalize(intoParent * rotation);
            node.local.translation = intoParent * (place - places[parent]);
            model.nodes[parent].children.add(index);
        }

        model.nodes.add(node);
        rotations.add(rotation);
        places.add(place);
        return index;
    }

    void addArm(float side)
    {
        auto suffix = std::string {side > 0.f ? "_l" : "_r"};
        auto at = [&](float x, float y, float z) { return Vec3 {side * x, y, z}; };

        auto upper = add("upperarm" + suffix, 0, at(0.15f, 1.4f, 0.f));
        auto lower = add("lowerarm" + suffix, upper, at(0.42f, 1.4f, 0.f));
        auto hand = add("hand" + suffix, lower, at(0.68f, 1.4f, 0.f));

        addFinger("thumb",
                  suffix,
                  hand,
                  at(0.7f, 1.39f, 0.03f),
                  normalize(at(0.6f, -0.3f, 0.7f)),
                  0.04f);

        for (int i = 0; i < longFingers.size(); ++i)
        {
            auto offset = static_cast<float>(i) - 1.5f;
            addFinger(longFingers[i],
                      suffix,
                      hand,
                      at(0.77f, 1.4f, -0.02f * offset),
                      normalize(at(1.f, -0.1f, -0.08f * offset)),
                      0.035f);
        }
    }

    void addFinger(const std::string& name,
                   const std::string& suffix,
                   int hand,
                   const Vec3& start,
                   const Vec3& along,
                   float bone)
    {
        auto parent = hand;
        auto place = start;

        for (int i = 1; i <= 4; ++i)
        {
            parent = add(name + "_0" + std::to_string(i) + suffix, parent, place);
            place = place + along * bone + Vec3 {0.f, -0.002f * i, 0.f};
            bone *= 0.8f;
        }
    }

    int nodeOf(const std::string& name) const
    {
        for (int i = 0; i < model.nodes.size(); ++i)
        {
            if (model.nodes[i].name == name)
                return i;
        }

        return -1;
    }

    Vec3 placeOf(const Pose& pose, const std::string& name) const
    {
        auto shaped = pose;
        return PoseShaper {model, shaped}.positionOf(nodeOf(name));
    }

    Vec3 palmward() const { return held * Vec3 {0.f, -1.f, 0.f}; }

    float depthOf(const Pose& pose, const std::string& name) const
    {
        return dot(placeOf(pose, name), palmward());
    }

    // For fingers that do not reach past the palm's own direction.
    Array<float, 3> bendsOf(const Pose& pose,
                            const std::string& finger,
                            const std::string& suffix) const
    {
        auto boneFrom = [&](int joint)
        {
            auto named = [&](int number)
            {
                return placeOf(pose,
                               finger + "_0" + std::to_string(number) + suffix);
            };
            return normalize(named(joint + 1) - named(joint));
        };

        auto ahead = held * Vec3 {suffix == "_l" ? 1.f : -1.f, 0.f, 0.f};
        auto axis = cross(ahead, palmward());
        auto between = [&](const Vec3& from, const Vec3& to)
        { return std::atan2(dot(cross(from, to), axis), dot(from, to)); };

        auto result = Array<float, 3> {};
        result[0] = std::asin(std::clamp(dot(boneFrom(1), palmward()), -1.f, 1.f));
        result[1] = between(boneFrom(1), boneFrom(2));
        result[2] = between(boneFrom(2), boneFrom(3));
        return result;
    }

    // The arms beating up and down, and forth and back.
    Pose swingingAt(double seconds) const
    {
        auto pose = restPose(model);
        auto shaper = PoseShaper {model, pose};
        auto angle = 0.5f * std::sin(static_cast<float>(seconds) * fullTurn * 0.9f);

        for (const auto* name: {"upperarm_l", "upperarm_r"})
            shaper.turn(
                nodeOf(name),
                Quat::fromAxisAngle(held * normalize(Vec3 {0.f, 0.6f, 1.f}), angle));

        return pose;
    }

    Model model;
    bool rolled = false;
    Quat held;
    Vector<Quat> rotations;
    Vector<Vec3> places;
};

HandLifeSettings stillHands()
{
    auto settings = HandLifeSettings {};
    settings.drift = 0.f;
    settings.swingGive = 0.f;
    return settings;
}

Pose withHands(const HandLife& hands, const Pose& incoming)
{
    auto pose = incoming;
    hands.applyTo(pose);
    return pose;
}

Pose heldIn(const HandRig& rig, const HandShape& shape)
{
    auto hands = HandLife {rig.model, stillHands()};
    hands.setShape(shape);
    hands.settle();
    return withHands(hands, restPose(rig.model));
}

float turnedBy(const Quat& from, const Quat& to)
{
    auto turn = from.inverse() * to;
    auto sine = length(Vec3 {turn.x, turn.y, turn.z});
    return 2.f * std::asin(std::min(sine, 1.f));
}

float mostTurned(const Pose& a, const Pose& b)
{
    auto most = 0.f;
    for (int i = 0; i < a.locals.size(); ++i)
        most = std::max(most, turnedBy(a.locals[i].rotation, b.locals[i].rotation));

    return most;
}

Vector<HandRig> allHandRigs()
{
    auto held = Quat::fromAxisAngle(normalize(Vec3 {0.5f, 1.f, -0.3f}), 2.1f);
    auto rigs = Vector<HandRig> {};
    rigs.add(HandRig {});
    rigs.add(HandRig {true});
    rigs.add(HandRig {true, held});
    return rigs;
}

auto tFistCloses = test("HandLife/fistBringsFingertipsToThePalm") = []
{
    for (auto& rig: allHandRigs())
    {
        auto open = heldIn(rig, openHand());
        auto closed = heldIn(rig, fist());

        for (auto suffix: {std::string {"_l"}, std::string {"_r"}})
        {
            auto middleOfPalm = (rig.placeOf(closed, "hand" + suffix)
                                 + rig.placeOf(closed, "middle_01" + suffix))
                                    * 0.5f
                                + rig.palmward() * 0.01f;

            for (const auto& finger: longFingers)
            {
                auto tip = finger + "_04" + suffix;
                auto knuckle = finger + "_01" + suffix;
                check(rig.depthOf(closed, tip)
                      > rig.depthOf(closed, knuckle) + 0.005f);
                check(length(rig.placeOf(closed, tip) - middleOfPalm)
                      < 0.6f * length(rig.placeOf(open, tip) - middleOfPalm));
            }

            auto thumb = "thumb_04" + suffix;
            auto middle = rig.placeOf(closed, "middle_02" + suffix);
            check(rig.depthOf(closed, thumb) > rig.depthOf(open, thumb));
            check(length(rig.placeOf(closed, thumb) - middle)
                  < length(rig.placeOf(open, thumb) - middle));
        }
    }
};

struct HeldHandle
{
    // From the knuckle towards the fingers.
    float along = 0.f;
    // Between the handle and the fingertip, which has reached round it if it is
    // deeper than the middle of the handle.
    float gap = 0.f;
    bool isReachedRound = false;
};

// A handle 4 cm thick across the palm, pushed against the finger, in the plane that
// finger bends in. Flesh is taken to be 8 mm thick over the bones.
HeldHandle
    handleHeldBy(const HandRig& rig, const Pose& pose, const std::string& finger)
{
    constexpr auto flesh = 0.008f;
    constexpr auto away = 0.02f + flesh;
    constexpr auto furthest = 0.06f;
    constexpr auto step = 0.0005f;

    auto points = Vector<Vec3> {rig.placeOf(pose, "hand_l")};

    for (auto joint: {"_01_l", "_02_l", "_03_l", "_04_l"})
        points.add(rig.placeOf(pose, finger + joint));

    for (auto& point: points)
        point.z = 0.f;

    auto knuckle = points[1];
    auto tip = points.back();

    for (auto along = furthest; along > -furthest; along -= step)
    {
        auto centre = knuckle + Vec3 {along, -away, 0.f};
        auto nearest = furthest;

        for (int i = 2; i < points.size(); ++i)
        {
            auto bone = points[i] - points[i - 1];
            auto share = dot(centre - points[i - 1], bone) / dot(bone, bone);
            auto touched = points[i - 1] + bone * std::clamp(share, 0.f, 1.f);
            nearest = std::min(nearest, length(centre - touched));
        }

        // Beyond the fingertip is clear of the finger too, but not in the hand.
        if (nearest >= away && centre.x < tip.x + away)
            return {.along = along,
                    .gap = length(centre - tip) - away,
                    .isReachedRound = tip.y < centre.y};
    }

    return {.along = -furthest};
}

auto tLooseGrip = test("HandLife/looseGripGoesRoundAHandle") = []
{
    auto rig = HandRig {};
    auto grip = heldIn(rig, looseGrip());
    auto closed = heldIn(rig, fist());

    for (auto& finger: {"middle", "ring"})
    {
        auto held = handleHeldBy(rig, grip, finger);
        check(held.along > -0.015f, "in the hand: " + std::to_string(held.along));
        check(held.isReachedRound && held.gap < 0.022f,
              std::string {finger} + ": " + std::to_string(held.gap));
        check(handleHeldBy(rig, closed, finger).along < -0.02f,
              "a fist has no room for it");
    }

    auto bendOf = [](const FingerShape& shape)
    { return shape.knuckle + shape.middle + shape.tip; };
    auto grips = bendOf(looseGrip().middle);
    check(grips > 1.3f * bendOf(relaxedHand().middle), "firmer than at rest");
    check(grips < 0.6f * bendOf(fist().middle), "and far from a fist");
};

auto tRolledSame = test("HandLife/boneAxesDoNotMatter") = []
{
    auto straight = HandRig {};
    auto rolled = HandRig {true};

    for (auto& shape: {relaxedHand(), openHand(), fist(), looseGrip()})
    {
        auto one = heldIn(straight, shape);
        auto other = heldIn(rolled, shape);

        for (auto& node: straight.model.nodes)
            check(length(straight.placeOf(one, node.name)
                         - rolled.placeOf(other, node.name))
                  < 1e-4f);
    }
};

auto tShapeAngles = test("HandLife/anglesCountFromAStraightFinger") = []
{
    auto settings = stillHands();
    settings.handDifference = 0.f;
    settings.fingerDifference = 0.f;

    auto rig = HandRig {true};
    auto hands = HandLife {rig.model, settings};
    auto shape = HandShape {};
    shape.index = {.knuckle = 0.4f, .middle = 0.6f, .tip = 0.3f};
    hands.setShape(shape);
    hands.settle();

    auto pose = withHands(hands, restPose(rig.model));

    for (auto suffix: {std::string {"_l"}, std::string {"_r"}})
    {
        auto bends = rig.bendsOf(pose, "index", suffix);
        check(std::abs(bends[0] - 0.4f) < 0.01f);
        check(std::abs(bends[1] - 0.6f) < 0.01f);
        check(std::abs(bends[2] - 0.3f) < 0.01f);
    }
};

auto tRelaxedGrows = test("HandLife/relaxedBendGrowsToTheLittleFinger") = []
{
    for (auto& rig: allHandRigs())
    {
        for (std::uint64_t seed = 0; seed < 8; ++seed)
        {
            auto hands = HandLife {rig.model, stillHands(), seed};
            auto pose = withHands(hands, restPose(rig.model));

            for (auto suffix: {std::string {"_l"}, std::string {"_r"}})
            {
                auto before = 0.f;

                for (const auto& finger: longFingers)
                {
                    auto bends = rig.bendsOf(pose, finger, suffix);
                    auto total = bends[0] + bends[1] + bends[2];
                    check(bends[0] > 0.1f && bends[1] > bends[0] && bends[2] > 0.1f);
                    check(total > before + 0.02f);
                    before = total;
                }
            }
        }
    }
};

auto tHandsDiffer = test("HandLife/theTwoHandsDifferSlightly") = []
{
    auto rig = HandRig {};
    auto pose =
        withHands(HandLife {rig.model, stillHands(), 4}, restPose(rig.model));
    auto left = rig.bendsOf(pose, "middle", "_l");
    auto right = rig.bendsOf(pose, "middle", "_r");
    auto apart = std::abs(left[1] - right[1]);
    check(apart > 0.01f);
    check(apart < 0.12f);
};

auto tContinuous = test("HandLife/shapesChangeWithoutAJump") = []
{
    constexpr auto frame = 1.f / 240.f;
    constexpr auto furthestInAFrame = 0.03f;

    auto rig = HandRig {true};
    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model};
    auto before = withHands(hands, incoming);

    for (int i = 0; i < 480; ++i)
    {
        if (i == 20)
            hands.setShape(fist());
        if (i == 44)
            hands.setShape(HandSide::Left, openHand());
        if (i == 50)
            hands.setShape(pointingHand());

        auto unmoved = withHands(hands, incoming);
        check(hasSameTurns(unmoved, before));

        hands.advance(frame, incoming);
        auto now = withHands(hands, incoming);
        check(mostTurned(before, now) < furthestInAFrame);
        before = now;
    }

    auto wanted = HandLife {rig.model};
    wanted.setShape(pointingHand());
    wanted.settle();
    check(mostTurned(before, withHands(wanted, incoming)) < 0.1f);
};

auto tFingerLag = test("HandLife/fingersSetOffOneAfterAnother") = []
{
    auto rig = HandRig {};
    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model, stillHands()};
    auto before = withHands(hands, incoming);
    hands.setShape(fist());
    hands.advance(0.08f, incoming);
    auto now = withHands(hands, incoming);

    auto turned = [&](const std::string& finger)
    {
        auto node = rig.nodeOf(finger + "_02_l");
        return turnedBy(before.locals[node].rotation, now.locals[node].rotation);
    };

    check(turned("index") > turned("middle"));
    check(turned("middle") > turned("ring"));
    check(turned("ring") > turned("pinky"));
};

auto tEveryFrameShape = test("HandLife/aShapeThatKeepsChangingIsFollowed") = []
{
    auto rig = HandRig {};
    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model, stillHands()};
    auto shape = openHand();

    for (int i = 0; i < 120; ++i)
    {
        shape.little.middle = 1.5f * static_cast<float>(i) / 120.f;
        hands.setShape(shape);
        hands.advance(handFrame, incoming);
    }

    auto pose = withHands(hands, incoming);
    check(rig.bendsOf(pose, "pinky", "_l")[1] > 0.8f);
};

auto tEachHand = test("HandLife/eachHandHasItsOwnShapeAndAmount") = []
{
    auto rig = HandRig {};
    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model, stillHands()};
    auto relaxed = withHands(hands, incoming);

    hands.setShape(HandSide::Right, fist());
    hands.settle();
    auto pose = withHands(hands, incoming);
    auto left = rig.nodeOf("index_02_l");
    auto right = rig.nodeOf("index_02_r");
    check(pose.locals[left].rotation == relaxed.locals[left].rotation);
    check(turnedBy(pose.locals[right].rotation, relaxed.locals[right].rotation)
          > 0.8f);

    hands.setAmount(HandSide::Right, 0.f);
    pose = withHands(hands, incoming);
    check(pose.locals[left].rotation == relaxed.locals[left].rotation);
    check(pose.locals[right].rotation == incoming.locals[right].rotation);

    hands.setAmount(HandSide::Right, 0.5f);
    auto half = withHands(hands, incoming);
    hands.setAmount(1.f);
    auto whole = withHands(hands, incoming);
    auto halfway =
        turnedBy(incoming.locals[right].rotation, half.locals[right].rotation);
    auto allTheWay =
        turnedBy(incoming.locals[right].rotation, whole.locals[right].rotation);
    check(std::abs(halfway - 0.5f * allTheWay) < 0.01f);
};

auto tAmountZero = test("HandLife/amountZeroReturnsTheInput") = []
{
    auto rig = HandRig {true};
    auto hands = HandLife {rig.model};
    hands.setShape(fist());
    hands.setAmount(0.f);

    for (int i = 0; i < 60; ++i)
    {
        auto incoming = rig.swingingAt(i * handFrame);
        hands.advance(handFrame, incoming);
        check(hasSameTurns(withHands(hands, incoming), incoming));
    }
};

auto tOnlyFingers = test("HandLife/onlyFingerJointsTurn") = []
{
    auto rig = HandRig {true};
    auto incoming = rig.swingingAt(0.2);
    auto pose = withHands(HandLife {rig.model}, incoming);

    for (int i = 0; i < pose.locals.size(); ++i)
    {
        auto& name = rig.model.nodes[i].name;
        auto isShaped = name.find("_01_") != std::string::npos
                        || name.find("_02_") != std::string::npos
                        || name.find("_03_") != std::string::npos;
        check(pose.locals[i].translation == incoming.locals[i].translation);
        check(isShaped || pose.locals[i].rotation == incoming.locals[i].rotation);
    }
};

auto tSameSeed = test("HandLife/sameSeedSameMotion") = []
{
    auto rig = HandRig {};
    auto one = HandLife {rig.model, {}, 7};
    auto same = HandLife {rig.model, {}, 7};
    auto other = HandLife {rig.model, {}, 8};
    auto incoming = restPose(rig.model);

    for (int i = 0; i < 200; ++i)
    {
        incoming = rig.swingingAt(i * handFrame);
        for (auto* hands: {&one, &same, &other})
            hands->advance(handFrame, incoming);

        check(hasSameTurns(withHands(one, incoming), withHands(same, incoming)));
    }

    check(mostTurned(withHands(one, incoming), withHands(other, incoming)) > 0.005f);
};

auto tDrift = test("HandLife/fingersDriftSlightlyAndOnTheirOwn") = []
{
    auto rig = HandRig {};
    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model, {}, 3};
    auto start = withHands(hands, incoming);
    auto furthest = 0.f;
    auto furthestApart = 0.f;

    for (int i = 0; i < 1200; ++i)
    {
        hands.advance(handFrame, incoming);
        auto now = withHands(hands, incoming);
        furthest = std::max(furthest, mostTurned(start, now));

        auto index = rig.bendsOf(now, "index", "_l")[0]
                     - rig.bendsOf(start, "index", "_l")[0];
        auto ring =
            rig.bendsOf(now, "ring", "_l")[0] - rig.bendsOf(start, "ring", "_l")[0];
        furthestApart = std::max(furthestApart, std::abs(index - ring));
    }

    check(furthest > 0.01f);
    check(furthest < 0.1f);
    check(furthestApart > 0.01f);
};

auto tSwing = test("HandLife/fingersOpenAsTheHandMovesToItsPalm") = []
{
    auto settings = HandLifeSettings {};
    settings.drift = 0.f;

    for (auto& rig: allHandRigs())
    {
        auto bendAfter = [&](float turn, const std::string& suffix)
        {
            auto hands = HandLife {rig.model, settings};
            auto pose = restPose(rig.model);
            hands.advance(handFrame, pose);

            for (int i = 0; i < 20; ++i)
            {
                auto shaper = PoseShaper {rig.model, pose};
                auto axis = rig.held * Vec3 {0.f, 0.f, suffix == "_l" ? -1.f : 1.f};
                shaper.turn(rig.nodeOf("upperarm" + suffix),
                            Quat::fromAxisAngle(axis, turn * handFrame));
                hands.advance(handFrame, pose);
            }

            auto index = rig.nodeOf("index_01" + suffix);
            auto shaped = withHands(hands, pose);
            auto incoming = restPose(rig.model);
            incoming.locals[index] = shaped.locals[index];
            return rig.bendsOf(incoming, "index", suffix)[0];
        };

        for (auto suffix: {std::string {"_l"}, std::string {"_r"}})
        {
            auto still = bendAfter(0.f, suffix);
            check(bendAfter(2.5f, suffix) < still - 0.02f);
            check(bendAfter(-2.5f, suffix) > still + 0.02f);
            check(bendAfter(-25.f, suffix) < still + settings.swingLimit + 0.01f);
        }
    }
};

auto tFrameRates = test("HandLife/frameRatesAgree") = []
{
    constexpr auto tolerance = 0.5f * fullTurn / 360.f;

    auto rig = HandRig {true};
    auto slow = HandLife {rig.model, {}, 5};
    auto fast = HandLife {rig.model, {}, 5};
    auto furthest = 0.f;

    for (int i = 0; i < 240; ++i)
    {
        if (i == 30 || i == 150)
        {
            slow.setShape(fist());
            fast.setShape(fist());
        }

        if (i == 34)
        {
            slow.setShape(openHand());
            fast.setShape(openHand());
        }

        for (int j = 1; j <= 4; ++j)
            fast.advance(1.f / 120.f, rig.swingingAt((4 * i + j) / 120.0));

        auto incoming = rig.swingingAt((i + 1) / 30.0);
        slow.advance(1.f / 30.f, incoming);
        furthest = std::max(
            furthest,
            mostTurned(withHands(slow, incoming), withHands(fast, incoming)));
    }

    check(furthest < tolerance);
};

auto tBackwardLimit = test("HandLife/noFingerBendsBackPastItsLimit") = []
{
    auto settings = HandLifeSettings {};
    settings.drift = 0.3f;

    for (auto& rig: allHandRigs())
    {
        auto hands = HandLife {rig.model, settings, 2};
        auto backwards = FingerShape {-1.f, -1.f, -1.f};
        auto shape = HandShape {};
        shape.index = backwards;
        shape.middle = backwards;
        shape.ring = openHand().ring;
        shape.little = openHand().little;
        hands.setShape(shape);

        for (int i = 0; i < 240; ++i)
        {
            auto swinging = rig.swingingAt(i * handFrame);
            hands.advance(handFrame, swinging);
            auto pose = withHands(hands, restPose(rig.model));

            for (auto suffix: {std::string {"_l"}, std::string {"_r"}})
            {
                for (const auto& finger: longFingers)
                {
                    for (auto bend: rig.bendsOf(pose, finger, suffix))
                        check(bend > -settings.furthestBack - 0.01f);
                }
            }
        }
    }
};

auto tMissing = test("HandLife/missingJointsAreLeftAlone") = []
{
    auto rig = HandRig {true};

    for (const auto* name: {"middle_02_l", "pinky_01_l", "thumb_03_l", "hand_r"})
        rig.model.nodes[rig.nodeOf(name)].name = "other";

    auto incoming = restPose(rig.model);
    auto hands = HandLife {rig.model};
    hands.setShape(fist());
    hands.settle();
    hands.advance(handFrame, incoming);
    auto pose = withHands(hands, incoming);

    auto isTurned = [&](const std::string& name)
    {
        auto node = rig.nodeOf(name);
        return turnedBy(pose.locals[node].rotation, incoming.locals[node].rotation)
               > 0.05f;
    };

    for (const auto* name: {"index_01_l", "index_03_l", "middle_01_l", "ring_02_l"})
        check(isTurned(name));

    for (const auto* name: {"middle_03_l", "pinky_02_l", "index_01_r", "thumb_01_r"})
        check(!isTurned(name));
};

auto tNoHands = test("HandLife/aModelWithoutHandsIsLeftAlone") = []
{
    auto empty = Model {};
    auto pose = restPose(empty);
    auto hands = HandLife {empty};
    hands.advance(handFrame, pose);
    hands.applyTo(pose);
    check(pose.locals.empty());

    auto rig = HandRig {};
    auto whole = HandLife {rig.model};
    whole.advance(handFrame, pose);
    whole.applyTo(pose);
    check(pose.locals.empty());

    for (auto& node: rig.model.nodes)
        node.name = "other";

    auto incoming = restPose(rig.model);
    auto unnamed = HandLife {rig.model};
    unnamed.advance(handFrame, incoming);
    check(hasSameTurns(withHands(unnamed, incoming), incoming));
};
} // namespace
