#include "HeadLookCamera.h"

#include <eacp/Core/Maths/Maths.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
namespace
{
constexpr auto tau = 6.283185307179586;

std::uint32_t mixBits(std::uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value;
}

struct Draws
{
    explicit Draws(std::uint32_t seed, std::int64_t stream = 0)
        : state(mixBits(seed
                        ^ mixBits(static_cast<std::uint32_t>(stream) + 0x9e3779b9U)))
    {
    }

    float next()
    {
        state = mixBits(state + 0x9e3779b9U);
        return static_cast<float>(state >> 8) / 16777216.f;
    }

    double nextPhase() { return tau * next(); }

    std::uint32_t state;
};

float smootherStep(float x)
{
    auto t = std::clamp(x, 0.f, 1.f);
    return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
}

float glanceProfile(float sinceStart, float turn, float hold)
{
    if (sinceStart <= 0.f)
        return 0.f;

    if (sinceStart < turn)
        return smootherStep(sinceStart / turn);

    if (sinceStart < turn + hold)
        return 1.f;

    return smootherStep(1.f - (sinceStart - turn - hold) / turn);
}

HeadPose glanceAt(const DriverMotion& motion, float seconds)
{
    auto slotLength = std::max(motion.glanceInterval, 1.e-3f);
    auto slot = std::floor(static_cast<double>(seconds) / slotLength);
    auto sinceSlot = static_cast<float>(seconds - slot * slotLength);

    auto draws = Draws {motion.seed, static_cast<std::int64_t>(slot)};
    auto chance = draws.next();
    auto side = draws.next() < 0.5f ? 1.f : -1.f;
    auto amount = 0.6f + 0.4f * draws.next();
    auto startDraw = draws.next();

    if (chance >= motion.glanceChance)
        return {};

    auto turn = std::max(motion.glanceTurnTime, 1.e-3f);
    auto hold = std::max(motion.glanceHoldTime, 0.f);
    auto fit = std::min(1.f, slotLength / (2.f * turn + hold));
    turn *= fit;
    hold *= fit;

    auto start = (slotLength - (2.f * turn + hold)) * startDraw;
    auto profile = glanceProfile(sinceSlot - start, turn, hold);

    auto result = HeadPose {};
    result.yaw = side * motion.glanceYaw * amount * profile;
    result.pitch = motion.glancePitch * profile;
    return result;
}

float waves(double phase, double first, double second, double third)
{
    return static_cast<float>(0.5 * std::sin(phase + first)
                              + 0.3 * std::sin(1.37 * phase + second)
                              + 0.2 * std::sin(2.11 * phase + third));
}

Mat4 headRotation(const HeadPose& pose)
{
    return Mat4::rotationY(pose.yaw) * Mat4::rotationX(pose.pitch)
           * Mat4::rotationZ(pose.roll);
}

Mat4 unscaled(const Mat4& world)
{
    auto placement = world.decompose();
    return Mat4::fromTRS(placement.translation, placement.rotation, {1.f, 1.f, 1.f});
}
} // namespace

HeadPose driverIdleAt(const DriverMotion& motion, float seconds)
{
    auto result = glanceAt(motion, seconds);

    auto draws = Draws {motion.seed, -1};
    auto phase = tau * motion.swayFrequency * seconds;
    result.yaw +=
        motion.swayYaw
        * static_cast<float>(0.65 * std::sin(phase + draws.nextPhase())
                             + 0.35 * std::sin(1.618 * phase + draws.nextPhase()));
    result.pitch +=
        motion.swayPitch
        * static_cast<float>(0.6 * std::sin(0.77 * phase + draws.nextPhase())
                             + 0.4 * std::sin(1.93 * phase + draws.nextPhase()));
    result.roll += motion.swayRoll
                   * static_cast<float>(std::sin(0.61 * phase + draws.nextPhase()));
    return result;
}

HeadPose driverVibrationAt(const DriverMotion& motion, float seconds)
{
    auto draws = Draws {motion.seed, -2};
    auto phase = tau * motion.vibrationFrequency * seconds;

    auto nextWaves = [&](double scale)
    {
        auto first = draws.nextPhase();
        auto second = draws.nextPhase();
        auto third = draws.nextPhase();
        return waves(scale * phase, first, second, third);
    };

    auto result = HeadPose {};
    result.pitch = motion.vibrationAngle * nextWaves(1.0);
    result.roll = 0.6f * motion.vibrationAngle * nextWaves(0.83);
    result.yaw = 0.3f * motion.vibrationAngle * nextWaves(1.21);
    result.offset.y = motion.vibrationLift * nextWaves(0.91);
    return result;
}

HeadPose clampToNeck(const HeadPose& pose, const NeckLimits& limits)
{
    auto result = pose;
    result.yaw = std::clamp(pose.yaw, -limits.yaw, limits.yaw);
    result.pitch = std::clamp(pose.pitch, -limits.pitchDown, limits.pitchUp);
    return result;
}

Mat4 headLocalEye(const HeadPose& pose, const HeadLookSettings& settings)
{
    auto neck = Vec3 {0.f, -settings.neckBelow, settings.neckBehind};
    auto rotation = headRotation(pose);
    auto eye = neck + transformDirection(rotation, -neck) + pose.offset;
    return Mat4::translation(eye) * rotation;
}

void HeadLookCamera::setAnchor(const SceneCamera& camera)
{
    anchor = camera;
    anchorWorld = unscaled(camera.view.inverted());
}

void HeadLookCamera::setAnchor(const Mat4& eyeWorld)
{
    anchorWorld = unscaled(eyeWorld);
}

bool HeadLookCamera::anchorAtSceneCamera(const Model& model, Span<const Mat4> worlds)
{
    auto camera = cameraAtNode(model, firstCameraNode(model), worlds);

    if (!camera)
        return false;

    setAnchor(*camera);
    return true;
}

void HeadLookCamera::beginLook()
{
    auto idle = idleMotion();
    auto& limits = settings.limits;
    yaw.value = std::clamp(yaw.value + idle.yaw, -limits.yaw, limits.yaw);
    pitch.value =
        std::clamp(pitch.value + idle.pitch, -limits.pitchDown, limits.pitchUp);
    roll.value += idle.roll;
    idleWeight.settle(0.f);

    targetYaw = yaw.value;
    targetPitch = pitch.value;
    looking = true;
}

void HeadLookCamera::look(float deltaX, float deltaY)
{
    if (!looking)
        return;

    auto& limits = settings.limits;
    targetYaw = std::clamp(
        targetYaw - deltaX * settings.sensitivity, -limits.yaw, limits.yaw);
    targetPitch = std::clamp(targetPitch - deltaY * settings.sensitivity,
                             -limits.pitchDown,
                             limits.pitchUp);
}

void HeadLookCamera::endLook()
{
    if (!looking)
        return;

    looking = false;
    releasedAt = elapsed;
}

bool HeadLookCamera::isLooking() const
{
    return looking;
}

void HeadLookCamera::advance(float seconds)
{
    if (seconds <= 0.f)
        return;

    auto idleStart = idleStartsAt();

    if (!looking && idleStart > elapsed && idleStart < elapsed + seconds)
    {
        auto end = elapsed + seconds;
        step(idleStart - elapsed);
        elapsed = idleStart;
        step(end - idleStart);
        elapsed = end;
        return;
    }

    step(seconds);
}

void HeadLookCamera::step(float seconds)
{
    auto headTime = looking ? settings.followTime : settings.returnTime;
    yaw.step(looking ? targetYaw : 0.f, headTime, seconds);
    pitch.step(looking ? targetPitch : 0.f, headTime, seconds);
    roll.step(0.f, settings.returnTime, seconds);

    auto idling = !looking && elapsed >= idleStartsAt();
    idleWeight.step(idling ? 1.f : 0.f, driver.idleFadeTime, seconds);

    elapsed += seconds;
}

float HeadLookCamera::idleStartsAt() const
{
    return releasedAt + driver.idleDelay;
}

float HeadLookCamera::time() const
{
    return elapsed;
}

void HeadLookCamera::reset()
{
    yaw.settle(0.f);
    pitch.settle(0.f);
    roll.settle(0.f);
    idleWeight.settle(1.f);
    targetYaw = 0.f;
    targetPitch = 0.f;
    elapsed = 0.f;
    releasedAt = std::numeric_limits<float>::lowest();
    looking = false;
}

HeadPose HeadLookCamera::idleMotion() const
{
    if (!driver.enabled)
        return {};

    auto idle = driverIdleAt(driver, elapsed);
    auto weight = idleWeight.value;
    return {idle.yaw * weight, idle.pitch * weight, idle.roll * weight, {}};
}

HeadPose HeadLookCamera::pose() const
{
    auto idle = idleMotion();
    auto vibration =
        driver.enabled ? driverVibrationAt(driver, elapsed) : HeadPose {};

    auto result = HeadPose {};
    result.yaw = yaw.value + idle.yaw + vibration.yaw;
    result.pitch = pitch.value + idle.pitch + vibration.pitch;
    result.roll = roll.value + idle.roll + vibration.roll;
    result.offset = vibration.offset;
    return clampToNeck(result, settings.limits);
}

Mat4 HeadLookCamera::eyeWorld() const
{
    return anchorWorld * headLocalEye(pose(), settings);
}

Vec3 HeadLookCamera::eyePosition() const
{
    return transformPoint(eyeWorld(), Vec3 {});
}

SceneCamera HeadLookCamera::sceneCamera() const
{
    auto world = eyeWorld();
    auto result = anchor;
    result.view = world.inverted();
    result.eye = transformPoint(world, Vec3 {});
    return result;
}
} // namespace EACPModels::Render
