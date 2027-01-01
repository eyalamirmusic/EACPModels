#include "RestAlignment.h"

#include "BoneTurns.h"
#include "TakeAnalysis.h"

#include <cmath>

namespace EACPModels
{
namespace
{
// How far a limb has to rest bent, in radians, for its hinge to count at all and
// to count in full.
constexpr auto leastTellingBend = 0.18f;
constexpr auto tellingBend = 0.52f;

// How closely that hinge has to agree with the assumed one: a limb that rests bent
// to the side or backwards does not show what it bends about.
constexpr auto fullAgreement = 0.5f;

using BodyFrames = Array<std::optional<BoneFrame>, bodyJointCount>;

std::optional<BoneFrame>& frameOf(BodyFrames& frames, BodyJoint joint)
{
    return frames[static_cast<int>(joint)];
}

float easedBetween(float from, float to, float value)
{
    return easedThrough((value - from) / (to - from));
}

BoneFrame swungTo(const BoneFrame& frame, const Vec3& along)
{
    return {.along = along,
            .across = acrossOr(turnOnto(frame.along, along) * frame.across, along)};
}

// The upper bone of a limb in a T-pose with the palms down, or of a straight leg.
BoneFrame plainFrameOf(BodyLimb limb)
{
    auto isLeft = limb == BodyLimb::LeftHand || limb == BodyLimb::LeftFoot;

    if (isHand(limb))
        return {.along = {isLeft ? 1.f : -1.f, 0.f, 0.f},
                .across = {0.f, isLeft ? -1.f : 1.f, 0.f}};

    return {.along = {0.f, -1.f, 0.f}, .across = {1.f, 0.f, 0.f}};
}

// Across is what the joint bends about.
BoneFrame upperFrameOf(BodyLimb limb, const Vec3& upper, const Vec3& lower)
{
    auto frame = swungTo(plainFrameOf(limb), upper);
    auto hinge = cross(upper, lower);
    auto bend = std::atan2(length(hinge), dot(upper, lower));
    auto shown = easedBetween(leastTellingBend, tellingBend, bend);

    if (shown <= 0.f)
        return frame;

    hinge = normalize(hinge);
    shown *= easedBetween(0.f, fullAgreement, dot(hinge, frame.across));
    frame.across = acrossOr(lerp(frame.across, hinge, shown), upper);
    return frame;
}

// The sole is level while it stands on the ground. A foot that points straight down
// has the body's left for it.
BoneFrame footFrameOf(const Vec3& along)
{
    constexpr auto steep = 0.2f;
    constexpr auto sloping = 0.5f;

    auto level = cross(Vec3 {0.f, 1.f, 0.f}, along);
    auto shown = easedBetween(steep, sloping, length(level));
    auto left = acrossOr({1.f, 0.f, 0.f}, along);

    if (shown <= 0.f)
        return {.along = along, .across = left};

    return {.along = along,
            .across = acrossOr(lerp(left, normalize(level), shown), along)};
}

// Measures both bodies between the same joints: those that both have.
class RestFrames
{
public:
    RestFrames(const BodyRig& rigToMeasure, const BodyRig& otherRig)
        : rig(rigToMeasure)
        , other(otherRig)
    {
    }

    BodyFrames measured(const HandRests& hands, const HandRests& otherHands) const
    {
        auto frames = BodyFrames {};

        if (auto neck = boneFrom(BodyJoint::Neck))
            frameOf(frames, BodyJoint::Neck) = BoneFrame {
                .along = *neck, .across = acrossOr({1.f, 0.f, 0.f}, *neck)};

        for (auto limb: bodyLimbs())
        {
            auto end = endJointOf(limb);
            auto lowerJoint = *parentOf(end);
            auto upperJoint = *parentOf(lowerJoint);
            auto upper = boneFrom(upperJoint);
            auto lower = boneFrom(lowerJoint);

            if (upper)
                frameOf(frames, upperJoint) =
                    upperFrameOf(limb, *upper, lower.value_or(*upper));

            if (lower)
                frameOf(frames, lowerJoint) =
                    swungTo(frameOf(frames, upperJoint).value_or(plainFrameOf(limb)),
                            *lower);

            if (isHand(limb))
            {
                auto clavicleJoint = *parentOf(upperJoint);
                auto side = static_cast<int>(limb);

                if (auto clavicle = boneFrom(clavicleJoint))
                    frameOf(frames, clavicleJoint) =
                        swungTo(plainFrameOf(limb), *clavicle);

                if (isShared(end))
                    frameOf(frames, end) = handFrameOf(
                        hands[side], otherHands[side], frameOf(frames, lowerJoint));
            }
            else if (auto foot = boneFrom(end))
            {
                frameOf(frames, end) = footFrameOf(*foot);
            }
        }

        return frames;
    }

private:
    bool isShared(BodyJoint joint) const
    {
        return rig.has(joint) && other.has(joint);
    }

    std::optional<Vec3> boneFrom(BodyJoint joint) const
    {
        constexpr auto shortest = 1e-6f;

        if (!isShared(joint))
            return {};

        for (auto end = boneEndOf(joint); end; end = boneEndOf(*end))
        {
            if (!isShared(*end))
                continue;

            auto bone = rig.positionOf(*end) - rig.positionOf(joint);
            auto otherBone = other.positionOf(*end) - other.positionOf(joint);

            if (length(bone) > shortest && length(otherBone) > shortest)
                return normalize(bone);
        }

        return {};
    }

    // What only one of the hands shows would be compared with a guess for the other:
    // without it, both follow the forearm.
    static std::optional<BoneFrame>
        handFrameOf(const HandRest& hand,
                    const HandRest& otherHand,
                    const std::optional<BoneFrame>& forearm)
    {
        if (!hand.along || !otherHand.along)
            return forearm;

        if (hand.palm && otherHand.palm)
            return BoneFrame {.along = *hand.along,
                              .across = acrossOr(*hand.palm, *hand.along)};

        if (!forearm)
            return {};

        return swungTo(*forearm, *hand.along);
    }

    const BodyRig& rig;
    const BodyRig& other;
};
} // namespace

HandRest handRestFrom(const Vec3& wrist,
                      const std::optional<Vec3>& index,
                      const std::optional<Vec3>& middle,
                      const std::optional<Vec3>& last)
{
    constexpr auto shortest = 1e-6f;

    auto hand = HandRest {};

    if (middle && length(*middle - wrist) > shortest)
        hand.along = normalize(*middle - wrist);

    if (index && last && length(*last - *index) > shortest)
        hand.palm = normalize(*last - *index);

    return hand;
}

RestAlignment::RestAlignment(const BodyRig& source,
                             const HandRests& sourceHands,
                             const BodyRig& target,
                             const HandRests& targetHands)
{
    auto wanted = RestFrames {source, target}.measured(sourceHands, targetHands);
    auto own = RestFrames {target, source}.measured(targetHands, sourceHands);

    for (int i = 0; i < bodyJointCount; ++i)
    {
        if (wanted[i] && own[i])
            turns[i] = turnBetween(
                own[i]->along, own[i]->across, wanted[i]->along, wanted[i]->across);
    }

    for (auto limb: bodyLimbs())
    {
        auto upper = *parentOf(*parentOf(endJointOf(limb)));
        hinges[static_cast<int>(limb)] =
            frameOf(own, upper).value_or(plainFrameOf(limb)).across;
    }
}
} // namespace EACPModels
