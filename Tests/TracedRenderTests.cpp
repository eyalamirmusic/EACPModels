#include "GoldenImages.h"
#include "GoldenScenes.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

// The renderer's ray-traced lighting, light shafts and depth of field on the
// ground-and-cube scene: each effect against the same frame without it, at
// points whose change is known, then against
// Goldens/<family>/<name>.png where this backend has one.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::Graphics::Image;

namespace TracedRenderTests
{
namespace
{
using GoldenScenes::overheadCamera;
using GoldenScenes::shadowImageSize;
using GoldenScenes::shadowOptions;

// Enough frames for the denoisers' histories to settle.
constexpr auto settleFrames = 6;

struct Rendered
{
    Image image;
    bool traced = false;
};

Rendered renderFrames(const Model& model,
                      const Vector<PunctualLight>& lights,
                      const RenderOptions& options,
                      const SceneCamera& camera = overheadCamera())
{
    auto view = ModelImageView {GpuModel::upload(model), camera, options};
    replaceLights(view.gpuModel, lights);
    view.renderer.setEnvironment(EnvironmentLighting::neutral());

    auto image = Image {};

    for (int frame = 0; frame < settleFrames; ++frame)
        image = view.renderImage(shadowImageSize, shadowImageSize);

    return {image, view.renderer.tracedLighting().result() != nullptr};
}

float brightnessAt(const Image& image, const SceneCamera& camera, const Vec3& point)
{
    return brightness(pixelAt(image, camera.viewProjection(1.f), point));
}

// How many pixels of the column's top half sit between a fifth and four
// fifths of the way from its darkest to its brightest: the width of the
// edge it crosses there.
int edgeWidthOf(const Image& image, int column)
{
    auto rows = image.height() / 2;
    auto darkest = 1.f;
    auto brightest = 0.f;

    for (int y = 0; y < rows; ++y)
    {
        auto value = brightness(image.at(column, y));
        darkest = std::min(darkest, value);
        brightest = std::max(brightest, value);
    }

    auto low = darkest + (brightest - darkest) * 0.2f;
    auto high = darkest + (brightest - darkest) * 0.8f;
    auto width = 0;

    for (int y = 0; y < rows; ++y)
    {
        auto value = brightness(image.at(column, y));
        width += value > low && value < high ? 1 : 0;
    }

    return width;
}

void checkGolden(const Image& image, std::string_view name)
{
    GoldenImages::saveRender(image, name);

    auto family = GoldenImages::backendFamily();

    if (!GoldenImages::loadGolden(family, name).isValid()
        && !GoldenImages::updatingGoldens())
    {
        eacp::Console::print(eacp::Strings::format(
            "{}: no {} golden yet, compared nothing", name, family));
        return;
    }

    // The traced effects are noisy before the denoiser and differ in their
    // last bits between devices.
    auto tolerance = GoldenImages::Tolerance {};
    tolerance.meanError = 2.f;
    check(GoldenImages::matchesGolden(image, name, tolerance));
}

// The cube in a material of its own, so the ground's can change alone.
Model groundAndCubeApart(const Material& ground)
{
    auto model = makeGroundAndCube();
    auto cube = model.materials[0];
    model.materials[0] = ground;
    model.materials.add(cube);
    model.meshes[1].primitives[0].materialIndex = 1;
    return model;
}

SceneCamera lowFrontCamera()
{
    auto orbit = OrbitCamera {};
    orbit.target = {0.f, 0.5f, 0.f};
    orbit.yaw = 0.f;
    orbit.pitch = 0.25f;
    orbit.distance = 5.f;
    orbit.nearPlane = 0.05f;
    orbit.farPlane = 50.f;
    return orbit.sceneCamera();
}
} // namespace
} // namespace TracedRenderTests

using namespace TracedRenderTests;

auto tTracedOcclusion = test("TracedRender/ambientOcclusionDarkensUnderTheCube") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = shadowOptions(false);
    options.environmentIntensity = 0.5f;
    options.rtAoRadius = 1.5f;
    auto traced = options;
    traced.rtAo = true;

    auto lights = Vector<PunctualLight> {};
    auto off = renderFrames(makeGroundAndCube(), lights, options);
    auto on = renderFrames(makeGroundAndCube(), lights, traced);
    check(on.traced, "the frame was traced");
    check(!off.traced, "nothing is traced while the options are off");

    if (!on.image.isValid() || !off.image.isValid())
        return;

    auto camera = overheadCamera();
    auto under = Vec3 {0.f, 0.f, 0.4f};
    auto open = Vec3 {-1.6f, 0.f, 1.6f};
    auto underOff = brightnessAt(off.image, camera, under);
    auto underOn = brightnessAt(on.image, camera, under);
    auto openOff = brightnessAt(off.image, camera, open);
    auto openOn = brightnessAt(on.image, camera, open);
    auto measured =
        eacp::Strings::format("under {:.3f} -> {:.3f}, open {:.3f} -> {:.3f}",
                              underOff,
                              underOn,
                              openOff,
                              openOn);

    check(underOff - underOn > 0.05f,
          "the ground under the cube darkens: " + measured);
    check(std::abs(openOn - openOff) < 0.03f,
          "open ground keeps its light: " + measured);

    auto change = brightnessChange(off.image, on.image, 0.02f);
    check(change.largestBrightening < 0.03f, "occlusion only takes light away");
    checkGolden(on.image, "TracedAmbientOcclusion");
};

auto tTracedShadow = test("TracedRender/rectLightCastsASoftTracedShadow") = []
{
    if (!Device::shared().isValid())
        return;

    auto light = makeRectLight({0.f, 2.f, -0.8f}, {0.f, 0.f, 0.4f}, 1.8f, 0.5f, 6.f);
    auto lights = Vector<PunctualLight> {light};
    auto options = shadowOptions(false);
    options.environmentIntensity = 0.05f;
    auto traced = options;
    traced.rtShadows = true;

    auto off = renderFrames(makeGroundAndCube(), lights, options);
    auto on = renderFrames(makeGroundAndCube(), lights, traced);
    check(on.traced);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    // The cube's centre (0, 0.8, 0) seen from the rect's centre lands on the
    // ground at z = 0.53.
    auto camera = overheadCamera();
    auto shadowed = Vec3 {0.f, 0.f, 0.6f};
    auto open = Vec3 {-1.5f, 0.f, 0.f};
    auto shadowedOff = brightnessAt(off.image, camera, shadowed);
    auto shadowedOn = brightnessAt(on.image, camera, shadowed);
    auto openOff = brightnessAt(off.image, camera, open);
    auto openOn = brightnessAt(on.image, camera, open);
    auto measured =
        eacp::Strings::format("shadow {:.3f} -> {:.3f}, open {:.3f} -> {:.3f}",
                              shadowedOff,
                              shadowedOn,
                              openOff,
                              openOn);

    check(shadowedOff - shadowedOn > 0.1f,
          "the cube shadows the ground: " + measured);
    check(std::abs(openOn - openOff) < 0.03f,
          "open ground keeps its light: " + measured);

    // An area light's shadow has a penumbra: between the umbra and the lit
    // ground, some pixels are part lit.
    auto change = brightnessChange(off.image, on.image, 0.02f);
    auto deep = brightnessChange(off.image, on.image, 0.2f);
    check(change.darkened > deep.darkened, "a penumbra around the umbra");
    check(change.largestBrightening < 0.03f, "shadows only take light away");
    checkGolden(on.image, "TracedRectShadow");
};

auto tTracedReflections = test("TracedRender/aMirrorFloorReflectsTheCube") = []
{
    if (!Device::shared().isValid())
        return;

    auto mirror = Material {};
    mirror.baseColourFactor = {0.9f, 0.9f, 0.9f, 1.f};
    mirror.metallicFactor = 1.f;
    mirror.roughnessFactor = 0.f;
    auto model = groundAndCubeApart(mirror);

    auto lights = Vector<PunctualLight> {makeSunLight({0.3f, -1.f, -0.5f}, 3.f)};
    auto options = shadowOptions(false);
    options.environmentIntensity = 0.1f;
    auto traced = options;
    traced.rtReflections = true;

    auto camera = lowFrontCamera();
    auto off = renderFrames(model, lights, options, camera);
    auto on = renderFrames(model, lights, traced, camera);
    check(on.traced);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    // From the low camera the floor at z = 1.5 mirrors the cube's sunlit
    // front face; without tracing it mirrors only the dim environment.
    auto reflection = Vec3 {0.f, 0.f, 1.5f};
    auto before = brightnessAt(off.image, camera, reflection);
    auto after = brightnessAt(on.image, camera, reflection);
    check(after - before > 0.1f,
          eacp::Strings::format(
              "the cube shows in the floor: {:.3f} -> {:.3f}", before, after));

    auto cube = Vec3 {0.f, 0.8f, 0.3f};
    check(std::abs(brightnessAt(on.image, camera, cube)
                   - brightnessAt(off.image, camera, cube))
              < 0.03f,
          "the diffuse cube itself is unchanged");
    checkGolden(on.image, "TracedReflections");
};

auto tLightShafts = test("TracedRender/lightShaftsBrightenTheAir") = []
{
    if (!Device::shared().isValid())
        return;

    auto lights = Vector<PunctualLight> {makeSunLight({0.6f, -1.f, -0.3f}, 3.f)};
    auto options = shadowOptions(true);
    options.environmentIntensity = 0.05f;
    auto hazy = options;
    hazy.lightShafts.enabled = true;
    hazy.lightShafts.density = 0.08f;

    auto off = renderFrames(makeGroundAndCube(), lights, options);
    auto on = renderFrames(makeGroundAndCube(), lights, hazy);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    auto change = brightnessChange(off.image, on.image, 0.01f);
    check(change.changed > 0.5f,
          eacp::Strings::format("most of the view gains haze: {:.3f}",
                                change.changed));
    check(change.darkened < 0.01f, "haze only adds light");
    checkGolden(on.image, "LightShafts");
};

auto tSpotShafts = test("TracedRender/lightShaftsFromEverySpot") = []
{
    if (!Device::shared().isValid())
        return;

    auto left = Vec3 {-1.2f, 0.f, 0.f};
    auto right = Vec3 {1.2f, 0.f, 0.f};
    auto spotOver = [](const Vec3& ground)
    {
        return makeSpotLight(
            ground + Vec3 {0.f, 2.5f, 0.f}, ground, 150.f, 0.15f, 0.25f);
    };
    auto lights = Vector<PunctualLight> {spotOver(left), spotOver(right)};
    auto options = shadowOptions(true);
    options.environmentIntensity = 0.05f;
    auto hazy = options;
    hazy.lightShafts.enabled = true;
    hazy.lightShafts.density = 0.25f;

    auto off = renderFrames(makeGroundAndCube(), lights, options);
    auto on = renderFrames(makeGroundAndCube(), lights, hazy);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    auto camera = overheadCamera();
    auto gainAt = [&](const Vec3& under)
    {
        auto behind = under + Vec3 {0.f, 0.f, -0.9f};
        return brightnessAt(on.image, camera, behind)
               - brightnessAt(off.image, camera, behind);
    };
    check(gainAt(left) > 0.01f,
          eacp::Strings::format("the first spot's beam: {:.3f}", gainAt(left)));
    check(gainAt(right) > 0.01f,
          eacp::Strings::format("the second spot's beam: {:.3f}", gainAt(right)));
};

auto tDepthOfField = test("TracedRender/depthOfFieldBlursOutOfFocus") = []
{
    if (!Device::shared().isValid())
        return;

    auto lights = Vector<PunctualLight> {makeSunLight({0.6f, -1.f, -0.3f}, 3.f)};
    auto options = shadowOptions(true);
    auto blurred = options;
    blurred.depthOfField.enabled = true;
    blurred.depthOfField.focusDistance = 20.f;
    blurred.depthOfField.focalLength = 0.2f;
    blurred.depthOfField.fNumber = 1.4f;

    auto off = renderFrames(makeGroundAndCube(), lights, options);
    auto on = renderFrames(makeGroundAndCube(), lights, blurred);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    // The ground's far edge against the background, down the middle column.
    auto widthOff = edgeWidthOf(off.image, off.image.width() / 2);
    auto widthOn = edgeWidthOf(on.image, on.image.width() / 2);
    check(widthOn >= widthOff + 3,
          eacp::Strings::format(
              "the edge spreads: {} -> {} pixels", widthOff, widthOn));
    checkGolden(on.image, "DepthOfField");
};
