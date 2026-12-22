#include "TempleLook.h"

namespace SunkenTempleDemo
{
namespace
{
constexpr auto ambientOcclusionRadius = 0.8f;
constexpr auto glyphBrightnessAtNight = 1.2f;

// Traced glyphs shine more than their average, whose dark gaps would dull
// them on the water.
constexpr auto reflectedGlow = 4.f;

// A film's night: enough moon to read the stone by.
constexpr auto moonlightScale = 2.5f;
constexpr auto nightGlowScale = 2.f;

// The mushrooms and the night flowers: next to nothing by day.
constexpr auto plantGlowByDay = 0.4f;
constexpr auto plantGlowAtNight = 2.2f;

// Puddles and the pool mirror the scene. Wet stone, rougher than this, shines
// with the sky alone: its traced reflection is the dark of the crowns, smeared
// along the paving by the denoiser.
constexpr auto roughestMirror = 0.2f;

// About the share of a card of leaves that is leaf, along each side.
constexpr auto leafCoverPerSide = 0.75f;

float smoothStep(float from, float to, float value)
{
    auto share = std::clamp((value - from) / (to - from), 0.f, 1.f);
    return share * share * (3.f - 2.f * share);
}

// 0 under an open sky to 1 when the storm has closed it.
float stormShareOf(const TempleMoment& moment)
{
    return smoothStep(0.55f, 1.f, moment.overcast);
}

// 1 while the sun stands low in the open.
float goldenShareOf(const TempleMoment& moment)
{
    constexpr auto goldenHeight = 0.2f;
    constexpr auto goldenReach = 0.42f;
    auto from = std::abs(moment.towardSun.y - goldenHeight) / goldenReach;
    return std::max(1.f - from * from, 0.f)
           * smoothStep(-0.05f, 0.06f, moment.towardSun.y)
           * (1.f - moment.overcast * moment.overcast);
}

Blocks::AutoExposureSettings templeAutoExposure()
{
    auto exposure = Blocks::AutoExposureSettings {};
    exposure.enabled = true;
    exposure.key = 0.18f;
    exposure.minLuminance = 0.022f;
    exposure.maxLuminance = 8.f;
    exposure.brighteningSpeed = 2.f;
    exposure.darkeningSpeed = 1.4f;
    return exposure;
}

// Teal shadows under warm highlights.
Blocks::ColourGradingSettings templeGrading()
{
    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.f, 0.004f, 0.008f};
    grading.gamma = {1.f, 1.f, 1.01f};
    grading.gain = {1.03f, 1.f, 0.96f};
    grading.saturation = 1.14f;
    grading.contrast = 1.08f;
    return grading;
}

Blocks::BloomSettings templeBloom(DeviceQuality quality)
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.25f;
    bloom.radius = 1.f;
    bloom.mipCount = quality == DeviceQuality::Full ? 6 : 4;
    bloom.threshold = 3.f;
    bloom.softKnee = 0.6f;
    return bloom;
}

Blocks::LightShaftSettings templeShafts(DeviceQuality quality)
{
    auto shafts = Blocks::LightShaftSettings {};
    shafts.enabled = true;
    shafts.anisotropy = 0.45f;
    shafts.intensity = 1.8f;
    shafts.steps = quality == DeviceQuality::Full ? 32 : 16;
    shafts.smooth = quality != DeviceQuality::Full;
    shafts.maxDistance = 45.f;
    // The dip looks away from the sun as often as toward it.
    shafts.underWater = {.density = 14.f, .anisotropy = 0.35f, .contrast = 0.6f};
    return shafts;
}

// The view sets the focus: on what the flight looks at.
Blocks::DepthOfFieldSettings templeDepthOfField()
{
    auto focus = Blocks::DepthOfFieldSettings {};
    focus.focalLength = 0.05f;
    focus.fNumber = 2.8f;
    focus.maxRadiusPixels = 7.f;
    return focus;
}

ShadowSettings templeShadows(DeviceQuality quality)
{
    auto shadows = ShadowSettings {};
    shadows.enabled = true;
    shadows.cascadeCount = quality == DeviceQuality::Full ? 4 : 3;
    shadows.directionalMapSize = quality == DeviceQuality::Full ? 2048 : 1024;
    shadows.maxDistance = 60.f;
    shadows.farCascadeInterval = 2;
    shadows.pointFacesPerFrame = 2;
    return shadows;
}

// A desktop without ray queries is an older one: High's photons would take it
// half the frame, and Low's blur away the webs of light.
Blocks::RippleQuality causticsQualityFor(DeviceQuality quality)
{
    if (quality != DeviceQuality::Full)
        return Blocks::RippleQuality::Low;

    return GPU::Device::shared().supportsRayQueries()
               ? Blocks::RippleQuality::High
               : Blocks::RippleQuality::Medium;
}

// Clear jade water: red goes in the first metre, the deep end glows green.
WaterSurface templeWater(DeviceQuality quality, const Pool& pool)
{
    auto water = WaterSurface {};
    water.enabled = true;
    water.origin = pool.origin;
    water.size = pool.size;
    water.level = pool.level;
    water.depth = pool.depth;
    water.absorption = {0.42f, 0.085f, 0.10f};
    water.scattering = {0.006f, 0.030f, 0.027f};
    // Seen from across a courtyard, ripples as steep as water's hardly show.
    water.rippleSteepness = 2.5f;
    water.caustics = 1.4f;
    water.mirroredCaustics = 4.f;
    water.foam = 0.35f;
    water.foamDepth = 0.05f;
    water.wind.longestWave = 0.8f;
    water.wind.direction = windHeading;
    water.motes = 1.f;
    // Within the clearance --check-flight holds the flight to.
    water.lensDistance = 0.3f;
    water.causticsQuality = causticsQualityFor(quality);
    return water;
}

const Node* nodeCalled(const Model& model, std::string_view name)
{
    auto index = findNode(model, name);
    return index >= 0 ? &model.nodes[index] : nullptr;
}

float numberIn(const Extras& extras, const char* group, const char* key, float other)
{
    const auto* found = extras.find(group);

    if (found == nullptr)
        return other;

    auto inner = Extras {};
    inner.json = *found;
    return static_cast<float>(inner.getNumber(key).value_or(other));
}
} // namespace

std::string templeAsset()
{
#ifdef SUNKEN_TEMPLE_LIGHT_ASSET
    return "SunkenTempleLight.glb";
#else
    return "SunkenTemple.glb";
#endif
}

bool Pool::contains(const Vec3& point) const
{
    return point.x > origin.x && point.x < origin.x + size.x && point.z > origin.y
           && point.z < origin.y + size.y;
}

Pool findPool(const Model& model)
{
    auto pool = Pool {};
    const auto* node = nodeCalled(model, "WaterSurface");

    if (node == nullptr)
        return pool;

    const auto& centre = node->local.translation;
    pool.size = {numberIn(node->extras, "eacpPool", "width", pool.size.x),
                 numberIn(node->extras, "eacpPool", "length", pool.size.y)};
    pool.origin = {centre.x - 0.5f * pool.size.x, centre.z - 0.5f * pool.size.y};
    pool.level = centre.y;
    pool.depth = numberIn(node->extras, "eacpPool", "depth", pool.depth);
    return pool;
}

WaterfallMouth findWaterfallMouth(const Model& model)
{
    auto mouth = WaterfallMouth {};

    if (const auto* node = nodeCalled(model, "WaterfallSource"))
    {
        mouth.lip = node->local.translation;
        mouth.width = numberIn(node->extras, "eacpWaterfall", "width", mouth.width);
    }

    return mouth;
}

Array<Vec3, 2> findBraziers(const Model& model)
{
    auto places =
        Array<Vec3, 2> {Vec3 {-5.7f, 2.25f, -8.75f}, Vec3 {5.7f, 2.25f, -8.75f}};
    constexpr auto names = Array<const char*, 2> {"BrazierLeft", "BrazierRight"};

    for (int i = 0; i < 2; ++i)
        if (const auto* node = nodeCalled(model, names[i]))
            places[i] = node->local.translation;

    return places;
}

static Vector<int> tracedCrowns(const GpuModel& gpuModel, const Model& model)
{
    const auto& sources = gpuModel.traceGeometry.sourceMaterials;
    auto crowns = Vector<int> {};

    for (int i = 0; i < sources.size(); ++i)
        if (sources[i] >= 0 && model.materials[sources[i]].name == "Foliage")
            crowns.add(i);

    return crowns;
}

void darkenReflectedStone(GpuModel& gpuModel)
{
    auto& traced = gpuModel.traceGeometry;

    for (int i = 0; i < traced.materials.size(); ++i)
    {
        if (traced.sourceMaterials[i] < 0)
            continue;

        const auto& source = gpuModel.materials[traced.sourceMaterials[i]];
        traced.materials[i].metallic = source.metallicFactor;
        traced.materials[i].roughness = source.roughnessFactor;
    }
}

void openCrownsToReflections(GpuModel& gpuModel, const Model& model)
{
    auto& meshes = gpuModel.traceGeometry.scene.meshes;
    auto next = 0;

    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
        {
            auto& traced = meshes[next++];

            if (primitive.materialIndex < 0
                || model.materials[primitive.materialIndex].name != "Foliage")
                continue;

            auto opened = Blocks::TraceMesh {};

            for (int i = 0; i + 2 < traced.indices.size(); i += 3)
            {
                auto corner = [&](int k)
                { return traced.positions[traced.indices[i + k]]; };
                auto centre = (corner(0) + corner(1) + corner(2)) * (1.f / 3.f);

                for (int k = 0; k < 3; ++k)
                {
                    opened.indices.add(
                        static_cast<std::uint32_t>(opened.positions.size()));
                    opened.positions.add(lerp(centre, corner(k), leafCoverPerSide));
                }
            }

            traced = std::move(opened);
        }

    for (auto crown: tracedCrowns(gpuModel, model))
        gpuModel.traceGeometry.materials[crown].coverage = 1.f;
}

ReflectedHaze::ReflectedHaze(const GpuModel& gpuModel, const Model& model)
    : crowns(tracedCrowns(gpuModel, model))
{
}

void ReflectedHaze::apply(GpuModel& gpuModel, const RenderOptions& options) const
{
    constexpr auto metresOfHaze = 18.f;
    const auto& haze = options.fog.haze;
    auto share =
        options.fog.enabled ? 1.f - std::exp(-haze.density * metresOfHaze) : 0.f;

    for (auto crown: crowns)
        gpuModel.traceGeometry.materials[crown].emissive = haze.colour * share;
}

GlyphGlow::GlyphGlow(const GpuModel& gpuModel, const Model& model)
{
    for (int i = 0; i < gpuModel.materials.size(); ++i)
        if (const auto& full = gpuModel.materials[i].emissiveFactor;
            full.x + full.y + full.z > 0.f)
            glows.add({i, full, model.materials[i].name == "PlantGlow"});
}

void GlyphGlow::apply(GpuModel& gpuModel, const TempleMoment& moment) const
{
    auto brightnessOf = [&](const Glow& glow)
    {
        return glow.isPlant
                   ? std::lerp(plantGlowByDay, plantGlowAtNight, moment.glow)
                   : std::lerp(0.5f, glyphBrightnessAtNight, moment.glow);
    };

    for (const auto& glow: glows)
        setEmissiveFactor(
            gpuModel, glow.material, glow.full * brightnessOf(glow), reflectedGlow);
}

RenderOptions makeTempleOptions(DeviceQuality quality, const Pool& pool)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.showSky = true;
    options.multiscatterSpecular = true;
    options.shadows = templeShadows(quality);
    options.bloom = templeBloom(quality);
    options.temporalAntialiasing.enabled = true;
    options.temporalAntialiasing.sharpness = 0.6f;
    options.autoExposure = templeAutoExposure();
    options.colourGrading = templeGrading();
    options.lightShafts = templeShafts(quality);
    options.depthOfField = templeDepthOfField();
    options.waterSurface = templeWater(quality, pool);
    options.fog.enabled = true;
    options.fog.haze.start = 4.f;
    options.fog.haze.heightFalloff = 0.16f;
    options.fog.haze.sunExponent = 8.f;
    enableRayTracedLighting(options, quality, ambientOcclusionRadius);
    options.rayTracingTier.reflectionRoughnessCutoff = roughestMirror;

    if (quality == DeviceQuality::Full)
    {
        // Weathered stone and rippled water hide a coarser trace.
        options.rayTracingTier.resolutionScale = 0.7f;
        options.rayTracingTier.softLightingScale = 0.6f;
        options.rayTracingTier.overlayScale = 0.6f;
        options.rayTracingTier.fewerPassesOnCoarserGrids = true;
    }

    return options;
}

// Gold while the sun stands low in the open, steel under the storm.
static Vec3 gainFor(const TempleMoment& moment)
{
    constexpr auto even = Vec3 {1.01f, 1.f, 0.99f};
    constexpr auto dawnGold = Vec3 {1.09f, 1.f, 0.86f};
    // The setting sun is seen itself, and colours enough.
    constexpr auto duskGold = Vec3 {0.98f, 1.f, 1.02f};
    constexpr auto steel = Vec3 {0.90f, 0.99f, 1.07f};
    const auto& gold = moment.towardSun.z < 0.f ? duskGold : dawnGold;
    auto open = 1.f - moment.overcast * moment.overcast;
    return lerp(lerp(steel, even, open), gold, goldenShareOf(moment));
}

void applyMoment(RenderOptions& options, const TempleMoment& moment)
{
    auto storm = stormShareOf(moment);
    auto golden = goldenShareOf(moment);

    options.waterSurface.wind.strength = std::lerp(0.018f, 0.1f, moment.wind);

    // The storm's mist hangs among the trees and stands the guardian out
    // against them.
    options.fog.haze.start = std::lerp(9.f, 17.f, storm);
    options.fog.haze.density =
        std::lerp(std::lerp(0.002f, 0.016f, moment.mist), 0.03f, storm);
    options.fog.haze.heightFalloff = std::lerp(0.16f, 0.05f, storm);
    options.lightShafts.density = std::lerp(0.004f, 0.018f, moment.mist);
    options.wetness.wetness = moment.wetness;
    options.wetness.puddles = moment.puddles;
    // Rings all over them would leave the puddles nothing to mirror.
    options.wetness.rain = 0.3f * moment.rain;
    options.exposure = moment.exposure;
    options.colourGrading.gain = gainFor(moment);
    options.colourGrading.contrast = std::lerp(1.13f, 1.18f, storm);
    options.colourGrading.saturation = std::lerp(1.12f, 0.98f, storm);

    // Cool shadows under the gold.
    options.colourGrading.lift =
        lerp(Vec3 {0.f, 0.004f, 0.008f}, Vec3 {-0.004f, 0.004f, 0.016f}, golden);
}

void applySkyToMist(RenderOptions& options, const Blocks::Atmosphere& atmosphere)
{
    constexpr auto headings = 6;
    constexpr auto elevation = 2.f;
    constexpr auto lightShare = 0.03f;
    auto horizon = Vec3 {};

    for (int i = 0; i < headings; ++i)
        horizon = horizon
                  + atmosphere.getRadiance(towardAzimuth(
                      360.f * static_cast<float>(i) / headings, elevation));

    options.fog.haze.colour = horizon * (1.f / headings);
    options.fog.haze.sunColour =
        atmosphere.getKeyLight().getIlluminance() * lightShare;
}

Blocks::AtmosphereSettings skyFor(const TempleMoment& moment,
                                  const Vec2& cloudOffset)
{
    auto sky = Blocks::AtmosphereSettings {};
    sky.towardSun = moment.towardSun;
    sky.towardMoon = moment.towardMoon;
    sky.turbidity = moment.turbidity;
    sky.overcast = moment.overcast;
    sky.moonIlluminance = sky.moonIlluminance * moonlightScale;
    sky.nightGlow = sky.nightGlow * nightGlowScale;
    sky.cloudOffset = cloudOffset;
    return sky;
}

Vec2 cloudDrift(const TempleMoment& moment, float seconds)
{
    // About a kilometre of cloud a minute in a gale.
    return windHeading * (std::lerp(0.02f, 0.14f, moment.wind) * seconds);
}

Blocks::RippleSettings makePoolRipples(DeviceQuality quality, const Pool& pool)
{
    return Blocks::makeRippleSettings(pool.origin,
                                      pool.size,
                                      quality == DeviceQuality::Full
                                          ? Blocks::RippleQuality::High
                                          : Blocks::RippleQuality::Low);
}
} // namespace SunkenTempleDemo
