#include "ConservatoryLook.h"

#include <algorithm>

namespace ConservatoryDemo
{
namespace
{
constexpr auto exposureCompensation = 0.5f;
constexpr auto environmentIntensity = 3.f;
constexpr auto temporalSharpness = 0.7f;
constexpr auto occlusionReach = 0.6f;
constexpr auto rayTracedPixelBudget = 1600.0 * 900.0;

// Lets a hanging lantern reach 20 m and a candle 5.5 m; the scene file gives
// its lights no range.
constexpr auto lightCutoffLux = 0.1f;

Blocks::AutoExposureSettings duskExposure()
{
    auto exposure = Blocks::AutoExposureSettings {};
    exposure.enabled = true;
    exposure.key = 0.18f;
    exposure.minLuminance = 0.02f;
    exposure.maxLuminance = 8.f;
    exposure.brighteningSpeed = 1.6f;
    exposure.darkeningSpeed = 1.f;
    return exposure;
}

// Cool shadows and warm highlights: the sky's blue in the blacks, the
// lanterns' amber in the whites.
Blocks::ColourGradingSettings blueHourGrading()
{
    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.f, 0.003f, 0.012f};
    grading.gamma = {0.99f, 1.f, 1.03f};
    grading.gain = {1.01f, 1.f, 0.98f};
    grading.saturation = 0.95f;
    grading.contrast = 1.07f;
    return grading;
}

// Only the lanterns' mantles, the doorway and the fireflies are past the
// threshold.
Blocks::BloomSettings lanternBloom(DeviceQuality quality)
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.05f;
    bloom.radius = 1.f;
    bloom.mipCount = quality == DeviceQuality::Full ? 6 : 4;
    bloom.threshold = 4.f;
    bloom.softKnee = 0.5f;
    return bloom;
}

Blocks::LightShaftSettings skyShafts(DeviceQuality quality)
{
    auto shafts = Blocks::LightShaftSettings {};
    shafts.enabled = true;
    shafts.density = 0.035f;
    shafts.anisotropy = 0.3f;
    shafts.intensity = 4.5f;
    shafts.steps = quality == DeviceQuality::Full ? 48 : 20;
    shafts.maxDistance = 30.f;
    return shafts;
}

// Humid air: the far end of the nave softens into the dusk.
Blocks::FogSettings humidAir()
{
    auto fog = Blocks::FogSettings {};
    fog.enabled = true;
    fog.haze.colour = {0.045f, 0.08f, 0.17f};
    fog.haze.start = 3.f;
    fog.haze.density = 0.007f;
    fog.haze.heightFalloff = 0.12f;
    fog.haze.baseHeight = 1.f;
    return fog;
}

Blocks::DepthOfFieldSettings portraitLens()
{
    auto focus = Blocks::DepthOfFieldSettings {};
    focus.enabled = true;
    focus.focalLength = 0.05f;
    focus.fNumber = 2.8f;
    focus.maxRadiusPixels = 9.f;
    return focus;
}

// A good portrait lens on fast film: noticed only when it is switched off.
Blocks::LensSettings portraitFinish()
{
    auto lens = Blocks::LensSettings {};
    lens.enabled = true;
    lens.vignette = 0.36f;
    lens.vignetteRoundness = 0.7f;
    lens.chromaticAberration = 0.0014f;
    lens.grain = 0.03f;
    lens.grainSize = 1.5f;
    lens.streaks.intensity = 0.22f;
    lens.streaks.points = 6;
    lens.streaks.length = 0.11f;
    lens.streaks.rotation = 0.26f;
    lens.streaks.threshold = 8.f;
    return lens;
}

// A sheltered pool stirred by its fountain: ripples a hand's width long and
// about a millimetre high. placeWater fits it to the scene.
Blocks::WaterSettings stirredPool()
{
    auto water = Blocks::WaterSettings {};
    water.enabled = true;
    water.waveHeight = 0.0009f;
    water.waveLength = 0.5f;
    water.waveSpeed = 0.5f;
    water.causticStrength = 1.f;
    water.causticFocus = 5.f;
    return water;
}

ShadowSettings duskShadows(DeviceQuality quality)
{
    auto full = quality == DeviceQuality::Full;
    auto shadows = ShadowSettings {};
    shadows.enabled = true;
    shadows.cascadeCount = full ? 4 : 3;
    shadows.directionalMapSize = full ? 2048 : 1024;
    shadows.pointMapSize = full ? 1024 : 256;
    shadows.maxDistance = 45.f;

    // The swaying lanterns and the wildlife touch every map every frame.
    if (!full)
    {
        shadows.farCascadeInterval = 4;
        shadows.pointFacesPerFrame = 3;
    }

    return shadows;
}
} // namespace

RenderOptions makeConservatoryOptions(DeviceQuality quality)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.exposure = exposureCompensation;
    options.environmentIntensity = environmentIntensity;
    options.showSky = true;
    options.multiscatterSpecular = true;
    options.lightCutoff = lightCutoffLux;
    options.shadows = duskShadows(quality);
    options.bloom = lanternBloom(quality);
    options.temporalAntialiasing.enabled = true;
    options.temporalAntialiasing.sharpness = temporalSharpness;
    options.autoExposure = duskExposure();
    options.colourGrading = blueHourGrading();
    options.lightShafts = skyShafts(quality);
    options.fog = humidAir();
    options.depthOfField = portraitLens();
    options.lens = portraitFinish();
    options.water = stirredPool();
    enableRayTracedLighting(options, quality, occlusionReach, true);

    if (quality == DeviceQuality::Full)
        options.rayTracingTier =
            Blocks::makeRayTracingTier(Blocks::RayTracingProfile::Balanced);

    return options;
}

double conservatoryPixelBudget(DeviceQuality quality, bool rayTraced)
{
    auto budget = renderPixelBudgetFor(quality);
    return rayTraced ? std::min(budget, rayTracedPixelBudget) : budget;
}

EnvironmentLighting makeConservatorySky()
{
    constexpr auto towardsSunset = Vec3 {-0.35f, 0.f, -1.f};
    return EnvironmentLighting::fromHdr(makeBlueHourEnvironment(towardsSunset));
}
} // namespace ConservatoryDemo
