#include "VaultLook.h"

#include <eacp/Core/Platform/Platform.h>

namespace VaultDemo
{
namespace
{
// Auto-exposure brings the vault's average to middle grey; the compensation
// keeps it a stop and a half under, so it reads as night with the exhibits
// lit out of the dark, and the still exposure is where that settles.
constexpr auto exposureCompensation = 0.35f;
constexpr auto stillExposure = 0.55f;
constexpr auto environmentIntensity = 0.6f;
constexpr auto vaultTonemapper = Tonemapper::AcesHill;

Blocks::AutoExposureSettings vaultAutoExposure()
{
    auto exposure = Blocks::AutoExposureSettings {};
    exposure.enabled = true;
    exposure.key = 0.18f;
    exposure.minLuminance = 0.01f;
    exposure.maxLuminance = 8.f;
    exposure.brighteningSpeed = 2.f;
    exposure.darkeningSpeed = 1.f;
    return exposure;
}

// Cool shadows and warm highlights, as tungsten spots in a dark room look on
// film: a little blue lifted into the blacks, the whites pushed warm, a
// touch more contrast and a touch less saturation.
Blocks::ColourGradingSettings nightGrading()
{
    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.f, 0.006f, 0.018f};
    grading.gamma = {1.f, 1.f, 1.02f};
    grading.gain = {1.03f, 1.f, 0.95f};
    grading.saturation = 0.92f;
    grading.contrast = 1.08f;
    return grading;
}

// A halo round the neon letters and the ceiling panel, well above the
// spot-lit exhibits, so only the emitters glow.
Blocks::BloomSettings vaultBloom(VaultQuality quality)
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.3f;
    bloom.radius = 1.f;
    bloom.mipCount = quality == VaultQuality::Full ? 5 : 4;
    bloom.threshold = 6.f;
    bloom.softKnee = 0.5f;
    return bloom;
}

// Dust in the air, enough to show every spot's beam where the camera looks
// across it without fogging the room: the march ends past the far wall.
Blocks::LightShaftSettings vaultLightShafts(VaultQuality quality)
{
    auto shafts = Blocks::LightShaftSettings {};
    shafts.enabled = true;
    shafts.density = 0.1f;
    shafts.anisotropy = 0.6f;
    shafts.intensity = 2.f;
    shafts.steps = quality == VaultQuality::Full ? 32 : 20;
    shafts.maxDistance = 12.f;
    return shafts;
}

// A 50 mm lens at f/4: the room behind an exhibit softens a little, never
// more than a few pixels. The view focuses it on the exhibit in the middle
// of the picture.
Blocks::DepthOfFieldSettings vaultDepthOfField()
{
    auto focus = Blocks::DepthOfFieldSettings {};
    focus.enabled = true;
    focus.focalLength = 0.05f;
    focus.fNumber = 4.f;
    focus.maxRadiusPixels = 6.f;
    return focus;
}

ShadowSettings vaultShadows(VaultQuality quality)
{
    auto shadows = ShadowSettings {};
    shadows.enabled = true;
    shadows.spotMapSize = quality == VaultQuality::Full ? 2048 : 1024;
    shadows.pointMapSize = quality == VaultQuality::Full ? 512 : 256;
    return shadows;
}
} // namespace

std::string_view qualityName(VaultQuality quality)
{
    return quality == VaultQuality::Full ? "full" : "reduced";
}

VaultQuality qualityForThisDevice()
{
    if (Platform::isWeb() || Platform::isIOS() || Platform::isAndroid())
        return VaultQuality::Reduced;

    if (drawsOnSoftwareRasteriser())
        return VaultQuality::Reduced;

    return VaultQuality::Full;
}

RenderOptions makeVaultOptions(VaultQuality quality)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = vaultTonemapper;
    options.exposure = exposureCompensation;
    options.environmentIntensity = environmentIntensity;
    options.showSky = false;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    options.multiscatterSpecular = true;
    options.shadows = vaultShadows(quality);
    options.bloom = vaultBloom(quality);
    options.temporalAntialiasing.enabled = true;
    options.autoExposure = vaultAutoExposure();
    options.colourGrading = nightGrading();
    enableRayTracedEffects(options, quality);
    return options;
}

void enableRayTracedEffects(RenderOptions& options, VaultQuality quality)
{
    options.rtReflections = true;
    options.rtShadows = true;
    options.rtAo = true;
    options.rtAoRadius = 0.5f;
    options.rayTracingTier = Blocks::makeRayTracingTier(
        quality == VaultQuality::Full ? Blocks::RayTracingProfile::Full
                                      : Blocks::RayTracingProfile::Reduced);
    options.lightShafts = vaultLightShafts(quality);
    options.depthOfField = vaultDepthOfField();
}

RenderOptions makeStillVaultOptions(VaultQuality quality)
{
    auto options = makeVaultOptions(quality);
    options.temporalAntialiasing.enabled = false;
    options.autoExposure.enabled = false;
    options.depthOfField.enabled = false;
    options.exposure = stillExposure;
    return options;
}

EnvironmentLighting makeVaultEnvironment(const EnvironmentSettings& settings)
{
    constexpr auto towardsMoon = Vec3 {0.3f, 0.6f, 0.75f};
    return EnvironmentLighting::fromHdr(makeNightEnvironment(towardsMoon), settings);
}
} // namespace VaultDemo
