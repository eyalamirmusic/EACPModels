#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Image;

namespace LensRenderTests
{
namespace
{
constexpr auto width = 320;
constexpr auto height = 180;

struct LensView final : GPUView
{
    LensView(const Model& model, const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , options(optionsToUse)
    {
        setSampleCount(1);
        camera.yaw = 0.f;
        camera.pitch = 0.f;
        camera.distance = 5.f;
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    Image renderFrame()
    {
        setBounds({0.f, 0.f, width, height});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

void addPanel(Model& model, const Vec3& centre, const Vec2& half, float glow)
{
    auto material = Material {};
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.emissiveFactor = {1.f, 1.f, 1.f};
    material.emissiveStrength = glow;
    model.materials.add(material);

    auto primitive = Primitive {};
    primitive.materialIndex = static_cast<int>(model.materials.size()) - 1;

    for (auto corner: {Vec3 {-half.x, -half.y, 0.f},
                       Vec3 {half.x, -half.y, 0.f},
                       Vec3 {half.x, half.y, 0.f},
                       Vec3 {-half.x, half.y, 0.f}})
    {
        auto vertex = Vertex {};
        vertex.position = centre + corner;
        vertex.normal = {0.f, 0.f, 1.f};
        vertex.tangent = {1.f, 0.f, 0.f, 1.f};
        primitive.vertices.add(vertex);
        primitive.bounds.include(vertex.position);
    }

    primitive.indices.add({0u, 1u, 2u, 0u, 2u, 3u});
    auto& mesh = model.meshes.emplace_back();
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));

    auto& node = model.nodes.emplace_back();
    node.meshIndex = static_cast<int>(model.meshes.size()) - 1;

    if (model.scenes.empty())
        model.scenes.emplace_back();

    model.scenes[0].roots.add(static_cast<int>(model.nodes.size()) - 1);
    model.defaultScene = 0;
}

// White bars across the whole frame, one of them over its centre.
Model picketFence()
{
    auto model = Model {};

    for (int bar = -6; bar <= 6; ++bar)
        addPanel(
            model, {static_cast<float>(bar) * 0.8f, 0.f, 0.f}, {0.2f, 4.f}, 0.8f);

    return model;
}

Model brightSpot()
{
    auto model = Model {};
    addPanel(model, {}, {0.06f, 0.06f}, 60.f);
    return model;
}

RenderOptions flatOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.environmentIntensity = 0.f;
    options.clearColor = {0.2f, 0.2f, 0.2f, 1.f};
    options.timeSeconds = 2.f;
    return options;
}

// A flat image between two 8-bit levels is off by its rounding, up to 0.002,
// where grain dithers it back; one on a level has the mean it was given.
auto greyShownAsLevel(int level)
{
    auto linear = convertSrgbToLinear(static_cast<float>(level) / 255.f);
    return decltype(RenderOptions::clearColor) {linear, linear, linear, 1.f};
}

Image shoot(const Model& model, const RenderOptions& options)
{
    auto view = LensView {model, options};
    return view.renderFrame();
}

float largestDifference(const Image& a, const Image& b)
{
    auto largest = 0.f;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto left = a.at(x, y);
            auto right = b.at(x, y);
            largest = std::max({largest,
                                std::abs(left.r - right.r),
                                std::abs(left.g - right.g),
                                std::abs(left.b - right.b)});
        }

    return largest;
}

float meanBrightness(const Image& image)
{
    auto total = 0.0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            total += brightness(image.at(x, y));

    return static_cast<float>(total / (image.width() * image.height()));
}

// The most any pixel of the middle row between the columns is coloured.
float widestFringe(const Image& image, int first, int end)
{
    auto widest = 0.f;

    for (int x = first; x < end; ++x)
    {
        auto pixel = image.at(x, height / 2);
        widest = std::max(widest, std::abs(pixel.r - pixel.b));
    }

    return widest;
}
} // namespace
} // namespace LensRenderTests

using namespace LensRenderTests;

auto tLensOff = test("Lens/offLeavesTheImageAsItWas") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = flatOptions();
    options.bloom.enabled = true;
    auto plain = shoot(brightSpot(), options);

    options.lens.enabled = true;
    check(largestDifference(shoot(brightSpot(), options), plain) == 0.f,
          "on with every amount 0");

    options.lens.enabled = false;
    options.lens.vignette = 1.f;
    options.lens.chromaticAberration = 0.01f;
    options.lens.distortion = 0.2f;
    options.lens.grain = 0.2f;
    options.lens.streaks.intensity = 2.f;
    check(largestDifference(shoot(brightSpot(), options), plain) == 0.f,
          "off whatever the amounts");
};

auto tLensVignette = test("Lens/vignetteDarkensTheCorners") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = flatOptions();
    auto plain = shoot(Model {}, options);
    options.lens.enabled = true;
    options.lens.vignette = 0.6f;
    auto shaded = shoot(Model {}, options);

    auto centre = brightness(shaded.at(width / 2, height / 2));
    auto side = brightness(shaded.at(width - 1, height / 2));
    auto corner = brightness(shaded.at(width - 1, height - 1));
    check(std::abs(centre - brightness(plain.at(width / 2, height / 2)))
              < 1.5f / 255.f,
          "the centre keeps its light");
    check(centre > side + 0.02f, "the sides lose some");
    check(side > corner + 0.02f, "the corners the most");
};

auto tLensAberration = test("Lens/aberrationFringesTheEdgesNotTheCentre") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = flatOptions();
    auto plain = shoot(picketFence(), options);
    options.lens.enabled = true;
    options.lens.chromaticAberration = 0.012f;
    auto fringed = shoot(picketFence(), options);

    auto centre = widestFringe(fringed, width / 2 - 20, width / 2 + 20);
    auto border = widestFringe(fringed, width - 40, width);
    check(widestFringe(plain, 0, width) < 0.01f, "no colour without it");
    check(centre < 0.03f, eacp::Strings::format("{:.3f} at the centre", centre));
    check(border > 0.1f, eacp::Strings::format("{:.3f} at the border", border));
};

auto tLensDistortion = test("Lens/barrelDistortionEnlargesTheCentre") = []
{
    if (!drawsLargeShaders())
        return;

    auto barWidth = [](const Image& image)
    {
        auto wide = 0;

        for (int x = width / 2 - 20; x < width / 2 + 20; ++x)
            wide += brightness(image.at(x, height / 2)) > 0.7f ? 1 : 0;

        return wide;
    };

    auto options = flatOptions();
    auto plain = barWidth(shoot(picketFence(), options));
    options.lens.enabled = true;
    options.lens.distortion = 0.4f;
    auto bent = barWidth(shoot(picketFence(), options));
    check(bent > plain, eacp::Strings::format("{} -> {} pixels", plain, bent));
};

auto tLensGrain = test("Lens/grainMovesButKeepsTheExposure") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = flatOptions();
    options.clearColor = greyShownAsLevel(124);
    auto plain = shoot(Model {}, options);
    options.lens.enabled = true;
    options.lens.grain = 0.1f;
    auto grained = shoot(Model {}, options);

    check(largestDifference(grained, plain) > 0.03f, "it shows");
    check(largestDifference(grained, plain) < 0.11f, "by no more than asked");

    auto plainMean = meanBrightness(plain);
    auto grainedMean = meanBrightness(grained);
    check(std::abs(grainedMean - plainMean) < 0.001f,
          eacp::Strings::format(
              "the mean stays: {:.5f} -> {:.5f}", plainMean, grainedMean));
    check(largestDifference(shoot(Model {}, options), grained) == 0.f,
          "the same at the same time");

    options.timeSeconds += 0.1f;
    check(largestDifference(shoot(Model {}, options), grained) > 0.03f,
          "another a moment later");
};

auto tLensStreaks = test("Lens/aBrightSpotGrowsAStar") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = flatOptions();
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    options.bloom.enabled = true;
    options.bloom.intensity = 0.1f;
    auto plain = shoot(brightSpot(), options);

    options.lens.enabled = true;
    options.lens.streaks.intensity = 3.f;
    options.lens.streaks.points = 2;
    options.lens.streaks.length = 0.3f;
    auto streaked = shoot(brightSpot(), options);

    auto addedAt = [&](int right, int down)
    {
        auto x = width / 2 + right;
        auto y = height / 2 + down;
        return brightness(streaked.at(x, y)) - brightness(plain.at(x, y));
    };

    check(addedAt(24, 0) > 0.05f && addedAt(-24, 0) > 0.05f, "along the line");
    check(addedAt(0, 24) < 0.01f, "not across it");
    check(addedAt(width / 2 - 2, 0) < 0.01f, "nor past its end");
};

auto tLensGolden = test("Lens/everyEffectTogether") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = picketFence();
    addPanel(model, {1.2f, 0.7f, 0.5f}, {0.05f, 0.05f}, 80.f);

    auto options = flatOptions();
    options.bloom.enabled = true;
    options.bloom.intensity = 0.1f;
    options.lens.enabled = true;
    options.lens.vignette = 0.6f;
    options.lens.chromaticAberration = 0.01f;
    options.lens.distortion = 0.05f;
    options.lens.grain = 0.04f;
    options.lens.streaks.intensity = 0.8f;
    options.lens.streaks.length = 0.25f;
    auto image = shoot(model, options);

    constexpr auto name = "LensFinish";
    GoldenImages::saveRender(image, name);

    if (!GoldenImages::updatingGoldens()
        && !GoldenImages::loadGolden(GoldenImages::backendFamily(), name).isValid())
    {
        eacp::Console::print("LensFinish: no golden for this backend yet");
        return;
    }

    check(GoldenImages::matchesGolden(image, name));
};
