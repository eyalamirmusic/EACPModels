#include "GoldenImages.h"
#include "GoldenScenes.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Image;

namespace WindRenderTests
{
namespace
{
using GoldenScenes::overheadCamera;
using GoldenScenes::shadowImageSize;
using GoldenScenes::shadowOptions;
using RenderTestHelpers::cubeNode;

constexpr auto sway = 0.8f;
constexpr auto phase = 0.35f;

Blocks::Wind strongWind()
{
    return {.enabled = true,
            .heading = {0.8f, 0.6f},
            .strength = 1.f,
            .gusts = 0.6f,
            .reach = 0.6f};
}

// The cube over the ground, with a material of its own called "Leaf" and
// every corner free to sway.
Model leafyCube()
{
    auto model = makeGroundAndCube();
    auto& mesh = model.meshes[model.nodes[cubeNode].meshIndex];

    for (auto& primitive: mesh.primitives)
    {
        auto leaf = primitive.materialIndex >= 0
                        ? model.materials[primitive.materialIndex]
                        : Material {};
        leaf.name = "Leaf";
        primitive.materialIndex = model.materials.size();
        model.materials.add(leaf);

        for (auto& vertex: primitive.vertices)
            vertex.uv1 = {sway, phase};
    }

    return model;
}

Vec3 shiftOf(const Vec3& world, const Vec3& origin, float seconds)
{
    auto wind = strongWind();
    auto heading = Blocks::windHeading(wind);
    auto moment = Blocks::windMomentAt(wind, seconds);
    auto shift = Blocks::windShift<float>({world.x,
                                           world.z,
                                           origin.x,
                                           origin.z,
                                           sway,
                                           phase,
                                           heading.x,
                                           heading.y,
                                           wind.gusts,
                                           moment.push,
                                           moment.seconds});
    return {shift.x, shift.y, shift.z};
}

// The same cube with each corner moved by hand to where the wind has it.
Model cubeMovedByHand(float seconds)
{
    auto model = leafyCube();
    auto world = worldMatrices(model)[cubeNode];
    auto back = world.inverted();
    auto origin = world.column(3).xyz();

    for (auto& primitive: model.meshes[model.nodes[cubeNode].meshIndex].primitives)
        for (auto& vertex: primitive.vertices)
        {
            auto rest = transformPoint(world, vertex.position);
            vertex.position =
                transformPoint(back, rest + shiftOf(rest, origin, seconds));
        }

    return model;
}

RenderOptions windyOptions(float seconds)
{
    auto options = shadowOptions(true);
    options.wind = strongWind();
    options.timeSeconds = seconds;
    return options;
}

Image render(const Model& model, const RenderOptions& options, bool sways)
{
    auto view = ModelImageView {GpuModel::upload(model), overheadCamera(), options};
    replaceLights(view.gpuModel, {makeSunLight({1.f, -1.2f, 0.3f})});
    view.renderer.setEnvironment(EnvironmentLighting::neutral());

    if (sways)
        letSway(view.gpuModel, model, {"Leaf"});

    return view.renderImage(shadowImageSize, shadowImageSize);
}

void checkSame(const Image& a, const Image& b, int tolerance, const char* why)
{
    check(a.isValid() && b.isValid());

    if (!a.isValid() || !b.isValid())
        return;

    auto difference = GoldenImages::compareImages(a, b, tolerance);
    check(difference.maxError <= tolerance,
          eacp::Strings::format("{}: {}", why, difference.describe()));
}
} // namespace
} // namespace WindRenderTests

using namespace WindRenderTests;

auto tWindRooted = test("Wind/whatIsRootedStaysAndNothingFliesOff") = []
{
    auto at = [](float swayed, float seconds)
    {
        return Blocks::windShift<float>(
            {2.f, 1.f, 1.5f, 1.f, swayed, 0.7f, 1.f, 0.f, 0.8f, 0.3f, seconds});
    };

    auto farthest = 0.f;

    for (int i = 0; i < 400; ++i)
    {
        auto seconds = 0.1f * static_cast<float>(i);
        auto rooted = at(0.f, seconds);
        check(rooted.x == 0.f && rooted.y == 0.f && rooted.z == 0.f);

        auto free = at(1.f, seconds);
        farthest = std::max(farthest, length(Vec3 {free.x, free.y, free.z}));
    }

    check(
        farthest > 0.1f && farthest < 0.6f,
        eacp::Strings::format("moves {:.3f} at most, for a reach of 0.3", farthest));
};

auto tWindOff = test("Wind/offOrOnWhatDoesNotSwayLeavesThePictureAsItWas") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = leafyCube();
    auto calm = windyOptions(3.f);
    calm.wind.enabled = false;
    auto plain = render(model, calm, false);
    checkSame(render(model, calm, true), plain, 0, "wind off");
    checkSame(
        render(model, windyOptions(3.f), false), plain, 0, "nothing sways in it");
};

auto tWindMoves = test("Wind/colourAndShadowMoveAlike") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto seconds = 3.f;
    auto options = windyOptions(seconds);
    auto blown = render(leafyCube(), options, true);
    auto byHand = render(cubeMovedByHand(seconds), options, false);
    auto still = render(leafyCube(), options, false);
    GoldenImages::saveRender(blown, "WindCube");

    check(blown.isValid() && byHand.isValid() && still.isValid());

    if (!blown.isValid() || !byHand.isValid() || !still.isValid())
        return;

    auto moved = brightnessChange(still, blown, 0.05f);
    check(moved.darkened > 0.005f, "the wind moves the cube and its shadow");

    // The hand-moved cube's shadow is fitted to other bounds, so its edges
    // fall a texel apart.
    auto apart = brightnessChange(byHand, blown, 0.05f);
    check(apart.darkened < 0.1f * moved.darkened,
          eacp::Strings::format("{:.3f}% darker than moved by hand, of {:.3f}%",
                                100.f * apart.darkened,
                                100.f * moved.darkened));
};

auto tWindInterval = test("Wind/shadowsStandStillBetweenMovesWhereAsked") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto interval = 3;
    auto model = leafyCube();
    auto view = ModelImageView {
        GpuModel::upload(model), overheadCamera(), windyOptions(3.f)};
    replaceLights(view.gpuModel, {makeSunLight({1.f, -1.2f, 0.3f})});
    view.renderer.setEnvironment(EnvironmentLighting::neutral());
    letSway(view.gpuModel, model, {"Leaf"});

    auto imageAt = [&](float seconds)
    {
        view.options.timeSeconds = seconds;
        return view.renderImage(shadowImageSize, shadowImageSize);
    };
    auto cascadesDrawn = [&]
    { return view.renderer.shadowFrame().counts.mapsDrawn; };

    imageAt(3.f);
    imageAt(3.1f);
    check(cascadesDrawn() > 0, "every frame unless asked");

    view.options.shadows.windInterval = interval;

    for (int frame = 0; frame < 2 * interval; ++frame)
    {
        auto seconds = 3.2f + 0.1f * static_cast<float>(frame);
        auto image = imageAt(seconds);
        auto moves = frame % interval == 0;
        check((cascadesDrawn() > 0) == moves,
              eacp::Strings::format("frame {} drew {}", frame, cascadesDrawn()));

        if (moves)
            checkSame(image,
                      render(model, windyOptions(seconds), true),
                      0,
                      "the shadows caught up");
    }

    view.options.wind.enabled = false;
    imageAt(4.f);
    check(cascadesDrawn() > 0, "the wind fell");
};

auto tWindMotion = test("Wind/motionIsHowFarTheWindMovedThePoint") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto before = 3.f;
    constexpr auto now = 3.1f;
    auto model = leafyCube();
    auto camera = overheadCamera();
    auto options = windyOptions(before);
    options.gBuffer = true;
    auto view = ModelImageView {GpuModel::upload(model), camera, options};
    letSway(view.gpuModel, model, {"Leaf"});
    view.renderer.setEnvironment(EnvironmentLighting::neutral());
    view.renderImage(shadowImageSize, shadowImageSize);
    view.options.timeSeconds = now;
    view.renderImage(shadowImageSize, shadowImageSize);

    const auto* motion = view.renderer.gBuffer().getMotion();
    check(motion != nullptr);

    if (motion == nullptr)
        return;

    // The middle of the cube's top.
    auto world = worldMatrices(model)[cubeNode];
    auto bounds = model.meshes[model.nodes[cubeNode].meshIndex].bounds;
    auto top = bounds.centre();
    top.y = bounds.maximum.y;
    auto rest = transformPoint(world, top);
    auto origin = world.column(3).xyz();
    auto viewProjection = camera.viewProjection(1.f);
    auto clipAt = [&](float seconds)
    {
        auto point = rest + shiftOf(rest, origin, seconds);
        return viewProjection * Vec4 {point.x, point.y, point.z, 1.f};
    };

    auto expected = Blocks::getMotionInUv(clipAt(now), clipAt(before));
    auto clip = clipAt(now);
    auto x = static_cast<int>((0.5f + 0.5f * clip.x / clip.w)
                              * static_cast<float>(motion->width()));
    auto y = static_cast<int>((0.5f - 0.5f * clip.y / clip.w)
                              * static_cast<float>(motion->height()));

    auto texels = Vector<std::uint16_t> {};
    texels.resize(motion->width() * motion->height() * 4, 0);
    motion->read(texels.data());
    auto first = (y * motion->width() + x) * 4;
    auto measured = Vec2 {eacp::GPU::halfToFloat(texels[first]),
                          eacp::GPU::halfToFloat(texels[first + 1])};

    check(std::hypot(expected.x, expected.y) > 1e-3f, "it moved");
    check(std::abs(measured.x - expected.x) < 3e-4f
              && std::abs(measured.y - expected.y) < 3e-4f,
          eacp::Strings::format("motion ({:.5f}, {:.5f}) for ({:.5f}, {:.5f})",
                                measured.x,
                                measured.y,
                                expected.x,
                                expected.y));
};
