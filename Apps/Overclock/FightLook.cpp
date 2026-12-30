#include "FightLook.h"

#include "FightMoves.h"

#include <algorithm>
#include <cmath>

namespace OverclockDemo
{
namespace
{
bool isLightQuality(OverclockQuality quality)
{
    return quality == OverclockQuality::Performance;
}

ShadowSettings lampShadows(OverclockQuality quality)
{
    auto shadows = ShadowSettings {};
    shadows.enabled = true;
    shadows.spotMapSize = isLightQuality(quality)             ? 1024
                          : quality == OverclockQuality::High ? 1536
                                                              : 3072;
    return shadows;
}

// What sets the fighters on the road.
Blocks::ScreenOcclusionSettings fightOcclusion(OverclockQuality quality)
{
    auto occlusion = Blocks::ScreenOcclusionSettings {};
    occlusion.enabled = !isLightQuality(quality);
    occlusion.radius = 0.8f;
    occlusion.intensity = 1.3f;
    occlusion.contactDistance = 0.28f;
    occlusion.contactIntensity = 2.5f;
    // Most of the lamps have no shadow map.
    occlusion.contactOnDirectLight = 3.f;
    return occlusion;
}

// Narrow, so that a cut between the lamps and the dark end of the street does
// not pump.
Blocks::AutoExposureSettings nightExposure()
{
    auto exposure = Blocks::AutoExposureSettings {};
    exposure.enabled = true;
    exposure.key = 0.13f;
    exposure.minLuminance = 0.035f;
    exposure.maxLuminance = 0.11f;
    return exposure;
}

Blocks::BloomSettings lampBloom(OverclockQuality quality)
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.07f;
    bloom.mipCount = isLightQuality(quality) ? 5 : 6;
    bloom.threshold = 1.5f;
    bloom.softKnee = 0.6f;
    return bloom;
}

// Blue in the shade against the lamps' warmth.
Blocks::ColourGradingSettings blueHourGrade()
{
    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.f, 0.001f, 0.006f};
    grading.gain = {1.02f, 1.f, 1.f};
    grading.saturation = 1.03f;
    grading.contrast = 1.06f;
    return grading;
}

Blocks::LensSettings cinemaLens()
{
    auto lens = Blocks::LensSettings {};
    lens.enabled = true;
    lens.vignette = 0.28f;
    lens.chromaticAberration = 0.0005f;
    lens.grain = 0.014f;
    lens.grainSize = 1.4f;
    return lens;
}

float distanceFromFight(const Vec3& place)
{
    return length(Vec3 {place.x, 0.f, place.z});
}

Vector<Marker>
    nearestMarkers(const Model& model, std::string_view prefix, int wanted)
{
    auto markers = findMarkersWithPrefix(model, prefix);
    std::sort(
        markers.begin(),
        markers.end(),
        [](const Marker& a, const Marker& b)
        { return distanceFromFight(a.position) < distanceFromFight(b.position); });

    while (markers.size() > wanted)
        markers.pop_back();

    return markers;
}

PunctualLight
    lampAt(const Vec3& place, const Vec3& colour, float candela, float range)
{
    auto light = makePointLight(place, candela);
    light.colour = colour;
    light.range = range;
    light.castsShadows = false;
    return light;
}

// A paper lamp's light, as a cone wide enough for the fronts of the houses,
// which can have a shadow map for a sixth of what a point light's takes.
PunctualLight shadowedLampAt(const Vec3& place, const Vec3& colour, float candela)
{
    constexpr auto lampWidth = 0.45f;
    // Out of its own shade, which would keep the light in.
    constexpr auto shadeDepth = 0.55f;
    auto light = makeSpotLight(place - Vec3 {0.f, shadeDepth, 0.f},
                               place - Vec3 {0.f, 2.f, 0.f},
                               candela,
                               0.7f,
                               1.32f);
    light.colour = colour;
    light.range = 22.f;
    light.size = lampWidth;
    return light;
}

// Warm and from high beside the fight, as if from a window: what models the
// fighters, and lays their shadows on the road.
PunctualLight fightKey()
{
    auto light =
        makeSpotLight({-5.2f, 6.2f, 2.2f}, {0.f, 0.7f, 0.f}, 170.f, 0.3f, 0.62f);
    light.colour = {1.f, 0.76f, 0.5f};
    light.range = 20.f;
    light.size = 0.35f;
    return light;
}

// Cool, large and soft from the other side: it parts them from the dark.
PunctualLight fightRim()
{
    auto light =
        makeRectLight({4.9f, 5.6f, -2.5f}, {0.f, 1.2f, 0.f}, 3.6f, 2.4f, 95.f);
    light.colour = {0.4f, 0.64f, 1.f};
    light.range = 14.f;
    light.castsShadows = false;
    return light;
}

// Low and nearly white, from where Vesper looks: it reaches her face, which
// the key and the rim leave in the shade of her brow.
PunctualLight faceFill()
{
    auto light =
        makeSpotLight({1.9f, 2.5f, -3.6f}, {0.f, 1.45f, 0.9f}, 48.f, 0.12f, 0.42f);
    light.colour = {1.f, 0.86f, 0.74f};
    light.range = 9.f;
    light.castsShadows = false;
    return light;
}
// Up at the east wall from down the street: whoever is thrown into it would be
// a silhouette against the plaster.
PunctualLight eastWallFill()
{
    auto light =
        makeSpotLight({0.4f, 4.6f, 5.6f}, {5.6f, 2.6f, 0.f}, 210.f, 0.2f, 0.5f);
    light.colour = {1.f, 0.88f, 0.74f};
    light.range = 12.f;
    light.castsShadows = false;
    return light;
}
} // namespace

OverclockQuality overclockQualityForThisDevice()
{
    return qualityForThisDevice() == DeviceQuality::Reduced
               ? OverclockQuality::Performance
               : OverclockQuality::High;
}

double overclockPixelBudget(OverclockQuality quality)
{
    if (qualityForThisDevice() == DeviceQuality::Reduced)
        return renderPixelBudgetFor(DeviceQuality::Reduced);

    if (quality == OverclockQuality::Ultra)
        return 2560.0 * 1440.0;

    return quality == OverclockQuality::High ? 1920.0 * 1080.0 : 1600.0 * 900.0;
}

RenderOptions makeFightOptions(OverclockQuality quality)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.exposure = 0.62f;
    options.showSky = true;
    options.environmentIntensity = 0.7f;
    options.multiscatterSpecular = true;
    options.specularAntialiasing = SpecularAntialiasing {};
    options.lightCutoff = 0.01f;
    options.shadows = lampShadows(quality);
    options.screenOcclusion = fightOcclusion(quality);
    options.bloom = lampBloom(quality);
    options.temporalAntialiasing.enabled = true;
    options.temporalAntialiasing.sharpness = 0.5f;
    options.autoExposure = nightExposure();
    options.colourGrading = blueHourGrade();
    options.lens = cinemaLens();
    options.motionBlur.enabled = true;
    options.motionBlur.samples = isLightQuality(quality)             ? 10
                                 : quality == OverclockQuality::High ? 14
                                                                     : 18;
    options.fog.enabled = true;
    options.fog.haze.start = 8.f;
    options.fog.haze.density = 0.008f;
    options.fog.haze.heightFalloff = 0.09f;
    // Puddles alone, which lie on level ground: a wetness would soak the walls
    // and the fighters too.
    options.wetness.puddles = 0.5f;
    options.wetness.puddleSpacing = 2.6f;
    return options;
}

Blocks::AtmosphereSettings blueHourSky()
{
    auto sky = Blocks::AtmosphereSettings {};
    sky.towardSun = normalize(Vec3 {0.25f, -0.075f, -0.96f});
    sky.moonIlluminance = {};
    sky.turbidity = 2.f;
    // Red cut: a low sun alone leaves a narrow street purple.
    sky.ozoneDensity = 1.f;
    sky.sunIlluminance = {11.f, 25.f, 38.f};
    sky.overcast = 0.2f;
    sky.starRadiance = 0.f;

    // As bright overhead as wanted, however far below the horizon the sun is.
    constexpr auto overhead = 0.34f;
    auto blue = Blocks::Atmosphere {sky}.getRadiance({0.f, 1.f, 0.f}).z;
    sky.sunIlluminance = sky.sunIlluminance * (overhead / blue);
    return sky;
}

void mistUnder(RenderOptions& options, const Blocks::Atmosphere& atmosphere)
{
    constexpr auto height = 0.12f;
    auto northAndSouth =
        atmosphere.getRadiance(normalize(Vec3 {0.f, height, -1.f}))
        + atmosphere.getRadiance(normalize(Vec3 {0.f, height, 1.f}));
    // The horizon is greener than the sky that lights the street's air.
    constexpr auto blueness = Vec3 {0.4f, 0.85f, 1.2f};
    constexpr auto lampGlow = Vec3 {0.005f, 0.007f, 0.008f};
    auto air = Vec3 {northAndSouth.x * blueness.x,
                     northAndSouth.y * blueness.y,
                     northAndSouth.z * blueness.z};
    options.fog.haze.colour = air * 0.22f + lampGlow;
}

ReflectionProbeSettings streetReflections(OverclockQuality quality)
{
    return {
        .position = {0.f, 2.6f, 0.f},
        .roomBounds = {.minimum = {-6.f, 0.f, -30.f}, .maximum = {6.f, 18.f, 30.f}},
        .size = isLightQuality(quality) ? 256 : 512,
        .radianceClamp = 10.f};
}

Vector<PunctualLight> streetLights(const Model& model, OverclockQuality quality)
{
    constexpr auto paperGlow = Vec3 {1.f, 0.68f, 0.38f};
    constexpr auto doorGlow = Vec3 {1.f, 0.78f, 0.5f};
    constexpr auto shopGlow = Vec3 {1.f, 0.82f, 0.6f};

    auto isLight = isLightQuality(quality);
    auto shadowed = isLight ? 2 : quality == OverclockQuality::High ? 3 : 4;
    // The key first: only the first four spot lights have shadow maps.
    auto lights = Vector<PunctualLight> {fightKey()};

    auto lamps = isLight ? 6 : quality == OverclockQuality::High ? 12 : 14;

    for (const auto& lamp: nearestMarkers(model, "LampLight_", lamps))
    {
        if (lights.size() < shadowed)
            lights.add(shadowedLampAt(lamp.position, paperGlow, 62.f));
        else
            lights.add(lampAt(lamp.position, paperGlow, 34.f, 15.f));
    }

    for (const auto& lamp: nearestMarkers(model, "DoorLight_", isLight ? 2 : 6))
        lights.add(lampAt(lamp.position + lamp.rotation * Vec3 {0.f, 0.f, 0.25f},
                          doorGlow,
                          9.f,
                          6.f));

    for (const auto& lamp: nearestMarkers(model, "ShopLight_", isLight ? 0 : 4))
        lights.add(lampAt(lamp.position, shopGlow, 12.f, 9.f));

    lights.add(fightRim());
    lights.add(faceFill());
    lights.add(eastWallFill());
    return lights;
}

Vector<PunctualLight> lightsUnderTheCircuit()
{
    return {fightKey(), fightRim(), faceFill()};
}

bool isStreetHidden(double seconds)
{
    auto wipe = circuitWipeAt(seconds);
    return wipe.reach >= 1.f && !wipe.streetInside;
}

Blocks::CircuitWorldSettings circuitLook()
{
    auto look = Blocks::CircuitWorldSettings {};
    look.wipeCentre = {0.f, 1.2f, 0.f};
    look.focusCentre = look.wipeCentre;
    look.focusRadius = 2.8f;
    look.contourFloor = 0.f;
    look.fadeDistance = 22.f;
    look.pulsePeriod = 6.f;
    static_assert(static_cast<int>(loopSeconds) % 6 == 0);
    return look;
}

void showCircuitAt(Blocks::CircuitWorldSettings& settings,
                   double seconds,
                   const Vec3& eye)
{
    auto wipe = circuitWipeAt(seconds);
    settings.wipeInverted = wipe.streetInside;
    settings.wipeRadius = wipe.reach * settings.coveringRadius(eye);
    settings.timeSeconds = static_cast<float>(loopTime(seconds));
}

Vector<Blocks::CircuitTint> fighterTintsAt(double seconds)
{
    constexpr auto hipHeight = 0.95f;
    constexpr auto below = 0.6f;
    constexpr auto above = 0.6f;
    constexpr auto vesperGlow = Vec3 {1.f, 0.5f, 0.1f};
    constexpr auto wardenGlow = Vec3 {0.42f, 0.2f, 1.f};

    static_assert(fighterCount <= Blocks::CircuitWorldSettings::maxTints);

    auto moment = fightAt(seconds);
    auto tints = Vector<Blocks::CircuitTint> {};

    for (int i = 0; i < fighterCount; ++i)
    {
        const auto& placement = moment.characters[i].placement;
        auto tilt = Quat::fromAxisAngle({0.f, 1.f, 0.f}, placement.heading)
                    * Quat::fromAxisAngle({1.f, 0.f, 0.f}, placement.pitch);
        auto up = tilt * Vec3 {0.f, 1.f, 0.f};
        auto hips = placement.position + Vec3 {0.f, hipHeight, 0.f};
        auto isVesper = i == vesper;
        tints.add({.from = hips - up * below,
                   .to = hips + up * above,
                   .radius = isVesper ? 0.8f : 0.9f,
                   .colour = isVesper ? vesperGlow : wardenGlow,
                   .brightness = isVesper ? 1.9f : 0.75f});
    }

    return tints;
}

void setLens(RenderOptions& options, const CameraShot& shot, float pictureHeight)
{
    constexpr auto widestBlur = 0.012f;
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

SceneCamera framedFor(SceneCamera camera, float width, float height)
{
    if (width > 0.f && width < height)
        camera.verticalFov =
            2.f * std::atan(std::tan(0.5f * camera.verticalFov) * height / width);

    return camera;
}

void setShutter(RenderOptions& options, float frameSeconds, float pictureHeight)
{
    constexpr auto shutterSeconds = 1.f / 60.f;
    constexpr auto longestStreak = 0.04f;
    auto& blur = options.motionBlur;
    blur.shutterFraction =
        std::clamp(shutterSeconds / std::max(frameSeconds, 1e-3f), 0.f, 1.f);
    blur.maxLengthPixels = longestStreak * pictureHeight;
}
} // namespace OverclockDemo
