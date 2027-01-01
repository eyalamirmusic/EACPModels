#pragma once

#include "BodyPose.h"
#include "Pose.h"

namespace EACPModels
{
enum class RestFinding
{
    Found,
    // For this and the findings below the body is taken to face +z with y up and its
    // soles at y = 0.
    //
    // No pelvis, nothing above it, or neither both thighs nor both upper arms.
    JointsMissing,
    // The joints are all in one place or one line.
    Unclear,
    // The hips face one way and the shoulders or the toes another, as when left and
    // right are swapped.
    Contradictory
};

// How a body stands in rest within its model: which way it faces, which way is up
// and where its soles are.
//
// The body's own space has x to its left, y up, z ahead and the soles at y = 0. Its
// origin is the model's, moved only along the body's up, and its unit the model's.
struct BodyRest
{
    bool isFound() const { return finding == RestFinding::Found; }
    // Faces +z with y up, so that only the soles may be elsewhere.
    bool isUnturned() const { return turn == Quat {}; }

    // From the model's space to the body's.
    Vec3 placeInBody(const Vec3& place) const;
    Quat turnInBody(const Quat& rotation) const;
    BodyRig rigInBody(const BodyRig& rig) const;

    RestFinding finding = RestFinding::JointsMissing;
    // From the body's space to the model's: exactly the identity for a body that
    // faces +z with y up. A lean of up to 30 degrees from an axis of the model, or a
    // twist of up to 15, belongs to the rest pose and is no turn.
    Quat turn {};
    // How far the soles are along the body's up. 0 for those close to it.
    float soleHeight = 0.f;
};

// From the places of the joints alone. The soles are judged from the balls of the
// feet or the ankles, to a few hundredths of the length of a leg, and only those
// more than a tenth of it away are taken to be elsewhere than at 0.
BodyRest findBodyRest(const BodyRig& rig);

// The soles are the lowest point of what the feet carry, where the model has a mesh.
BodyRest findBodyRest(const Model& model, const BodyRig& rig);

// For what moves a body that a pose has standing upright, as BodyFit writes it: the
// joints in the body's space, whichever way the model itself rests. A rotation in
// such a pose times the inverse of the rig's is how far that joint is turned from
// standing straight and facing +z. The soles are judged from the joints alone.
BodyRig makeStandingRig(const Model& model, int firstNode = 0);

// The model's rest pose stood upright, facing +z with its soles at y = 0: all that
// it has from firstNode on goes along.
Pose standingRestPose(const Model& model, const BodyRest& rest, int firstNode = 0);
} // namespace EACPModels
