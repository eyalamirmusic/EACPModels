#include "GoldenImages.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace RenderTestHelpers;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

auto tLayoutLevels = test("SceneColourLayout/levelsHalveDownToOneTexel") = []
{
    auto layout = SceneColourLayout::forTarget(320, 240);
    check(layout.factor == 1, "a small target is copied at full size");
    check(layout.levels.size() == 10, "320 to 1 wide, 240 to 1 high");
    check(layout.levels[0] == SceneColourLevel {20, 320, 240},
          "after a two-record table entry per level");
    check(layout.levels[1] == SceneColourLevel {20 + 320 * 240, 160, 120});
    check(layout.levels.back().width == 1 && layout.levels.back().height == 1);

    auto last = layout.levels.back();
    check(layout.recordCount == last.firstRecord + 1);
    check(layout.bytes() == layout.recordCount * SceneColourLayout::recordBytes);

    auto table = layout.table();
    check(table.size() == layout.levels.size() * 4);
    check(table[4] == static_cast<float>(layout.levels[1].firstRecord));
    check(table[5] == 160.f && table[6] == 120.f);
};

auto tLayoutOdd = test("SceneColourLayout/oddSidesRoundUp") = []
{
    auto layout = SceneColourLayout::forTarget(5, 3);
    auto sizes = Vector<SceneColourLevel> {};

    for (const auto& level: layout.levels)
        sizes.add({0, level.width, level.height});

    check(sizes
          == Vector<SceneColourLevel> {{0, 5, 3}, {0, 3, 2}, {0, 2, 1}, {0, 1, 1}});
};

auto tLayoutLarge = test("SceneColourLayout/largeTargetsScaleDown") = []
{
    auto ultraHd = SceneColourLayout::forTarget(3840, 2160);
    check(ultraHd.factor == 1, "4K keeps its full resolution");
    check(ultraHd.levels[0].width == 3840 && ultraHd.levels[0].height == 2160);

    auto eightK = SceneColourLayout::forTarget(7680, 4320);
    check(eightK.factor == 2);
    check(eightK.levels[0].width == 3840);

    auto huge = SceneColourLayout::forTarget(32768, 16384);
    check(huge.factor == 4, "the factor stops at 4");
    check(huge.levels[0].width == 8192);

    check(SceneColourLayout::forTarget(0, 10).empty());
};

namespace
{
struct GlassView final : GPUView
{
    explicit GlassView(const Model& model)
        : gpuModel(GpuModel::upload(model))
    {
        setSampleCount(1);
        options.sampleCount = 1;
        camera.frame(gpuModel.bounds);
        camera.yaw = 0.f;
        camera.pitch = 0.f;
        renderer.setEnvironment(EnvironmentLighting::neutral());
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

struct Rendered
{
    Image image;
    SceneDraws draws;
};

int addSphere(Model& model, float radius, const Material& material, const TRS& at)
{
    model.materials.add(material);
    auto primitive = makeUvSphere(
        {.radius = radius, .materialIndex = model.materials.size() - 1});

    auto mesh = Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);

    auto node = Node {};
    node.meshIndex = model.meshes.size() - 1;
    node.local = at;
    model.nodes.add(node);

    if (model.scenes.empty())
    {
        model.scenes.add(Scene {});
        model.defaultScene = 0;
    }

    model.scenes[0].roots.add(model.nodes.size() - 1);
    return model.nodes.size() - 1;
}

Bounds boxBounds(const Vec3& minimum, const Vec3& maximum)
{
    auto bounds = Bounds {};
    bounds.minimum = minimum;
    bounds.maximum = maximum;
    return bounds;
}

TRS placedAt(const Vec3& translation, float scale = 1.f)
{
    auto trs = TRS {};
    trs.translation = translation;
    trs.scale = {scale, scale, scale};
    return trs;
}

Material glass(float roughness)
{
    auto material = Material {};
    material.metallicFactor = 0.f;
    material.roughnessFactor = roughness;
    material.transmission = TransmissionLayer {.factor = 1.f};
    return material;
}

Material glowingRed()
{
    auto material = Material {};
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.emissiveFactor = {1.f, 0.f, 0.f};
    return material;
}

// A glass sphere at the origin, and optionally a small red light-emitting
// sphere behind it on the camera's axis.
Model glassScene(float roughness, bool redBehind)
{
    auto model = Model {};
    addSphere(model, 1.f, glass(roughness), placedAt({}));

    if (redBehind)
        addSphere(model, 0.35f, glowingRed(), placedAt({0.f, 0.f, -2.f}));

    model.bounds = boxBounds({-1.f, -1.f, -2.35f}, {1.f, 1.f, 1.f});
    return model;
}

Rendered renderGlass(const Model& model, std::string_view name)
{
    auto view = GlassView {model};
    view.setBounds({0.f, 0.f, 128.f, 128.f});
    auto image = view.renderToImage(1.f);

    if (image.isValid())
        GoldenImages::saveRender(image, name);

    return {image, view.renderer.lastSceneDraws()};
}

// The glass lit by one light only: no image-based light, clamped tone. With
// framing, the camera shows only that part of the model.
Rendered renderLitGlass(const Model& model,
                        const PunctualLight& light,
                        std::string_view name,
                        bool shadows = false,
                        std::optional<Bounds> framing = {})
{
    auto view = GlassView {model};
    auto lights = Vector<PunctualLight> {light};
    view.gpuModel.lights = lights;
    view.gpuModel.lightBuffer = makeLightBuffer(Device::shared(), lights);
    view.options.environmentIntensity = 0.f;
    view.options.tonemapper = Tonemapper::Clamp;
    view.options.shadows.enabled = shadows;

    if (framing)
        view.camera.frame(*framing);

    view.setBounds({0.f, 0.f, 128.f, 128.f});
    auto image = view.renderToImage(1.f);

    if (image.isValid())
        GoldenImages::saveRender(image, name);

    return {image, view.renderer.lastSceneDraws()};
}

PunctualLight lightFromCamera(float intensity)
{
    auto light = PunctualLight {};
    light.type = LightType::Directional;
    light.direction = {0.f, 0.f, -1.f};
    light.intensity = intensity;
    return light;
}

Color centreMean(const Image& image, int radius = 3)
{
    auto sum = Color {0.f, 0.f, 0.f, 1.f};
    auto count = 0;
    auto cx = image.width() / 2;
    auto cy = image.height() / 2;

    for (int y = cy - radius; y < cy + radius; ++y)
        for (int x = cx - radius; x < cx + radius; ++x)
        {
            auto pixel = image.at(x, y);
            sum = {sum.r + pixel.r, sum.g + pixel.g, sum.b + pixel.b, 1.f};
            ++count;
        }

    auto scale = 1.f / static_cast<float>(std::max(count, 1));
    return {sum.r * scale, sum.g * scale, sum.b * scale, 1.f};
}
} // namespace

auto tBehindGlass = test("Transmission/objectBehindGlassShowsThrough") = []
{
    if (!drawsLargeShaders())
        return;

    auto withRed = renderGlass(glassScene(0.f, true), "GlassRedBehind");
    auto empty = renderGlass(glassScene(0.f, false), "GlassAlone");
    check(withRed.image.isValid() && empty.image.isValid());

    check(redness(centreMean(withRed.image)) > 0.2f,
          "the red sphere is seen through the glass");
    check(std::abs(redness(centreMean(empty.image))) < 0.05f,
          "the glass alone passes the grey studio");
};

auto tCopyOnlyWhenNeeded =
    test("Transmission/sceneCopiedOnlyForTransmissiveDraws") = []
{
    if (!drawsLargeShaders())
        return;

    auto withGlass = renderGlass(glassScene(0.f, true), "GlassRedBehind");
    check(withGlass.draws.sceneColourCopied);
    check(withGlass.draws.transmissiveDraws == 1);
    check(withGlass.draws.transmissionLayers == 1, "one copy without nesting");
    check(withGlass.draws.draws == 2, "both spheres drawn across the two passes");

    auto opaqueModel = Model {};
    addSphere(opaqueModel, 1.f, glowingRed(), placedAt({}));
    opaqueModel.bounds = boxBounds({-1.f, -1.f, -1.f}, {1.f, 1.f, 1.f});

    auto opaque = renderGlass(opaqueModel, "OpaqueRedOnly");
    check(!opaque.draws.sceneColourCopied);
    check(opaque.draws.transmissiveDraws == 0);
    check(opaque.draws.draws == 1);
};

auto tRoughBlurs = test("Transmission/roughGlassBlursWhatIsBehind") = []
{
    if (!drawsLargeShaders())
        return;

    auto smooth = redness(
        centreMean(renderGlass(glassScene(0.f, true), "GlassRedBehind").image));
    auto rough = redness(
        centreMean(renderGlass(glassScene(1.f, true), "RoughGlassRedBehind").image));
    check(rough < smooth * 0.5f, "rough glass spreads the small red sphere out");
};

namespace
{
Primitive flatStrip(float y, float z, float depth, int materialIndex)
{
    constexpr auto reach = 20.f;
    auto strip = Primitive {};
    strip.materialIndex = materialIndex;
    appendParallelogram(
        strip, {-reach, y, z + depth}, {2.f * reach, 0.f, 0.f}, {0.f, 0.f, -depth});
    return strip;
}

// Deep water filling the view over glowing stripes that run across it.
Model stripesUnderWater()
{
    constexpr auto stripes = 160;
    constexpr auto stripeDepth = 0.125f;

    auto model = Model {};
    auto water = glass(0.f);
    water.volume = VolumeLayer {.thicknessFactor = 2.f};
    model.materials.add(water);
    model.materials.add(glowingRed());

    auto mesh = Mesh {};
    mesh.primitives.add(flatStrip(0.f, -20.f, 40.f, 0));

    for (int i = 0; i < stripes; ++i)
        mesh.primitives.add(
            flatStrip(-0.5f, (i - stripes / 2) * 2.f * stripeDepth, stripeDepth, 1));

    model.meshes.add(mesh);

    auto node = Node {};
    node.meshIndex = 0;
    model.nodes.add(node);
    model.bounds = boxBounds({-1.f, -1.f, -1.f}, {1.f, 1.f, 1.f});
    return model;
}
} // namespace

auto tScreenEdge = test("Transmission/refractionPastTheScreenRepeatsNoEdge") = []
{
    if (!drawsLargeShaders())
        return;

    auto view = GlassView {stripesUnderWater()};
    view.camera.pitch = 0.6f;
    view.setBounds({0.f, 0.f, 128.f, 128.f});
    auto image = view.renderToImage(1.f);
    check(image.isValid());

    if (!image.isValid())
        return;

    GoldenImages::saveRender(image, "RefractionAtScreenEdge");

    auto least = 1.f;
    auto most = 0.f;

    for (int y = image.height() - 14; y < image.height(); ++y)
    {
        auto seen = redness(image.at(image.width() / 2, y));
        least = std::min(least, seen);
        most = std::max(most, seen);
    }

    check(most - least > 0.3f,
          eacp::Strings::format(
              "the stripes go on to the bottom row: {:.3f} to {:.3f}", least, most));
};

auto tVolumeScale = test("Transmission/thicknessFollowsNodeScale") = []
{
    if (!drawsLargeShaders())
        return;

    auto tintedGlass = [](float scale, std::string_view name)
    {
        auto material = glass(0.f);
        material.volume = VolumeLayer {.thicknessFactor = 0.5f,
                                       .attenuationDistance = 1.f,
                                       .attenuationColour = {1.f, 0.3f, 0.3f}};
        auto model = Model {};
        addSphere(model, 1.f, material, placedAt({}, scale));
        model.bounds = boxBounds({-scale, -scale, -scale}, {scale, scale, scale});
        return redness(centreMean(renderGlass(model, name).image));
    };

    auto small = tintedGlass(1.f, "RedVolumeScale1");
    auto large = tintedGlass(3.f, "RedVolumeScale3");
    check(large > small + 0.05f,
          "a node three times larger is three times as thick");
};

auto tInstanceScale = test("Transmission/thicknessFollowsInstanceScale") = []
{
    if (!drawsLargeShaders())
        return;

    auto tintedGlass =
        [](float nodeScale, float instanceScale, std::string_view name)
    {
        auto material = glass(0.f);
        material.volume = VolumeLayer {.thicknessFactor = 0.5f,
                                       .attenuationDistance = 1.f,
                                       .attenuationColour = {1.f, 0.3f, 0.3f}};
        auto model = Model {};
        auto node = addSphere(model, 1.f, material, placedAt({}, nodeScale));

        if (instanceScale != 1.f)
            model.nodes[node].instances.add(placedAt({}, instanceScale));

        auto extent = nodeScale * instanceScale;
        model.bounds =
            boxBounds({-extent, -extent, -extent}, {extent, extent, extent});
        return redness(centreMean(renderGlass(model, name).image));
    };

    auto plain = tintedGlass(1.f, 1.f, "RedVolumeScale1");
    auto byNode = tintedGlass(3.f, 1.f, "RedVolumeScale3");
    auto byInstance = tintedGlass(1.f, 3.f, "RedVolumeInstanceScale3");
    auto byBoth = tintedGlass(1.5f, 2.f, "RedVolumeNodeAndInstanceScale");

    check(byInstance > plain + 0.05f, "a three times larger instance is thicker");
    check(std::abs(byInstance - byNode) < 0.02f,
          "an instance's scale thickens it as the node's scale does");
    check(std::abs(byBoth - byNode) < 0.02f, "the two scales multiply");
};

auto tLightInFront = test("Transmission/lightInFrontShinesThroughRoughGlass") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = glassScene(1.f, false);
    auto dark = renderLitGlass(model, lightFromCamera(0.f), "RoughGlassUnlit");
    auto lit = renderLitGlass(model, lightFromCamera(8.f), "RoughGlassLitFromFront");
    check(dark.image.isValid() && lit.image.isValid());

    auto brightness = [](const Color& colour)
    { return (colour.r + colour.g + colour.b) / 3.f; };
    auto gain =
        brightness(centreMean(lit.image)) - brightness(centreMean(dark.image));
    check(gain > 0.3f,
          "the light behind the camera passes into the rough glass, which glows");
};

auto tLightBehind = test("Transmission/lightBehindShinesThroughSmoothGlass") = []
{
    if (!drawsLargeShaders())
        return;

    auto behind = lightFromCamera(4.f);
    behind.direction = {0.f, 0.f, 1.f};
    auto model = glassScene(0.f, false);
    auto dark = renderLitGlass(model, lightFromCamera(0.f), "GlassUnlit");
    auto lit = renderLitGlass(model, behind, "GlassLitFromBehind");
    check(dark.image.isValid() && lit.image.isValid());

    auto peak = 0.f;

    for (int y = 0; y < lit.image.height(); ++y)
        for (int x = 0; x < lit.image.width(); ++x)
            peak = std::max(peak, lit.image.at(x, y).r - dark.image.at(x, y).r);

    check(peak > 0.5f, "the light facing the camera shines through the glass");
};

auto tFrontLightShadowed =
    test("Transmission/occluderShadowsTheLightThroughGlass") = []
{
    if (!drawsLargeShaders())
        return;

    // A sun straight above rough glass, with or without an opaque ball
    // above it, out of the camera's view, in its way.
    auto sceneWith = [](bool occluded)
    {
        auto model = Model {};
        addSphere(model, 1.f, glass(1.f), placedAt({}));

        if (occluded)
            addSphere(model, 1.5f, Material {}, placedAt({0.f, 4.f, 0.f}));

        model.bounds = boxBounds({-1.5f, -1.f, -1.5f}, {1.5f, 5.5f, 1.5f});
        return model;
    };

    auto sun = lightFromCamera(8.f);
    sun.direction = {0.f, -1.f, 0.f};
    auto glassOnly = boxBounds({-1.f, -1.f, -1.f}, {1.f, 1.f, 1.f});

    auto open =
        renderLitGlass(sceneWith(false), sun, "GlassUnderSun", true, glassOnly);
    auto shaded = renderLitGlass(
        sceneWith(true), sun, "GlassUnderOccludedSun", true, glassOnly);
    check(open.image.isValid() && shaded.image.isValid());

    auto upperMean = [](const Image& image)
    {
        auto sum = 0.f;
        auto count = 0;
        auto cx = image.width() / 2;
        auto cy = image.height() / 2;

        for (int y = cy - 26; y < cy - 10; ++y)
            for (int x = cx - 8; x < cx + 8; ++x)
            {
                auto pixel = image.at(x, y);
                sum += (pixel.r + pixel.g + pixel.b) / 3.f;
                ++count;
            }

        return sum / static_cast<float>(std::max(count, 1));
    };

    check(upperMean(open.image) > 0.4f, "the sun shines through the glass top");
    check(upperMean(shaded.image) < upperMean(open.image) - 0.25f,
          "the ball's shadow stops the sun passing through the glass");
};

namespace
{
Material redGlass()
{
    auto material = glass(0.f);
    material.baseColourFactor = {1.f, 0.f, 0.f, 1.f};
    return material;
}

Material glowingWhite()
{
    auto material = Material {};
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.emissiveFactor = {1.f, 1.f, 1.f};
    return material;
}

// A red glass sphere in front of a white light-emitting one, and optionally a
// clear glass pane, a sphere, in front of both on the camera's axis.
Model nestedGlassScene(bool withPane)
{
    auto model = Model {};

    if (withPane)
        addSphere(model, 1.f, glass(0.f), placedAt({}));

    addSphere(model, 0.5f, redGlass(), placedAt({0.f, 0.f, -2.f}));
    addSphere(model, 1.5f, glowingWhite(), placedAt({0.f, 0.f, -4.f}));
    model.bounds = boxBounds({-1.5f, -1.5f, -5.5f}, {1.5f, 1.5f, 1.f});
    return model;
}
} // namespace

auto tNestedGlass = test("Transmission/glassSeesGlassBehindIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto nested = renderGlass(nestedGlassScene(true), "GlassInFrontOfRedGlass");
    auto alone = renderGlass(nestedGlassScene(false), "RedGlassAlone");
    check(nested.image.isValid() && alone.image.isValid());

    auto seenThroughPane = redness(centreMean(nested.image));
    auto seenDirectly = redness(centreMean(alone.image));
    check(seenDirectly > 0.2f, "the red glass tints the white light behind it");
    check(seenThroughPane > 0.2f, "the red glass is seen through the clear pane");
    check(std::abs(seenThroughPane - seenDirectly) < 0.2f,
          "the clear pane barely changes it");

    check(nested.draws.transmissionLayers == 2, "the pane draws a layer later");
    check(nested.draws.transmissiveDraws == 2);
    check(alone.draws.transmissionLayers == 1);
};

namespace
{
struct Shot
{
    Image image;
    SceneDraws draws;
    int copyPasses = 0;
    int glassPasses = 0;
};

// Several frames, for the pass timings of one to have come back.
Shot shootAround(const Model& model,
                 const Vec3& centre,
                 int sampleCount,
                 bool culls,
                 std::string_view name)
{
    auto view = GlassView {model};
    auto reach = Vec3 {1.5f, 1.5f, 1.5f};
    view.camera.frame(boxBounds(centre - reach, centre + reach));
    view.options.sampleCount = sampleCount;
    view.options.frustumCulling = culls;
    view.setBounds({0.f, 0.f, 128.f, 128.f});

    auto shot = Shot {};

    for (int i = 0; i < 6; ++i)
        shot.image = view.renderToImage(1.f);

    for (const auto& pass: Device::shared().lastFrameTimings().passes)
    {
        shot.copyPasses += pass.label == "Scene colour" ? 1 : 0;
        shot.glassPasses += pass.label == "Scene behind glass" ? 1 : 0;
    }

    if (shot.image.isValid())
        GoldenImages::saveRender(shot.image, name);

    shot.draws = view.renderer.lastSceneDraws();
    return shot;
}

int changedPixels(const Image& a, const Image& b)
{
    auto count = 0;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto p = a.at(x, y);
            auto q = b.at(x, y);
            count += p.r != q.r || p.g != q.g || p.b != q.b ? 1 : 0;
        }

    return count;
}

constexpr auto farFromGlass = Vec3 {60.f, 0.f, 0.f};

Material halfClear()
{
    auto material = Material {};
    material.baseColourFactor = {0.1f, 0.8f, 0.2f, 0.5f};
    material.alphaMode = AlphaMode::Blend;
    return material;
}

// The glass at the origin, and out of its sight a red sphere behind a
// blended one.
Model glassAndFarSpheres()
{
    auto model = glassScene(0.f, false);
    addSphere(model, 0.8f, glowingRed(), placedAt(farFromGlass));
    addSphere(
        model, 0.5f, halfClear(), placedAt(farFromGlass + Vec3 {0.4f, 0.f, 1.f}));
    return model;
}

void checkPasses(const Shot& shot, int copies, int glassPasses)
{
    check(shot.draws.transmissionLayers == copies);
    check(shot.draws.sceneColourCopied == (copies > 0));

    if (Device::shared().supportsPassTimings())
    {
        check(shot.copyPasses == copies,
              eacp::Strings::format("{} copy passes", shot.copyPasses));
        check(shot.glassPasses == glassPasses,
              eacp::Strings::format("{} glass passes", shot.glassPasses));
    }
}
} // namespace

auto tGlassOutOfView = test("Transmission/glassOutOfViewCostsNoCopyOrPass") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = glassAndFarSpheres();

    for (auto samples: {1, 4})
    {
        auto suffix = eacp::Strings::format("{}", samples);
        auto culled = shootAround(
            model, farFromGlass, samples, true, "GlassOutOfView" + suffix);
        auto drawn = shootAround(
            model, farFromGlass, samples, false, "GlassOutOfViewDrawn" + suffix);
        check(culled.image.isValid() && drawn.image.isValid());

        checkPasses(culled, 0, 0);
        checkPasses(drawn, 1, 1);
        check(culled.draws.draws == 2 && culled.draws.culledDraws == 1);
        check(changedPixels(culled.image, drawn.image) == 0,
              "the picture is the one drawn with the copy and the pass");
        check(redness(centreMean(culled.image)) > 0.1f);
    }
};

auto tEmptyGlassLayer = test("Transmission/anEmptyLayerIsSkippedAlone") = []
{
    if (!drawsLargeShaders())
        return;

    // Instanced glass takes a layer of its own before it is culled.
    auto model = glassScene(0.f, true);
    auto far = addSphere(model, 1.f, glass(0.f), placedAt({}));
    model.nodes[far].instances.add(placedAt({60.f, 0.f, -9.f}));
    model.nodes[far].instances.add(placedAt({64.f, 0.f, -9.f}));

    auto culled = shootAround(model, {}, 1, true, "GlassLayerEmpty");
    auto drawn = shootAround(model, {}, 1, false, "GlassLayerDrawn");
    checkPasses(culled, 1, 1);
    checkPasses(drawn, 2, 2);
    check(culled.draws.draws + culled.draws.culledDraws == drawn.draws.draws);
    check(culled.draws.instances + culled.draws.culledInstances
          == drawn.draws.instances);
    check(changedPixels(culled.image, drawn.image) == 0);
};

namespace
{
Blocks::RainOnGlass heavyRain()
{
    auto rain = Blocks::RainOnGlass {};
    rain.enabled = true;
    rain.coverage = 1.f;
    rain.dropletSize = 0.18f;
    rain.runSpeed = 0.3f;
    return rain;
}

Image renderRainyGlass(const std::optional<Blocks::RainOnGlass>& rain,
                       float timeSeconds,
                       std::string_view name)
{
    auto view = GlassView {glassScene(0.f, true)};
    view.options.timeSeconds = timeSeconds;

    if (rain)
        view.options.rainOnGlass = *rain;

    view.setBounds({0.f, 0.f, 128.f, 128.f});
    auto image = view.renderToImage(1.f);

    if (image.isValid())
        GoldenImages::saveRender(image, name);

    return image;
}

int differingPixels(const Image& a, const Image& b)
{
    auto count = 0;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto p = a.at(x, y);
            auto q = b.at(x, y);
            auto difference = std::max(
                {std::abs(p.r - q.r), std::abs(p.g - q.g), std::abs(p.b - q.b)});
            count += difference > 2.f / 255.f ? 1 : 0;
        }

    return count;
}
} // namespace

auto tRainOffUnchanged = test("RainOnGlass/offRendersAsBefore") = []
{
    if (!drawsLargeShaders())
        return;

    auto plain = renderRainyGlass(std::nullopt, 0.f, "RainPlainGlass");
    auto timed = renderRainyGlass(std::nullopt, 5.f, "RainPlainGlassLater");
    auto disabled = heavyRain();
    disabled.enabled = false;
    auto off = renderRainyGlass(disabled, 5.f, "RainDisabledGlass");
    check(plain.isValid() && timed.isValid() && off.isValid());
    check(differingPixels(plain, timed) == 0, "time alone changes nothing");
    check(differingPixels(plain, off) == 0, "disabled rain changes nothing");
};

auto tRainBends = test("RainOnGlass/dropletsBendTheGlass") = []
{
    if (!drawsLargeShaders())
        return;

    auto plain = renderRainyGlass(std::nullopt, 0.f, "RainPlainGlass");
    auto rainy = renderRainyGlass(heavyRain(), 0.f, "RainyGlass");
    check(plain.isValid() && rainy.isValid());
    check(differingPixels(plain, rainy) > 200, "droplets change the glass");
};

auto tRainMoves = test("RainOnGlass/dropletsMoveWithTime") = []
{
    if (!drawsLargeShaders())
        return;

    auto early = renderRainyGlass(heavyRain(), 0.f, "RainyGlass");
    auto later = renderRainyGlass(heavyRain(), 2.f, "RainyGlassLater");
    check(early.isValid() && later.isValid());
    check(differingPixels(early, later) > 50, "the rain runs and changes");
};
