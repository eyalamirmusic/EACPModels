#pragma once

#include "BodyPose.h"

#include <optional>

namespace EACPModels
{
// How a bone lies while its body stands in rest: where it points, and which way it
// is rolled about that. Both of length 1 and square to each other.
struct BoneFrame
{
    Vec3 along {1.f, 0.f, 0.f};
    Vec3 across {0.f, 1.f, 0.f};
};

// How a hand lies in rest, as far as its fingers tell.
struct HandRest
{
    // From the wrist to the root of the middle finger, of length 1.
    std::optional<Vec3> along;
    // From the root of the index finger towards that of the little or the ring one.
    std::optional<Vec3> palm;
};

// The left and the right hand.
using HandRests = Array<HandRest, 2>;

// From the places of the finger roots in the space of the body, each empty for a
// finger that was not found.
HandRest handRestFrom(const Vec3& wrist,
                      const std::optional<Vec3>& index,
                      const std::optional<Vec3>& middle,
                      const std::optional<Vec3>& last);

// What to turn a body's bones by, as they stand in rest, for them to lie as those of
// another do, and what its elbows and knees bend about.
//
// The roll of a limb comes from the axis its joint bends about. A limb that rests
// bent shows that axis. One that is all but straight does not: its axis is then taken
// to be that of a T-pose with the palms down or of a straight leg, carried along
// as the limb swings to where it is. Between the two it goes over from one to
// the other without a jump.
struct RestAlignment
{
    RestAlignment() = default;
    // Both rigs in the space of their bodies. Joints that either lacks stay as they
    // are, as do the trunk, the head and the toes.
    RestAlignment(const BodyRig& source,
                  const HandRests& sourceHands,
                  const BodyRig& target,
                  const HandRests& targetHands);

    const Quat& of(BodyJoint joint) const { return turns[static_cast<int>(joint)]; }

    Array<Quat, bodyJointCount> turns {};
    // The target's in rest, by BodyLimb.
    Array<Vec3, 4> hinges {};
};
} // namespace EACPModels
