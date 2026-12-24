#include "../Apps/BlocksScene/BlocksSceneView.h"

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/GPU/Codegen/PackedScalars.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <string_view>

using namespace nano;
using namespace BlocksSceneDemo;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace BlocksRenderTests
{
namespace
{
constexpr auto imageWidth = 480;
constexpr auto imageHeight = 320;

float brightnessOf(const Color& colour)
{
    return (colour.r + colour.g + colour.b) / 3.f;
}

float averageBrightness(const Image& image)
{
    auto total = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            total += brightnessOf(image.at(x, y));

    return total / static_cast<float>(image.width() * image.height());
}

// The mean colour of the 3x3 pixels around where a world point lands.
Color colourAt(const Image& image, const BlocksSceneView& view, const Vec3& point)
{
    auto aspect = static_cast<float>(imageWidth) / static_cast<float>(imageHeight);
    auto clip =
        view.getViewProjection(aspect) * Vec4 {point.x, point.y, point.z, 1.f};
    auto x = static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * image.width());
    auto y = static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * image.height());

    auto sum = Color {0.f, 0.f, 0.f, 0.f};

    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            auto pixel = image.at(x + dx, y + dy);
            sum.r += pixel.r / 9.f;
            sum.g += pixel.g / 9.f;
            sum.b += pixel.b / 9.f;
        }

    return sum;
}

float brightnessAt(const Image& image,
                   const BlocksSceneView& view,
                   const Vec3& point)
{
    return brightnessOf(colourAt(image, view, point));
}

float distanceBetween(const Color& a, const Color& b)
{
    auto dr = a.r - b.r;
    auto dg = a.g - b.g;
    auto db = a.b - b.b;
    return std::sqrt(dr * dr + dg * dg + db * db);
}

void saveForInspection(const Image& image, std::string_view name)
{
    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    image.save(directory / eacp::Strings::format("{}.png", name));
}

SceneSettings settingsWithFilter(Blocks::ShadowFilter filter)
{
    auto settings = SceneSettings {};
    settings.shadows.filter = filter;
    return settings;
}

SceneSettings settingsWithCascades(Blocks::ShadowFilter filter)
{
    auto settings = SceneSettings {};
    settings.shadowKind = SceneShadowKind::Cascades;
    settings.cascades.filter = filter;
    return settings;
}

Image renderScene(BlocksSceneView& view)
{
    return view.renderImage(imageWidth, imageHeight);
}

// Ground beside a shadow point, across the shadow from it: lit whatever
// cascade reads it.
Vec3 besideTheShadow(const Vec3& point, float side)
{
    return point + Vec3 {0.35f, 0.f, -0.5f} * (side * 2.f);
}
} // namespace
} // namespace BlocksRenderTests

using namespace BlocksRenderTests;

auto tScene = test("BlocksRender/aSceneOfBlocksDraws") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = BlocksSceneView {};
    auto image = renderScene(view);
    check(image.isValid());

    if (!image.isValid())
        return;

    saveForInspection(image, "Scene");

    const auto& pass = view.getScenePass();
    check(pass.runs.size() == 3, "ground, cubes and spheres: one draw each");
    check(averageBrightness(image) > 0.2f);

    auto sky = image.at(imageWidth / 2, 4);
    auto ground = colourAt(image, view, BlocksSceneView::getOpenGroundPoint());
    check(sky.b > sky.r, "a blue sky at the top");
    check(ground.g > ground.b, "green ground in front");
};

auto tCulling = test("BlocksRender/cullingDropsWhatTheCameraCannotSee") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = BlocksSceneView {};
    auto culled = renderScene(view);
    const auto& pass = view.getScenePass();
    auto total = view.getInstances().getTotalInstances();

    check(pass.numCulled >= 13, "the row behind the camera");
    check(pass.numInstances + pass.numCulled == total);

    auto aspect = static_cast<float>(imageWidth) / static_cast<float>(imageHeight);
    auto frustum =
        Blocks::Frustum::fromViewProjection(view.getViewProjection(aspect));
    auto expected = Blocks::GatheredInstances<SceneInstance> {};
    Blocks::gatherVisibleInstances(view.getInstances(),
                                   view.getMeshSpheres(),
                                   &frustum,
                                   Blocks::InstanceData::TransformsAndAttributes,
                                   expected);
    check(pass.runs == expected.runs, "the GPU draws what the CPU kept");

    auto settings = SceneSettings {};
    settings.cullInstances = false;
    view.setSettings(settings);
    auto everything = renderScene(view);
    check(view.getScenePass().numCulled == 0);
    check(view.getScenePass().numInstances == total);

    auto difference =
        std::abs(averageBrightness(everything) - averageBrightness(culled));
    check(difference < 1e-3f, "culling changes nothing on screen");
};

auto tShadows = test("BlocksRender/everyFilterDarkensThePillarsShadow") = []
{
    if (!Device::shared().isValid())
        return;

    auto unshadowedView =
        BlocksSceneView {settingsWithFilter(Blocks::ShadowFilter::Off)};
    auto unshadowed = renderScene(unshadowedView);
    auto shadowPoint = unshadowedView.getPillarShadowPoint();
    auto openPoint = BlocksSceneView::getOpenGroundPoint();
    auto litBrightness = brightnessAt(unshadowed, unshadowedView, shadowPoint);
    auto openBrightness = brightnessAt(unshadowed, unshadowedView, openPoint);

    for (auto filter: {Blocks::ShadowFilter::Single,
                       Blocks::ShadowFilter::Taps4,
                       Blocks::ShadowFilter::Taps9,
                       Blocks::ShadowFilter::Taps16})
    {
        auto view = BlocksSceneView {settingsWithFilter(filter)};
        auto image = renderScene(view);
        auto shadowed = brightnessAt(image, view, shadowPoint);
        auto open = brightnessAt(image, view, openPoint);
        auto name = eacp::Strings::format("Shadow{}", static_cast<int>(filter));

        saveForInspection(image, name);
        check(view.getShadowPass().numInstances > 0, "casters drawn");
        check(litBrightness - shadowed > 0.1f,
              eacp::Strings::format("{}: the shadow darkens {:.3f} -> {:.3f}",
                                    name,
                                    litBrightness,
                                    shadowed));
        check(std::abs(open - openBrightness) < 0.02f,
              eacp::Strings::format("{}: open ground keeps its light", name));
    }
};

auto tResize = test("BlocksRender/theShadowMapResizesBetweenFrames") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = BlocksSceneView {};
    auto shadowPoint = view.getPillarShadowPoint();
    auto large = renderScene(view);

    auto settings = view.getSettings();
    settings.shadows.size = 512;
    settings.shadows.filter = Blocks::ShadowFilter::Taps4;
    view.setSettings(settings);
    auto small = renderScene(view);

    auto openPoint = BlocksSceneView::getOpenGroundPoint();
    check(brightnessAt(small, view, openPoint)
              - brightnessAt(small, view, shadowPoint)
          > 0.1f);
    check(std::abs(brightnessAt(large, view, shadowPoint)
                   - brightnessAt(small, view, shadowPoint))
          < 0.1f);
};

auto tHaze = test("BlocksRender/hazeTakesOverWithDistance") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = BlocksSceneView {};
    auto image = renderScene(view);

    const auto& haze = view.getHaze().colour;
    auto hazeOnScreen = Color {std::pow(haze.x, 1.f / 2.2f),
                               std::pow(haze.y, 1.f / 2.2f),
                               std::pow(haze.z, 1.f / 2.2f)};

    auto nearGround = colourAt(image, view, BlocksSceneView::getOpenGroundPoint());
    auto farGround = colourAt(image, view, BlocksSceneView::getFarGroundPoint());

    check(distanceBetween(farGround, hazeOnScreen) + 0.1f
              < distanceBetween(nearGround, hazeOnScreen),
          "far ground fades toward the haze");
};

auto tSkyHaze = test("BlocksRender/hazeOverTheSkyIsOffUntilAsked") = []
{
    if (!Device::shared().isValid())
        return;

    auto clearView = BlocksSceneView {};
    auto clear = renderScene(clearView);

    auto hazySettings = SceneSettings {};
    hazySettings.hazeOverSky = true;
    auto hazyView = BlocksSceneView {hazySettings};
    auto hazy = renderScene(hazyView);
    saveForInspection(hazy, "SkyHaze");

    const auto& haze = clearView.getHaze().colour;
    auto hazeOnScreen = Color {std::pow(haze.x, 1.f / 2.2f),
                               std::pow(haze.y, 1.f / 2.2f),
                               std::pow(haze.z, 1.f / 2.2f)};

    auto clearDistance = 0.f;
    auto hazyDistance = 0.f;
    constexpr auto bandHeight = 8;

    for (int y = 0; y < bandHeight; ++y)
        for (int x = 0; x < imageWidth; ++x)
        {
            clearDistance += distanceBetween(clear.at(x, y), hazeOnScreen);
            hazyDistance += distanceBetween(hazy.at(x, y), hazeOnScreen);
        }

    auto pixels = static_cast<float>(bandHeight * imageWidth);
    check(hazyDistance / pixels + 0.02f < clearDistance / pixels,
          eacp::Strings::format("the sky fades toward the haze: {:.3f} from {:.3f}",
                                hazyDistance / pixels,
                                clearDistance / pixels));

    auto ground = BlocksSceneView::getOpenGroundPoint();
    check(distanceBetween(colourAt(clear, clearView, ground),
                          colourAt(hazy, hazyView, ground))
              == 0.f,
          "the ground is hazed as it was");
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tPrecompiled = test("BlocksRender/theBlocksOwnProgramsArePrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto shadowMap = Blocks::ShadowMap {};
    auto caster = Blocks::ShadowCasterProgram<Blocks::PositionNormalVertex> {};
    caster.prepare(shadowMap.makeCasterPipeline());
    check(caster.isPrecompiled(), "the caster");

    auto packedCaster =
        Blocks::ShadowCasterProgram<Blocks::PackedPositionNormalVertex> {};
    packedCaster.prepare(shadowMap.makeCasterPipeline());
    check(packedCaster.isPrecompiled(), "the packed caster");

    auto sky = Blocks::GradientSkyProgram {};
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.sampleCount = 1;
    sky.prepare(descriptor);

    for (auto curve: Blocks::listAllToneCurves())
    {
        auto values = GPU::OverrideValues {};
        Blocks::setToneCurve(values, curve);
        check(sky.isPrecompiled(values),
              eacp::Strings::format("the sky under curve {}",
                                    static_cast<int>(curve)));
    }

    auto bloomDescriptor = GPU::RenderPipelineDescriptor {};
    bloomDescriptor.colorFormat = GPU::PixelFormat::RGBA16Float;
    bloomDescriptor.depth = false;

    auto downsample = Blocks::BloomDownsampleProgram {};
    downsample.prepare(bloomDescriptor);
    check(downsample.isPrecompiled(), "the bloom downsample");

    auto upsample = Blocks::BloomUpsampleProgram {};
    upsample.prepare(bloomDescriptor);
    check(upsample.isPrecompiled(), "the bloom upsample");

    auto composite = Blocks::BloomCompositeProgram {};
    composite.prepare(descriptor);

    for (auto curve: Blocks::listAllToneCurves())
    {
        auto values = GPU::OverrideValues {};
        Blocks::setToneCurve(values, curve);
        check(composite.isPrecompiled(values),
              eacp::Strings::format("the bloom composite under curve {}",
                                    static_cast<int>(curve)));
    }

    auto resolve = Blocks::TemporalResolveProgram {};
    resolve.prepare(bloomDescriptor);
    check(resolve.isPrecompiled(), "the temporal resolve");

    auto sharpen = Blocks::TemporalSharpenProgram {};
    sharpen.prepare(bloomDescriptor);
    check(sharpen.isPrecompiled(), "the temporal sharpen");

    auto measure = Blocks::LuminanceMeasureProgram {};
    measure.prepare(bloomDescriptor);
    check(measure.isPrecompiled(), "the luminance measure");

    auto reduce = Blocks::LuminanceReduceProgram {};
    reduce.prepare(bloomDescriptor);
    check(reduce.isPrecompiled(), "the luminance reduce");

    auto adaptDescriptor = bloomDescriptor;
    adaptDescriptor.colorFormat = GPU::pixelFormatFor(GPU::TextureFormat::R32Float);
    auto adapt = Blocks::ExposureAdaptProgram {};
    adapt.prepare(adaptDescriptor);
    check(adapt.isPrecompiled(), "the exposure adaptation");

    auto emissiveParticles = Blocks::EmissiveParticleProgram {};
    emissiveParticles.prepare(bloomDescriptor);
    check(emissiveParticles.isPrecompiled(), "the emissive particles");

    auto streaks = Blocks::LensStreakProgram {};
    streaks.prepare(bloomDescriptor);
    check(streaks.isPrecompiled(), "the lens streaks");

    auto litParticles = Blocks::LitParticleProgram {};
    litParticles.prepare(bloomDescriptor);
    check(litParticles.isPrecompiled(), "the lit particles");

    auto upscale = Blocks::UpscaleProgram {};
    upscale.prepare(descriptor);
    check(upscale.isPrecompiled(), "the upscale");
};
#endif

auto tToneCurves = test("BlocksRender/theToneCurveIsAPipelineOverride") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = BlocksSceneView {};
    auto softShoulder = renderScene(view);

    auto settings = view.getSettings();
    settings.toneCurve = Blocks::ToneCurve::None;
    view.setSettings(settings);
    auto linear = renderScene(view);

    settings.toneCurve = Blocks::ToneCurve::Aces;
    view.setSettings(settings);
    auto aces = renderScene(view);

    settings.toneCurve = Blocks::ToneCurve::KhronosNeutral;
    view.setSettings(settings);
    auto neutral = renderScene(view);

    saveForInspection(linear, "ToneCurveNone");
    saveForInspection(aces, "ToneCurveAces");
    saveForInspection(neutral, "ToneCurveNeutral");

    check(averageBrightness(softShoulder) - averageBrightness(linear) > 0.1f,
          "gamma encoding brightens the picture");
    check(averageBrightness(aces) > averageBrightness(linear));
    check(averageBrightness(neutral) > averageBrightness(linear));
};

auto tCascadesNearAndFar = test("BlocksRender/cascadesShadeNearAndFar") = []
{
    if (!Device::shared().isValid())
        return;

    auto unshadowedView =
        BlocksSceneView {settingsWithCascades(Blocks::ShadowFilter::Off)};
    auto unshadowed = renderScene(unshadowedView);

    auto cascadedView =
        BlocksSceneView {settingsWithCascades(Blocks::ShadowFilter::Taps16)};
    auto cascaded = renderScene(cascadedView);

    auto singleMapView = BlocksSceneView {};
    auto singleMap = renderScene(singleMapView);

    saveForInspection(cascaded, "Cascades");
    saveForInspection(singleMap, "CascadesSingleMapForComparison");

    auto nearPoint = cascadedView.getPillarShadowPoint();
    auto farPoint = cascadedView.getFarWallShadowPoint();
    auto openPoint = BlocksSceneView::getOpenGroundPoint();

    auto litNear = brightnessAt(unshadowed, unshadowedView, nearPoint);
    auto litFar = brightnessAt(unshadowed, unshadowedView, farPoint);
    auto shadedNear = brightnessAt(cascaded, cascadedView, nearPoint);
    auto shadedFar = brightnessAt(cascaded, cascadedView, farPoint);
    auto singleMapFar = brightnessAt(singleMap, singleMapView, farPoint);

    check(litNear - shadedNear > 0.1f,
          eacp::Strings::format(
              "the near pillar's shadow {:.3f} -> {:.3f}", litNear, shadedNear));
    check(litFar - shadedFar > 0.05f,
          eacp::Strings::format(
              "the far post's shadow {:.3f} -> {:.3f}", litFar, shadedFar));
    check(std::abs(brightnessAt(cascaded, cascadedView, openPoint)
                   - brightnessAt(unshadowed, unshadowedView, openPoint))
              < 0.02f,
          "open ground keeps its light");
    check(std::abs(singleMapFar - litFar) < 0.02f,
          eacp::Strings::format("the single map does not reach the far wall: {:.3f}",
                                singleMapFar));

    const auto& map = cascadedView.getCascadedShadowMap();
    check(map.getNumCascades() == Blocks::maxCascades);

    for (int cascade = 0; cascade < map.getNumCascades(); ++cascade)
        check(cascadedView.getCascadePass(cascade).numInstances > 0,
              eacp::Strings::format("cascade {} draws casters", cascade));

    check(cascadedView.getCascadePass(0).numCulled > 0,
          "the nearest cascade culls what is outside it");
    check(cascadedView.getViewDepthOf(farPoint) > map.getCascade(2).farDistance,
          "the far shadow is read from the last cascade");
};

auto tCascadeSelection = test("BlocksRender/theCascadeIsPickedByViewDepth") = []
{
    if (!Device::shared().isValid())
        return;

    auto probe = BlocksSceneView {};
    auto nearPoint = probe.getPillarShadowPoint();
    auto farPoint = probe.getFarWallShadowPoint();
    auto farDepth = probe.getViewDepthOf(farPoint);

    auto unshadowedView =
        BlocksSceneView {settingsWithCascades(Blocks::ShadowFilter::Off)};
    auto unshadowed = renderScene(unshadowedView);
    auto litNear = brightnessAt(unshadowed, unshadowedView, nearPoint);
    auto litFar = brightnessAt(unshadowed, unshadowedView, farPoint);

    auto shortSettings = settingsWithCascades(Blocks::ShadowFilter::Taps9);
    shortSettings.cascades.shadowDistance = farDepth - 12.f;
    shortSettings.cascades.blendBand = 0.f;
    auto shortView = BlocksSceneView {shortSettings};
    auto shortReach = renderScene(shortView);
    saveForInspection(shortReach, "CascadesShortReach");

    check(litNear - brightnessAt(shortReach, shortView, nearPoint) > 0.1f,
          "the near shadow is inside the cascades");
    check(std::abs(brightnessAt(shortReach, shortView, farPoint) - litFar) < 0.02f,
          "past the last cascade everything is lit");
    check(shortView.getViewDepthOf(farPoint)
              > shortView.getCascadedShadowMap().getCascade(3).farDistance,
          "the far wall is past the last cascade");

    auto oneSettings = settingsWithCascades(Blocks::ShadowFilter::Taps9);
    oneSettings.cascades.numCascades = 1;
    oneSettings.cascades.shadowDistance = farDepth + 12.f;
    auto oneView = BlocksSceneView {oneSettings};
    auto oneCascade = renderScene(oneView);
    saveForInspection(oneCascade, "CascadesOne");

    check(oneView.getCascadedShadowMap().getNumCascades() == 1);
    check(litNear - brightnessAt(oneCascade, oneView, nearPoint) > 0.1f,
          "one cascade shades near");
    check(litFar - brightnessAt(oneCascade, oneView, farPoint) > 0.05f, "and far");
};

auto tCascadeSeam = test("BlocksRender/aShadowAcrossASplitShowsNoSeam") = []
{
    if (!Device::shared().isValid())
        return;

    auto probe = BlocksSceneView {};
    auto camera = probe.getCamera();
    auto lowPoint = probe.getPillarShadowPointAtHeight(1.6f);
    auto highPoint = probe.getPillarShadowPointAtHeight(3.4f);
    auto split =
        (probe.getViewDepthOf(lowPoint) + probe.getViewDepthOf(highPoint)) * 0.5f;

    check(probe.getViewDepthOf(lowPoint) < split - 0.2f
              && probe.getViewDepthOf(highPoint) > split + 0.2f,
          "the two points lie either side of the split");

    auto unshadowedView =
        BlocksSceneView {settingsWithCascades(Blocks::ShadowFilter::Off)};
    auto unshadowed = renderScene(unshadowedView);

    for (auto blendBand: {0.f, 0.25f})
    {
        auto settings = settingsWithCascades(Blocks::ShadowFilter::Taps16);
        settings.cascades.numCascades = 2;
        settings.cascades.splitBlend = 0.f;
        settings.cascades.shadowDistance = 2.f * split - camera.nearPlane;
        settings.cascades.blendBand = blendBand;

        auto view = BlocksSceneView {settings};
        auto image = renderScene(view);
        auto name = eacp::Strings::format("CascadeSeam{}",
                                          static_cast<int>(blendBand * 100.f));
        saveForInspection(image, name);

        auto firstEnd = view.getCascadedShadowMap().getCascade(0).farDistance;
        check(std::abs(firstEnd - split) < 0.01f,
              eacp::Strings::format("{}: the split falls mid-shadow", name));

        auto low = brightnessAt(image, view, lowPoint);
        auto high = brightnessAt(image, view, highPoint);
        auto litLow = brightnessAt(unshadowed, unshadowedView, lowPoint);
        auto litHigh = brightnessAt(unshadowed, unshadowedView, highPoint);

        check(litLow - low > 0.1f && litHigh - high > 0.1f,
              eacp::Strings::format("{}: shaded either side, {:.3f} -> {:.3f} and "
                                    "{:.3f} -> {:.3f}",
                                    name,
                                    litLow,
                                    low,
                                    litHigh,
                                    high));
        check(std::abs((litLow - low) - (litHigh - high)) < 0.06f,
              eacp::Strings::format("{}: as dark either side", name));

        for (auto point: {lowPoint, highPoint})
            for (auto side: {-1.f, 1.f})
            {
                auto beside = besideTheShadow(point, side);
                check(std::abs(brightnessAt(image, view, beside)
                               - brightnessAt(unshadowed, unshadowedView, beside))
                          < 0.02f,
                      eacp::Strings::format("{}: lit beside the shadow", name));
            }
    }
};

namespace BloomRenderTests
{
namespace
{
using EACPModels::makeOwned;
using EACPModels::OwningPointer;
using EACPModels::Vec2;

constexpr auto bloomWidth = 320;
constexpr auto bloomHeight = 200;

struct BrightSpot final
{
    Vec2 centre;
    float radius = 1.f;
    Vec3 radiance;
};

const BrightSpot whiteSpot {{80.f, 100.f}, 4.f, {40.f, 40.f, 40.f}};
const BrightSpot orangeSpot {{200.f, 64.f}, 3.f, {30.f, 12.f, 2.f}};
const BrightSpot blueSpot {{250.f, 150.f}, 6.f, {2.f, 5.f, 16.f}};

// Dim patches, every channel below the default threshold's knee.
const BrightSpot dimGrey {{80.f, 100.f}, 30.f, {0.45f, 0.4f, 0.35f}};
const BrightSpot dimRed {{200.f, 64.f}, 24.f, {0.4f, 0.1f, 0.05f}};
const BrightSpot dimBlue {{250.f, 150.f}, 36.f, {0.1f, 0.2f, 0.45f}};

// One 8-bit step and a little, for the read-back's rounding.
constexpr auto pixelTolerance = 1.5f / 255.f;

// A dark HDR scene with a few small, very bright discs: what bloom is for.
struct BrightSpotsProgram final : Blocks::ComposedProgram
{
    BrightSpotsProgram()
    {
        compile();
        setVertices(Blocks::bloomCorners);
    }

    EACP_SHADER(firstSpot,
                firstRadiance,
                secondSpot,
                secondRadiance,
                thirdSpot,
                thirdRadiance)

    void define() override
    {
        using namespace eacp::GPU;

        auto corner = vertexInput(&Blocks::BloomCornerVertex::position);
        setPosition(float4(corner, 0.f, 1.f));

        auto pixel = fragmentCoordinate().xy();
        auto lit = [&](const Float3& spot, const Float3& radiance)
        {
            auto inside = length(pixel - spot.xy()) < spot.z();
            return radiance * select(inside, 1.f, 0.f);
        };

        auto background = float3(constant(0.012f), 0.014f, 0.02f);
        auto colour = background + lit(firstSpot, firstRadiance)
                      + lit(secondSpot, secondRadiance)
                      + lit(thirdSpot, thirdRadiance);
        setFragment(float4(colour, 1.f));
    }

    void setSpot(int index, const BrightSpot& spot)
    {
        auto placed = Vec3 {spot.centre.x, spot.centre.y, spot.radius};
        auto& position = index == 0   ? firstSpot
                         : index == 1 ? secondSpot
                                      : thirdSpot;
        auto& radiance = index == 0   ? firstRadiance
                         : index == 1 ? secondRadiance
                                      : thirdRadiance;
        position = placed;
        radiance = spot.radiance;
    }

    // xy the centre in pixels, z the radius.
    GPU::Uniform<GPU::Float3> firstSpot;
    GPU::Uniform<GPU::Float3> firstRadiance;
    GPU::Uniform<GPU::Float3> secondSpot;
    GPU::Uniform<GPU::Float3> secondRadiance;
    GPU::Uniform<GPU::Float3> thirdSpot;
    GPU::Uniform<GPU::Float3> thirdRadiance;
};

// The spots drawn into an HDR target, Bloom drawn from it, and the two
// composed into the drawable as a game would: the scene alone with intensity
// 0, which adds nothing.
struct BloomSpotsView final : eacp::GPU::GPUView
{
    explicit BloomSpotsView(const Blocks::BloomSettings& settingsToUse)
        : settings(settingsToUse)
    {
        setSampleCount(1);
        spots.setSpot(0, whiteSpot);
        spots.setSpot(1, orangeSpot);
        spots.setSpot(2, blueSpot);
    }

    void render(eacp::GPU::Frame& frame) override
    {
        auto size = frame.pixelSize();
        auto width = static_cast<int>(size.x);
        auto height = static_cast<int>(size.y);

        if (!sceneTarget || sceneTarget->width() != width
            || sceneTarget->height() != height)
            sceneTarget = makeSceneTarget(width, height);

        if (!isPrepared)
        {
            auto descriptor = GPU::RenderPipelineDescriptor {};
            descriptor.colorFormat =
                GPU::pixelFormatFor(GPU::TextureFormat::RGBA16Float);
            descriptor.depth = false;
            spots.prepare(descriptor);

            auto present = GPU::RenderPipelineDescriptor {};
            present.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
            present.depth = false;
            auto values = GPU::OverrideValues {};
            Blocks::setToneCurve(values, toneCurve);
            composite.prepare(present, values);
            isPrepared = true;
        }

        {
            auto pass = frame.beginPass(*sceneTarget);
            pass.draw(spots);
        }

        composite.sceneImage = *sceneTarget;

        if (bloom.render(frame, *sceneTarget, settings))
        {
            bloom.setComposite(composite.bloom, settings.intensity);
        }
        else
        {
            composite.bloom.image = *sceneTarget;
            composite.bloom.parameters = Vec4 {};
        }

        auto pass = frame.beginPass();
        composite.draw(pass);
    }

    static OwningPointer<GPU::Texture> makeSceneTarget(int width, int height)
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = GPU::TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        return makeOwned<GPU::Texture>(
            GPU::Device::shared().makeTexture(descriptor, nullptr));
    }

    Image renderImage()
    {
        setBounds({0.f,
                   0.f,
                   static_cast<float>(bloomWidth),
                   static_cast<float>(bloomHeight)});
        return renderToImage(1.f);
    }

    Blocks::BloomSettings settings;
    Blocks::ToneCurve toneCurve = Blocks::ToneCurve::KhronosNeutral;
    BrightSpotsProgram spots;
    Blocks::Bloom bloom;
    Blocks::BloomCompositeProgram composite;
    OwningPointer<GPU::Texture> sceneTarget;
    bool isPrepared = false;
};

Blocks::BloomSettings bloomWithIntensity(float intensity)
{
    auto settings = Blocks::BloomSettings {};
    settings.enabled = true;
    settings.intensity = intensity;
    return settings;
}

Blocks::BloomSettings unthresholded(Blocks::BloomSettings settings)
{
    settings.threshold = 0.f;
    return settings;
}

void showDimSpots(BloomSpotsView& view)
{
    view.spots.setSpot(0, dimGrey);
    view.spots.setSpot(1, dimRed);
    view.spots.setSpot(2, dimBlue);
}

float channelDrop(const Color& before, const Color& after)
{
    return std::max({before.r - after.r, before.g - after.g, before.b - after.b});
}

float channelChange(const Color& before, const Color& after)
{
    return std::max({std::abs(before.r - after.r),
                     std::abs(before.g - after.g),
                     std::abs(before.b - after.b)});
}

// The most any channel of any pixel lost from without to with.
float largestDarkening(const Image& without, const Image& with)
{
    auto largest = 0.f;

    for (int y = 0; y < without.height(); ++y)
        for (int x = 0; x < without.width(); ++x)
            largest =
                std::max(largest, channelDrop(without.at(x, y), with.at(x, y)));

    return largest;
}

float largestChange(const Image& without, const Image& with)
{
    auto largest = 0.f;

    for (int y = 0; y < without.height(); ++y)
        for (int x = 0; x < without.width(); ++x)
            largest =
                std::max(largest, channelChange(without.at(x, y), with.at(x, y)));

    return largest;
}

float brightnessBeside(const Image& image, const BrightSpot& spot, float distance)
{
    auto x = static_cast<int>(spot.centre.x + spot.radius + distance);
    auto y = static_cast<int>(spot.centre.y);
    return brightnessOf(image.at(x, y));
}

float brightnessAtCentre(const Image& image, const BrightSpot& spot)
{
    return brightnessOf(
        image.at(static_cast<int>(spot.centre.x), static_cast<int>(spot.centre.y)));
}
} // namespace
} // namespace BloomRenderTests

using namespace BloomRenderTests;

auto tBloomGlows = test("BlocksBloom/brightSpotsGlowIntoTheDarkAroundThem") = []
{
    if (!Device::shared().isValid())
        return;

    auto offView = BloomSpotsView {bloomWithIntensity(0.f)};
    auto off = offView.renderImage();
    auto onView = BloomSpotsView {Blocks::BloomSettings {.enabled = true}};
    auto on = onView.renderImage();
    check(off.isValid() && on.isValid());

    if (!off.isValid() || !on.isValid())
        return;

    saveForInspection(off, "BloomOff");
    saveForInspection(on, "BloomOn");

    check(onView.bloom.getNumLevels() == 6);
    check(onView.bloom.getLevelSizes()[0]
          == Blocks::BloomLevelSize {bloomWidth / 2, bloomHeight / 2});

    for (const auto& spot: {whiteSpot, orangeSpot, blueSpot})
    {
        auto near = brightnessBeside(on, spot, 6.f);
        auto further = brightnessBeside(on, spot, 24.f);
        auto dark = brightnessBeside(off, spot, 6.f);

        check(brightnessAtCentre(on, spot) > 0.5f, "the spot stays bright");
        check(near > dark + 0.03f,
              eacp::Strings::format(
                  "a glow beside the spot: {:.3f} over {:.3f}", near, dark));
        check(near > further, "the glow fades with distance");
    }

    auto corner = brightnessOf(on.at(4, bloomHeight - 4));
    auto darkCorner = brightnessOf(off.at(4, bloomHeight - 4));
    check(std::abs(corner - darkCorner) < 0.05f,
          eacp::Strings::format("far from every spot little changes: {:.3f} and "
                                "{:.3f}",
                                corner,
                                darkCorner));
};

// Through the clamp alone, as a hue-preserving tone curve such as Khronos
// Neutral may lower one channel of a pixel as light of another hue is added.
auto tBloomAdds = test("BlocksBloom/neverDarkensAnyPixel") = []
{
    if (!Device::shared().isValid())
        return;

    auto offView = BloomSpotsView {bloomWithIntensity(0.f)};
    offView.toneCurve = Blocks::ToneCurve::None;
    auto off = offView.renderImage();

    for (auto settings: {bloomWithIntensity(0.5f),
                         bloomWithIntensity(1.f),
                         unthresholded(bloomWithIntensity(0.5f))})
    {
        auto onView = BloomSpotsView {settings};
        onView.toneCurve = Blocks::ToneCurve::None;
        auto on = onView.renderImage();
        check(off.isValid() && on.isValid());

        if (!off.isValid() || !on.isValid())
            return;

        auto darkened = largestDarkening(off, on);
        check(darkened <= pixelTolerance,
              eacp::Strings::format("threshold {} intensity {}: a pixel lost {:.4f}",
                                    settings.threshold,
                                    settings.intensity,
                                    darkened));
    }
};

auto tBloomThresholded = test("BlocksBloom/aThresholdLeavesTheDarkUntouched") = []
{
    if (!Device::shared().isValid())
        return;

    auto offView = BloomSpotsView {bloomWithIntensity(0.f)};
    showDimSpots(offView);
    auto off = offView.renderImage();

    auto thresholdedView = BloomSpotsView {bloomWithIntensity(1.f)};
    showDimSpots(thresholdedView);
    auto thresholded = thresholdedView.renderImage();

    auto everythingView = BloomSpotsView {unthresholded(bloomWithIntensity(1.f))};
    showDimSpots(everythingView);
    auto everything = everythingView.renderImage();

    check(off.isValid() && thresholded.isValid() && everything.isValid());

    if (!off.isValid() || !thresholded.isValid() || !everything.isValid())
        return;

    saveForInspection(thresholded, "BloomThresholdedDim");
    saveForInspection(everything, "BloomUnthresholdedDim");

    check(thresholdedView.bloom.hasResult(), "bloom still drew its chain");

    auto changed = largestChange(off, thresholded);
    check(changed <= pixelTolerance,
          eacp::Strings::format("below the threshold nothing changes: {:.4f}",
                                changed));
    check(largestDarkening(off, everything) <= pixelTolerance);
    check(averageBrightness(everything) > averageBrightness(off) + 0.01f,
          "without a threshold the same dim scene glows");
};

auto tBloomRadius = test("BlocksBloom/aWiderRadiusReachesFurther") = []
{
    if (!Device::shared().isValid())
        return;

    auto narrowSettings = bloomWithIntensity(0.5f);
    auto wideSettings = narrowSettings;
    wideSettings.radius = 3.f;

    auto narrowView = BloomSpotsView {narrowSettings};
    auto narrow = narrowView.renderImage();
    auto wideView = BloomSpotsView {wideSettings};
    auto wide = wideView.renderImage();

    saveForInspection(wide, "BloomWide");
    check(brightnessBeside(wide, whiteSpot, 30.f)
          > brightnessBeside(narrow, whiteSpot, 30.f));
};

auto tBloomDisabled = test("BlocksBloom/disabledDrawsNothing") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = bloomWithIntensity(0.5f);
    auto view = BloomSpotsView {settings};
    view.renderImage();
    check(view.bloom.hasResult());

    settings.enabled = false;
    view.settings = settings;
    auto image = view.renderImage();
    check(image.isValid());
    check(!view.bloom.hasResult());
    check(view.bloom.getNumLevels() == 0, "no targets kept while off");
};

namespace BlocksUpscalingTests
{
namespace
{
constexpr auto inputSide = 64;
constexpr auto outputSide = 128;
constexpr auto convergenceFrames = 16;

struct Rgb final
{
    float r = 0.f;
    float g = 0.f;
    float b = 0.f;
};

using Pattern = std::function<Rgb(float u, float v)>;

Pattern constantPattern(const Rgb& value)
{
    return [value](float, float) { return value; };
}

Rgb smoothPattern(float u, float v)
{
    constexpr auto turn = 2.f * std::numbers::pi_v<float>;

    return {0.5f + 0.4f * std::sin(turn * 6.f * u) * std::cos(turn * 5.f * v),
            0.5f + 0.4f * std::cos(turn * 7.f * u + 1.f),
            0.5f + 0.4f * std::sin(turn * (4.f * u + 6.f * v))};
}

Pattern movedPattern(float shiftU)
{
    return [shiftU](float u, float v) { return smoothPattern(u - shiftU, v); };
}

float absDifference(const Rgb& a, const Rgb& b)
{
    return (std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b)) / 3.f;
}

float meanError(const Vector<Rgb>& image, const Pattern& pattern, int border)
{
    auto sum = 0.f;
    auto count = 0;

    for (int y = border; y < outputSide - border; ++y)
        for (int x = border; x < outputSide - border; ++x)
        {
            auto u = (static_cast<float>(x) + 0.5f) / outputSide;
            auto v = (static_cast<float>(y) + 0.5f) / outputSide;
            sum += absDifference(image[y * outputSide + x], pattern(u, v));
            ++count;
        }

    return sum / static_cast<float>(count);
}

float largestError(const Vector<Rgb>& image, const Rgb& expected)
{
    auto largest = 0.f;

    for (auto& pixel: image)
        largest = std::max(largest, absDifference(pixel, expected));

    return largest;
}

enum class Path
{
    fallback,
    native
};

// Forces eacp's fallback, or lifts it, for upscalers made while it lives.
struct ChosenPath final
{
    explicit ChosenPath(Path path)
        : wasForced(Device::shared().isUpscalerFallbackForced())
    {
        Device::shared().setUpscalerFallback(path == Path::fallback);
    }

    ~ChosenPath() { Device::shared().setUpscalerFallback(wasForced); }

    bool wasForced;
};

bool canRun(Path path)
{
    return Device::shared().isValid()
           && (path == Path::fallback || Device::shared().supportsNativeUpscaling());
}

struct FrameView final : GPU::GPUView
{
    void render(GPU::Frame& frame) override { draw(frame); }

    std::function<void(GPU::Frame&)> draw = [](GPU::Frame&) {};
};

GPU::Texture makeInput(GPU::TextureFormat format)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = inputSide;
    descriptor.height = inputSide;
    descriptor.format = format;
    auto zeros = Vector<float> {};
    zeros.resize(inputSide * inputSide * 4);
    return Device::shared().makeTexture(descriptor, zeros.data());
}

GPU::Texture makeDepthTarget()
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = inputSide;
    descriptor.height = inputSide;
    descriptor.format = GPU::TextureFormat::RGBA8Unorm;
    descriptor.renderTarget = true;
    descriptor.sampleableDepth = true;
    return Device::shared().makeTexture(descriptor, nullptr);
}

// The block fed frames as a game would: the jitter from beginFrame, a
// G-buffer-style motion target (getMotionInUv's convention), a kept depth.
struct Harness final
{
    explicit Harness(Path pathToUse)
        : path(pathToUse)
    {
        settings.enabled = true;
        settings.colourFormat = GPU::TextureFormat::RGBA32Float;
        view.setBounds({0.f, 0.f, 4.f, 4.f});
    }

    bool isValid() const
    {
        return colour.isValid() && motion.isValid() && depth.isValid();
    }

    // gBufferMotion: every pixel's motion as a G-buffer holds it, in uv from
    // last frame's position to this one's.
    bool step(const Pattern& pattern, Vec2 gBufferMotion = {})
    {
        auto jitter = upscaling.beginFrame(
            {inputSide, inputSide}, {outputSide, outputSide}, settings);
        fillColour(pattern, jitter);
        fillMotion(gBufferMotion);

        auto upscaled = false;
        view.draw = [&](GPU::Frame& frame)
        {
            auto keepDepth = GPU::RenderPassDescriptor {};
            keepDepth.depthAction = GPU::DepthAction::Keep;
            {
                auto pass = frame.beginPass(depth, keepDepth);
            }

            upscaled = upscaling.upscale(frame, colour, depth, motion);
        };

        view.renderToImage(1.f);
        return upscaled;
    }

    bool steps(int count, const Pattern& pattern)
    {
        auto all = true;

        for (int i = 0; i < count; ++i)
            all = step(pattern) && all;

        return all;
    }

    Vector<Rgb> readOutput() const
    {
        auto image = Vector<Rgb> {};
        auto* result = upscaling.getResult();

        if (result == nullptr)
            return image;

        auto halves = Vector<std::uint16_t> {};
        halves.resize(outputSide * outputSide * 4);
        result->read(halves.data());

        for (int i = 0; i < outputSide * outputSide; ++i)
            image.add({GPU::halfToFloat(halves[i * 4]),
                       GPU::halfToFloat(halves[i * 4 + 1]),
                       GPU::halfToFloat(halves[i * 4 + 2])});

        return image;
    }

    ChosenPath path;
    Blocks::UpscalingSettings settings;
    Blocks::TemporalUpscaling upscaling;
    GPU::Texture colour = makeInput(GPU::TextureFormat::RGBA32Float);
    GPU::Texture motion = makeInput(GPU::TextureFormat::RGBA32Float);
    GPU::Texture depth = makeDepthTarget();
    FrameView view;

private:
    void fillColour(const Pattern& pattern, Vec2 jitter)
    {
        auto texels = Vector<float> {};

        for (int y = 0; y < inputSide; ++y)
            for (int x = 0; x < inputSide; ++x)
            {
                auto u = (static_cast<float>(x) + 0.5f - jitter.x) / inputSide;
                auto v = (static_cast<float>(y) + 0.5f - jitter.y) / inputSide;
                auto value = pattern(u, v);
                texels.add(value.r);
                texels.add(value.g);
                texels.add(value.b);
                texels.add(1.f);
            }

        colour.update(texels.data());
    }

    void fillMotion(Vec2 gBufferMotion)
    {
        auto texels = Vector<float> {};

        for (int i = 0; i < inputSide * inputSide; ++i)
        {
            texels.add(gBufferMotion.x);
            texels.add(gBufferMotion.y);
            texels.add(1.f);
            texels.add(1.f);
        }

        motion.update(texels.data());
    }
};

void saveOutput(const Vector<Rgb>& output, std::string_view name)
{
    auto image = Image {outputSide, outputSide};

    for (int y = 0; y < outputSide; ++y)
        for (int x = 0; x < outputSide; ++x)
        {
            auto& pixel = output[y * outputSide + x];
            image.set(x, y, Color {pixel.r, pixel.g, pixel.b, 1.f});
        }

    saveForInspection(image, name);
}

void keepsAConstant(Path path)
{
    if (!canRun(path))
        return;

    auto harness = Harness {path};
    check(harness.isValid());

    auto value = Rgb {0.2f, 0.5f, 0.8f};
    auto pattern = constantPattern(value);
    auto tolerance = path == Path::fallback ? 0.005f : 0.02f;

    check(harness.step(pattern));
    check(harness.upscaling.isNative() == (path == Path::native));
    auto first = harness.readOutput();
    check(first.size() == outputSide * outputSide, "the output's size");
    check(largestError(first, value) < tolerance);

    check(harness.steps(7, pattern));
    check(largestError(harness.readOutput(), value) < tolerance);
}

void convergesOnAStaticPattern(Path path, std::string_view goldenName)
{
    if (!canRun(path))
        return;

    auto harness = Harness {path};
    check(harness.isValid());

    auto pattern = Pattern {smoothPattern};
    check(harness.step(pattern));
    auto firstError = meanError(harness.readOutput(), pattern, 2);

    check(harness.steps(convergenceFrames - 1, pattern));
    auto converged = harness.readOutput();
    auto convergedError = meanError(converged, pattern, 2);
    saveOutput(converged, goldenName);

    eacp::LOG("Blocks upscaling, static: first ",
              firstError,
              ", converged ",
              convergedError);
    check(convergedError < 0.75f * firstError);
}

// The G-buffer's motion is turned round for eacp: following it tracks a
// moving pattern far better than ignoring it or reading it backwards.
void followsTheGBuffersMotion(Path path)
{
    if (!canRun(path))
        return;

    auto pixel = 1.f / static_cast<float>(inputSide);

    auto run = [&](Vec2 gBufferMotion)
    {
        auto harness = Harness {path};
        check(harness.isValid());

        for (int frame = 0; frame < convergenceFrames; ++frame)
            harness.step(movedPattern(static_cast<float>(frame) * pixel),
                         gBufferMotion);

        auto last = movedPattern(static_cast<float>(convergenceFrames - 1) * pixel);
        return meanError(harness.readOutput(), last, 4);
    };

    auto followed = run({pixel, 0.f});
    auto reversed = run({-pixel, 0.f});
    auto ignored = run({});

    eacp::LOG("Blocks upscaling, moving: followed ",
              followed,
              ", reversed ",
              reversed,
              ", ignored ",
              ignored);
    check(followed < 0.5f * ignored);
    check(followed < 0.75f * reversed);
}
} // namespace
} // namespace BlocksUpscalingTests

using namespace BlocksUpscalingTests;

auto tUpscaleFallbackConstant =
    test("BlocksUpscaling/fallbackKeepsAConstantAtTheOutputSize") = []
{ keepsAConstant(Path::fallback); };

auto tUpscaleNativeConstant =
    test("BlocksUpscaling/nativeKeepsAConstantAtTheOutputSize") = []
{ keepsAConstant(Path::native); };

auto tUpscaleFallbackConverges =
    test("BlocksUpscaling/fallbackConvergesOnAStaticPattern") = []
{ convergesOnAStaticPattern(Path::fallback, "UpscaleFallback"); };

auto tUpscaleNativeConverges =
    test("BlocksUpscaling/nativeConvergesOnAStaticPattern") = []
{ convergesOnAStaticPattern(Path::native, "UpscaleNative"); };

auto tUpscaleFallbackMotion = test("BlocksUpscaling/fallbackFollowsTheMotion") = []
{ followsTheGBuffersMotion(Path::fallback); };

auto tUpscaleNativeMotion = test("BlocksUpscaling/nativeFollowsTheMotion") = []
{ followsTheGBuffersMotion(Path::native); };

auto tUpscaleMissingDepth =
    test("BlocksUpscaling/aDepthThatCannotBeSampledIsRefused") = []
{
    if (!Device::shared().isValid())
        return;

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = inputSide;
    descriptor.height = inputSide;
    descriptor.format = GPU::TextureFormat::RGBA8Unorm;
    descriptor.renderTarget = true;
    descriptor.depth = true;

    auto harness = Harness {Path::fallback};
    harness.depth = Device::shared().makeTexture(descriptor, nullptr);
    check(!harness.step(constantPattern({0.5f, 0.5f, 0.5f})));
    check(harness.upscaling.getResult() == nullptr);
};

namespace BlocksMotionBlurTests
{
namespace
{
constexpr auto side = 64;
constexpr auto farDepth = 10.f;
constexpr auto nearDepth = 2.f;
constexpr auto dark = 0.1f;
constexpr auto bright = 0.9f;
constexpr auto squareShade = 0.3f;
constexpr auto squareFirst = 24;
constexpr auto squareEnd = 40;

struct Texel final
{
    float value = 0.f;
    Vec2 motion;
    float depth = farDepth;
};

using Field = std::function<Texel(int x, int y)>;

float stripes(int coordinate)
{
    return (coordinate / 4) % 2 == 0 ? dark : bright;
}

Field verticalStripes(Vec2 motion)
{
    return [motion](int x, int) { return Texel {stripes(x), motion}; };
}

Field horizontalStripes(Vec2 motion)
{
    return [motion](int, int y) { return Texel {stripes(y), motion}; };
}

bool insideSquare(int x, int y)
{
    return x >= squareFirst && x < squareEnd && y >= squareFirst && y < squareEnd;
}

Field stillSquareOverMovingStripes(Vec2 motion)
{
    return [motion](int x, int y)
    {
        if (insideSquare(x, y))
            return Texel {squareShade, {}, nearDepth};

        return Texel {stripes(x), motion};
    };
}

GPU::Texture makeHalfTexture(const Vector<float>& values)
{
    auto halves = Vector<std::uint16_t> {};

    for (auto value: values)
        halves.add(GPU::halfFromFloat(value));

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = side;
    descriptor.height = side;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    return Device::shared().makeTexture(descriptor, halves.data());
}

struct FrameView final : GPU::GPUView
{
    void render(GPU::Frame& frame) override { draw(frame); }

    std::function<void(GPU::Frame&)> draw = [](GPU::Frame&) {};
};

struct Blurred final
{
    bool rendered = false;
    Vector<float> values;
    // The longest streak of each tile and its length.
    Vector<Vec3> tiles;
    int tilesAcross = 0;

    float at(int x, int y) const { return values[y * side + x]; }
};

void readTiles(const GPU::Texture& tiles, Blurred& result)
{
    auto halves = Vector<std::uint16_t> {};
    halves.resize(tiles.width() * tiles.height() * 4);
    tiles.read(halves.data());
    result.tilesAcross = tiles.width();

    for (int i = 0; i < halves.size(); i += 4)
        result.tiles.add({GPU::halfToFloat(halves[i]),
                          GPU::halfToFloat(halves[i + 1]),
                          GPU::halfToFloat(halves[i + 2])});
}

Blurred blur(const Field& field, const Blocks::MotionBlurSettings& settings)
{
    auto colour = Vector<float> {};
    auto motion = Vector<float> {};

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            auto texel = field(x, y);
            colour.add(texel.value);
            colour.add(texel.value);
            colour.add(texel.value);
            colour.add(1.f);
            motion.add(texel.motion.x);
            motion.add(texel.motion.y);
            motion.add(texel.depth);
            motion.add(1.f);
        }

    auto scene = makeHalfTexture(colour);
    auto motionTarget = makeHalfTexture(motion);
    auto motionBlur = Blocks::MotionBlur {};
    auto result = Blurred {};

    auto view = FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = [&](GPU::Frame& frame)
    { result.rendered = motionBlur.render(frame, scene, motionTarget, settings); };
    view.renderToImage(1.f);

    if (const auto* output = motionBlur.getResult())
    {
        auto halves = Vector<std::uint16_t> {};
        halves.resize(side * side * 4);
        output->read(halves.data());

        for (int i = 0; i < side * side; ++i)
            result.values.add(GPU::halfToFloat(halves[i * 4]));
    }

    if (const auto* tiles = motionBlur.getTiles())
        readTiles(*tiles, result);

    return result;
}

Blocks::MotionBlurSettings enabledSettings()
{
    auto settings = Blocks::MotionBlurSettings {};
    settings.enabled = true;
    return settings;
}

float largestChange(const Blurred& blurred, const Field& field)
{
    auto largest = 0.f;

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            largest =
                std::max(largest, std::abs(blurred.at(x, y) - field(x, y).value));

    return largest;
}

float rowContrast(const Blurred& blurred, int y, int first, int end)
{
    auto lowest = 1.f;
    auto highest = 0.f;

    for (int x = first; x < end; ++x)
    {
        lowest = std::min(lowest, blurred.at(x, y));
        highest = std::max(highest, blurred.at(x, y));
    }

    return highest - lowest;
}

void save(const Blurred& blurred, std::string_view name)
{
    auto image = Image {side, side};

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            auto value = blurred.at(x, y);
            image.set(x, y, Color {value, value, value, 1.f});
        }

    BlocksRenderTests::saveForInspection(image, name);
}

// A quarter of the image a frame, through a half-open shutter: 8 pixels.
constexpr auto sideways = Vec2 {0.25f, 0.f};
} // namespace
} // namespace BlocksMotionBlurTests

using namespace BlocksMotionBlurTests;

auto tMotionBlurStill = test("BlocksMotionBlur/noMotionLeavesTheImageAlone") = []
{
    if (!Device::shared().isValid())
        return;

    auto field = verticalStripes({});
    auto blurred = blur(field, enabledSettings());
    check(blurred.rendered);
    check(blurred.values.size() == side * side, "the result's size");
    check(largestChange(blurred, field) < 0.002f);
};

auto tMotionBlurAlong = test("BlocksMotionBlur/blursAlongTheMotionOnly") = []
{
    if (!Device::shared().isValid())
        return;

    auto across = blur(verticalStripes(sideways), enabledSettings());
    check(across.rendered && across.values.size() == side * side);
    save(across, "MotionBlurAcross");

    auto contrast = rowContrast(across, side / 2, 8, side - 8);
    eacp::LOG("Blocks motion blur, stripes across the motion: contrast ", contrast);
    check(contrast < 0.25f * (bright - dark), "stripes across the motion blur");

    auto alongField = horizontalStripes(sideways);
    auto along = blur(alongField, enabledSettings());
    check(along.values.size() == side * side);
    check(largestChange(along, alongField) < 0.01f,
          "stripes along the motion stay sharp");
};

auto tMotionBlurTiles = test("BlocksMotionBlur/aTileHoldsItsOneMovingPixel") = []
{
    if (!Device::shared().isValid())
        return;

    struct Pixel final
    {
        int x = 0;
        int y = 0;
    };

    auto settings = enabledSettings();
    auto tileSize = Blocks::motionBlurTileSize(settings);
    auto motion = Vec2 {0.25f, -0.125f};
    auto streak = Blocks::motionBlurStreak(motion,
                                           {side * 1.f, side * 1.f},
                                           settings.shutterFraction,
                                           settings.maxLengthPixels);

    // Inside a tile, in its last column, its last row and its first of both.
    for (auto moving:
         {Pixel {37, 22}, Pixel {47, 30}, Pixel {14, 63}, Pixel {32, 48}})
    {
        auto field = [&](int x, int y)
        {
            auto moves = x == moving.x && y == moving.y;
            return Texel {stripes(x), moves ? motion : Vec2 {}};
        };
        auto blurred = blur(field, settings);
        check(blurred.rendered);
        check(blurred.tilesAcross == side / tileSize);
        check(blurred.tiles.size() == blurred.tilesAcross * blurred.tilesAcross);

        auto holder =
            moving.y / tileSize * blurred.tilesAcross + moving.x / tileSize;

        for (int tile = 0; tile < blurred.tiles.size(); ++tile)
        {
            auto due =
                tile == holder ? Vec3 {streak.x, streak.y, length(streak)} : Vec3 {};
            const auto& held = blurred.tiles[tile];
            check(length(held - due) < 0.02f,
                  eacp::Strings::format("pixel {}, {}: tile {} holds {}, {}, {}",
                                        moving.x,
                                        moving.y,
                                        tile,
                                        held.x,
                                        held.y,
                                        held.z));
        }
    }
};

auto tMotionBlurOff = test("BlocksMotionBlur/disabledDrawsNothing") = []
{
    if (!Device::shared().isValid())
        return;

    auto blurred = blur(verticalStripes(sideways), {});
    check(!blurred.rendered);
    check(blurred.values.empty());
};

auto tMotionBlurDepth = test("BlocksMotionBlur/aStillForegroundStaysSharp") = []
{
    if (!Device::shared().isValid())
        return;

    auto field = stillSquareOverMovingStripes(sideways);
    auto blurred = blur(field, enabledSettings());
    check(blurred.values.size() == side * side);
    save(blurred, "MotionBlurStillSquare");

    auto largest = 0.f;

    for (int y = squareFirst; y < squareEnd; ++y)
        for (int x = squareFirst; x < squareEnd; ++x)
            largest = std::max(largest, std::abs(blurred.at(x, y) - squareShade));

    check(largest < 0.01f, "the square neither smears nor takes the stripes");
    check(rowContrast(blurred, 8, 8, side - 8) < 0.25f * (bright - dark),
          "the stripes behind it blur");
};

auto tGBufferSnapshot =
    test("BlocksGBuffer/aLayerSnapshotKeepsBothTargetsAsTheyStood") = []
{
    if (!Device::shared().isValid())
        return;

    auto filled = [](float value)
    {
        auto values = Vector<float> {};
        values.resize(side * side * 4, value);
        return makeHalfTexture(values);
    };

    auto before = filled(0.25f);
    auto beforeMotion = filled(0.5f);
    auto after = filled(0.75f);
    auto targets = Blocks::GBufferTargets {};
    check(targets.prepare(side, side));
    check(targets.getSurfaceSnapshot() == nullptr, "no snapshot before one");

    auto snapshotted = false;
    auto view = BlocksMotionBlurTests::FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = [&](GPU::Frame& frame)
    {
        frame.copy(before, *targets.getSurface());
        frame.copy(beforeMotion, *targets.getMotion());
        snapshotted = targets.snapshotLayer(frame);
        frame.copy(after, *targets.getSurface());
        frame.copy(after, *targets.getMotion());
    };
    view.renderToImage(1.f);
    check(snapshotted);

    auto centreValueOf = [](const GPU::Texture* texture)
    {
        if (texture == nullptr)
            return -1.f;

        auto halves = Vector<std::uint16_t> {};
        halves.resize(side * side * 4);
        texture->read(halves.data());
        return GPU::halfToFloat(halves[(side * side / 2 + side / 2) * 4]);
    };

    check(std::abs(centreValueOf(targets.getSurfaceSnapshot()) - 0.25f) < 1e-3f,
          "the surface as it stood");
    check(std::abs(centreValueOf(targets.getMotionSnapshot()) - 0.5f) < 1e-3f,
          "the motion as it stood");
    check(std::abs(centreValueOf(targets.getSurface()) - 0.75f) < 1e-3f,
          "the targets drawn on after it");
};

namespace BlocksParticleTests
{
namespace
{
constexpr auto width = 480;
constexpr auto height = 320;
constexpr auto fieldDepth = 4.f;
constexpr auto wallDepth = 2.f;
constexpr auto backgroundDepth = 40.f;

using EACPModels::LightType;
using EACPModels::PunctualLight;
using EACPModels::Span;

using DepthAt = std::function<float(int x, int y)>;

struct Shot final
{
    bool drawn = false;
    Vector<Vec3> colours;

    Vec3 at(int x, int y) const { return colours[y * width + x]; }
};

GPU::Texture makeHdr(const std::function<Vec4(int x, int y)>& texelAt)
{
    auto halves = Vector<std::uint16_t> {};

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto texel = texelAt(x, y);

            for (int channel = 0; channel < 4; ++channel)
                halves.add(GPU::halfFromFloat(texel[channel]));
        }

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    return Device::shared().makeTexture(descriptor, halves.data());
}

Vec3 backgroundAt(int, int y)
{
    auto down = static_cast<float>(y) / height;
    return Vec3 {0.004f, 0.007f, 0.016f} * (1.f + 2.f * down);
}

Mat4 projection()
{
    return Mat4::perspective(static_cast<float>(width) / height, 0.8f, 0.1f, 100.f);
}

float openAir(int, int)
{
    return backgroundDepth;
}

Shot shoot(const Vector<Blocks::ParticleField>& fields,
           const DepthAt& depthAt,
           const Blocks::ParticleLighting& lighting = {},
           float seconds = 3.f,
           const Blocks::DepthOfFieldSettings& lens = {})
{
    auto scene = makeHdr(
        [](int x, int y)
        {
            auto colour = backgroundAt(x, y);
            return Vec4 {colour.x, colour.y, colour.z, 1.f};
        });
    auto depth =
        makeHdr([&](int x, int y) { return Vec4 {0.f, 0.f, depthAt(x, y), 1.f}; });
    auto particles = Blocks::Particles {};
    auto view = Blocks::ParticleView::from(Mat4 {}, projection(), seconds);
    view.sceneDepth = &depth;
    view.lens = lens;
    auto shot = Shot {};

    auto frameView = BlocksMotionBlurTests::FrameView {};
    frameView.setBounds({0.f, 0.f, 4.f, 4.f});
    frameView.draw = [&](GPU::Frame& frame)
    {
        shot.drawn = particles.drawOver(
            frame,
            scene,
            Span<const Blocks::ParticleField>(fields.data(), fields.size()),
            view,
            lighting);
    };
    frameView.renderToImage(1.f);

    if (const auto* output = particles.getResult())
    {
        auto halves = Vector<std::uint16_t> {};
        halves.resize(width * height * 4);
        output->read(halves.data());

        for (int i = 0; i < width * height; ++i)
            shot.colours.add({GPU::halfToFloat(halves[i * 4]),
                              GPU::halfToFloat(halves[i * 4 + 1]),
                              GPU::halfToFloat(halves[i * 4 + 2])});
    }

    return shot;
}

float addedAt(const Shot& shot, int x, int y)
{
    auto added = shot.at(x, y) - backgroundAt(x, y);
    return (added.x + added.y + added.z) / 3.f;
}

float totalAdded(const Shot& shot)
{
    auto total = 0.f;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            total += addedAt(shot, x, y);

    return total;
}

Vec2 pixelOf(const Vec3& point)
{
    auto clip = projection() * Vec4 {point.x, point.y, point.z, 1.f};
    return {(clip.x / clip.w * 0.5f + 0.5f) * width,
            (0.5f - clip.y / clip.w * 0.5f) * height};
}

void save(const Shot& shot, std::string_view name)
{
    auto image = Image {width, height};
    auto display = [](float value)
    { return std::pow(1.f - std::exp(-value * 1.5f), 1.f / 2.2f); };

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto colour = shot.at(x, y);
            image.set(
                x,
                y,
                Color {
                    display(colour.x), display(colour.y), display(colour.z), 1.f});
        }

    BlocksRenderTests::saveForInspection(image, name);
}

Blocks::ParticleField fireflies()
{
    auto field = Blocks::ParticleField {};
    field.centre = {0.f, 0.f, -fieldDepth};
    field.halfExtents = {1.2f, 0.7f, 0.8f};
    field.count = 90;
    field.minSize = 0.06f;
    field.maxSize = 0.2f;
    field.colour = {1.f, 0.72f, 0.2f};
    field.intensity = 4.f;
    field.wanderAmplitude = 0.2f;
    field.flickerRate = 0.4f;
    field.flickerDepth = 0.8f;
    return field;
}

Blocks::ParticleField dust()
{
    auto field = Blocks::ParticleField {};
    field.style = Blocks::ParticleStyle::Lit;
    field.centre = {0.f, 0.f, -fieldDepth};
    field.halfExtents = {2.2f, 1.4f, 1.5f};
    field.count = 3000;
    field.minSize = 0.008f;
    field.maxSize = 0.03f;
    field.drift = {0.03f, -0.02f, 0.f};
    return field;
}

PunctualLight lamp()
{
    auto light = PunctualLight {};
    light.type = LightType::Point;
    light.position = {-0.9f, 0.2f, -fieldDepth};
    light.colour = {1.f, 0.65f, 0.35f};
    light.intensity = 6.f;
    return light;
}

Blocks::ParticleLighting lightingFrom(const PunctualLight& light)
{
    auto lighting = Blocks::ParticleLighting {};
    lighting.lights = Span<const PunctualLight>(&light, 1);
    return lighting;
}
} // namespace
} // namespace BlocksParticleTests

auto tParticlesGlow = test("BlocksParticles/glowWhereTheCpuPutsThem") = []
{
    using namespace BlocksParticleTests;

    if (!Device::shared().isValid())
        return;

    auto field = fireflies();
    auto shot = shoot({field}, openAir);
    check(shot.drawn && shot.colours.size() == width * height);

    auto bounds = Blocks::getParticleBounds(field);
    auto nearCorner =
        pixelOf({bounds.minimum.x, bounds.maximum.y, bounds.maximum.z});
    auto farCorner = pixelOf({bounds.maximum.x, bounds.minimum.y, bounds.maximum.z});
    auto litOutside = 0;
    auto litInside = 0;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto outside = x < nearCorner.x - 3.f || x > farCorner.x + 3.f
                           || y < nearCorner.y - 3.f || y > farCorner.y + 3.f;
            auto lit = addedAt(shot, x, y) > 0.001f;
            litOutside += outside && lit ? 1 : 0;
            litInside += !outside && lit ? 1 : 0;
        }

    check(litOutside == 0, "none outside the volume");
    check(litInside > 500, "and plenty inside");

    auto bright = 0;
    auto found = 0;

    for (int index = 0; index < field.count; ++index)
    {
        auto state = Blocks::getParticleAt(field, index, 3.f);

        if (state.brightness < 0.3f)
            continue;

        auto pixel = pixelOf(state.position);
        auto expected = field.intensity * state.brightness
                        * (field.colour.x + field.colour.y + field.colour.z) / 3.f;
        ++bright;
        found += addedAt(shot, static_cast<int>(pixel.x), static_cast<int>(pixel.y))
                         > expected * 0.5f
                     ? 1
                     : 0;
    }

    check(bright > 10 && found == bright, "each at its place on the CPU");
};

auto tParticlesDepth =
    test("BlocksParticles/hideBehindAndSoftenAgainstTheScene") = []
{
    using namespace BlocksParticleTests;

    if (!Device::shared().isValid())
        return;

    auto field = fireflies();
    auto open = shoot({field}, openAir);
    auto halfWall = shoot({field},
                          [](int x, int)
                          { return x < width / 2 ? wallDepth : backgroundDepth; });
    auto behindWall = 0.f;
    auto change = 0.f;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (x < width / 2)
                behindWall = std::max(behindWall, addedAt(halfWall, x, y));
            else
                change = std::max(change, length(halfWall.at(x, y) - open.at(x, y)));

    check(behindWall < 1e-3f, "nothing shows through the wall");
    check(change < 1e-3f, "nothing changes beside it");

    auto throughMiddle = [](int, int) { return fieldDepth; };
    auto hard = field;
    hard.softDistance = 1e-3f;
    auto soft = field;
    soft.softDistance = 0.6f;
    auto hardLight = totalAdded(shoot({hard}, throughMiddle));
    auto softLight = totalAdded(shoot({soft}, throughMiddle));
    auto openLight = totalAdded(open);
    check(hardLight < openLight * 0.9f, "a plane through the field hides some");
    check(softLight < hardLight * 0.9f && softLight > 0.f, "and softens the rest");
};

auto tParticlesLit = test("BlocksParticles/litOnesScatterTheLightThatArrives") = []
{
    using namespace BlocksParticleTests;

    if (!Device::shared().isValid())
        return;

    auto light = lamp();
    check(std::abs(totalAdded(shoot({dust()}, openAir))) < 1.f,
          "dark without a light");

    auto lit = shoot({dust()}, openAir, lightingFrom(light));
    auto beside = 0.f;
    auto across = 0.f;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            (x < width / 2 ? beside : across) += addedAt(lit, x, y);

    check(beside > across * 2.f && across > 0.f, "brightest around the lamp");

    auto ambient = Blocks::ParticleLighting {};
    ambient.ambient = {0.2f, 0.2f, 0.2f};
    check(totalAdded(shoot({dust()}, openAir, ambient)) > 5.f);

    save(shoot({dust(), fireflies()}, openAir, lightingFrom(light)), "Particles");
};

auto tParticlesOutOfFocus =
    test("BlocksParticles/outOfFocusTheyAreDiscsOfTheSameLight") = []
{
    using namespace BlocksParticleTests;

    if (!Device::shared().isValid())
        return;

    auto litPixels = [](const Shot& shot)
    {
        auto lit = 0;

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                lit += addedAt(shot, x, y) > 0.002f ? 1 : 0;

        return lit;
    };

    auto focusedAt = [](float distance)
    {
        auto lens = Blocks::DepthOfFieldSettings {};
        lens.enabled = true;
        lens.focusDistance = distance;
        lens.focalLength = 0.1f;
        return lens;
    };

    auto firefly = fireflies();
    firefly.count = 1;
    firefly.halfExtents = {0.4f, 0.3f, 0.01f};
    firefly.wanderAmplitude = 0.f;
    firefly.flickerDepth = 0.f;
    firefly.lifetime = 0.f;
    firefly.intensity = 40.f;

    auto mote = firefly;
    mote.style = Blocks::ParticleStyle::Lit;
    mote.intensity = 200.f;
    auto ambient = Blocks::ParticleLighting {};
    ambient.ambient = {1.f, 1.f, 1.f};

    for (const auto& field: {firefly, mote})
    {
        auto plain = shoot({field}, openAir, ambient);
        auto sharp = shoot({field}, openAir, ambient, 3.f, focusedAt(fieldDepth));
        auto soft = shoot({field}, openAir, ambient, 3.f, focusedAt(1.f));

        check(std::abs(totalAdded(sharp) / totalAdded(plain) - 1.f) < 0.02f,
              "in focus it keeps its light");
        check(litPixels(soft) > litPixels(sharp) * 3 / 2,
              eacp::Strings::format(
                  "it spreads: {} -> {} pixels", litPixels(sharp), litPixels(soft)));
        check(std::abs(totalAdded(soft) / totalAdded(sharp) - 1.f) < 0.05f,
              eacp::Strings::format("its light: {:.2f} -> {:.2f}",
                                    totalAdded(sharp),
                                    totalAdded(soft)));
    }

    save(shoot({fireflies()}, openAir, {}, 3.f, focusedAt(1.f)),
         "ParticlesOutOfFocus");
};

auto tParticlesNone = test("BlocksParticles/nothingToDrawMakesNoResult") = []
{
    using namespace BlocksParticleTests;

    if (!Device::shared().isValid())
        return;

    auto none = fireflies();
    none.count = 0;
    check(!shoot({}, openAir).drawn);
    check(!shoot({none}, openAir).drawn);
};
