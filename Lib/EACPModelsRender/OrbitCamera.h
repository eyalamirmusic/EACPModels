#pragma once

#include <EACPModels/Common.h>
#include <EACPModels/Maths/Bounds.h>
#include <EACPModels/Scene/SceneCamera.h>

#include <optional>

namespace EACPModels::Render
{
// Where an orbit camera looks from once it has framed a model: turned to
// yaw and pitch (radians), then its distance scaled by zoom (below 1 is
// closer).
struct OrbitFraming
{
    float yaw = 0.f;
    float pitch = 0.f;
    float zoom = 1.f;
};

// How far a user's gestures move an orbit camera, and where they may take it:
// sensitivity scales every orbit, pan and dolly (below 1 is gentler), and
// with a room the target and the eye stay inside it.
struct OrbitLimits
{
    float sensitivity = 1.f;
    std::optional<Bounds> room;
};

// The bounds shrunk by margin on every side, never past their centre.
Bounds insetBounds(const Bounds& bounds, float margin);

struct OrbitCamera
{
    Vec3 target;
    float yaw = 0.45f;
    float pitch = 0.30f;
    float distance = 3.f;
    float verticalFov = 0.78539816f;
    float nearPlane = 0.01f;
    float farPlane = 1000.f;

    // Aims at the bounds' centre from far enough that its bounding sphere
    // fits the view, keeping the direction; empty bounds reset the target
    // and distance.
    void frame(const Bounds& bounds);
    void frame(const Bounds& bounds, const OrbitFraming& framing);

    void orbit(float deltaX, float deltaY);
    void pan(float deltaX, float deltaY, float viewportHeight);
    void dolly(float factor);

    // Takes over from another camera without a jump: the eye and the way it
    // looks are the camera's, the target `distance` in front of it.
    void lookAlong(const SceneCamera& camera);

    // Brings the target and the eye inside the room. A target beyond the
    // room seen from an eye inside it slides back along the view, so the
    // picture holds; otherwise the target is clamped, and an eye outside
    // comes in along the view, towards the target.
    void keepInside(const Bounds& room);

    // The same target, direction and distance; the lens may differ.
    bool hasSameViewAs(const OrbitCamera& other) const;

    Vec3 eyePosition() const;
    Mat4 viewMatrix() const;
    Mat4 projectionMatrix(float aspectRatio) const;
    Mat4 viewProjectionMatrix(float aspectRatio) const;

    SceneCamera sceneCamera() const;

private:
    void fitClipPlanesToDistance();
};

// A default OrbitCamera framed on the bounds, as a SceneCamera.
SceneCamera framedCamera(const Bounds& bounds, const OrbitFraming& framing = {});
} // namespace EACPModels::Render
