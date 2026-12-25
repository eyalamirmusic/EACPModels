#include "../Apps/BlocksScene/BlocksSceneView.h"

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

using namespace nano;

namespace ScaledTargetTests
{
namespace Blocks = EACPModels::Blocks;
namespace GPU = eacp::GPU;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace
{
constexpr auto patternWidth = 320;
constexpr auto patternHeight = 200;

// Slow waves on the left and flat bands with a hard edge between them on the
// right, the same picture at any resolution.
struct PatternProgram final : Blocks::ComposedProgram
{
    PatternProgram()
    {
        compile();
        setVertices(Blocks::fullscreenCorners);
    }

    EACP_SHADER(brightness)

    void define() override
    {
        using namespace GPU;

        auto corner = vertexInput(&Blocks::FullscreenCornerVertex::position);
        setPosition(float4(corner, 0.5f, 1.f));

        auto at = varying(corner);
        auto waves = float3(sin(at.x() * 9.f) * 0.4f + 0.5f,
                            sin(at.y() * 7.f) * 0.4f + 0.5f,
                            sin((at.x() + at.y()) * 5.f) * 0.4f + 0.5f);
        auto level = select(at.y() > 0.1f, brightness * 0.8f, brightness * 0.2f);
        auto bands = float3(level, level, level);
        setFragment(float4(select(at.x() > 0.f, bands, waves), 1.f));
    }

    GPU::Uniform<GPU::Float> brightness;
};

struct PatternView final : GPU::GPUView
{
    explicit PatternView(const Blocks::ScaledTargetSettings& settingsToUse)
        : settings(settingsToUse)
    {
        setDepth(settings.depth);
        setSampleCount(settings.sampleCount);
        setBounds({0.f,
                   0.f,
                   static_cast<float>(patternWidth),
                   static_cast<float>(patternHeight)});
    }

    void render(GPU::Frame& frame) override
    {
        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        descriptor.sampleCount = settings.sampleCount;
        descriptor.depth = settings.depth;
        pattern.prepare(descriptor);
        pattern.brightness = 1.f;

        if (!scale)
        {
            auto pass = frame.beginPass();
            pass.draw(pattern);
            return;
        }

        scaled.prepare(frame, *scale, settings);

        {
            auto pass = scaled.beginScenePass(frame);
            pass.draw(pattern);
        }

        if (scaled.isScaled())
        {
            auto pass = frame.beginPass();
            scaled.present(pass);
        }
    }

    Image drawAt(std::optional<float> scaleToUse)
    {
        scale = scaleToUse;
        return renderToImage(1.f);
    }

    Blocks::ScaledTargetSettings settings;
    std::optional<float> scale;
    PatternProgram pattern;
    Blocks::ScaledTarget scaled;
};

float differenceOf(const Color& a, const Color& b)
{
    return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
}

struct Difference
{
    float mean = 0.f;
    float largest = 0.f;
};

Difference compare(const Image& a, const Image& b)
{
    auto result = Difference {};

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto difference = differenceOf(a.at(x, y), b.at(x, y));
            result.mean += difference;
            result.largest = std::max(result.largest, difference);
        }

    result.mean /= static_cast<float>(a.width() * a.height());
    return result;
}

std::string describe(const Difference& difference)
{
    return eacp::Strings::format(
        "mean {:.4f}, largest {:.4f}", difference.mean, difference.largest);
}

void save(const Image& image, std::string_view name)
{
    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    image.save(directory / eacp::Strings::format("{}.png", name));
}

float smallestInBands(const Image& image)
{
    auto smallest = 1.f;

    for (int y = 0; y < patternHeight; ++y)
        smallest = std::min(smallest, image.at(patternWidth * 3 / 4, y).r);

    return smallest;
}

float largestInBands(const Image& image)
{
    auto largest = 0.f;

    for (int y = 0; y < patternHeight; ++y)
        largest = std::max(largest, image.at(patternWidth * 3 / 4, y).r);

    return largest;
}
} // namespace
} // namespace ScaledTargetTests

using namespace ScaledTargetTests;

auto tScaledFull = test("BlocksScaledTarget/fullScaleDrawsStraightToTheFrame") = []
{
    if (!GPU::Device::shared().isValid())
        return;

    auto view = PatternView {{}};
    auto direct = view.drawAt({});
    auto full = view.drawAt(1.f);

    check(!view.scaled.isScaled());
    check(view.scaled.getScene() == nullptr);
    check(view.scaled.getInputSize()
          == Blocks::UpscaleSize {patternWidth, patternHeight});
    check(compare(direct, full).largest == 0.f);
};

auto tScaledHalf = test("BlocksScaledTarget/halfScaleLooksLikeTheFullPicture") = []
{
    if (!GPU::Device::shared().isValid())
        return;

    for (auto settings: {Blocks::ScaledTargetSettings {},
                         Blocks::ScaledTargetSettings {.depth = false},
                         Blocks::ScaledTargetSettings {.sampleCount = 4}})
    {
        auto view = PatternView {settings};
        auto direct = view.drawAt({});
        auto half = view.drawAt(0.5f);
        save(half, "ScaledTargetHalf");

        check(view.scaled.isScaled());
        check(view.scaled.getInputSize()
              == Blocks::UpscaleSize {patternWidth / 2, patternHeight / 2});

        auto difference = compare(direct, half);
        check(difference.mean < 0.01f, describe(difference));

        check(smallestInBands(half) > 0.19f && largestInBands(half) < 0.81f,
              "no ring beside the edge");
        check(compare(direct, view.drawAt(1.f)).largest == 0.f, "and back");
    }
};

auto tScaledScene = test("BlocksScaledTarget/theBlocksSceneDrawsAtHalfScale") = []
{
    if (!GPU::Device::shared().isValid())
        return;

    auto view = BlocksSceneDemo::BlocksSceneView {};
    auto unset = view.renderImage(patternWidth * 2, patternHeight * 2);
    check(!view.resolution.upscales(), "Auto draws a small view in full");

    view.resolution.setFixedScale(1.f);
    auto full = view.renderImage(patternWidth * 2, patternHeight * 2);
    check(compare(unset, full).largest == 0.f);

    view.resolution.setFixedScale(0.5f);
    auto half = view.renderImage(patternWidth * 2, patternHeight * 2);
    save(half, "SceneAtHalfScale");
    check(view.resolution.describe() == "50%: 320x200 (50%)");

    auto difference = compare(full, half);
    check(difference.mean > 0.f && difference.mean < 0.03f, describe(difference));
};
