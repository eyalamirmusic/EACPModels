#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/Water/RippleSimulation.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string_view>

// RenderOptions::water over a small pool: a tiled floor stepping down into the
// deep, stone walls, and a post through the surface. The three views named
// Water... are written to the build's GoldenOutput for a person to look at.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Frame;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace WaterSurfaceRenderTests
{
namespace
{
constexpr auto poolOrigin = Vec2 {-3.f, -4.f};
constexpr auto poolSize = Vec2 {6.f, 8.f};
constexpr auto rim = 0.3f;
constexpr auto shallowDepth = 0.45f;
constexpr auto deepDepth = 2.2f;
constexpr auto testWidth = 320;
constexpr auto testHeight = 180;
constexpr auto up = Vec3 {0.f, 1.f, 0.f};
constexpr auto towardSunset = Vec3 {0.42f, 0.46f, -0.78f};
constexpr auto towardNoon = Vec3 {0.35f, 0.85f, -0.38f};

Material matte(const Vec3& colour, float roughness = 0.85f)
{
    auto material = Material {};
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = roughness;
    material.doubleSided = true;
    return material;
}

Material glowing(const Vec3& colour, float strength)
{
    auto material = matte({0.f, 0.f, 0.f});
    material.emissiveFactor = colour;
    material.emissiveStrength = strength;
    return material;
}

struct SceneBuilder
{
    int addMaterial(const Material& material)
    {
        model.materials.add(material);
        return model.materials.size() - 1;
    }

    void add(const Primitive& primitive, const Vec3& at = {})
    {
        auto mesh = Mesh {};
        mesh.bounds = primitive.bounds;
        mesh.primitives.add(primitive);
        model.meshes.add(mesh);
        model.bounds.include(primitive.bounds.minimum + at);
        model.bounds.include(primitive.bounds.maximum + at);

        auto node = Node {};
        node.meshIndex = model.meshes.size() - 1;
        node.local.translation = at;
        model.nodes.add(node);
    }

    void addBox(int material, const Vec3& low, const Vec3& high)
    {
        auto box = Primitive {};
        box.materialIndex = material;
        auto x = Vec3 {high.x - low.x, 0.f, 0.f};
        auto y = Vec3 {0.f, high.y - low.y, 0.f};
        auto z = Vec3 {0.f, 0.f, high.z - low.z};
        appendParallelogram(box, low, y, x);
        appendParallelogram(box, low + z, x, y);
        appendParallelogram(box, low, z, y);
        appendParallelogram(box, low + x, y, z);
        appendParallelogram(box, low, x, z);
        appendParallelogram(box, low + y, z, x);
        add(box);
    }

    // Square tiles over the box's faces, alternating between two materials.
    void addTiles(int light,
                  int dark,
                  const Vec3& corner,
                  const Vec3& across,
                  const Vec3& along,
                  int columns,
                  int rows)
    {
        auto tiles = Array<Primitive, 2> {};
        tiles[0].materialIndex = light;
        tiles[1].materialIndex = dark;
        auto a = across * (1.f / static_cast<float>(columns));
        auto b = along * (1.f / static_cast<float>(rows));

        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < columns; ++column)
                appendParallelogram(tiles[(row + column) % 2],
                                    corner + a * static_cast<float>(column)
                                        + b * static_cast<float>(row),
                                    a,
                                    b);

        for (const auto& half: tiles)
            add(half);
    }

    void addSphere(int material, const Vec3& centre, float radius)
    {
        add(makeUvSphere({.radius = radius, .materialIndex = material}), centre);
    }

    Model build()
    {
        auto scene = Scene {};

        for (int i = 0; i < model.nodes.size(); ++i)
            scene.roots.add(i);

        model.scenes.add(scene);
        model.defaultScene = 0;
        return model;
    }

    Model model;
};

struct PoolChoices
{
    bool post = true;
    bool columns = true;
    bool glowAbove = false;
    bool barAbove = false;
    bool glowBelow = false;
    // Behind the far edge, wider and higher than any picture of it.
    bool wallAbove = false;
    bool beach = false;
    // A wall by the near edge under a roof, which keeps the sun off it.
    bool pavilion = false;
    // Something between the high sun and the whole pool, out of view.
    bool overcast = false;
};

Model makePool(const PoolChoices& choices = {})
{
    auto scene = SceneBuilder {};
    auto sand = scene.addMaterial(matte({0.78f, 0.70f, 0.55f}));
    auto teal = scene.addMaterial(matte({0.24f, 0.48f, 0.50f}));
    auto stone = scene.addMaterial(matte({0.62f, 0.57f, 0.50f}));
    auto wood = scene.addMaterial(matte({0.55f, 0.30f, 0.16f}));

    auto x0 = poolOrigin.x;
    auto z0 = poolOrigin.y;
    auto x1 = x0 + poolSize.x;
    auto z1 = z0 + poolSize.y;
    auto toRim = Vec3 {0.f, rim + deepDepth, 0.f};

    // The far half is deep; steps lead down from the near, shallow one.
    scene.addTiles(sand,
                   teal,
                   {x0, -deepDepth, z1 - 4.f},
                   {poolSize.x, 0.f, 0.f},
                   {0.f, 0.f, -4.f},
                   12,
                   8);

    for (int step = 0; step < 4; ++step)
    {
        auto share = static_cast<float>(step) / 4.f;
        auto height = -shallowDepth - (deepDepth - shallowDepth) * (1.f - share);
        auto from = z1 - 4.f + 0.4f * static_cast<float>(step);
        scene.addTiles(sand,
                       teal,
                       {x0, height, from + 0.4f},
                       {poolSize.x, 0.f, 0.f},
                       {0.f, 0.f, -0.4f},
                       12,
                       1);
        auto riser = (deepDepth - shallowDepth) / 4.f;
        scene.addTiles(teal,
                       sand,
                       {x1, height, from + 0.4f},
                       {-poolSize.x, 0.f, 0.f},
                       {0.f, riser, 0.f},
                       12,
                       1);
    }

    scene.addTiles(sand,
                   teal,
                   {x0, -shallowDepth, z1},
                   {poolSize.x, 0.f, 0.f},
                   {0.f, 0.f, -2.4f},
                   12,
                   5);

    // The walls, and a stone floor around them.
    scene.addTiles(
        sand, teal, {x0, -deepDepth, z0}, {poolSize.x, 0.f, 0.f}, toRim, 12, 5);
    scene.addTiles(
        sand, teal, {x0, -deepDepth, z1}, {0.f, 0.f, -poolSize.y}, toRim, 16, 5);
    scene.addTiles(
        sand, teal, {x1, -deepDepth, z0}, {0.f, 0.f, poolSize.y}, toRim, 16, 5);
    scene.addTiles(
        sand, teal, {x1, -deepDepth, z1}, {-poolSize.x, 0.f, 0.f}, toRim, 12, 5);
    auto low = rim - 0.12f;
    auto gap = 0.02f;
    scene.addBox(stone, {x0 - 5.f, low, z0 - 6.f}, {x1 + 5.f, rim, z0 - gap});
    scene.addBox(stone, {x0 - 5.f, low, z1 + gap}, {x1 + 5.f, rim, z1 + 5.f});
    scene.addBox(stone, {x0 - 5.f, low, z0 - gap}, {x0 - gap, rim, z1 + gap});
    scene.addBox(stone, {x1 + gap, low, z0 - gap}, {x1 + 5.f, rim, z1 + gap});

    if (choices.beach)
    {
        auto beach = Primitive {};
        beach.materialIndex = scene.addMaterial(matte({0.80f, 0.68f, 0.48f}));
        appendParallelogram(beach,
                            {0.2f, -shallowDepth - 0.05f, z1},
                            {2.8f, 0.62f, 0.f},
                            {0.f, 0.f, -2.3f});
        scene.add(beach);
    }

    if (choices.columns)
    {
        for (auto x: {-2.6f, -0.9f, 0.9f, 2.6f})
            scene.addBox(
                stone, {x - 0.22f, rim, z0 - 1.2f}, {x + 0.22f, 3.2f, z0 - 0.76f});

        scene.addBox(stone, {-3.2f, 3.2f, z0 - 1.35f}, {3.2f, 3.6f, z0 - 0.6f});
    }

    if (choices.post)
        scene.addBox(wood, {0.65f, -deepDepth, -1.1f}, {0.85f, 0.9f, -0.9f});

    if (choices.glowAbove)
        scene.addSphere(scene.addMaterial(glowing({1.f, 0.05f, 0.02f}, 6.f)),
                        {-0.8f, 0.9f, -1.6f},
                        0.35f);

    if (choices.glowBelow)
        scene.addBox(scene.addMaterial(glowing({1.f, 0.f, 0.f}, 3.f)),
                     {-0.6f, -1.1f, z0},
                     {0.6f, -0.3f, z0 + 0.05f});

    if (choices.wallAbove)
        scene.addBox(scene.addMaterial(glowing({1.f, 0.f, 0.f}, 3.f)),
                     {-16.f, rim, z0 - 0.3f},
                     {16.f, 16.f, z0 - 0.1f});

    if (choices.barAbove)
        scene.addBox(scene.addMaterial(glowing({1.f, 0.f, 0.f}, 3.f)),
                     {-1.2f, 0.35f, 0.6f},
                     {1.2f, 0.5f, 0.7f});

    if (choices.pavilion)
    {
        auto plaster = scene.addMaterial(matte({0.80f, 0.76f, 0.68f}));
        scene.addBox(
            plaster, {x0 - 1.f, rim, z1 + 0.9f}, {x1 + 1.f, 3.f, z1 + 1.2f});
        scene.addBox(
            plaster, {x0 - 1.f, 3.f, z1 - 2.2f}, {x1 + 1.f, 3.2f, z1 + 1.2f});

        for (auto x: {-1.6f, 1.6f})
            scene.addBox(
                plaster, {x - 0.2f, rim, z1 + 0.05f}, {x + 0.2f, 3.f, z1 + 0.45f});
    }

    if (choices.overcast)
    {
        auto middle = towardNoon * (9.f / towardNoon.y);
        scene.addBox(
            stone, middle - Vec3 {6.f, 0.1f, 6.f}, middle + Vec3 {6.f, 0.1f, 6.f});
    }

    return scene.build();
}

// A clear evening: blue overhead, paling to a warm horizon.
EnvironmentLighting eveningSky()
{
    auto image = HdrImage::filled(256, 128, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto elevation = 1.f
                             - 2.f * (static_cast<float>(y) + 0.5f)
                                   / static_cast<float>(image.height);
            auto angle =
                static_cast<float>(x) / static_cast<float>(image.width) * 6.2831853f;
            auto height = std::max(elevation, 0.f);
            auto haze = std::exp(-height * 5.f);
            auto cloud = std::max(std::sin(angle * 3.f + height * 9.f)
                                      * std::sin(angle * 5.f - height * 23.f),
                                  0.f)
                         * haze * (1.f - haze) * 1.6f;
            auto blue = Vec3 {0.14f, 0.32f, 0.72f};
            auto pale = Vec3 {0.95f, 0.78f, 0.62f};
            auto sky =
                blue * (1.f - haze) + pale * haze + Vec3 {1.f, 0.9f, 0.8f} * cloud;
            image.set(x, y, elevation > 0.f ? sky : Vec3 {0.20f, 0.18f, 0.16f});
        }

    return EnvironmentLighting::fromHdr(image);
}

SceneCamera cameraAt(const Vec3& eye, const Vec3& target, const Vec3& above = up)
{
    auto camera = SceneCamera {};
    camera.eye = eye;
    camera.view = Mat4::lookAt(eye, target, above);
    camera.verticalFov = 0.9f;
    camera.nearPlane = 0.03f;
    camera.farPlane = 200.f;
    return camera;
}

SceneCamera grazingCamera()
{
    return cameraAt({-1.5f, 0.75f, 4.6f}, {0.35f, -0.1f, -1.6f});
}

SceneCamera overheadCamera()
{
    return cameraAt({-1.2f, 4.4f, 3.4f}, {0.1f, -0.6f, -0.9f});
}

SceneCamera submergedCamera()
{
    return cameraAt({-1.9f, -1.55f, -0.2f}, {0.9f, -0.35f, -2.4f});
}

RenderOptions waterOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.showSky = true;
    options.waterSurface.enabled = true;
    options.waterSurface.origin = poolOrigin;
    options.waterSurface.size = poolSize;
    options.waterSurface.depth = deepDepth;
    options.waterSurface.causticsQuality = testedCausticsQuality();
    return options;
}

PunctualLight eveningSun()
{
    auto sun = PunctualLight {};
    sun.type = LightType::Directional;
    sun.direction = -normalize(towardSunset);
    sun.colour = {1.f, 0.86f, 0.68f};
    sun.intensity = 5.f;
    return sun;
}

struct PoolView final : GPU::GPUView
{
    PoolView(const Model& model,
             const SceneCamera& cameraToUse,
             const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , camera(cameraToUse)
        , options(optionsToUse)
    {
        setSampleCount(1);
        renderer.setEnvironment(eveningSky());
        auto lights = Vector<PunctualLight> {eveningSun()};
        replaceLights(gpuModel, lights);
    }

    void setSunToward(const Vec3& toward)
    {
        auto sun = eveningSun();
        sun.direction = -normalize(toward);
        auto lights = Vector<PunctualLight> {sun};
        replaceLights(gpuModel, lights);
    }

    void follow(const Blocks::Atmosphere& atmosphere)
    {
        keyLight.apply(gpuModel, atmosphere.getKeyLight());
        renderer.setAtmosphere(atmosphere);
    }

    void jumpTo(const Blocks::Atmosphere& atmosphere)
    {
        keyLight.apply(gpuModel, atmosphere.getKeyLight());
        renderer.setAtmosphereNow(atmosphere);
        renderer.resetTemporalHistory();
    }

    void addRipples()
    {
        rippled = true;
        ripples.setSettings(Blocks::makeRippleSettings(
            poolOrigin, poolSize, Blocks::RippleQuality::High));
    }

    // A few drops now and then, a stroke behind them.
    void disturb()
    {
        if (stepIndex % 18 != 0)
            return;

        auto spots = Array<Vec2, 4> {
            {-1.4f, 1.5f}, {1.5f, -2.4f}, {-0.6f, -0.4f}, {1.2f, 1.9f}};
        ripples.addDrop(spots[(stepIndex / 18) % 4], 0.22f, 0.1f);

        if (stepIndex == 36)
            ripples.addStroke({-2.2f, -2.f}, {-0.9f, -2.8f}, 0.25f, 0.06f);
    }

    void render(Frame& frame) override
    {
        for (int step = 0; step < stepsPerFrame; ++step)
        {
            if (rippled)
            {
                disturb();
                auto pass = frame.beginCompute("Ripples");
                ripples.advance(pass, stepSeconds);
            }

            ++stepIndex;
        }

        if (rippled)
            options.waterSurface.ripples = ripples.getField();

        auto frameSeconds = stepSeconds * static_cast<float>(stepsPerFrame);
        options.autoExposure.deltaSeconds = frameSeconds;
        renderer.render(frame, gpuModel, camera, options);
        options.timeSeconds += frameSeconds;
    }

    Image renderFrames(int count, int width = testWidth, int height = testHeight)
    {
        setBounds({0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
        auto image = Image {};

        for (int i = 0; i < count; ++i)
            image = renderToImage(1.f);

        return image;
    }

    // The picture `steps` steps on. A CPU draws a third of the frames, each
    // three steps long, so its ripples and its exposure are as far on.
    Image renderPicture(int steps)
    {
        auto size = pictureSize();
        stepsPerFrame = drawsOnTheCpu() ? 3 : 1;
        return renderFrames(steps / stepsPerFrame, size.width, size.height);
    }

    static constexpr auto stepSeconds = 1.f / 60.f;

    GpuModel gpuModel;
    SceneCamera camera;
    RenderOptions options;
    Renderer renderer;
    KeyLight keyLight;
    Blocks::RippleSimulation ripples;
    bool rippled = false;
    int stepsPerFrame = 1;
    int stepIndex = 0;
};

float redness(const Color& colour)
{
    return colour.r - std::max(colour.g, colour.b);
}

float blueness(const Color& colour)
{
    return colour.b / std::max(colour.r, 1e-3f);
}

Vec2 pixelOf(const SceneCamera& camera, const Vec3& world, const Image& image)
{
    auto width = static_cast<float>(image.width());
    auto height = static_cast<float>(image.height());
    auto clip = camera.viewProjection(width / height)
                * Vec4 {world.x, world.y, world.z, 1.f};
    return {(clip.x / clip.w * 0.5f + 0.5f) * width,
            (0.5f - clip.y / clip.w * 0.5f) * height};
}

Color meanAround(const Image& image, const Vec2& pixel, int radius = 4)
{
    auto sum = Color {0.f, 0.f, 0.f, 1.f};
    auto count = 0.f;

    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx)
        {
            auto x =
                std::clamp(static_cast<int>(pixel.x) + dx, 0, image.width() - 1);
            auto y =
                std::clamp(static_cast<int>(pixel.y) + dy, 0, image.height() - 1);
            auto at = image.at(x, y);
            sum = {sum.r + at.r, sum.g + at.g, sum.b + at.b, 1.f};
            count += 1.f;
        }

    return {sum.r / count, sum.g / count, sum.b / count, 1.f};
}

int countPixels(const Image& image, const std::function<bool(int, int)>& matches)
{
    auto count = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            count += matches(x, y) ? 1 : 0;

    return count;
}

int differingPixels(const Image& a, const Image& b, float tolerance)
{
    return countPixels(a,
                       [&](int x, int y)
                       {
                           auto p = a.at(x, y);
                           auto q = b.at(x, y);
                           return std::abs(p.r - q.r) > tolerance
                                  || std::abs(p.g - q.g) > tolerance
                                  || std::abs(p.b - q.b) > tolerance;
                       });
}

int blackPixels(const Image& image)
{
    return countPixels(
        image, [&](int x, int y) { return brightness(image.at(x, y)) < 0.004f; });
}

void checkDrawnEverywhere(const Image& image)
{
    check(image.isValid());
    check(blackPixels(image) == 0,
          "no pixel is black, as one that is not finite is");
}

void drawPicture(const SceneCamera& camera, std::string_view name)
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.temporalAntialiasing.enabled = true;
    options.rtReflections = true;
    options.shadows.enabled = true;
    options.bloom.enabled = true;
    options.exposure = 0.9f;

    auto view = PoolView {makePool({.beach = true}), camera, options};
    view.addRipples();
    auto image = view.renderPicture(75);
    checkDrawnEverywhere(image);
    GoldenImages::saveRender(image, name);
}
} // namespace

auto tWaterOffChangesNothing = test("WaterSurface/offDrawsTheSamePicture") = []
{
    if (!drawsLargeShaders())
        return;

    auto plain = RenderOptions {};
    plain.sampleCount = 1;
    plain.showSky = true;
    auto off = waterOptions();
    off.waterSurface.enabled = false;
    off.waterSurface.wind.strength = 0.5f;

    auto without = PoolView {makePool(), grazingCamera(), plain};
    auto with = PoolView {makePool(), grazingCamera(), off};
    auto expected = without.renderFrames(1);
    auto actual = with.renderFrames(1);
    check(differingPixels(expected, actual, 0.f) == 0);
    check(!with.renderer.gBuffer().isValid(), "no G-buffer is drawn");
    check(with.renderer.sceneColour().buffer() == nullptr, "no copy is made");
};

auto tWaterDepthTints = test("WaterSurface/deeperWaterIsDarkerAndBluer") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = cameraAt({0.f, 7.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, -1.f});
    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    options.showSky = false;
    auto pool = makePool({.post = false, .columns = false});
    auto view = PoolView {pool, camera, options};
    auto wet = view.renderFrames(1);
    view.options.waterSurface.enabled = false;
    auto dry = view.renderFrames(1);

    auto shallow = pixelOf(camera, {0.f, -shallowDepth, 2.8f}, wet);
    auto deep = pixelOf(camera, {0.f, -deepDepth, -2.2f}, wet);
    auto shallowWet = meanAround(wet, shallow, 10);
    auto deepWet = meanAround(wet, deep, 10);
    auto shallowDry = meanAround(dry, shallow, 10);
    auto deepDry = meanAround(dry, deep, 10);

    auto keptIn = [](const Color& in, const Color& out)
    { return brightness(in) / std::max(brightness(out), 1e-3f); };
    check(keptIn(deepWet, deepDry) < keptIn(shallowWet, shallowDry) * 0.85f,
          "the deep keeps less of its light");
    check(blueness(deepWet) > blueness(shallowWet) * 1.3f, "and is bluer");
    check(blueness(shallowWet) > blueness(shallowDry), "than the shallows");
};

auto tWaterDoesNotBleed = test("WaterSurface/whatStandsAboveDoesNotBleedIn") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.12f;
    options.waterSurface.wind.longestWave = 0.5f;
    options.shadows.enabled = false;
    auto pool = makePool({.columns = false, .barAbove = true});
    auto view = PoolView {pool, overheadCamera(), options};
    auto wet = view.renderFrames(1);
    view.options.waterSurface.enabled = false;
    auto dry = view.renderFrames(1);

    auto barNear = [&](int x, int y)
    {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                auto at = dry.at(std::clamp(x + dx, 0, dry.width() - 1),
                                 std::clamp(y + dy, 0, dry.height() - 1));

                if (redness(at) > 0.45f)
                    return true;
            }

        return false;
    };

    check(countPixels(dry, [&](int x, int y) { return barNear(x, y); }) > 100,
          "the bar is in the picture");
    auto bled =
        countPixels(wet,
                    [&](int x, int y)
                    { return !barNear(x, y) && redness(wet.at(x, y)) > 0.35f; });
    check(bled == 0,
          eacp::Strings::format("{} pixels beside the bar are red", bled));
};

auto tWaterTracesReflections = test("WaterSurface/tracedReflectionShowsTheGlow") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    auto camera = grazingCamera();
    auto pool = makePool({.post = false, .glowAbove = true});

    // Where the glow's mirror image under the surface is seen.
    auto image = Vec3 {-0.8f, -0.9f, -1.6f};
    auto rednessWith = [&](bool traced)
    {
        options.rtReflections = traced;
        auto view = PoolView {pool, camera, options};
        auto picture = view.renderFrames(4);
        checkDrawnEverywhere(picture);

        if (traced && view.renderer.tracedLighting().result() == nullptr)
            return -1.f;

        return redness(meanAround(picture, pixelOf(camera, image, picture), 1));
    };

    auto without = rednessWith(false);
    auto with = rednessWith(true);
    check(without < 0.15f, "the environment alone has no glow to show");
    check(with < 0.f || with > without + 0.1f, "the traced water mirrors it");
};

// Red marks on black, a quarter of the picture, as glyphs are.
int addMarks(Model& model)
{
    auto image = ImageData {};
    image.width = 4;
    image.height = 1;

    for (auto red: {255, 0, 0, 0})
        for (auto channel: {red, 0, 0, 255})
            image.rgba.add(static_cast<std::uint8_t>(channel));

    model.images.add(std::move(image));
    model.textures.add(TextureRef {model.images.size() - 1, -1});
    return model.textures.size() - 1;
}

auto tWaterReflectsLiveGlow = test("WaterSurface/aGlowRaisedLaterIsReflected") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto strength = 6.f;
    auto pool = makePool({.post = false, .glowAbove = true});
    auto glow = 0;

    while (pool.materials[glow].emissiveStrength != strength)
        ++glow;

    auto& marked = pool.materials[glow];
    marked.emissiveFactor = {1.f, 1.f, 1.f};
    marked.emissiveStrength = 0.01f;
    marked.emissiveTexture.textureIndex = addMarks(pool);

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    options.rtReflections = true;
    auto camera = grazingCamera();
    auto image = Vec3 {-0.8f, -0.9f, -1.6f};
    auto view = PoolView {pool, camera, options};

    auto reflectedRedness = [&]
    {
        view.renderer.resetTemporalHistory();
        auto picture = view.renderFrames(4);
        checkDrawnEverywhere(picture);
        return redness(meanAround(picture, pixelOf(camera, image, picture), 1));
    };

    auto dim = reflectedRedness();

    if (view.renderer.tracedLighting().result() == nullptr)
        return;

    setEmissiveFactor(view.gpuModel, glow, {strength, strength, strength});
    const auto& traced = view.gpuModel.traceGeometry;

    for (int i = 0; i < traced.materials.size(); ++i)
        if (traced.sourceMaterials[i] == glow)
            check(std::abs(traced.materials[i].emissive.x - strength / 4.f) < 1e-3f,
                  "traced rays see the texture's average, counted once");

    auto raised = reflectedRedness();
    check(raised > dim + 0.1f,
          eacp::Strings::format(
              "the water mirrors the raised glow: {:.3f} -> {:.3f}", dim, raised));

    setEmissiveFactor(view.gpuModel, glow, {strength, strength, strength}, 4.f);
    auto brightened = reflectedRedness();
    check(brightened > raised + 0.02f,
          eacp::Strings::format("and more so with a brighter reflection: {:.3f}",
                                brightened));
};

auto tWaterFromBelow = test("WaterSurface/seenFromBelowItIsAWindowAndAMirror") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    options.waterSurface.absorption = {0.02f, 0.02f, 0.02f};
    options.waterSurface.scattering = {};
    auto pool = makePool({.post = false, .columns = false, .glowBelow = true});
    auto eye = Vec3 {0.f, -1.2f, 0.f};

    for (auto traced: {false, true})
    {
        options.rtReflections = traced;
        auto looking = [&](const Vec3& target, const Vec3& above)
        {
            auto view = PoolView {pool, cameraAt(eye, target, above), options};
            auto picture = view.renderFrames(4);
            checkDrawnEverywhere(picture);
            return meanAround(picture, {testWidth * 0.5f, testHeight * 0.5f}, 4);
        };

        auto window = looking({0.f, 0.f, 0.f}, {0.f, 0.f, -1.f});
        auto mirror = looking({0.f, 0.f, -2.6f}, up);
        check(blueness(window) > 1.3f, "straight up is the sky");
        check(redness(mirror) > 0.3f,
              "a shallow look up is the glow on the wall under the water");
    }

    drawPicture(submergedCamera(), "WaterFromBelow");
};

auto tWaterWindowHasNoBorder =
    test("WaterSurface/aTallPictureFromBelowHasNoBorderInItsWindow") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto width = 90;
    constexpr auto height = 196;
    constexpr auto windowRows = height * 2 / 5;

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    options.waterSurface.absorption = {0.02f, 0.02f, 0.02f};
    options.waterSurface.scattering = {};
    auto pool = makePool({.post = false, .columns = false, .wallAbove = true});
    auto camera = cameraAt({0.f, -1.2f, 0.5f}, {0.f, 0.3f, -1.2f});
    auto view = PoolView {pool, camera, options};
    auto picture = view.renderFrames(2, width, height);
    checkDrawnEverywhere(picture);

    auto beside =
        countPixels(picture,
                    [&](int x, int y)
                    { return y < windowRows && redness(picture.at(x, y)) < 0.2f; });
    check(beside == 0,
          eacp::Strings::format("the wall fills the window, but for {} pixels",
                                beside));
};

auto tWaterStandsOnMsaa = test("WaterSurface/drawsMultisampledAndUpscaled") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.sampleCount = 4;
    auto multisampled = PoolView {makePool(), grazingCamera(), options};
    checkDrawnEverywhere(multisampled.renderFrames(1));

    options.sampleCount = 1;
    options.renderScale = 0.6f;
    auto upscaled = PoolView {makePool(), grazingCamera(), options};
    checkDrawnEverywhere(upscaled.renderFrames(3));
};

auto tWaterDoesNotSmear = test("WaterMotion/movingRipplesKeepTheirShape") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    auto render = [&](bool temporal)
    {
        options.temporalAntialiasing.enabled = temporal;
        auto view = PoolView {makePool(), overheadCamera(), options};
        view.addRipples();
        return view.renderFrames(30);
    };

    auto plain = render(false);
    auto resolved = render(true);
    auto total = 0.f;

    for (int y = 0; y < plain.height(); ++y)
        for (int x = 0; x < plain.width(); ++x)
            total +=
                std::abs(brightness(plain.at(x, y)) - brightness(resolved.at(x, y)));

    auto mean = total / static_cast<float>(plain.width() * plain.height());
    check(mean < 0.02f, eacp::Strings::format("mean difference {}", mean));
};

namespace
{
// Level across the pool, clear of the post.
SceneCamera cameraAtHeight(float height)
{
    return cameraAt({-0.8f, height, 2.2f}, {-0.6f, height, -4.f});
}

Color meanOfRows(const Image& image, float from, float to)
{
    auto middle = Vec2 {0.5f * static_cast<float>(image.width()),
                        0.5f * (from + to) * static_cast<float>(image.height())};
    auto radius =
        static_cast<int>(0.5f * (to - from) * static_cast<float>(image.height()));
    return meanAround(image, middle, radius);
}
} // namespace

auto tWaterSplits = test("WaterSurface/theSurfaceSplitsThePictureOnTheLens") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = waterOptions();
    options.waterSurface.wind.strength = 0.f;
    options.waterSurface.caustics = 0.f;
    options.waterSurface.mirroredCaustics = 0.f;
    options.waterSurface.motes = 1.f;
    auto view = PoolView {makePool(), cameraAtHeight(0.f), options};
    auto astride = view.renderFrames(1);
    view.options.waterSurface.enabled = false;
    auto dry = view.renderFrames(1);
    checkDrawnEverywhere(astride);

    auto overTheLine = static_cast<int>(0.44f * testHeight);
    auto changedAbove = countPixels(
        astride,
        [&](int x, int y)
        {
            auto wet = astride.at(x, y);
            return y < overTheLine
                   && std::abs(brightness(wet) - brightness(dry.at(x, y))) > 0.01f;
        });
    check(changedAbove == 0,
          eacp::Strings::format("{} pixels over the line changed", changedAbove));

    auto below = meanOfRows(astride, 0.6f, 0.95f);
    auto belowDry = meanOfRows(dry, 0.6f, 0.95f);
    check(blueness(below) > blueness(belowDry) * 1.2f,
          eacp::Strings::format("under the line {} is bluer than {}",
                                blueness(below),
                                blueness(belowDry)));
};

auto tWaterCrossing = test("WaterMotion/crossingItNeitherTearsNorFlashes") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto steps = 40;
    constexpr auto reach = 0.3f;
    auto options = waterOptions();
    options.temporalAntialiasing.enabled = true;
    options.lightShafts.enabled = true;
    options.waterSurface.motes = 1.f;
    auto view = PoolView {makePool(), cameraAtHeight(reach), options};
    view.addRipples();
    view.renderFrames(40);
    auto previous = 0.f;
    auto largest = 0.f;

    for (int step = 0; step <= steps; ++step)
    {
        auto share = static_cast<float>(step) / steps;
        view.camera = cameraAtHeight(reach * (1.f - 2.f * share));
        auto picture = view.renderFrames(1);
        checkDrawnEverywhere(picture);
        auto level = brightness(meanOfRows(picture, 0.f, 1.f));

        if (step > 0)
            largest = std::max(largest, std::abs(level - previous));

        previous = level;
    }

    check(largest < 0.06f,
          eacp::Strings::format("the largest step in brightness is {}", largest));

    view.camera = cameraAtHeight(reach);
    view.options.waterSurface.secondsSinceSurfacing = 0.3f;
    checkDrawnEverywhere(view.renderFrames(1));
};

auto tWaterPictures = test("WaterPictures/pictures") = []
{
    drawPicture(grazingCamera(), "WaterGrazing");
    drawPicture(overheadCamera(), "WaterFromAbove");
    drawPicture(cameraAtHeight(0.03f), "WaterAstride");
};

auto tCausticFloor = test("WaterFloor/showsCausticsInTheSunAlone") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = cameraAt({0.f, 7.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, -1.f});
    auto options = waterOptions();
    options.shadows.enabled = true;
    options.waterSurface.wind.strength = 0.f;
    options.waterSurface.causticsQuality = Blocks::RippleQuality::Medium;

    // How far the deep floor's brightness departs from what it is without
    // caustics, whatever else the ripples do to the picture.
    auto departureUnder = [&](bool overcast, bool rippled)
    {
        auto pool =
            makePool({.post = false, .columns = false, .overcast = overcast});
        auto pictureWith = [&](float caustics)
        {
            options.waterSurface.caustics = caustics;
            auto view = PoolView {pool, camera, options};
            view.setSunToward(towardNoon);

            if (rippled)
                view.addRipples();

            return view.renderFrames(40);
        };
        auto with = pictureWith(1.f);
        auto without = pictureWith(0.f);
        auto low = pixelOf(camera, {-2.f, -deepDepth, -3.f}, with);
        auto high = pixelOf(camera, {2.f, -deepDepth, -0.5f}, with);
        auto total = 0.f;
        auto count = 0;

        for (int y = static_cast<int>(low.y); y < static_cast<int>(high.y); ++y)
            for (int x = static_cast<int>(low.x); x < static_cast<int>(high.x); ++x)
            {
                total += std::abs(brightness(with.at(x, y))
                                  - brightness(without.at(x, y)));
                ++count;
            }

        return total / static_cast<float>(std::max(count, 1));
    };

    auto sunny = departureUnder(false, true);
    auto still = departureUnder(false, false);
    auto shaded = departureUnder(true, true);
    check(sunny > 0.02f, eacp::Strings::format("in the sun {}", sunny));
    check(still < 0.004f, eacp::Strings::format("under still water {}", still));
    check(shaded < 0.002f, eacp::Strings::format("in the shade {}", shaded));
};

auto tCausticPictures = test("WaterLight/causticPictures") = []
{
    if (!drawsLargeShaders())
        return;

    struct Picture
    {
        const char* name;
        SceneCamera camera;
        Vec3 toward;
        bool pavilion = false;
        bool beams = false;
    };

    auto pictures =
        Array<Picture, 5> {{"CausticsFromAbove", overheadCamera(), towardNoon},
                           {"CausticsGrazing", grazingCamera(), towardNoon},
                           {"CausticsUnderWater",
                            cameraAt({-2.2f, -1.2f, 0.4f}, {0.8f, -1.35f, -2.8f}),
                            towardNoon},
                           {"CausticsBeams",
                            cameraAt({-1.7f, -1.7f, 0.1f}, {0.9f, -0.75f, -3.6f}),
                            towardNoon,
                            false,
                            true},
                           {"CausticsOnWall",
                            cameraAt({-1.6f, 1.1f, -1.2f}, {0.5f, 1.5f, 4.6f}),
                            {0.30f, 0.62f, -0.72f},
                            true}};

    for (const auto& picture: pictures)
    {
        auto options = waterOptions();
        options.temporalAntialiasing.enabled = true;
        options.rtReflections = true;
        options.shadows.enabled = true;
        options.bloom.enabled = true;
        options.exposure = 0.7f;
        options.lightShafts.enabled = picture.beams;
        options.lightShafts.density = 0.3f;
        options.lightShafts.steps = 48;

        auto pool =
            makePool({.columns = !picture.pavilion, .pavilion = picture.pavilion});
        auto view = PoolView {pool, picture.camera, options};
        view.setSunToward(picture.toward);
        view.addRipples();
        auto image = view.renderPicture(75);
        checkDrawnEverywhere(image);
        GoldenImages::saveRender(image, picture.name);
    }
};

namespace
{
// 0 looks along the pool, away from the near edge, and 90 to its right.
Vec3 overThePool(float azimuth, float elevation)
{
    constexpr auto degree = 0.0174533f;
    auto flat = std::cos(elevation * degree);
    return {flat * std::sin(azimuth * degree),
            std::sin(elevation * degree),
            -flat * std::cos(azimuth * degree)};
}

struct Hour
{
    std::string_view name;
    Blocks::AtmosphereSettings sky;
};

Vector<Hour> hoursOverThePool()
{
    auto sunrise = Hour {"Sunrise", {}};
    sunrise.sky.towardSun = overThePool(24.f, 5.f);
    sunrise.sky.towardMoon = overThePool(-156.f, -10.f);
    sunrise.sky.overcast = 0.22f;
    sunrise.sky.turbidity = 3.f;

    auto noon = Hour {"Noon", {}};
    noon.sky.towardSun = overThePool(40.f, 58.f);
    noon.sky.towardMoon = overThePool(-140.f, -50.f);
    noon.sky.overcast = 0.38f;

    auto storm = Hour {"Storm", {}};
    storm.sky.towardSun = overThePool(20.f, 35.f);
    storm.sky.towardMoon = overThePool(-160.f, -30.f);
    storm.sky.overcast = 1.f;

    auto night = Hour {"Night", {}};
    night.sky.towardSun = overThePool(-150.f, -40.f);
    night.sky.towardMoon = overThePool(20.f, 28.f);
    night.sky.overcast = 0.2f;

    return {sunrise, noon, storm, night};
}

RenderOptions liveSkyOptions()
{
    auto options = waterOptions();
    options.tonemapper = Tonemapper::AcesHill;
    options.temporalAntialiasing.enabled = true;
    options.rtReflections = true;
    options.shadows.enabled = true;
    options.shadows.maxDistance = 40.f;
    options.bloom.enabled = true;
    options.autoExposure.enabled = true;
    options.autoExposure.key = 0.2f;
    options.autoExposure.minLuminance = 0.022f;
    return options;
}

float meanBrightness(const Image& image)
{
    auto sum = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            sum += brightness(image.at(x, y));

    return sum / static_cast<float>(image.width() * image.height());
}

float meanLuminance(const GPU::Texture& texture)
{
    auto halves = Vector<std::uint16_t> {};
    halves.resize(texture.width() * texture.height() * 4, 0);
    texture.read(halves.data());
    auto sum = 0.f;

    for (int i = 0; i < halves.size(); i += 4)
        sum += GPU::halfToFloat(halves[i]) * 0.2126f
               + GPU::halfToFloat(halves[i + 1]) * 0.7152f
               + GPU::halfToFloat(halves[i + 2]) * 0.0722f;

    return sum * 4.f / static_cast<float>(halves.size());
}

// The largest change of pace between neighbouring frames, as a share.
float largestStep(const Vector<float>& levels)
{
    auto largest = 0.f;

    for (int i = 2; i < levels.size(); ++i)
    {
        auto jerk = levels[i] - 2.f * levels[i - 1] + levels[i - 2];
        largest = std::max(largest, std::abs(jerk) / std::max(levels[i], 1e-6f));
    }

    return largest;
}

void drawThroughTheDay(std::string_view place, const SceneCamera& camera)
{
    if (!drawsLargeShaders())
        return;

    for (const auto& hour: hoursOverThePool())
    {
        auto pictureWith = [&](float caustics)
        {
            auto options = liveSkyOptions();
            options.waterSurface.caustics = caustics;
            options.waterSurface.mirroredCaustics *= caustics;

            // The coarse grid spreads the moon's faint lines too thin to see.
            if (hour.name == "Night")
                options.waterSurface.causticsQuality = Blocks::RippleQuality::Medium;

            auto view = PoolView {makePool({.beach = true}), camera, options};
            view.addRipples();
            view.jumpTo(Blocks::Atmosphere {hour.sky});
            return view.renderPicture(75);
        };
        auto image = pictureWith(1.f);
        auto name = eacp::Strings::format("WaterLiveSky{}{}", place, hour.name);
        GoldenImages::saveRender(image, name);

        auto mean = meanBrightness(image);
        check(image.isValid());
        check(mean > 0.05f && mean < 0.9f,
              eacp::Strings::format("{}: {}", name, mean));

        if (hour.name != "Noon" && hour.name != "Night")
            continue;

        auto changed = differingPixels(image, pictureWith(0.f), 0.02f);
        check(
            changed > image.width() * image.height() / 100,
            eacp::Strings::format(
                "{}: the sun or the moon draws caustics, {} pixels", name, changed));
    }
}
} // namespace

// Every prefix is a ctest entry with a time limit of its own, so the long
// cases on a CPU have one each.
auto tGrazingLiveSky = test("WaterSkyGrazing/underALiveSkyThroughTheDay") = []
{
    drawThroughTheDay("Grazing",
                      cameraAt({-1.5f, 1.05f, 4.9f}, {0.35f, 0.35f, -1.6f}));
};

auto tLiveSkyFromAbove = test("WaterSkyAbove/underALiveSkyThroughTheDay") = []
{ drawThroughTheDay("Above", overheadCamera()); };

// A minute of sunset with the moon taking over: the caustics and the beams
// fade out and in again without a step.
auto tCausticsFadeAtDusk =
    test("WaterDusk/causticsFadeAsTheSunGivesWayToTheMoon") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto frames = 220;
    constexpr auto degreesPerFrame = 0.1f;

    auto levelsWith = [&](float caustics)
    {
        auto options = waterOptions();
        options.shadows.enabled = true;
        options.waterSurface.caustics = caustics;
        options.waterSurface.mirroredCaustics *= caustics;
        options.lightShafts.enabled = true;
        options.lightShafts.density = 0.3f;

        auto view = PoolView {makePool(),
                              cameraAt({-1.7f, -1.2f, 0.1f}, {0.9f, -0.75f, -3.6f}),
                              options};
        auto levels = Vector<float> {};

        for (int i = 0; i < frames; ++i)
        {
            auto elevation = 10.f - degreesPerFrame * static_cast<float>(i);
            auto sky = Blocks::AtmosphereSettings {};
            sky.towardSun = overThePool(24.f, elevation);
            sky.towardMoon = overThePool(-156.f, -elevation);
            view.follow(Blocks::Atmosphere {sky});
            view.renderFrames(1, 160, 90);
            view.options.timeSeconds = 0.f;
            levels.add(meanLuminance(*view.renderer.hdrTarget()));
        }

        return levels;
    };

    auto with = largestStep(levelsWith(1.f));
    auto without = largestStep(levelsWith(0.f));
    check(with < without + 0.02f,
          eacp::Strings::format(
              "largest step {} with caustics, {} without", with, without));
    check(with < 0.05f, eacp::Strings::format("largest step {}", with));
};
} // namespace WaterSurfaceRenderTests
