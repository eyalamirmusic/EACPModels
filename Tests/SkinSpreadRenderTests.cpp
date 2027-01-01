#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

using namespace nano;

// RenderOptions::skinDiffusion, on small scenes of skin seen straight on.
namespace SkinSpreadTests
{
namespace
{
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Image;

constexpr auto side = 256;
constexpr auto viewDistance = 0.5f;

// Half of what the picture shows across, in metres, at the walls' depth.
constexpr auto halfShown = 0.025f;
constexpr auto metresPerPixel = halfShown * 2.f / static_cast<float>(side);

constexpr auto skinMaterial = 0;
constexpr auto plainMaterial = 1;

Material matt(SurfaceModel model, float brightness = 0.8f)
{
    auto material = Material {};
    material.baseColourFactor = {brightness, brightness, brightness, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.7f;
    material.surface.model = model;
    return material;
}

Model sunlitScene(float sunYaw, const Material& skin = matt(SurfaceModel::Skin))
{
    auto model = Model {};
    model.meshes.add(Mesh {});
    model.materials.add(skin);
    model.materials.add(matt(SurfaceModel::Standard));
    model.bounds = {{-0.05f, -0.05f, -0.05f}, {0.05f, 0.05f, 0.05f}};
    model.meshes[0].bounds = model.bounds;
    model.lights.add({.type = LightType::Directional, .intensity = 3.f});

    auto shapes = Node {};
    shapes.meshIndex = 0;
    model.nodes.add(shapes);

    auto sun = Node {};
    sun.lightIndex = 0;
    sun.local.rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, sunYaw);
    model.nodes.add(sun);

    auto scene = Scene {};
    scene.roots.add(0);
    scene.roots.add(1);
    model.scenes.add(scene);
    model.defaultScene = 0;
    return model;
}

void addCard(Model& model,
             int material,
             const Vec3& origin,
             const Vec3& across,
             const Vec3& up)
{
    auto card = Primitive {};
    card.materialIndex = material;
    appendParallelogram(card, origin, across, up);
    card.bounds = model.bounds;
    model.meshes[0].primitives.add(card);
}

// Facing the camera, from one x to another.
void addWall(Model& model, int material, float from, float to, float z)
{
    addCard(
        model, material, {from, -0.05f, z}, {to - from, 0.f, 0.f}, {0.f, 0.1f, 0.f});
}

void addBall(Model& model, int material, float radius)
{
    model.meshes[0].primitives.add(makeUvSphere(
        {.radius = radius, .segments = 96, .rings = 48, .materialIndex = material}));
}

constexpr auto eighthTurn = std::numbers::pi_v<float> / 4.f;

// A wall with a thin blade standing on it, edge on to the camera. The sun throws
// its shadow over x from 0 to the blade; left of 0 the wall is lit.
Model halfShadowedWall(const Material& skin)
{
    constexpr auto blade = 0.03f;
    auto model = sunlitScene(eighthTurn, skin);
    addWall(model, skinMaterial, -0.05f, 0.05f, 0.f);
    addCard(model,
            plainMaterial,
            {blade, -0.05f, 0.f},
            {0.f, 0.f, blade},
            {0.f, 0.1f, 0.f});
    addCard(model,
            plainMaterial,
            {blade, -0.05f, blade},
            {0.f, 0.f, -blade},
            {0.f, 0.1f, 0.f});
    return model;
}

RenderOptions plainOptions(bool spreads)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.skinDiffusion = spreads;
    options.environmentIntensity = 0.f;
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

ModelImageView viewOf(const Model& model, const RenderOptions& options)
{
    auto fov = 2.f * std::atan(halfShown / viewDistance);
    return {GpuModel::upload(model),
            cameraLookingAt({0.f, 0.f, viewDistance}, {}, fov),
            options};
}

Image drawn(const Model& model,
            const RenderOptions& options,
            const std::string& name)
{
    auto view = viewOf(model, options);
    view.renderer.setEnvironment(EnvironmentLighting::neutral());
    auto image = view.renderImage(side, side);
    check(image.isValid(), name);

    if (image.isValid())
        GoldenImages::saveRender(image, name);

    return image;
}

struct BeforeAndAfter
{
    Image wrapped;
    Image spread;
};

BeforeAndAfter
    drawBoth(const Model& model, const std::string& name, bool shadows = false)
{
    auto off = plainOptions(false);
    auto on = plainOptions(true);
    off.shadows.enabled = shadows;
    on.shadows.enabled = shadows;
    return {drawn(model, off, name + "Wrapped"), drawn(model, on, name + "Spread")};
}

float fromDisplay(float encoded)
{
    return encoded <= 0.04045f ? encoded / 12.92f
                               : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
}

// Down a few rows at the picture's middle.
Vec3 lightAtColumn(const Image& image, int column)
{
    constexpr auto rows = 8;
    auto sum = Vec3 {};

    for (int row = 0; row < rows; ++row)
    {
        auto pixel = image.at(column, side / 2 - rows / 2 + row);
        sum = sum
              + Vec3 {
                  fromDisplay(pixel.r), fromDisplay(pixel.g), fromDisplay(pixel.b)};
    }

    return sum / static_cast<float>(rows);
}

Vec3 meanOverColumns(const Image& image, int from, int to)
{
    auto sum = Vec3 {};

    for (int column = from; column < to; ++column)
        sum = sum + lightAtColumn(image, column);

    return sum / static_cast<float>(to - from);
}

// Skin that light does not spread in, and skin that it does. The wrapped light of
// RenderOptions::skinDiffusion off is no measure of either: it reads its shadows
// off the surface, which moves their edges.
struct SharpAndSoft
{
    Image sharp;
    Image soft;
};

SharpAndSoft drawShadowEdge(const std::string& name)
{
    auto options = plainOptions(true);
    options.shadows.enabled = true;
    auto solid = matt(SurfaceModel::Skin);
    solid.surface.skinScatterRadius = {};
    return {drawn(halfShadowedWall(solid), options, name + "Sharp"),
            drawn(halfShadowedWall(matt(SurfaceModel::Skin)), options, name)};
}

// How far into the shadow a channel still has a twentieth of the lit wall's
// light, in millimetres.
float reachIntoShadow(const Image& image, float Vec3::* channel)
{
    auto lit = meanOverColumns(image, 8, 40).*channel;
    auto reach = 0;

    for (int column = side / 2; column < side * 3 / 4; ++column)
        if (lightAtColumn(image, column).*channel > lit * 0.05f)
            reach = column - side / 2 + 1;

    return static_cast<float>(reach) * metresPerPixel * 1000.f;
}
} // namespace

auto tSpreadEdge = test("SkinSpread/lightBleedsIntoAShadowReddestFurthest") = []
{
    if (!drawsLargeShaders())
        return;

    auto wall = drawShadowEdge("SkinSpreadEdge");
    auto before = reachIntoShadow(wall.sharp, &Vec3::x);
    auto red = reachIntoShadow(wall.soft, &Vec3::x);
    auto green = reachIntoShadow(wall.soft, &Vec3::y);
    auto blue = reachIntoShadow(wall.soft, &Vec3::z);
    auto found = std::to_string(before) + " mm before, then " + std::to_string(red)
                 + " " + std::to_string(green) + " " + std::to_string(blue);

    check(red > 2.f && red < 5.f, found);
    check(red > before + 1.5f, found);
    check(red > green + 0.5f && green > blue, found);
};

auto tSpreadEnergy = test("SkinSpread/noLightIsLostOrMade") = []
{
    if (!drawsLargeShaders())
        return;

    auto wall = drawShadowEdge("SkinSpreadEnergy");
    auto before = meanOverColumns(wall.sharp, 8, side * 3 / 4);
    auto after = meanOverColumns(wall.soft, 8, side * 3 / 4);

    for (auto channel: {&Vec3::x, &Vec3::y, &Vec3::z})
    {
        auto kept = after.*channel / (before.*channel);
        check(std::abs(kept - 1.f) < 0.02f, std::to_string(kept));
    }
};

auto tSpreadShine = test("SkinSpread/theShineStaysSharp") = []
{
    if (!drawsLargeShaders())
        return;

    // Without a colour, skin sends the eye nothing but its highlights.
    auto model = sunlitScene(0.5f, matt(SurfaceModel::Skin, 0.f));
    addBall(model, skinMaterial, 0.02f);
    auto ball = drawBoth(model, "SkinSpreadShine");
    auto difference = GoldenImages::compareImages(ball.spread, ball.wrapped, 1);
    check(difference.overThresholdFraction == 0.f, difference.describe());

    auto brightest = 0.f;

    for (int column = 0; column < side; ++column)
        brightest = std::max(brightest, lightAtColumn(ball.spread, column).x);

    check(brightest > 0.01f, std::to_string(brightest));
};

auto tSpreadOutline = test("SkinSpread/noneLeavesTheSkinOrReachesAcrossAGap") = []
{
    if (!drawsLargeShaders())
        return;

    auto lone = sunlitScene(0.5f);
    addBall(lone, skinMaterial, 0.02f);
    auto ball = drawBoth(lone, "SkinSpreadOutline");
    auto strays = 0;

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (ball.wrapped.at(x, y).r == 0.f && ball.spread.at(x, y).r > 0.f
                && std::hypot(static_cast<float>(x - side / 2),
                              static_cast<float>(y - side / 2))
                           * metresPerPixel
                       > 0.0203f)
                ++strays;

    check(strays == 0, std::to_string(strays));

    // The sun comes from the left, so the near wall shades the far one beside it.
    auto apart = sunlitScene(-eighthTurn);
    addWall(apart, skinMaterial, -0.05f, 0.f, 0.03f);
    addWall(apart, skinMaterial, -0.05f, 0.05f, 0.f);
    auto walls = drawBoth(apart, "SkinSpreadGap", true);
    auto lit = meanOverColumns(walls.spread, 40, 100).x;
    auto shaded = meanOverColumns(walls.spread, side / 2 + 2, side / 2 + 16).x;
    check(lit > 0.3f, std::to_string(lit));
    check(shaded < 0.002f, std::to_string(shaded));
};

// A plain ball stands out of the wall. Beside it the wall is evenly lit, which no
// spreading changes, through a coat, a sheen and haze alike.
auto tSpreadScene = test("SkinSpread/skinSitsInTheSceneAsBefore") = []
{
    if (!drawsLargeShaders())
        return;

    auto layered = matt(SurfaceModel::Skin, 0.5f);
    layered.clearcoat = ClearcoatLayer {.factor = 1.f, .roughnessFactor = 0.3f};
    layered.sheen =
        SheenLayer {.colourFactor = {0.3f, 0.3f, 0.3f}, .roughnessFactor = 0.5f};

    for (const auto& skin: {matt(SurfaceModel::Skin, 0.5f), layered})
    {
        auto model = sunlitScene(0.5f, skin);
        addWall(model, skinMaterial, -0.05f, 0.05f, 0.f);
        addBall(model, plainMaterial, 0.01f);

        auto off = plainOptions(false);
        off.fog.enabled = true;
        off.fog.haze.start = 0.f;
        off.fog.haze.density = 1.f;
        auto on = off;
        on.skinDiffusion = true;

        auto wrapped = drawn(model, off, "SkinSpreadSceneWrapped");
        auto spread = drawn(model, on, "SkinSpreadSceneSpread");
        auto difference = GoldenImages::compareImages(spread, wrapped, 2);
        check(difference.overThresholdFraction < 0.001f, difference.describe());
    }
};

auto tSpreadUnused = test("SkinSpread/aSceneWithoutItDrawsAsBefore") = []
{
    if (!drawsLargeShaders())
        return;

    auto plain = sunlitScene(0.5f, matt(SurfaceModel::Standard));
    addBall(plain, plainMaterial, 0.02f);

    auto skin = sunlitScene(0.5f);
    addBall(skin, skinMaterial, 0.02f);

    auto multisampled = plainOptions(true);
    multisampled.sampleCount = 4;

    auto checkUnused = [](const Model& model, const RenderOptions& options)
    {
        auto view = viewOf(model, options);
        auto asked = view.renderImage(side, side);

        for (const auto& program: view.renderer.describePrecompilation())
            check(program.program != "SkinCompositeShader"
                  && program.program != "PbrShader (skin layers)");

        auto without = options;
        without.skinDiffusion = false;
        auto other = viewOf(model, without);
        auto difference =
            GoldenImages::compareImages(asked, other.renderImage(side, side), 0);
        check(difference.maxError == 0, difference.describe());
    };

    checkUnused(plain, plainOptions(true));

    if (eacp::GPU::Device::shared().supportsSampleCount(4))
        checkUnused(skin, multisampled);
};
} // namespace SkinSpreadTests
