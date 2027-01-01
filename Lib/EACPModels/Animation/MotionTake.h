#pragma once

#include "BodyPose.h"
#include "BodyRest.h"
#include "Pose.h"

namespace EACPModels
{
// A moment of a take: the body, in the space of the footing under it.
struct BodyMoment
{
    Footing footing {};
    BodyPose body {};
};

enum class TakeSide
{
    AsPerformed,
    Mirrored
};

// One animation of a motion library, played as a body that travels. The footing
// is on the ground under the pelvis, facing ahead of the hips, both smoothed so
// that the sway of steps and strikes stays in the body. Its headings do not wrap:
// a full turn to the left adds two pi.
//
// The take is in the space of the performer's body as it stands in rest (see
// BodyRest), whichever way that faces in the library: y is up, a heading of 0 is
// where the rest pose faces, and the ground is under its soles. Lengths are in the
// library's units.
//
// Times before the start and after the end give the first and the last moment.
// Keeps the library, which must outlive it.
class MotionTake
{
public:
    // Stands in rest for an index out of range (see findAnimation).
    MotionTake(const Model& libraryToPlay, int animationIndex);

    float getDuration() const { return duration; }

    // The performer's own joints, as they stand in rest, in the take's space.
    const BodyRig& getRig() const { return rig; }

    BodyMoment at(float time, TakeSide side = TakeSide::AsPerformed) const;
    Footing footingAt(float time, TakeSide side = TakeSide::AsPerformed) const;

private:
    void trackFootings();
    Footing performedFootingAt(float time) const;
    Pose bodyPoseAt(float time) const;

    const Model* library = nullptr;
    int animation = -1;
    float duration = 0.f;
    BodyRest standing;
    BodyRig rig;
    Pose rest;
    // Those that move the body's joints: the rest of the library's pose goes unread.
    Vector<AnimationChannel> bodyChannels;
    // Evenly spaced from the start of the take to its end.
    Vector<Footing> footings;
};
} // namespace EACPModels
