#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/Codegen/PackedScalars.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>

using namespace nano;
using namespace EACPModels;
namespace GPU = eacp::GPU;
using eacp::GPU::Device;

namespace ExposureRenderTests
{
namespace
{
constexpr auto measureSize = Blocks::luminanceMeasureSize;

// Each tap of the measuring grid lands on a texel's centre at this size.
constexpr auto sceneSize = measureSize * 4;

using LuminanceAt = std::function<float(int x, int y)>;

// The mean of 2 x 2 texels in one bilinear tap, six times from 64 to 1.
struct HalvingProgram final : Blocks::ComposedProgram
{
    HalvingProgram()
    {
        source.sampling = {GPU::TextureFilter::Linear,
                           GPU::TextureAddressMode::Clamp};
        compile();
        setVertices(Blocks::fullscreenCorners);
    }

    EACP_SHADER(source, targetTexelSize)

    void define() override
    {
        auto corner = vertexInput(&Blocks::FullscreenCornerVertex::position);
        setPosition(float4(corner, 0.f, 1.f));

        auto uv = fragmentCoordinate().xy() * targetTexelSize;
        setFragment(float4(sampleLevel(source, uv, 0.f).x(), 0.f, 0.f, 1.f));
    }

    GPU::Uniform<GPU::Texture2D> source;
    GPU::Uniform<GPU::Float2> targetTexelSize;
};

struct FrameView final : GPU::GPUView
{
    void render(GPU::Frame& frame) override { draw(frame); }

    std::function<void(GPU::Frame&)> draw = [](GPU::Frame&) {};
};

GPU::Texture makeLevel(int size)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size;
    descriptor.height = size;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    return Device::shared().makeTexture(descriptor, nullptr);
}

GPU::Texture makeScene(const LuminanceAt& luminance)
{
    auto halves = Vector<std::uint16_t> {};

    for (int y = 0; y < sceneSize; ++y)
        for (int x = 0; x < sceneSize; ++x)
        {
            auto value = GPU::halfFromFloat(luminance(x, y));
            halves.add(value);
            halves.add(value);
            halves.add(value);
            halves.add(GPU::halfFromFloat(1.f));
        }

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = sceneSize;
    descriptor.height = sceneSize;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    return Device::shared().makeTexture(descriptor, halves.data());
}

template <typename Program>
void prepareForLevels(Program& program)
{
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(GPU::TextureFormat::RGBA16Float);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    program.prepare(descriptor);
}

template <typename Program>
void drawLevel(GPU::Frame& frame,
               const GPU::Texture& target,
               const GPU::Texture& source,
               Program& program)
{
    auto texel = 1.f / static_cast<float>(target.width());
    program.source = source;
    program.targetTexelSize = Vec2 {texel, texel};
    auto pass = frame.beginPass(target);
    pass.draw(program);
}

void drawFrame(const std::function<void(GPU::Frame&)>& draw)
{
    auto view = FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = draw;
    view.renderToImage(1.f);
}

Blocks::AutoExposureSettings exposureSettings()
{
    auto settings = Blocks::AutoExposureSettings {};
    settings.enabled = true;
    settings.minLuminance = 1.f / 256.f;
    settings.maxLuminance = 1024.f;
    return settings;
}

float averageByHalving(const GPU::Texture& scene)
{
    auto settings = exposureSettings();
    auto measure = Blocks::LuminanceMeasureProgram {};
    auto halve = HalvingProgram {};
    prepareForLevels(measure);
    prepareForLevels(halve);
    measure.logRange =
        Vec2 {std::log2(settings.minLuminance), std::log2(settings.maxLuminance)};

    auto levels = Vector<GPU::Texture> {};

    for (auto size = measureSize; size >= 1; size /= 2)
        levels.add(makeLevel(size));

    drawFrame(
        [&](GPU::Frame& frame)
        {
            drawLevel(frame, levels[0], scene, measure);

            for (int i = 1; i < levels.size(); ++i)
                drawLevel(frame, levels[i], levels[i - 1], halve);
        });

    auto halves = Array<std::uint16_t, 4> {};
    levels.back().read(halves.data());
    return GPU::halfToFloat(halves[0]);
}

// The first frame has nothing to adapt from, so it is the measured average.
float averageOfAutoExposure(const GPU::Texture& scene)
{
    auto exposure = Blocks::AutoExposure {};
    auto rendered = false;
    drawFrame([&](GPU::Frame& frame)
              { rendered = exposure.render(frame, scene, exposureSettings()); });
    check(rendered);
    check(exposure.getNumLevels() == 4, "64, 16, 4, 1");

    auto value = 0.f;

    if (const auto* result = exposure.getResult())
        result->read(&value);

    return value;
}

float expectedAverage(const LuminanceAt& luminance)
{
    auto settings = exposureSettings();
    auto sum = 0.0;

    for (int y = 0; y < sceneSize; ++y)
        for (int x = 0; x < sceneSize; ++x)
            sum += std::log2(std::clamp(
                luminance(x, y), settings.minLuminance, settings.maxLuminance));

    return static_cast<float>(sum / (sceneSize * sceneSize));
}

void checkAverage(const LuminanceAt& luminance,
                  float tolerance,
                  const std::string& name)
{
    auto scene = makeScene(luminance);
    auto expected = expectedAverage(luminance);
    auto actual = averageOfAutoExposure(scene);
    auto halved = averageByHalving(scene);

    check(std::abs(actual - expected) < tolerance,
          eacp::Strings::format(
              "{}: {:.6f} for an average of {:.6f}", name, actual, expected));
    check(std::abs(actual - halved) < tolerance,
          eacp::Strings::format(
              "{}: {:.6f}, by halving {:.6f}", name, actual, halved));
}
} // namespace

auto tGradientAverage = test("Exposure/reducesAGradientToItsAverage") = []
{
    if (!Device::shared().isValid())
        return;

    auto across = [](int x, int y)
    {
        auto share = static_cast<float>(x + 2 * y) / (3.f * sceneSize);
        return std::exp2(-3.f + 4.f * share);
    };
    checkAverage(across, 0.004f, "gradient");
};

auto tBrightTexelAverage = test("Exposure/countsABrightTexelWhereverItIs") = []
{
    if (!Device::shared().isValid())
        return;

    // One texel of the measured level at log2 8 among zeros, where a half
    // float still holds a 4096th of it closely.
    constexpr auto share = 8.f / (measureSize * measureSize);

    struct Spot
    {
        int x = 0;
        int y = 0;
    };

    auto spots = Array<Spot, 7> {{0, 0},
                                 {1, 0},
                                 {2, 1},
                                 {31, 32},
                                 {33, 14},
                                 {47, 48},
                                 {measureSize - 1, measureSize - 1}};

    for (const auto& spot: spots)
    {
        auto luminance = [&](int x, int y)
        { return x / 4 == spot.x && y / 4 == spot.y ? 256.f : 1.f; };
        checkAverage(luminance,
                     0.03f * share,
                     eacp::Strings::format("bright at {}, {}", spot.x, spot.y));
    }
};
} // namespace ExposureRenderTests
