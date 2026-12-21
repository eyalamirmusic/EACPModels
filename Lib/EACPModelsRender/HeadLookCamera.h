#pragma once

#include <EACPModels/Common.h>
#include <EACPModels/Maths/CriticalSpring.h>
#include <EACPModels/Scene/SceneCamera.h>

#include <cstdint>
#include <limits>

namespace EACPModels::Render
{
// How far a seated head turns from straight ahead, in radians: yaw to either
// side, pitch up and down.
struct NeckLimits
{
    float yaw = 1.4f;
    float pitchUp = 0.6f;
    float pitchDown = 0.7f;
};

// How the head answers a drag: sensitivity is radians per point dragged,
// followTime how long the head takes to catch up with the drag, returnTime
// how long it takes to come back to straight ahead once released. The eye
// pivots around a neck neckBehind metres behind it and neckBelow below it.
struct HeadLookSettings
{
    NeckLimits limits;
    float sensitivity = 0.005f;
    float followTime = 0.08f;
    float returnTime = 0.45f;
    float neckBehind = 0.1f;
    float neckBelow = 0.08f;
};

// The motion of a driver who is left alone: glances into the corners now and
// then, a slow sway of the head, and the road's vibration. Angles are radians,
// lengths metres and times seconds. Glances and sway start idleDelay after a
// look is released and fade in over idleFadeTime; vibration never stops.
struct DriverMotion
{
    bool enabled = true;
    std::uint32_t seed = 1;

    float glanceInterval = 5.f;
    float glanceChance = 0.6f;
    float glanceYaw = 0.45f;
    float glancePitch = -0.05f;
    float glanceTurnTime = 0.6f;
    float glanceHoldTime = 1.2f;

    float swayFrequency = 0.23f;
    float swayYaw = 0.025f;
    float swayPitch = 0.015f;
    float swayRoll = 0.012f;

    float vibrationFrequency = 11.f;
    float vibrationAngle = 0.0015f;
    float vibrationLift = 0.0012f;

    float idleDelay = 1.5f;
    float idleFadeTime = 0.8f;
};

// A head's turn and the small shift of the eye that rides on it: yaw left,
// pitch up and roll counter-clockwise are positive; offset moves the eye in
// the anchor's space (x right, y up, z back).
struct HeadPose
{
    float yaw = 0.f;
    float pitch = 0.f;
    float roll = 0.f;
    Vec3 offset;
};

// The glances and sway of the driver's motion at a time, a pure function of
// it and the settings.
HeadPose driverIdleAt(const DriverMotion& motion, float seconds);

// The road's vibration at a time, a pure function of it and the settings.
HeadPose driverVibrationAt(const DriverMotion& motion, float seconds);

// The pose clamped to the limits.
HeadPose clampToNeck(const HeadPose& pose, const NeckLimits& limits);

// Where the eye sits, and how it is turned, in the space of an eye looking
// straight ahead from the origin: the head pivots around the neck.
Mat4 headLocalEye(const HeadPose& pose, const HeadLookSettings& settings);

// A seated camera: anchored at an eye (the scene's camera in a vehicle),
// turned by the user's drags within the neck's limits, springing back to
// straight ahead when let go, and moved as a driver's head is when left alone.
// The anchor may move every frame; advance() moves only the head.
class HeadLookCamera
{
public:
    HeadLookSettings settings;
    DriverMotion driver;

    // The eye straight ahead and its lens; the view's scale is dropped.
    void setAnchor(const SceneCamera& camera);
    void setAnchor(const Mat4& eyeWorld);

    // Anchors at the scene's first camera placed by worlds; false, leaving
    // the anchor, when the scene has none.
    bool anchorAtSceneCamera(const Model& model, Span<const Mat4> worlds);

    // A look starts from where the head is, idle motion included.
    void beginLook();
    void look(float deltaX, float deltaY);
    void endLook();
    bool isLooking() const;

    void advance(float seconds);
    float time() const;

    // Back to straight ahead and still, at time zero.
    void reset();

    HeadPose pose() const;
    Mat4 eyeWorld() const;
    Vec3 eyePosition() const;
    SceneCamera sceneCamera() const;

private:
    HeadPose idleMotion() const;
    float idleStartsAt() const;
    void step(float seconds);

    SceneCamera anchor;
    Mat4 anchorWorld;
    CriticalSpring yaw;
    CriticalSpring pitch;
    CriticalSpring roll;
    CriticalSpring idleWeight {1.f, 0.f};
    float targetYaw = 0.f;
    float targetPitch = 0.f;
    float elapsed = 0.f;
    float releasedAt = std::numeric_limits<float>::lowest();
    bool looking = false;
};
} // namespace EACPModels::Render
