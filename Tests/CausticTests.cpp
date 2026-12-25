#include <EACPModelsBlocks/Water/RippleSimulation.h>
#include <EACPModelsBlocks/Water/WaterCaustics.h>
#include <EACPModelsBlocks/Water/WaterOptics.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/Graphics/Image/Image.h>

#include <algorithm>
#include <cmath>

// The light water gathers, on the device and read back. Each case that needs
// one skips without it.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace CausticTests
{
namespace
{
constexpr auto poolOrigin = Vec2 {-3.f, -3.f};
constexpr auto poolSize = Vec2 {6.f, 6.f};

CausticSettings overPool(float windStrength)
{
    auto settings = makeCausticSettings(poolOrigin, poolSize);
    settings.sunTravel = {-0.35f, -0.85f, 0.3f};
    settings.wind.strength = windStrength;
    return settings;
}

float layerOf(const Vec4& light, int layer)
{
    return layer == 0   ? light.x
           : layer == 1 ? light.y
           : layer == 2 ? light.z
                        : light.w;
}

struct Pool
{
    Pool()
        : ripples(makeRippleSettings(poolOrigin, poolSize))
    {
    }

    void run(int frames, const CausticSettings& settings)
    {
        auto commands = Device::shared().makeCommandBuffer();

        {
            auto pass = commands.beginCompute();

            for (int i = 0; i < frames; ++i)
                ripples.advance(pass, 1.f / 60.f);

            check(caustics.render(pass, settings, ripples.getField(), 1.3f));
        }

        commands.commit();
        const auto& field = caustics.getField();
        columns = settings.columns;
        light.resize(settings.columns * settings.rows, Vec4 {});
        field.buffer->read(light.data(),
                           static_cast<std::int64_t>(sizeof(Vec4)) * light.size());
    }

    double mean(int layer) const
    {
        auto total = 0.0;

        for (const auto& cell: light)
            total += layerOf(cell, layer);

        return total / light.size();
    }

    float least(int layer) const
    {
        auto result = 1e9f;

        for (const auto& cell: light)
            result = std::min(result, layerOf(cell, layer));

        return result;
    }

    float most(int layer) const
    {
        auto result = 0.f;

        for (const auto& cell: light)
            result = std::max(result, layerOf(cell, layer));

        return result;
    }

    // The mean light on a ring about the pool's middle.
    float around(float radius, int layer) const
    {
        constexpr auto samples = 256;
        auto rows = light.size() / columns;
        auto total = 0.f;

        for (int i = 0; i < samples; ++i)
        {
            auto angle = 6.2831853f * static_cast<float>(i) / samples;
            auto x = (0.5f + radius * std::cos(angle) / poolSize.x) * columns;
            auto z = (0.5f + radius * std::sin(angle) / poolSize.y) * rows;
            total += layerOf(
                light[static_cast<int>(z) * columns + static_cast<int>(x)], layer);
        }

        return total / samples;
    }

    Image pictureOf(int layer) const
    {
        auto rows = light.size() / columns;
        auto image = Image {columns, rows};

        for (int z = 0; z < rows; ++z)
            for (int x = 0; x < columns; ++x)
            {
                auto shade = std::sqrt(std::clamp(
                    layerOf(light[z * columns + x], layer) / 5.f, 0.f, 1.f));
                image.set(x, z, Color {shade, shade, shade, 1.f});
            }

        return image;
    }

    RippleSimulation ripples;
    WaterCaustics caustics;
    Vector<Vec4> light;
    int columns = 1;
};
} // namespace
} // namespace CausticTests

using namespace CausticTests;

auto tCausticSun = test("Caustics/theSunBendsIntoTheWater") = []
{
    auto slanting = normalize(Vec3 {0.8f, -0.6f, 0.f});
    auto bent = refractIntoWater(slanting);
    check(std::abs(bent.x * waterRefractiveIndex - slanting.x) < 1e-5f,
          "by Snell's law");
    check(std::abs(dot(bent, bent) - 1.f) < 1e-5f);
    check(reachesWater(slanting));
    check(!reachesWater({1.f, 0.f, 0.f}) && !reachesWater({0.f, 1.f, 0.f}),
          "a sun on the horizon or under it lights no water");
    check(!makeCausticField({}, nullptr).isOn());
};

auto tCausticFade = test("Caustics/aSettingSunTakesThemAlong") = []
{
    auto presenceAt = [](float degrees)
    {
        auto elevation = degrees * 0.0174533f;
        return causticPresence({std::cos(elevation), -std::sin(elevation), 0.f});
    };
    check(presenceAt(8.f) == 1.f && presenceAt(0.f) == 0.f);
    check(presenceAt(-20.f) == 0.f && causticPresence({}) == 0.f);

    for (auto degrees = 8.f; degrees > 0.f; degrees -= 0.1f)
    {
        auto change = presenceAt(degrees) - presenceAt(degrees - 0.1f);
        check(change >= 0.f && change < 0.04f,
              eacp::Strings::format("at {}: {}", degrees, change));
    }
};

auto tCausticFlat = test("Caustics/stillWaterLetsTheLightThroughEvenly") = []
{
    if (!Device::shared().isValid())
        return;

    auto pool = Pool {};
    pool.run(1, overPool(0.f));

    for (int layer = 0; layer < causticLayers; ++layer)
        check(pool.least(layer) > 0.99f && pool.most(layer) < 1.01f,
              eacp::Strings::format(
                  "layer {}: {} to {}", layer, pool.least(layer), pool.most(layer)));
};

auto tCausticMean = test("Caustics/wavesMoveTheLightAndLoseNone") = []
{
    if (!Device::shared().isValid())
        return;

    auto pool = Pool {};
    pool.ripples.addDrop({0.7f, -0.5f}, 0.25f, 0.08f);
    pool.ripples.addStroke({-2.f, -2.f}, {-1.f, 1.5f}, 0.2f, 0.05f);
    pool.run(40, overPool(0.06f));

    for (int layer = 0; layer < causticLayers; ++layer)
        check(std::abs(pool.mean(layer) - 1.0) < 0.03,
              eacp::Strings::format("layer {}: {}", layer, pool.mean(layer)));

    check(pool.most(1) > 2.f && pool.least(1) < 0.7f,
          eacp::Strings::format(
              "filaments and dark between: {} to {}", pool.least(1), pool.most(1)));

    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);

    for (int layer = 0; layer < causticLayers; ++layer)
        pool.pictureOf(layer).save(directory
                                   / eacp::Strings::format("Caustics{}.png", layer));
};

auto tCausticRecords = test("Caustics/otherLeadingRecordsKeepTheLight") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = overPool(0.06f);
    auto pool = Pool {};
    pool.run(1, settings);
    auto light = pool.light;

    auto leading = Vector<float> {1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f};
    pool.caustics.setLeadingRecords(leading);
    check(!pool.caustics.getField().isOn());
    pool.run(0, settings);

    auto records = Vector<Vec4> {};
    records.resize(light.size() + 2, Vec4 {});
    pool.caustics.getField().buffer->read(
        records.data(), static_cast<std::int64_t>(sizeof(Vec4)) * records.size());
    check(records[0].x == 1.f && records[0].w == 4.f && records[1].w == 8.f);

    auto most = 0.f;

    for (int index = 0; index < light.size(); ++index)
        most = std::max(most, std::abs(records[index + 2].x - light[index].x));

    check(most == 0.f);
};

auto tCausticRing = test("Caustics/aDropThrowsABrightRing") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = overPool(0.f);
    settings.sunTravel = {0.f, -1.f, 0.f};
    auto pool = Pool {};
    pool.ripples.addDrop({0.f, 0.f}, 0.25f, 0.06f);
    pool.run(45, settings);

    auto brightest = 0.f;
    auto at = 0.f;

    for (auto radius = 0.3f; radius < 2.5f; radius += 0.02f)
        if (auto light = pool.around(radius, 1); light > brightest)
        {
            brightest = light;
            at = radius;
        }

    check(brightest > 1.3f && at > 0.6f && at < 2.f,
          eacp::Strings::format("{} at {}", brightest, at));
    check(std::abs(pool.around(2.7f, 1) - 1.f) < 0.05f, "still water beyond it");
};

auto tCausticCost = test("Caustics/costPerFrame", Tags::nightly()) = []
{
    if (!Device::shared().isValid())
        return;

    constexpr auto frames = 20;

    for (auto quality:
         {RippleQuality::Low, RippleQuality::Medium, RippleQuality::High})
    {
        auto settings = makeCausticSettings({-4.f, -6.f}, {8.f, 12.f}, quality);
        auto ripples =
            RippleSimulation {makeRippleSettings({-4.f, -6.f}, {8.f, 12.f})};
        auto caustics = WaterCaustics {};
        auto commands = Device::shared().makeCommandBuffer();

        {
            auto pass = commands.beginCompute("Caustics");
            ripples.advance(pass, 1.f / 60.f);

            for (int i = 0; i < frames; ++i)
                caustics.render(pass, settings, ripples.getField(), 0.1f * i);
        }

        commands.commit();
        eacp::LOG(eacp::Strings::format("Caustics {} x {}: {:.3f} ms a frame, {} KB",
                                        settings.columns,
                                        settings.rows,
                                        commands.timings().milliseconds / frames,
                                        caustics.allocatedBytes() / 1024));
        check(caustics.getField().isOn());
    }
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tCausticPrecompiled = test("Caustics/theKernelsArePrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto isPrecompiled = [](auto&& kernel)
    {
        kernel.prepare();
        return kernel.isPrecompiled() && kernel.isValid();
    };
    check(isPrecompiled(CausticClearKernel {}), "the clearing");
    check(isPrecompiled(CausticPhotonKernel {}), "the photons");
    check(isPrecompiled(CausticResolveKernel {}), "the resolve");
};
#endif
