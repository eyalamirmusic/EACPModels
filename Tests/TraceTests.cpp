#include "TraceScenes.h"

#include <EACPModelsBlocks/Focus/FocusMaths.h>
#include <EACPModelsBlocks/Volumetrics/LightShaftPrograms.h>
#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace nano;
using namespace TraceScenes;

namespace TraceTests
{
namespace
{
// What WebGPU promises every device, so a kernel inside these runs on any
// adapter without asking for more.
template <typename Kernel>
bool fitsWebGpuDefaultLimits()
{
    using eacp::GPU::BindingKind;

    auto kernel = Kernel {};
    const auto& reflection = kernel.reflection();
    auto countOf = [&](BindingKind kind)
    {
        return reflection.bindings.countIf([&](const auto& binding)
                                           { return binding.kind == kind; });
    };

    return countOf(BindingKind::StorageBuffer) <= 8
           && countOf(BindingKind::StorageTexture) <= 4
           && countOf(BindingKind::Texture) <= 16
           && reflection.workgroupSize.threadCount() <= 256
           && reflection.workgroupSize.x <= 256
           && reflection.threadgroupMemoryBytes <= 16384
           && reflection.uniformBlockSize <= 65536;
}
} // namespace
} // namespace TraceTests

using namespace TraceTests;

auto tNormals = test("Trace/theReferenceReportsWorldNormalsAndBarycentrics") = []
{
    auto scene = TraceScene {};
    scene.meshes.add(boxMesh());
    auto instance = TraceInstance {};
    instance.transform = Mat4::translation({0.f, 1.f, 0.f}) * Mat4::rotationY(0.5f)
                         * Mat4::scale(Vec3 {2.f, 1.f, 1.f});
    instance.id = 42;
    scene.instances.add(instance);

    auto ray = TraceRay {};
    ray.origin = {0.f, 5.f, 0.f};
    ray.direction = {0.f, -1.f, 0.f};
    auto hit = bruteForceClosest(scene, ray);

    check(hit.isHit());
    check(std::abs(hit.distance - 3.5f) < 1e-4f, "the top face at y = 1.5");
    check(hit.normal.y > 0.999f, "facing up");
    check(hit.instanceId() == 42);
    check(hit.u >= 0.f && hit.v >= 0.f && hit.u + hit.v <= 1.f);

    const auto& mesh = scene.meshes[0];
    auto corner = [&](int c)
    {
        auto index = static_cast<int>(mesh.indices[hit.triangleIndex() * 3 + c]);
        return transformPoint(instance.transform, mesh.positions[index]);
    };
    auto point =
        corner(0) * (1.f - hit.u - hit.v) + corner(1) * hit.u + corner(2) * hit.v;
    auto expected = ray.origin + ray.direction * hit.distance;
    check(length(point - expected) < 1e-4f, "u and v weight the second and third");

    auto side = TraceRay {};
    side.origin = {5.f, 1.f, 0.f};
    side.direction = {-1.f, 0.f, 0.f};
    auto sideHit = bruteForceClosest(scene, side);
    check(sideHit.isHit());
    auto frontFace = Vec3 {std::sin(0.5f), 0.f, std::cos(0.5f)};
    check(length(sideHit.normal - frontFace) < 1e-4f,
          "the stretched box's +z face, turned with it");
};

auto tReferenceMisses = test("Trace/theReferenceMissesWhereNothingIsHit") = []
{
    auto scene = mixedScene();
    auto ray = TraceRay {};
    ray.origin = {0.f, 6.f, 0.f};
    ray.direction = {0.f, -1.f, 0.f};
    check(bruteForceClosest(scene, ray).isHit());
    check(bruteForceVisibility(scene, ray) == 0.f);

    auto miss = bruteForceClosest(scene, ray, 8u);
    check(!miss.isHit() && miss.distance == -1.f && miss.triangle == -1.f
              && miss.instance == -1.f,
          "no instance carries bit 8");

    ray.tMax = -1.f;
    check(!bruteForceClosest(scene, ray).isHit(), "an inactive ray");
    check(bruteForceVisibility(scene, ray) == 1.f);
};

auto tLimits = test("Trace/kernelsFitWebGpuDefaultLimits") = []
{
    check(fitsWebGpuDefaultLimits<CameraRayKernel>());
    check(fitsWebGpuDefaultLimits<TemporalAccumulationKernel>());
    check(fitsWebGpuDefaultLimits<AtrousKernel>());
    check(fitsWebGpuDefaultLimits<SignalToTextureKernel>());
    check(fitsWebGpuDefaultLimits<TraceCompositeKernel>());
    check(fitsWebGpuDefaultLimits<GBufferSurfaceKernel>());
    check(fitsWebGpuDefaultLimits<HitSurfaceKernel>());
    check(fitsWebGpuDefaultLimits<OcclusionRayKernel>());
    check(fitsWebGpuDefaultLimits<ShadowRayKernel>());
    check(fitsWebGpuDefaultLimits<ReflectionRayKernel>());
    check(fitsWebGpuDefaultLimits<ReflectionShadingKernel>());
    check(fitsWebGpuDefaultLimits<GlobalIlluminationRayKernel>());
    check(fitsWebGpuDefaultLimits<GlobalIlluminationShadingKernel>());
    check(fitsWebGpuDefaultLimits<GlobalIlluminationResolveKernel>());
    check(fitsWebGpuDefaultLimits<VisibilityResolveKernel>());
    check(fitsWebGpuDefaultLimits<RadianceResolveKernel>());
    check(fitsWebGpuDefaultLimits<TraceUpsampleKernel>());
    check(fitsWebGpuDefaultLimits<TracedLightingComposeKernel>());
};

auto tCamera = test("Trace/cameraRaysCoverTheView") = []
{
    auto camera = TraceCamera::lookAt(
        {0.f, 0.f, 5.f}, {0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, 0.8f, 2.f);
    auto centre = camera.rayThrough(50, 25, 101, 51);
    check(length(centre.direction - Vec3 {0.f, 0.f, -1.f}) < 1e-5f);

    auto topLeft = camera.rayThrough(0, 0, 100, 50);
    check(topLeft.direction.x < 0.f && topLeft.direction.y > 0.f);
    check(std::abs(length(topLeft.direction) - 1.f) < 1e-5f);
};

auto tFromView = test("Trace/aViewMatrixGivesTheLookAtCamera") = []
{
    auto eye = Vec3 {2.f, 1.5f, 4.f};
    auto target = Vec3 {0.f, 0.5f, 0.f};
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto expected = TraceCamera::lookAt(eye, target, up, 0.7f, 1.5f);
    auto camera = TraceCamera::fromView(Mat4::lookAt(eye, target, up), 0.7f, 1.5f);

    check(length(camera.eye - expected.eye) < 1e-4f);
    check(length(camera.forward - expected.forward) < 1e-4f);
    check(length(camera.right - expected.right) < 1e-4f);
    check(length(camera.up - expected.up) < 1e-4f);
};

auto tRandom = test("TraceSampling/randomNumbersAreUnitAndVaried") = []
{
    auto sum = 0.f;
    auto inRange = true;
    constexpr auto count = 4096;

    for (int i = 0; i < count; ++i)
    {
        auto pair = traceRandomPair(static_cast<std::uint32_t>(i), 3, 7);
        inRange = inRange && pair.first >= 0.f && pair.first < 1.f
                  && pair.second >= 0.f && pair.second < 1.f;
        sum += pair.first + pair.second;
    }

    check(inRange);
    check(std::abs(sum / (2.f * count) - 0.5f) < 0.02f, "a mean near a half");

    auto stream = traceRandomPair(5, 3, 7, 1);
    auto main = traceRandomPair(5, 3, 7, 0);
    check(stream.first != main.first, "streams differ");
};

auto tFrame = test("TraceSampling/tangentFramesAreOrthonormal") = []
{
    auto random = std::mt19937 {11u};
    auto worst = 0.f;

    for (int i = 0; i < 500; ++i)
    {
        auto normal = normalize(randomPoint(random, 1.f) + Vec3 {0.f, 0.f, 1e-3f});
        auto frame = tangentFrameOf(normal);
        worst = std::max({worst,
                          std::abs(length(frame.tangent) - 1.f),
                          std::abs(length(frame.bitangent) - 1.f),
                          std::abs(dot(frame.tangent, normal)),
                          std::abs(dot(frame.bitangent, normal)),
                          std::abs(dot(frame.tangent, frame.bitangent))});

        auto local = Vec3 {0.3f, -0.2f, 0.9f};
        worst = std::max(worst, length(frame.toLocal(frame.toWorld(local)) - local));
    }

    check(worst < 1e-4f);
};

auto tCosine = test("TraceSampling/cosineSamplesCoverTheHemisphere") = []
{
    auto meanCosine = 0.f;
    auto allAbove = true;
    constexpr auto count = 4096;

    for (int i = 0; i < count; ++i)
    {
        auto pair = traceRandomPair(static_cast<std::uint32_t>(i), 0, 0);
        auto direction = sampleCosineHemisphere(pair.first, pair.second);
        allAbove = allAbove && direction.z >= 0.f
                   && std::abs(length(direction) - 1.f) < 1e-4f;
        meanCosine += direction.z;
    }

    check(allAbove);
    // The mean cosine of a cosine-weighted hemisphere is 2/3.
    check(std::abs(meanCosine / count - 2.f / 3.f) < 0.02f);
};

auto tGgx = test("TraceSampling/visibleNormalsFaceTheViewer") = []
{
    auto view = normalize(Vec3 {0.6f, 0.f, 0.8f});
    auto allValid = true;
    auto spreadSmooth = 0.f;
    auto spreadRough = 0.f;
    constexpr auto count = 1024;

    for (int i = 0; i < count; ++i)
    {
        auto pair = traceRandomPair(static_cast<std::uint32_t>(i), 1, 2);
        auto smooth = sampleGgxVisibleNormal(view, 0.05f, pair.first, pair.second);
        auto rough = sampleGgxVisibleNormal(view, 0.8f, pair.first, pair.second);
        allValid = allValid && smooth.z > 0.f && rough.z > 0.f
                   && dot(smooth, view) >= -1e-4f && dot(rough, view) >= -1e-4f
                   && std::abs(length(rough) - 1.f) < 1e-3f;
        spreadSmooth += 1.f - smooth.z;
        spreadRough += 1.f - rough.z;
    }

    check(allValid, "above the surface and facing the view");
    check(spreadSmooth < spreadRough * 0.2f,
          "a smooth surface stays near its normal");
};

auto tCone = test("TraceSampling/coneSamplesStayInsideTheCone") = []
{
    auto cosMax = std::cos(0.2f);
    auto inside = true;

    for (int i = 0; i < 1024; ++i)
    {
        auto pair = traceRandomPair(static_cast<std::uint32_t>(i), 0, 1);
        auto direction = sampleUniformCone(cosMax, pair.first, pair.second);
        inside = inside && direction.z >= cosMax - 1e-5f
                 && std::abs(length(direction) - 1.f) < 1e-4f;
    }

    check(inside);
};

auto tDisk = test("TraceSampling/diskSamplesStayInsideTheDisk") = []
{
    auto inside = true;
    auto farthest = 0.f;

    for (int i = 0; i < 1024; ++i)
    {
        auto pair = traceRandomPair(static_cast<std::uint32_t>(i), 0, 2);
        auto point = sampleConcentricDisk(pair.first, pair.second);
        auto radius = std::sqrt(point.x * point.x + point.y * point.y);
        inside = inside && radius <= 1.f + 1e-5f;
        farthest = std::max(farthest, radius);
    }

    check(inside);
    check(farthest > 0.9f, "the samples reach the rim");
};

auto tReflect = test("TraceSampling/reflectionMirrorsAboutTheNormal") = []
{
    auto reflected = reflectAbout(normalize(Vec3 {1.f, -1.f, 0.f}), {0.f, 1.f, 0.f});
    check(length(reflected - normalize(Vec3 {1.f, 1.f, 0.f})) < 1e-5f);
};

auto tTier = test("RayTracingTier/theWebTracesLess") = []
{
    check(chooseRayTracingProfile(true) == RayTracingProfile::Reduced);
    check(chooseRayTracingProfile(false) == RayTracingProfile::Full);

    auto full = makeRayTracingTier(RayTracingProfile::Full);
    auto reduced = makeRayTracingTier(RayTracingProfile::Reduced);
    check(full.resolutionScale == 1.f && full.bounces == 1);
    check(reduced.resolutionScale < full.resolutionScale);
    check(reduced.occlusionRaysPerPixel <= full.occlusionRaysPerPixel);
    check(reduced.reflectionRoughnessCutoff <= full.reflectionRoughnessCutoff);

    auto expected = makeRayTracingTier(chooseRayTracingProfile(isWebPlatform()));
    check(chooseRayTracingTier() == expected);
};

auto tGrid = test("RayTracingTier/theGridScalesWithTheTier") = []
{
    auto tier = RayTracingTier {};
    check(traceGridSize(1920, 1080, tier) == TraceGridSize {1920, 1080});

    tier.resolutionScale = 0.5f;
    check(traceGridSize(1920, 1080, tier) == TraceGridSize {960, 540});
    check(traceGridSize(1, 1, tier) == TraceGridSize {1, 1});
};

auto tCoarserGrids = test("RayTracingTier/occlusionAndTheOverlayTraceCoarser") = []
{
    auto settings = TracedLightingSettings {};
    settings.reflections = true;
    settings.occlusion = true;
    settings.tier = makeRayTracingTier(RayTracingProfile::Full);
    auto full = tracedLightingBytes({100, 50}, settings);
    check(tracedLightingBufferBytes({100, 50}, settings).softSurfaces == 0);

    settings.tier.softLightingScale = 0.5f;
    settings.tier.overlayScale = 0.5f;
    check(softLightingGrid({100, 50}, settings.tier) == TraceGridSize {50, 25});
    check(overlayGrid({100, 50}, settings.tier) == TraceGridSize {50, 25});

    auto parts = tracedLightingBufferBytes({100, 50}, settings);
    check(parts.softSurfaces == 50 * 25 * 32);
    check(parts.softOcclusionSignal == 50 * 25 * 16);
    check(parts.softBouncedSignal == 0);
    check(tracedLightingBytes({100, 50}, settings) < full);
};

auto tPhoneGrid = test("RayTracingTier/aReducedPhoneTracesAtHalfItsDrawable") = []
{
    auto reduced = makeRayTracingTier(RayTracingProfile::Reduced);
    auto grid = traceGridSize(3152, 1772, reduced);
    check(grid == TraceGridSize {1576, 886});
    check(fitTraceGrid(grid, reduced) == grid);
};

auto tFittedGrid = test("RayTracingTier/theGridFitsTheSmallestBinding") = []
{
    auto full = makeRayTracingTier(RayTracingProfile::Full);
    auto reduced = makeRayTracingTier(RayTracingProfile::Reduced);
    auto bytesOf = [](const TraceGridSize& grid, const RayTracingTier& tier)
    {
        return static_cast<std::int64_t>(grid.pixels())
               * largestTraceBytesPerPixel(tier);
    };

    check(largestTraceBytesPerPixel(full) == 3 * 32);

    auto small = TraceGridSize {1280, 720};
    check(fitTraceGrid(small, full) == small);

    auto reducedWeb = traceGridSize(1920, 1080, reduced);
    check(fitTraceGrid(reducedWeb, reduced) == reducedWeb);

    auto large = traceGridSize(3840, 2160, full);
    auto fitted = fitTraceGrid(large, full);
    check(bytesOf(large, full) > maxTraceBindingBytes);
    check(bytesOf(fitted, full) <= maxTraceBindingBytes);
    check(bytesOf(fitted, full) > maxTraceBindingBytes * 9 / 10);
    check(std::abs(static_cast<float>(fitted.width) / fitted.height - 16.f / 9.f)
          < 0.01f);
};

TracedLightingSettings everythingAt(RayTracingProfile profile)
{
    auto settings = TracedLightingSettings {};
    settings.reflections = true;
    settings.shadows = true;
    settings.occlusion = true;
    settings.tier = makeRayTracingTier(profile);
    return settings;
}

auto tMobileTier = test("RayTracingTier/aPhoneTracesWithinItsBudget") = []
{
    auto mobile = makeRayTracingTier(RayTracingProfile::Mobile);
    check(!mobile.occlusion && mobile.memoryBudgetBytes == mobileTraceMemoryBudget);
    check(makeRayTracingTier(RayTracingProfile::Full).memoryBudgetBytes == 0);
    check(makeRayTracingTier(RayTracingProfile::Reduced).memoryBudgetBytes == 0);
    check(!tracedSettingsWithinTier(everythingAt(RayTracingProfile::Mobile))
               .occlusion);

    auto settings = everythingAt(RayTracingProfile::Mobile);
    auto grid = tracedLightingGrid(1280, 720, settings);
    auto bytes = tracedLightingBytes(grid, settings);
    check(bytes <= mobileTraceMemoryBudget, "within the budget");
    check(bytes > mobileTraceMemoryBudget * 9 / 10, "using most of it");
    check(grid.width >= 320 && grid.width <= 640, "a quarter to half the width");
    check(std::abs(static_cast<float>(grid.width) / grid.height - 16.f / 9.f)
          < 0.01f);

    auto before = everythingAt(RayTracingProfile::Reduced);
    check(tracedLightingBytes({1576, 886}, before) > std::int64_t {800} << 20,
          "the old phone grid took over 800 MB");
};

auto tBudgetTooSmall =
    test("RayTracingTier/noTracingWhereTheBudgetHoldsTooLittle") = []
{
    auto settings = everythingAt(RayTracingProfile::Mobile);
    settings.tier.memoryBudgetBytes = std::int64_t {1} << 20;
    check(tracedLightingGrid(1280, 720, settings).pixels() == 0);

    auto small = tracedLightingGrid(64, 36, everythingAt(RayTracingProfile::Mobile));
    check(small == TraceGridSize {32, 18}, "a small grid within the budget stays");
};

auto tDesktopGrid = test("RayTracingTier/theDesktopGridIsUnbudgeted") = []
{
    auto settings = everythingAt(RayTracingProfile::Full);
    check(tracedLightingGrid(1280, 720, settings) == TraceGridSize {1280, 720});

    auto bindingLimited = fitTraceGrid({1920, 1080}, settings.tier);
    check(tracedLightingGrid(1920, 1080, settings) == bindingLimited);
    check(tracedSettingsWithinTier(settings).occlusion);
};

auto tEstimateParts = test("TracedLighting/theEstimateCountsOnlyWhatIsEnabled") = []
{
    auto grid = TraceGridSize {100, 50};
    auto pixels = std::int64_t {5000};
    auto settings = everythingAt(RayTracingProfile::Full);
    settings.occlusion = false;
    settings.shadows = false;

    auto parts = tracedLightingBufferBytes(grid, settings);
    check(parts.shadowSignal == 0 && parts.occlusionSignal == 0
          && parts.visibility == 0);
    check(parts.rays == pixels * 32 && parts.hits == pixels * 32);
    check(parts.denoisers
          == traceDenoiserBytes(100, 50, TraceDenoiserOutput::Buffer));
    check(traceDenoiserBytes(100, 50) == pixels * (6 * 16 + 8) + 8);
    check(parts.denoisers == pixels * (6 * 16) + 8, "no texture nobody reads");

    auto opaqueAndOverlay = parts.scratch() + 2 * parts.layer();
    check(tracedLightingBytes(grid, settings) == opaqueAndOverlay);
};

auto tBouncedTier = test("RayTracingTier/globalIlluminationWhereTheTierAllows") = []
{
    auto bouncedAt = [](RayTracingProfile profile)
    {
        auto settings = everythingAt(profile);
        settings.globalIllumination = true;
        return settings;
    };

    check(!TracedLightingSettings {}.globalIllumination, "off unless asked for");
    check(tracedSettingsWithinTier(bouncedAt(RayTracingProfile::Full))
              .globalIllumination);
    check(tracedSettingsWithinTier(bouncedAt(RayTracingProfile::Reduced))
              .globalIllumination);

    auto mobile = bouncedAt(RayTracingProfile::Mobile);
    check(!tracedSettingsWithinTier(mobile).globalIllumination);
    check(tracedLightingGrid(1280, 720, mobile)
              == tracedLightingGrid(
                  1280, 720, everythingAt(RayTracingProfile::Mobile)),
          "a phone's grid is what it was");
};

auto tBalancedTier = test("RayTracingTier/balancedTracesSoftLightingCoarser") = []
{
    auto settings = everythingAt(RayTracingProfile::Balanced);
    settings.globalIllumination = true;
    auto grid = tracedLightingGrid(1600, 900, settings);
    check(grid == TraceGridSize {1200, 675});
    check(softLightingGrid(grid, settings.tier) == TraceGridSize {800, 450});
    check(overlayGrid(grid, settings.tier) == TraceGridSize {800, 450});

    auto parts = tracedLightingBufferBytes(grid, settings);
    auto softPixels = std::int64_t {800 * 450};
    check(parts.softSurfaces == softPixels * 32);
    check(parts.softOcclusionSignal == softPixels * 16);
    check(parts.softBouncedSignal == softPixels * 16);
    check(parts.denoisers
          == 2 * traceDenoiserBytes(1200, 675, TraceDenoiserOutput::Buffer)
                 + 2 * traceDenoiserBytes(800, 450, TraceDenoiserOutput::Buffer));

    auto full = everythingAt(RayTracingProfile::Full);
    full.globalIllumination = true;
    auto fullGrid = tracedLightingGrid(1600, 900, full);
    check(softLightingGrid(fullGrid, full.tier) == fullGrid
          && overlayGrid(fullGrid, full.tier) == fullGrid);
    check(tracedLightingBufferBytes(fullGrid, full).softSurfaces == 0);
    check(tracedLightingBytes(grid, settings) < tracedLightingBytes(fullGrid, full));
};

auto tBouncedEstimate =
    test("TracedLighting/theEstimateCountsGlobalIllumination") = []
{
    auto grid = TraceGridSize {100, 50};
    auto pixels = std::int64_t {5000};
    auto alone = TracedLightingSettings {};
    alone.tier = makeRayTracingTier(RayTracingProfile::Full);
    alone.globalIllumination = true;
    check(alone.anyEnabled());

    auto parts = tracedLightingBufferBytes(grid, alone);
    check(parts.rays == pixels * 32 && parts.lightRays == pixels * 32);
    check(parts.hits == pixels * 32 && parts.visibility == pixels * 4);
    check(parts.radiance == pixels * 32 && parts.bouncedSignal == pixels * 16);
    check(parts.reflectionSignal == 0 && parts.occlusionSignal == 0);
    check(parts.denoisers
          == traceDenoiserBytes(100, 50, TraceDenoiserOutput::Buffer));
    check(tracedLightingBytes(grid, alone) == parts.scratch() + parts.layer(),
          "the overlay has none");

    auto without = everythingAt(RayTracingProfile::Full);
    auto with = without;
    with.globalIllumination = true;
    auto before = tracedLightingBufferBytes(grid, without);
    check(before.lightRays == 0 && before.bouncedSignal == 0);
    // Light rays, a second radiance record per ray, the signal, its denoiser.
    check(tracedLightingBytes(grid, with) - tracedLightingBytes(grid, without)
          == pixels * (32 + 16 + 16)
                 + traceDenoiserBytes(100, 50, TraceDenoiserOutput::Buffer));
};

auto tChosenLights = test("TraceLights/rectLightsAndCastersAreTraced") = []
{
    auto lights = Vector<PunctualLight> {};
    auto quiet = makePointLight({0.f, 2.f, 0.f});
    quiet.castsShadows = false;
    lights.add(quiet);
    lights.add(makeRectLight({0.f, 3.f, 0.f}, {}, 1.f, 1.f));
    lights.add(makeSunLight({0.f, -1.f, 0.f}));
    lights.add(makeSpotLight({1.f, 2.f, 0.f}, {}));
    lights.add(makePointLight({-1.f, 2.f, 0.f}));

    auto chosen = chooseTracedShadowLights(
        Span<const PunctualLight>(lights.data(), lights.size()));
    check(chosen[0] == 1 && chosen[1] == 2 && chosen[2] == 3);

    auto rectLast =
        Vector<PunctualLight> {lights[3], lights[2], lights[4], lights[1]};
    auto chosenRectLast = chooseTracedShadowLights(
        Span<const PunctualLight>(rectLast.data(), rectLast.size()));
    check(chosenRectLast[0] == 3 && chosenRectLast[1] == 0 && chosenRectLast[2] == 1,
          "rect lights, which no map shadows, come first");

    auto records =
        traceLightRecords(Span<const PunctualLight>(lights.data(), lights.size()));
    check(records.size() == lights.size() * traceLightRecordCount);
    check(records[2 * traceLightRecordCount + 1].w > 0.f,
          "a sun without a size gets the real sun's");
};

auto tCoc = test("DepthOfField/circleOfConfusionGrowsAwayFromFocus") = []
{
    auto settings = DepthOfFieldSettings {};
    settings.focusDistance = 4.f;
    settings.maxRadiusPixels = 1000.f;
    auto scale = circleOfConfusionScale(settings, 1080);

    // 50 mm f/2.8 focused at 4 m: an aperture radius of 8.9 mm, magnified
    // 0.05 / 3.95 and mapped from 24 mm of sensor to 1080 pixels.
    auto expected = 0.5f * (0.05f / 2.8f) * 0.05f / 3.95f * 1080.f / 0.024f;
    check(std::abs(scale - expected) < expected * 1e-3f);

    check(std::abs(circleOfConfusion(4.f, scale, settings)) < 1e-5f,
          "sharp at focus");
    check(circleOfConfusion(2.f, scale, settings) < 0.f, "negative in front");
    check(circleOfConfusion(8.f, scale, settings) > 0.f, "positive behind");
    check(circleOfConfusion(1000.f, scale, settings)
              > circleOfConfusion(8.f, scale, settings),
          "growing toward the far blur");
    check(std::abs(circleOfConfusion(1e6f, scale, settings) - scale) < scale * 1e-3f,
          "the far blur approaches the scale");

    settings.maxRadiusPixels = 4.f;
    check(circleOfConfusion(0.5f, scale, settings) == -4.f, "clamped in front");
};

auto tPhase = test("LightShafts/henyeyGreensteinIsNormalisedAndForward") = []
{
    for (auto g: {0.f, 0.4f, -0.3f, 0.8f})
    {
        constexpr auto steps = 4000;
        auto integral = 0.0;

        for (int i = 0; i < steps; ++i)
        {
            auto cosTheta = -1.f + (static_cast<float>(i) + 0.5f) * 2.f / steps;
            integral += henyeyGreenstein(cosTheta, g) * (2.f / steps);
        }

        // Over the sphere: 2 pi times the integral over cos theta.
        check(std::abs(integral * 2.0 * std::numbers::pi - 1.0) < 1e-2,
              "phase " + std::to_string(g) + " integrates to one");
    }

    check(henyeyGreenstein(1.f, 0.4f) > henyeyGreenstein(-1.f, 0.4f));
};
