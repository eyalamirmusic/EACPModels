#include "RaceLook.h"

#include <algorithm>
#include <cmath>

namespace RacewayDemo
{
namespace
{
constexpr auto shutterSeconds = 1.f / 80.f;
constexpr auto occlusionReach = 1.2f;

// Off the front right of a car on the grandstand straight: the pack comes at
// the cameras lit, and the stands face the light.
constexpr auto towardSun = Vec3 {0.55f, 0.22f, 0.79f};

// Narrow, as a camera's operator would allow: the stands' shade opens up a
// little and the sky never burns.
Blocks::AutoExposureSettings broadcastExposure()
{
    auto exposure = Blocks::AutoExposureSettings {};
    exposure.enabled = true;
    exposure.key = 0.18f;
    exposure.minLuminance = 0.1f;
    exposure.maxLuminance = 0.24f;
    exposure.brighteningSpeed = 3.f;
    exposure.darkeningSpeed = 2.f;
    return exposure;
}

Blocks::ColourGradingSettings filmicGrading()
{
    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.f, 0.001f, 0.003f};
    grading.gain = {1.03f, 1.f, 0.96f};
    grading.saturation = 1.04f;
    grading.contrast = 1.04f;
    return grading;
}

// Only lamps, glints and the sun itself.
Blocks::BloomSettings lensBloom(RaceQuality quality)
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.04f;
    bloom.mipCount = quality == RaceQuality::Performance ? 5 : 6;
    bloom.threshold = 5.f;
    bloom.softKnee = 0.5f;
    return bloom;
}

ShadowSettings sunShadows(RaceQuality quality)
{
    auto isLight = quality == RaceQuality::Performance;
    auto shadows = ShadowSettings {};
    shadows.enabled = true;
    shadows.cascadeCount = 4;
    shadows.directionalMapSize = isLight ? 2048 : 3072;
    shadows.maxDistance = 250.f;
    shadows.splitBlend = 0.88f;
    shadows.farCascadeInterval = isLight ? 2 : 1;
    return shadows;
}

Blocks::LensSettings broadcastLens()
{
    auto lens = Blocks::LensSettings {};
    lens.enabled = true;
    lens.vignette = 0.2f;
    lens.chromaticAberration = 0.0004f;
    lens.grain = 0.012f;
    lens.grainSize = 1.4f;
    return lens;
}

// Paint, glass and lacquer; the asphalt's own sheen is the sky's.
constexpr auto roughestMirror = 0.35f;

bool isReducedDevice()
{
    return qualityForThisDevice() == DeviceQuality::Reduced;
}

Blocks::RayTracingTier reducedDeviceTracing()
{
    auto tier =
        Blocks::makeRayTracingTier(rayTracingProfileFor(DeviceQuality::Reduced));
    tier.reflectionRoughnessCutoff = roughestMirror;
    return tier;
}

Blocks::RayTracingTier tracingFor(RaceQuality quality)
{
    if (isReducedDevice())
        return reducedDeviceTracing();

    auto isFine = quality == RaceQuality::Ultra;
    auto tier =
        Blocks::makeRayTracingTier(isFine ? Blocks::RayTracingProfile::Balanced
                                          : Blocks::RayTracingProfile::Reduced);
    tier.occlusion = true;
    tier.globalIllumination = false;
    tier.reflectionRoughnessCutoff = roughestMirror;
    tier.fewerPassesOnCoarserGrids = true;
    tier.visibilityRaysAfterCut = 8;
    return tier;
}
} // namespace

RaceQuality raceQualityForThisDevice()
{
    return isReducedDevice() ? RaceQuality::Performance : RaceQuality::High;
}

double racePixelBudget(RaceQuality quality)
{
    if (isReducedDevice())
        return renderPixelBudgetFor(DeviceQuality::Reduced);

    if (quality == RaceQuality::Ultra)
        return 2560.0 * 1440.0;

    return quality == RaceQuality::High ? 1920.0 * 1080.0 : 1600.0 * 900.0;
}

RenderOptions makeRaceOptions(RaceQuality quality)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.exposure = 1.2f;
    options.showSky = true;
    options.multiscatterSpecular = true;
    options.specularAntialiasing = SpecularAntialiasing {};
    options.shadows = sunShadows(quality);
    options.bloom = lensBloom(quality);
    options.temporalAntialiasing.enabled = true;
    options.temporalAntialiasing.sharpness = 0.55f;
    options.autoExposure = broadcastExposure();
    options.colourGrading = filmicGrading();
    options.lens = broadcastLens();
    options.motionBlur.enabled = true;
    options.motionBlur.samples = quality == RaceQuality::Performance ? 10 : 18;
    options.fog.enabled = true;
    options.fog.haze.start = 60.f;
    options.fog.haze.density = 0.00055f;
    options.fog.haze.heightFalloff = 0.012f;
    options.fog.haze.sunExponent = 10.f;
    options.rayTracingTier = tracingFor(quality);
    options.rtAoRadius = occlusionReach;
    setRaceRayTracing(options, quality != RaceQuality::Performance);
    return options;
}

void setRaceRayTracing(RenderOptions& options, bool wanted)
{
    auto on = wanted && rayTracingIsAffordable();
    options.rtReflections = on;
    options.rtAo = on && options.rayTracingTier.occlusion;
    options.rtShadows = false;
    options.rtGlobalIllumination = false;
}

Blocks::AtmosphereSettings raceSky()
{
    auto sky = Blocks::AtmosphereSettings {};
    sky.towardSun = normalize(towardSun);
    sky.turbidity = 3.4f;
    sky.overcast = 0.34f;
    sky.cloudOffset = {1.7f, 0.4f};
    return sky;
}

void hazeUnder(RenderOptions& options, const Blocks::Atmosphere& atmosphere)
{
    constexpr auto headings = 8;
    constexpr auto height = 0.05f;
    constexpr auto glowShare = 0.02f;
    auto horizon = Vec3 {};

    for (int i = 0; i < headings; ++i)
    {
        auto angle = 6.2831853f * static_cast<float>(i) / headings;
        horizon = horizon
                  + atmosphere.getRadiance(
                      normalize(Vec3 {std::sin(angle), height, std::cos(angle)}));
    }

    options.fog.haze.colour = horizon * (1.f / headings);
    options.fog.haze.sunColour =
        atmosphere.getKeyLight().getIlluminance() * glowShare;
}

void setLens(RenderOptions& options, const CameraShot& shot, float pictureHeight)
{
    constexpr auto widestBlur = 0.013f;
    auto& lens = options.depthOfField;
    lens.enabled = shot.fNumber > 0.f;

    if (!lens.enabled)
        return;

    lens.focusDistance = shot.focusDistance;
    lens.fNumber = shot.fNumber;
    lens.focalLength =
        0.5f * lens.sensorHeight / std::tan(0.5f * shot.camera.verticalFov);
    lens.maxRadiusPixels = widestBlur * pictureHeight;
}

void setShutter(RenderOptions& options, float frameSeconds, float pictureHeight)
{
    constexpr auto longestStreak = 0.045f;
    auto& blur = options.motionBlur;
    blur.shutterFraction =
        std::clamp(shutterSeconds / std::max(frameSeconds, 1e-3f), 0.f, 1.f);
    blur.maxLengthPixels = longestStreak * pictureHeight;
}
} // namespace RacewayDemo
