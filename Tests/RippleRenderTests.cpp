#include <EACPModelsBlocks/Water/RippleSampling.h>
#include <EACPModelsBlocks/Water/RippleSimulation.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/Graphics/Image/Image.h>

#include <algorithm>
#include <cmath>
#include <random>

// The ripple simulation on the device, its field read back. Each case skips
// without one.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::BufferUsage;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace RippleRenderTests
{
namespace
{
// A square pool of square cells, a cell's corner at its middle.
RippleSettings squarePool()
{
    auto settings = RippleSettings {};
    settings.origin = {-4.f, -4.f};
    settings.size = {8.f, 8.f};
    settings.columns = 128;
    settings.rows = 128;
    return settings;
}

template <typename Record>
void recordAndWait(Record&& record)
{
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        record(pass);
    }

    commands.commit();
}

void advanceFrames(RippleSimulation& ripples, int frames, float frameSeconds)
{
    auto record = [&](auto& pass)
    {
        for (int i = 0; i < frames; ++i)
            ripples.advance(pass, frameSeconds);
    };
    recordAndWait(record);
}

// (height, velocity) per cell.
Vector<Vec2> readField(const RippleSimulation& ripples)
{
    const auto& settings = ripples.getSettings();
    auto cells = Vector<Vec2>(settings.columns * settings.rows);
    auto field = ripples.getField();
    check(field.buffer != nullptr);

    if (field.buffer != nullptr)
        field.buffer->read(cells.data(),
                           static_cast<std::int64_t>(sizeof(Vec2)) * cells.size());

    return cells;
}

double meanHeight(const Vector<Vec2>& cells)
{
    auto total = 0.0;

    for (const auto& cell: cells)
        total += cell.x;

    return total / cells.size();
}

float highest(const Vector<Vec2>& cells)
{
    auto result = 0.f;

    for (const auto& cell: cells)
        result = std::max(result, std::abs(cell.x));

    return result;
}

float largestHeightDifference(const Vector<Vec2>& a, const Vector<Vec2>& b)
{
    auto result = 0.f;

    for (int i = 0; i < a.size(); ++i)
        result = std::max(result, std::abs(a[i].x - b[i].x));

    return result;
}

bool allFinite(const Vector<Vec2>& cells)
{
    return std::all_of(cells.begin(),
                       cells.end(),
                       [](const Vec2& cell)
                       { return std::isfinite(cell.x) && std::isfinite(cell.y); });
}

double energyOf(const RippleSettings& settings, const Vector<Vec2>& cells)
{
    auto cell = rippleCellSize(settings);
    auto speedSquared = static_cast<double>(settings.waveSpeed) * settings.waveSpeed;
    auto energy = 0.0;

    for (int z = 0; z + 1 < settings.rows; ++z)
        for (int x = 0; x + 1 < settings.columns; ++x)
        {
            const auto& here = cells[z * settings.columns + x];
            const auto& right = cells[z * settings.columns + x + 1];
            const auto& front = cells[(z + 1) * settings.columns + x];
            auto riseX = (right.x - here.x) / cell.x;
            auto riseZ = (front.x - here.x) / cell.y;
            energy +=
                here.y * here.y + speedSquared * (riseX * riseX + riseZ * riseZ);
        }

    return energy;
}

// How far from the middle of the pool the water has moved.
float reachOf(const RippleSettings& settings, const Vector<Vec2>& cells)
{
    auto cell = rippleCellSize(settings);
    auto threshold = highest(cells) * 0.05f;
    auto reach = 0.f;

    for (int z = 0; z < settings.rows; ++z)
        for (int x = 0; x < settings.columns; ++x)
            if (std::abs(cells[z * settings.columns + x].x) > threshold)
                reach = std::max(
                    reach,
                    std::hypot((x + 0.5f - settings.columns * 0.5f) * cell.x,
                               (z + 0.5f - settings.rows * 0.5f) * cell.y));

    return reach;
}

// Slopes toward the upper left bright, away from it dark.
Image shadeField(const RippleSettings& settings, const Vector<Vec2>& cells)
{
    auto image = Image {settings.columns, settings.rows};
    auto cell = rippleCellSize(settings);

    for (int z = 0; z < settings.rows; ++z)
        for (int x = 0; x < settings.columns; ++x)
        {
            auto heightAt = [&](int column, int row)
            {
                auto inColumn = std::clamp(column, 0, settings.columns - 1);
                auto inRow = std::clamp(row, 0, settings.rows - 1);
                return cells[inRow * settings.columns + inColumn].x;
            };
            auto riseX = (heightAt(x + 1, z) - heightAt(x - 1, z)) / cell.x;
            auto riseZ = (heightAt(x, z + 1) - heightAt(x, z - 1)) / cell.y;
            auto light = std::clamp(0.5f + (riseX + riseZ) * 1.2f, 0.f, 1.f);
            image.set(x, z, Color {light * 0.75f, light * 0.95f, light, 1.f});
        }

    return image;
}

float brightnessRange(const Image& image)
{
    auto darkest = 1.f;
    auto brightest = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto blue = image.at(x, y).b;
            darkest = std::min(darkest, blue);
            brightest = std::max(brightest, blue);
        }

    return brightest - darkest;
}

struct RippleProbeKernel final : GPU::ComputeProgram
{
    RippleProbeKernel() { compile(); }

    void define() override
    {
        auto index = threadId();
        auto world = points.read2(index);
        auto lookup = receiver.lookup();
        auto sample = sampleRipples(lookup, world);
        auto covered = GPU::select(ripplesCover(lookup, world), 1.f, 0.f);
        write(results,
              index * 2u,
              GPU::float4(sample.height, sample.velocity, sample.slope));
        write(results,
              index * 2u + 1u,
              GPU::float4(
                  sample.normal().xy(), sampleRippleHeight(lookup, world), covered));
    }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        visitor("points", points);
        visitor("results", results);
        receiver.visit(visitor);
    }

    GPU::Uniform<GPU::InputBuffer> points;
    GPU::Uniform<GPU::OutputBuffer> results;
    RippleReceiver receiver;
};
} // namespace
} // namespace RippleRenderTests

using namespace RippleRenderTests;

auto tFrameRates = test("RippleRender/theFrameRateDoesNotChangeTheRipples") = []
{
    if (!Device::shared().isValid())
        return;

    auto fieldAfter = [](int frames)
    {
        auto ripples = RippleSimulation {squarePool()};
        check(ripples.addDrop({0.5f, -1.f}, 0.4f, 0.1f));
        check(ripples.addStroke({-2.f, 0.f}, {1.f, 2.f}, 0.3f, 0.05f));
        advanceFrames(ripples, frames, 1.f / static_cast<float>(frames));
        return readField(ripples);
    };

    auto expected = fieldAfter(60);
    check(highest(expected) > 1e-3f, "there are ripples to compare");

    for (auto frames: {30, 47, 144, 240})
        check(largestHeightDifference(fieldAfter(frames), expected) == 0.f);
};

auto tSpread = test("RippleRender/aDropSpreadsOutwardEvenly") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    auto ripples = RippleSimulation {settings};
    ripples.addDrop({0.f, 0.f}, 0.4f, 0.1f);

    advanceFrames(ripples, 30, 1.f / 60.f);
    auto early = readField(ripples);
    advanceFrames(ripples, 60, 1.f / 60.f);
    auto late = readField(ripples);

    auto travelled = reachOf(settings, late) - reachOf(settings, early);
    check(std::abs(travelled - settings.waveSpeed) < 0.25f,
          eacp::Strings::format("a second carries the ring {:.3f}", travelled));

    auto lopsided = 0.f;
    auto last = settings.columns - 1;

    for (int z = 0; z < settings.rows; ++z)
        for (int x = 0; x < settings.columns; ++x)
        {
            auto here = late[z * settings.columns + x].x;
            auto mirrored = late[z * settings.columns + last - x].x;
            auto turned = late[x * settings.columns + z].x;
            lopsided = std::max(
                {lopsided, std::abs(here - mirrored), std::abs(here - turned)});
        }

    check(lopsided < highest(late) * 1e-2f,
          eacp::Strings::format("mirrored within {}", lopsided));
};

auto tDepth = test("RippleRender/dropsAndStrokesAreAsDeepAsAsked") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    settings.waveSpeed = 0.f;
    auto middle = settings.rows / 2 * settings.columns + settings.columns / 2;

    auto drop = RippleSimulation {settings};
    drop.addDrop({0.f, 0.f}, 0.8f, 0.1f);
    advanceFrames(drop, 1, 1.f / 60.f);
    auto dropDepth = -readField(drop)[middle].x;
    check(std::abs(dropDepth - 0.1f) < 0.01f,
          eacp::Strings::format("a drop {:.4f} deep", dropDepth));

    auto whole = RippleSimulation {settings};
    whole.addStroke({-2.f, 0.f}, {2.f, 0.f}, 0.8f, 0.1f);
    advanceFrames(whole, 1, 1.f / 60.f);
    auto wholeField = readField(whole);
    auto strokeDepth = -wholeField[middle].x;
    check(std::abs(strokeDepth - 0.1f) < 0.01f,
          eacp::Strings::format("a stroke {:.4f} deep", strokeDepth));

    auto pieces = RippleSimulation {settings};

    for (int i = 0; i < 16; ++i)
        pieces.addStroke({-2.f + 0.25f * static_cast<float>(i), 0.f},
                         {-1.75f + 0.25f * static_cast<float>(i), 0.f},
                         0.8f,
                         0.1f);

    advanceFrames(pieces, 1, 1.f / 60.f);
    check(largestHeightDifference(readField(pieces), wholeField) < 1e-4f,
          "a drag reported in pieces leaves the same wake");
};

auto tDecay = test("RippleRender/dampedRipplesDieAway") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    auto ripples = RippleSimulation {settings};
    ripples.addDrop({1.f, 0.5f}, 0.4f, 0.1f);
    advanceFrames(ripples, 30, 1.f / 60.f);
    auto energy = energyOf(settings, readField(ripples));
    auto first = energy;

    for (int second = 0; second < 6; ++second)
    {
        advanceFrames(ripples, 60, 1.f / 60.f);
        auto next = energyOf(settings, readField(ripples));
        check(next < energy);
        energy = next;
    }

    check(energy < first * std::exp(-settings.damping * 6.f) * 1.3f,
          eacp::Strings::format("{} of the energy left", energy / first));
};

auto tMeanLevel = test("RippleRender/theMeanLevelStays") = []
{
    if (!Device::shared().isValid())
        return;

    auto ripples = RippleSimulation {squarePool()};
    // Across a corner, along a wall and out of the pool.
    ripples.addDrop({-4.f, -4.f}, 0.5f, 0.2f);
    ripples.addDrop({3.95f, 1.f}, 0.5f, 0.2f);
    ripples.addStroke({2.f, 2.f}, {6.f, 5.f}, 0.4f, 0.1f);
    advanceFrames(ripples, 1, 1.f / 60.f);
    auto start = readField(ripples);
    check(highest(start) > 0.05f);
    check(std::abs(meanHeight(start)) < 1e-6);

    advanceFrames(ripples, 600, 1.f / 60.f);
    auto drift = meanHeight(readField(ripples));
    check(std::abs(drift) < 1e-5, eacp::Strings::format("drifted {}", drift));
};

auto tLongRain = test("RippleRender/aLongDownpourStaysFinite") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    // Far too fast for the grid at the steps asked for, which are shortened.
    settings.waveSpeed = 12.f;
    auto ripples = RippleSimulation {settings};
    auto random = std::mt19937 {7};
    auto place = std::uniform_real_distribution<float> {-4.f, 4.f};

    for (int batch = 0; batch < 40; ++batch)
    {
        auto record = [&](auto& pass)
        {
            for (int frame = 0; frame < 50; ++frame)
            {
                for (int drop = 0; drop < 64; ++drop)
                    check(ripples.addDrop(
                        {place(random), place(random)}, 0.1f, 0.02f));

                ripples.advance(pass, 1.f / 60.f);
            }
        };
        recordAndWait(record);
    }

    auto cells = readField(ripples);
    check(allFinite(cells));
    check(highest(cells) < 1.f,
          eacp::Strings::format("{} at the highest", highest(cells)));
    check(std::abs(meanHeight(cells)) < 1e-4,
          eacp::Strings::format("drifted {}", meanHeight(cells)));
};

auto tReset = test("RippleRender/resetAndResizeStillTheWater") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    auto ripples = RippleSimulation {settings};
    check(ripples.getField().buffer == nullptr);
    ripples.addDrop({0.f, 0.f}, 0.4f, 0.1f);
    advanceFrames(ripples, 4, 1.f / 60.f);
    check(highest(readField(ripples)) > 0.f);
    check(ripples.allocatedBytes() == rippleSimulationBytes(settings));

    ripples.addDrop({0.f, 0.f}, 0.4f, 0.1f);
    ripples.reset();
    check(ripples.getQueuedDisturbances() == 0);
    check(highest(readField(ripples)) == 0.f);
    advanceFrames(ripples, 4, 1.f / 60.f);
    check(highest(readField(ripples)) == 0.f);

    ripples.addDrop({0.f, 0.f}, 0.4f, 0.1f);
    advanceFrames(ripples, 4, 1.f / 60.f);
    settings.columns = 64;
    settings.rows = 96;
    ripples.setSettings(settings);
    check(highest(readField(ripples)) == 0.f);
    check(ripples.allocatedBytes() == rippleSimulationBytes(settings));

    for (int i = 0; i < maxRippleDisturbances; ++i)
        check(ripples.addDrop({0.f, 0.f}, 0.4f, 0.001f));

    check(!ripples.addDrop({0.f, 0.f}, 0.4f, 0.001f), "the queue is full");
};

auto tSampling = test("RippleRender/shadersReadTheFieldBilinearly") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = squarePool();
    auto cell = rippleCellSize(settings);
    auto ripples = RippleSimulation {settings};
    ripples.addDrop({0.3f, 0.2f}, 0.8f, 0.1f);
    advanceFrames(ripples, 25, 1.f / 60.f);
    // Part of a step, so the field is drawn between two of them.
    advanceFrames(ripples, 1, 1.f / 480.f);

    auto cells = readField(ripples);
    auto field = ripples.getField();
    check(field.grid.z > 0.f);

    auto heightAt = [&](int x, int z)
    {
        const auto& state = cells[z * settings.columns + x];
        return state.x - state.y * field.grid.z;
    };

    // A cell's centre, a point between four, and one outside the water.
    constexpr auto x = 72;
    constexpr auto z = 60;
    auto centre = Vec2 {settings.origin.x + (x + 0.5f) * cell.x,
                        settings.origin.y + (z + 0.5f) * cell.y};
    auto points = Vector<Vec2> {
        centre,
        {centre.x + 0.25f * cell.x, centre.y + 0.5f * cell.y},
        {settings.origin.x - 1.f, 0.f},
    };

    auto pointBuffer = Device::shared().makeBuffer(points, BufferUsage::Storage);
    auto results = Vector<Vec4>(points.size() * 2);
    auto bytes = static_cast<std::int64_t>(sizeof(Vec4)) * results.size();
    auto resultBuffer = Device::shared().makeBuffer(bytes, BufferUsage::Storage);

    auto probe = RippleProbeKernel {};
    probe.prepare();
    check(probe.isValid());
    probe.points = pointBuffer;
    probe.results = resultBuffer;
    probe.receiver.set(field);
    recordAndWait([&](auto& pass) { pass.dispatch(probe, points.size()); });
    resultBuffer.read(results.data(), bytes);

    constexpr auto allowed = 1e-5f;
    auto riseX = (heightAt(x + 1, z) - heightAt(x - 1, z)) / (2.f * cell.x);
    auto riseZ = (heightAt(x, z + 1) - heightAt(x, z - 1)) / (2.f * cell.y);
    check(std::abs(riseX) + std::abs(riseZ) > 1e-3f, "a sloping point");
    check(std::abs(results[0].x - heightAt(x, z)) < allowed);
    check(std::abs(results[0].z - riseX) < 1e-3f);
    check(std::abs(results[0].w - riseZ) < 1e-3f);

    auto up = 1.f / std::sqrt(1.f + riseX * riseX + riseZ * riseZ);
    check(std::abs(results[1].x + riseX * up) < 1e-3f);
    check(std::abs(results[1].y - up) < 1e-3f);

    auto near = heightAt(x, z) * 0.75f + heightAt(x + 1, z) * 0.25f;
    auto far = heightAt(x, z + 1) * 0.75f + heightAt(x + 1, z + 1) * 0.25f;
    check(std::abs(results[2].x - (near + far) * 0.5f) < allowed);
    check(std::abs(results[3].z - results[2].x) < allowed);

    check(results[1].w == 1.f && results[5].w == 0.f, "inside and outside");
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tWaterPrecompiled = test("RippleRender/theRippleKernelsArePrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto potential = RipplePotentialKernel {};
    potential.prepare();
    check(potential.isPrecompiled() && potential.isValid(), "the potential");

    auto disturb = RippleDisturbKernel {};
    disturb.prepare();
    check(disturb.isPrecompiled() && disturb.isValid(), "the disturbance");

    auto step = RippleStepKernel {};
    step.prepare();
    check(step.isPrecompiled() && step.isValid(), "the step");
};
#endif

auto tPicture = test("RippleRender/aPoolOfRipplesDraws") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings =
        makeRippleSettings({-4.f, -6.f}, {8.f, 12.f}, RippleQuality::High);
    auto ripples = RippleSimulation {settings};
    ripples.addDrop({-1.5f, -3.f}, 0.3f, 0.08f);
    advanceFrames(ripples, 70, 1.f / 60.f);

    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute("Ripples");
        auto from = Vec2 {-3.f, 4.f};

        for (int i = 1; i <= 60; ++i)
        {
            auto t = static_cast<float>(i) / 60.f;
            auto to = Vec2 {-3.f + 6.f * t, 4.f - 3.f * std::sin(t * 3.f)};
            ripples.addStroke(from, to, 0.2f, 0.06f);
            ripples.advance(pass, 1.f / 60.f);
            from = to;
        }
    }

    commands.commit();
    eacp::LOG(eacp::Strings::format(
        "WaterRender: 60 frames of 2 steps and a stroke, {} x {} cells: {:.3f} ms",
        settings.columns,
        settings.rows,
        commands.timings().milliseconds));

    auto cells = readField(ripples);
    check(allFinite(cells) && highest(cells) > 1e-3f);

    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    auto image = shadeField(settings, cells);
    image.save(directory / "Ripples.png");
    check(brightnessRange(image) > 0.3f, "crests and troughs show");
};
