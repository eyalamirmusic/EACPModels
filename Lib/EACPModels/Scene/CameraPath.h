#pragma once

#include "SceneCamera.h"

namespace EACPModels
{
// A camera from an eye to a point, with Y up unless it looks straight along it.
SceneCamera cameraLookingAt(const Vec3& eye,
                            const Vec3& target,
                            float verticalFov,
                            float nearPlane = 0.05f,
                            float farPlane = 200.f);

// How far in front of the camera a point is, along the way it looks: the
// distance a lens focuses at to have it sharp.
float depthOf(const SceneCamera& camera, const Vec3& point);

// Where a camera is, looks and focuses at one moment of a path.
struct CameraStop
{
    // Seconds from the path's start, ascending along it.
    float seconds = 0.f;
    Vec3 eye;
    Vec3 target;
    // The point the lens is focused on.
    Vec3 focus;
    float verticalFov = 0.78539816f;
};

// A closed flight through its stops: a smooth curve that passes each on time
// and comes back to the first after `duration` seconds, with no change of
// speed at the seam. Stops may be moved between frames, to keep one aimed at
// something that sways.
struct CameraPath
{
    Vector<CameraStop> stops;
    float duration = 0.f;

    // Any time, wrapped into the path. The default stop without any.
    CameraStop at(float seconds) const;
};
} // namespace EACPModels
