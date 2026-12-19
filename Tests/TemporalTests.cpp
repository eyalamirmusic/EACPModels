#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::Maths::nearlyEqual;

namespace TemporalTests
{
namespace
{
constexpr auto targetWidth = 320;
constexpr auto targetHeight = 200;

Mat4 testProjection()
{
    return Mat4::perspective(1.6f, 0.9f, 0.1f, 50.f);
}

Vec2 pixelOf(const Mat4& projection, const Vec3& point)
{
    auto clip = projection * Vec4 {point.x, point.y, point.z, 1.f};
    auto x = clip.x / clip.w;
    auto y = clip.y / clip.w;
    return {(x * 0.5f + 0.5f) * targetWidth, (0.5f - y * 0.5f) * targetHeight};
}

bool nearVec3(const Vec3& a, const Vec3& b, float allowed)
{
    return nearlyEqual(a.x, b.x, allowed) && nearlyEqual(a.y, b.y, allowed)
           && nearlyEqual(a.z, b.z, allowed);
}
} // namespace
} // namespace TemporalTests

using namespace TemporalTests;

auto tHalton = test("BlocksTemporal/haltonIsTheRadicalInverse") = []
{
    check(getHaltonValue(0, 2) == 0.f);
    check(nearlyEqual(getHaltonValue(1, 2), 0.5f));
    check(nearlyEqual(getHaltonValue(2, 2), 0.25f));
    check(nearlyEqual(getHaltonValue(3, 2), 0.75f));
    check(nearlyEqual(getHaltonValue(4, 2), 0.125f));
    check(nearlyEqual(getHaltonValue(1, 3), 1.f / 3.f));
    check(nearlyEqual(getHaltonValue(2, 3), 2.f / 3.f));
    check(nearlyEqual(getHaltonValue(3, 3), 1.f / 9.f));
};

auto tJitterRange = test("BlocksTemporal/jitterStaysInsideThePixelAndRepeats") = []
{
    auto sum = Vec2 {};
    constexpr auto count = 8;

    for (int frame = 0; frame < count; ++frame)
    {
        auto jitter = getTemporalJitter(frame, count);
        check(jitter.x > -0.5f && jitter.x < 0.5f && jitter.y > -0.5f
              && jitter.y < 0.5f);
        check(getTemporalJitter(frame + count, count) == jitter, "repeats");
        sum.x += jitter.x;
        sum.y += jitter.y;

        for (int other = 0; other < frame; ++other)
            check(getTemporalJitter(other, count) != jitter, "every offset differs");
    }

    check(std::abs(sum.x / count) < 0.07f && std::abs(sum.y / count) < 0.07f,
          "centred on the pixel");
    check(getTemporalJitter(5, 1) == getTemporalJitter(0, 1),
          "one sample stays put");
};

auto tJitteredProjection =
    test("BlocksTemporal/jitteredProjectionMovesEveryPointByTheJitter") = []
{
    auto projection = testProjection();
    auto jitter = Vec2 {0.25f, -0.375f};
    auto jittered =
        getJitteredProjection(projection, jitter, targetWidth, targetHeight);

    for (auto point:
         {Vec3 {0.f, 0.f, -2.f}, Vec3 {1.f, -0.5f, -6.f}, Vec3 {-3.f, 2.f, -20.f}})
    {
        auto before = pixelOf(projection, point);
        auto after = pixelOf(jittered, point);
        check(nearlyEqual(after.x - before.x, jitter.x, 1e-3f));
        check(nearlyEqual(after.y - before.y, jitter.y, 1e-3f));

        auto depthBefore = transformPoint(projection, point).z;
        auto depthAfter = transformPoint(jittered, point).z;
        check(nearlyEqual(depthBefore, depthAfter, 1e-6f), "depth is untouched");
    }

    check(getJitteredProjection(projection, {}, targetWidth, targetHeight)
          == projection);
};

auto tMotion = test("BlocksTemporal/motionIsTheMoveOnScreenInUv") = []
{
    auto projection = testProjection();
    auto point = Vec3 {0.5f, 0.25f, -4.f};
    auto moved = Vec3 {0.75f, 0.f, -4.f};
    auto clipOf = [&](const Vec3& p)
    { return projection * Vec4 {p.x, p.y, p.z, 1.f}; };

    auto motion = getMotionInUv(clipOf(moved), clipOf(point));
    auto before = pixelOf(projection, point);
    auto after = pixelOf(projection, moved);
    check(nearlyEqual(motion.x, (after.x - before.x) / targetWidth, 1e-5f));
    check(nearlyEqual(motion.y, (after.y - before.y) / targetHeight, 1e-5f));
    check(motion.x > 0.f && motion.y > 0.f, "right and down");
    check(getMotionInUv(clipOf(point), clipOf(point)) == Vec2 {});
};

auto tExposureKey = test("BlocksExposure/theExposurePutsTheAverageAtTheKey") = []
{
    auto settings = AutoExposureSettings {};
    check(
        nearlyEqual(getExposureForLuminance(0.05f, settings) * 0.05f, 0.18f, 1e-5f));
    check(nearlyEqual(getExposureForLuminance(2.f, settings) * 2.f, 0.18f, 1e-5f));
    check(nearlyEqual(getExposureForLuminance(0.f, settings),
                      0.18f / settings.minLuminance,
                      1e-2f),
          "a black scene stops at the range");
    check(nearlyEqual(getExposureForLuminance(1000.f, settings),
                      0.18f / settings.maxLuminance,
                      1e-5f));
};

auto tAdaptation =
    test("BlocksExposure/adaptationEasesTowardsTheMeasuredLuminance") = []
{
    auto settings = AutoExposureSettings {};
    auto adapted = 0.05f;
    auto previousGap = std::log2(1.f / adapted);

    for (int frame = 0; frame < 600; ++frame)
    {
        adapted = adaptLuminance(adapted, 1.f, settings);
        auto gap = std::log2(1.f / adapted);
        check(gap <= previousGap && gap >= 0.f, "closes, never passes");
        previousGap = gap;
    }

    check(nearlyEqual(adapted, 1.f, 1e-3f), "ten seconds settle it");

    auto oneSecondUp = 0.05f;
    auto oneSecondDown = 1.f;

    for (int frame = 0; frame < 60; ++frame)
    {
        oneSecondUp = adaptLuminance(oneSecondUp, 1.f, settings);
        oneSecondDown = adaptLuminance(oneSecondDown, 0.05f, settings);
    }

    auto upGap = std::log2(1.f / oneSecondUp);
    auto downGap = std::log2(oneSecondDown / 0.05f);
    check(upGap < downGap, "adapts to light faster than to the dark");
    check(nearlyEqual(upGap, std::log2(20.f) * std::exp(-3.f), 1e-3f),
          "e^-speed of the gap is left after a second");

    auto paused = settings;
    paused.deltaSeconds = 0.f;
    check(nearlyEqual(adaptLuminance(0.05f, 1.f, paused), 0.05f, 1e-6f));
    check(nearlyEqual(getAdaptationShare(1.f, 1e6f), 1.f, 1e-6f));
};

auto tGradingOff = test("BlocksGrading/disabledOrNeutralGradingLeavesTheColour") = []
{
    auto colour = Vec3 {0.2f, 0.5f, 0.9f};
    check(gradeColour(colour, {}) == colour);

    auto neutral = ColourGradingSettings {};
    neutral.enabled = true;
    check(nearVec3(gradeColour(colour, neutral), colour, 1e-5f));
};

auto tGradingWheels =
    test("BlocksGrading/liftGammaAndGainMoveTheirPartOfTheRange") = []
{
    auto lift = ColourGradingSettings {};
    lift.enabled = true;
    lift.lift = {0.1f, 0.1f, 0.1f};
    check(nearVec3(gradeColour({0.f, 0.f, 0.f}, lift), {0.1f, 0.1f, 0.1f}, 1e-5f));
    check(nearVec3(gradeColour({1.f, 1.f, 1.f}, lift), {1.f, 1.f, 1.f}, 1e-5f));

    auto gain = ColourGradingSettings {};
    gain.enabled = true;
    gain.gain = {0.5f, 1.f, 1.f};
    check(nearVec3(gradeColour({1.f, 1.f, 1.f}, gain), {0.5f, 1.f, 1.f}, 1e-5f));
    check(nearVec3(gradeColour({0.f, 0.f, 0.f}, gain), {0.f, 0.f, 0.f}, 1e-5f));

    auto gamma = ColourGradingSettings {};
    gamma.enabled = true;
    gamma.gamma = {2.f, 2.f, 2.f};
    auto mid = gradeColour({0.25f, 0.25f, 0.25f}, gamma);
    check(nearlyEqual(mid.x, 0.5f, 1e-5f), "gamma 2 lifts the mid-tones");
    check(nearVec3(gradeColour({1.f, 1.f, 1.f}, gamma), {1.f, 1.f, 1.f}, 1e-5f));

    auto grey = ColourGradingSettings {};
    grey.enabled = true;
    grey.saturation = 0.f;
    auto desaturated = gradeColour({0.9f, 0.2f, 0.1f}, grey);
    check(nearlyEqual(desaturated.x, desaturated.y, 1e-5f)
          && nearlyEqual(desaturated.y, desaturated.z, 1e-5f));

    auto harder = ColourGradingSettings {};
    harder.enabled = true;
    harder.contrast = 2.f;
    check(nearVec3(
        gradeColour({0.5f, 0.5f, 0.5f}, harder), {0.5f, 0.5f, 0.5f}, 1e-5f));
    check(gradeColour({0.6f, 0.6f, 0.6f}, harder).x > 0.6f);
};
