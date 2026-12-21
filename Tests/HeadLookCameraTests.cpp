#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Maths::halfPi;
using eacp::Maths::nearlyEqual;

namespace
{
HeadLookCamera stillCamera()
{
    auto camera = HeadLookCamera {};
    camera.driver.enabled = false;
    return camera;
}

void advanceInSteps(HeadLookCamera& camera, float seconds, int steps)
{
    for (int i = 0; i < steps; ++i)
        camera.advance(seconds / static_cast<float>(steps));
}

bool samePose(const HeadPose& a, const HeadPose& b, float allowed)
{
    return nearlyEqual(a.yaw, b.yaw, allowed)
           && nearlyEqual(a.pitch, b.pitch, allowed)
           && nearlyEqual(a.roll, b.roll, allowed)
           && nearlyEqual(a.offset, b.offset, allowed);
}

void lookAndRelease(HeadLookCamera& camera, int stepsPerSecond)
{
    camera.beginLook();
    camera.look(-120.f, 40.f);
    advanceInSteps(camera, 1.f, stepsPerSecond);
    camera.endLook();
    advanceInSteps(camera, 3.f, 3 * stepsPerSecond);
}

Graphics::MouseEvent leftDrag(float deltaX, float deltaY)
{
    auto event = Graphics::MouseEvent {};
    event.button = Graphics::MouseButton::Left;
    event.delta = {deltaX, deltaY};
    return event;
}
} // namespace

auto tSpringStep = test("CriticalSpring/oneLongStepLandsWhereManyShortOnesDo") = []
{
    auto once = CriticalSpring {};
    auto often = CriticalSpring {};
    once.step(1.f, 0.3f, 0.5f);

    for (int i = 0; i < 50; ++i)
        often.step(1.f, 0.3f, 0.01f);

    check(nearlyEqual(once.value, often.value, 1.e-5f));
    check(nearlyEqual(once.velocity, often.velocity, 1.e-4f));
    check(once.value > 0.8f && once.value < 1.f);
};

auto tClamp = test("HeadLookCamera/dragsStopAtTheNeckLimits") = []
{
    auto camera = stillCamera();
    camera.beginLook();
    camera.look(-100000.f, -100000.f);
    camera.advance(5.f);

    auto& limits = camera.settings.limits;
    check(nearlyEqual(camera.pose().yaw, limits.yaw, 1.e-4f));
    check(nearlyEqual(camera.pose().pitch, limits.pitchUp, 1.e-4f));

    camera.look(200000.f, 200000.f);
    camera.advance(5.f);
    check(nearlyEqual(camera.pose().yaw, -limits.yaw, 1.e-4f));
    check(nearlyEqual(camera.pose().pitch, -limits.pitchDown, 1.e-4f));

    auto pose = HeadPose {3.f, 3.f, 0.2f, {}};
    auto clamped = clampToNeck(pose, limits);
    check(nearlyEqual(clamped.yaw, limits.yaw));
    check(nearlyEqual(clamped.pitch, limits.pitchUp));
    check(nearlyEqual(clamped.roll, 0.2f));
};

auto tSpringBack = test("HeadLookCamera/releasingSpringsBackToStraightAhead") = []
{
    auto camera = stillCamera();
    camera.beginLook();
    camera.look(150.f, -60.f);
    camera.advance(1.f);
    check(camera.pose().yaw < -0.5f);
    check(camera.pose().pitch > 0.2f);

    camera.endLook();
    check(!camera.isLooking());

    for (int i = 0; i < 180; ++i)
    {
        camera.advance(1.f / 60.f);
        check(camera.pose().yaw <= 0.f);
        check(camera.pose().pitch >= 0.f);
    }

    check(nearlyEqual(camera.pose().yaw, 0.f, 1.e-3f));
    check(nearlyEqual(camera.pose().pitch, 0.f, 1.e-3f));
};

auto tFrameRate = test("HeadLookCamera/frameRateDoesNotChangeTheMotion") = []
{
    auto slow = HeadLookCamera {};
    auto fast = HeadLookCamera {};
    lookAndRelease(slow, 30);
    lookAndRelease(fast, 144);

    check(nearlyEqual(slow.time(), fast.time(), 1.e-4f));
    check(samePose(slow.pose(), fast.pose(), 1.e-3f));

    auto stillSlow = stillCamera();
    auto stillFast = stillCamera();
    stillSlow.beginLook();
    stillFast.beginLook();
    stillSlow.look(-80.f, 30.f);
    stillFast.look(-80.f, 30.f);
    advanceInSteps(stillSlow, 0.2f, 6);
    advanceInSteps(stillFast, 0.2f, 29);
    check(samePose(stillSlow.pose(), stillFast.pose(), 1.e-4f));
};

auto tNeck = test("HeadLookCamera/turningPivotsTheEyeAroundTheNeck") = []
{
    auto settings = HeadLookSettings {};
    settings.neckBehind = 0.1f;
    settings.neckBelow = 0.f;

    auto straight = headLocalEye({}, settings);
    check(nearlyEqual(transformPoint(straight, Vec3 {}), Vec3 {}));

    auto left = headLocalEye({halfPi, 0.f, 0.f, {}}, settings);
    check(nearlyEqual(transformPoint(left, Vec3 {}), Vec3 {-0.1f, 0.f, 0.1f}));
    check(nearlyEqual(transformDirection(left, Vec3 {0.f, 0.f, -1.f}),
                      Vec3 {-1.f, 0.f, 0.f}));

    settings.neckBehind = 0.f;
    settings.neckBelow = 0.1f;
    auto down = headLocalEye({0.f, -halfPi, 0.f, {}}, settings);
    check(nearlyEqual(transformPoint(down, Vec3 {}), Vec3 {0.f, -0.1f, -0.1f}));

    auto camera = stillCamera();
    camera.setAnchor(Mat4::translation({1.f, 2.f, 3.f}));
    check(nearlyEqual(camera.eyePosition(), Vec3 {1.f, 2.f, 3.f}));

    camera.beginLook();
    camera.look(-100000.f, 0.f);
    camera.advance(5.f);
    auto moved = camera.eyePosition() - Vec3 {1.f, 2.f, 3.f};
    check(moved.x < -0.05f);
    check(moved.z > 0.f);
};

auto tAnchor = test("HeadLookCamera/sceneCameraKeepsTheAnchorsLensAndEye") = []
{
    auto anchor = SceneCamera {};
    anchor.view = Mat4::lookAt({4.f, 1.f, 2.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f});
    anchor.eye = {4.f, 1.f, 2.f};
    anchor.verticalFov = 0.5f;
    anchor.nearPlane = 0.05f;

    auto camera = stillCamera();
    camera.setAnchor(anchor);
    auto seen = camera.sceneCamera();

    check(nearlyEqual(seen.verticalFov, 0.5f));
    check(nearlyEqual(seen.nearPlane, 0.05f));
    check(nearlyEqual(seen.eye, anchor.eye, 1.e-4f));
    check(nearlyEqual(seen.forward(), anchor.forward(), 1.e-4f));
};

auto tIdle = test("DriverMotion/isAPureFunctionOfTime") = []
{
    auto motion = DriverMotion {};
    auto widest = 0.f;

    for (int i = 0; i < 1200; ++i)
    {
        auto seconds = static_cast<float>(i) * 0.1f;
        auto idle = driverIdleAt(motion, seconds);
        check(samePose(idle, driverIdleAt(motion, seconds), 0.f));
        widest = std::max(widest, std::abs(idle.yaw));

        auto shake = driverVibrationAt(motion, seconds);
        check(samePose(shake, driverVibrationAt(motion, seconds), 0.f));
        check(std::abs(shake.pitch) <= motion.vibrationAngle);
        check(std::abs(shake.offset.y) <= motion.vibrationLift);
    }

    check(widest > motion.glanceYaw * 0.5f);
    check(widest <= motion.glanceYaw + motion.swayYaw);

    auto other = motion;
    other.seed = 7;
    auto differs = false;

    for (int i = 0; i < 100; ++i)
    {
        auto seconds = static_cast<float>(i) * 0.37f;
        differs = differs
                  || !samePose(driverIdleAt(motion, seconds),
                               driverIdleAt(other, seconds),
                               1.e-6f);
    }

    check(differs);

    auto first = HeadLookCamera {};
    auto second = HeadLookCamera {};
    lookAndRelease(first, 60);
    lookAndRelease(second, 60);
    check(samePose(first.pose(), second.pose(), 0.f));
};

auto tIdleFade = test("HeadLookCamera/idleMotionWaitsAfterALook") = []
{
    auto camera = HeadLookCamera {};
    camera.driver.vibrationAngle = 0.f;
    camera.driver.vibrationLift = 0.f;
    camera.beginLook();
    camera.advance(3.f);
    check(nearlyEqual(camera.pose().roll, 0.f, 1.e-4f));

    camera.endLook();
    advanceInSteps(camera, 1.f, 60);
    check(nearlyEqual(camera.pose().roll, 0.f, 1.e-4f));

    advanceInSteps(camera, 4.f, 240);
    auto idle = driverIdleAt(camera.driver, camera.time());
    check(nearlyEqual(camera.pose().roll, idle.roll, 2.e-3f));
};

auto tControls = test("HeadLookControls/aLeftDragTurnsTheHead") = []
{
    auto camera = stillCamera();
    auto right = leftDrag(0.f, 0.f);
    right.button = Graphics::MouseButton::Right;

    check(!pressHeadLook(camera, right));
    check(!camera.isLooking());

    check(pressHeadLook(camera, leftDrag(0.f, 0.f)));
    check(dragHeadLook(camera, leftDrag(60.f, 20.f)));
    camera.advance(1.f);
    check(camera.pose().yaw < -0.2f);
    check(camera.pose().pitch < -0.05f);

    check(releaseHeadLook(camera, leftDrag(0.f, 0.f)));
    check(!camera.isLooking());
    check(!releaseHeadLook(camera, leftDrag(0.f, 0.f)));
};
