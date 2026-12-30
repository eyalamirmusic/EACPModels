#include "GoldenScenes.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace RenderTestHelpers;
using eacp::Graphics::Image;

namespace ScreenOcclusionRenderTests
{
namespace
{
using GoldenScenes::overheadCamera;
using GoldenScenes::shadowImageSize;

struct OccludedPicture
{
    Image image;
    bool occluded = false;
};

RenderOptions ambientOnly()
{
    auto options = GoldenScenes::shadowOptions(false);
    options.environmentIntensity = 0.5f;
    options.gBuffer = true;
    return options;
}

RenderOptions withOcclusion(RenderOptions options)
{
    options.screenOcclusion.enabled = true;
    return options;
}

OccludedPicture
    drawOccluded(const Model& model, const RenderOptions& options, int frames = 1)
{
    auto view = ModelImageView {GpuModel::upload(model), overheadCamera(), options};
    replaceLights(view.gpuModel, {});
    view.renderer.setEnvironment(EnvironmentLighting::neutral());
    auto image = Image {};

    for (int frame = 0; frame < frames; ++frame)
        image = view.renderImage(shadowImageSize, shadowImageSize);

    return {image, view.renderer.screenOcclusion().result() != nullptr};
}

float widestChange(const Image& first, const Image& second)
{
    auto widest = 0.f;

    for (int y = 0; y < first.height(); ++y)
        for (int x = 0; x < first.width(); ++x)
            widest = std::max(
                widest,
                std::abs(brightness(first.at(x, y)) - brightness(second.at(x, y))));

    return widest;
}

constexpr auto cubeFront = 0.3f;

Model cubeStandingOnTheGround()
{
    constexpr auto floatsAt = 0.5f;
    auto model = makeGroundAndCube();
    model.nodes[cubeNode].local.translation = {0.f, -floatsAt, 0.f};
    return model;
}
} // namespace

auto tOcclusionOff =
    test("ScreenOcclusionRender/offDrawsTheSamePictureWhateverTheSettings") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = ambientOnly();
    auto changed = options;
    changed.screenOcclusion.radius = 3.f;
    changed.screenOcclusion.intensity = 5.f;
    changed.screenOcclusion.contactDistance = 1.f;

    auto plain = drawOccluded(cubeStandingOnTheGround(), options);
    auto off = drawOccluded(cubeStandingOnTheGround(), changed);
    check(!plain.occluded && !off.occluded);
    check(widestChange(plain.image, off.image) == 0.f);
};

auto tOcclusionContact =
    test("ScreenOcclusionRender/theCubeDarkensTheGroundItStandsOn") = []
{
    if (!drawsLargeShaders())
        return;

    auto off = drawOccluded(cubeStandingOnTheGround(), ambientOnly());
    auto on = drawOccluded(cubeStandingOnTheGround(), withOcclusion(ambientOnly()));
    check(on.occluded);

    if (!on.image.isValid() || !off.image.isValid())
        return;

    auto camera = overheadCamera();
    auto lossAt = [&](const Vec3& point)
    {
        return brightnessAt(off.image, camera, point)
               - brightnessAt(on.image, camera, point);
    };
    auto atTheCube = lossAt({0.f, 0.f, cubeFront + 0.05f});
    auto open = lossAt({-1.6f, 0.f, 1.6f});
    auto measured =
        eacp::Strings::format("at the cube {:.3f}, open {:.3f}", atTheCube, open);
    check(atTheCube > 0.05f, measured);
    check(std::abs(open) < 0.01f, measured);
};

auto tOcclusionPlane = test("ScreenOcclusionRender/bareGroundKeepsItsLight") = []
{
    if (!drawsLargeShaders())
        return;

    auto off = drawOccluded(makeGroundAndCube(false), ambientOnly());
    auto on = drawOccluded(makeGroundAndCube(false), withOcclusion(ambientOnly()));
    check(on.occluded);
    check(widestChange(off.image, on.image) < 0.005f);
};

auto tOcclusionStill = test("ScreenOcclusionRender/aStillSceneHoldsStill") = []
{
    if (!drawsLargeShaders())
        return;

    auto jittered = ambientOnly();
    jittered.temporalAntialiasing.enabled = true;

    auto changeInAFrame = [](const RenderOptions& options)
    {
        auto before = drawOccluded(cubeStandingOnTheGround(), options, 32);
        auto after = drawOccluded(cubeStandingOnTheGround(), options, 33);
        return widestChange(before.image, after.image);
    };

    auto without = changeInAFrame(jittered);
    auto with = changeInAFrame(withOcclusion(jittered));
    check(with < without + 0.01f,
          eacp::Strings::format(
              "largest change {:.3f}, {:.3f} without", with, without));
};
} // namespace ScreenOcclusionRenderTests
