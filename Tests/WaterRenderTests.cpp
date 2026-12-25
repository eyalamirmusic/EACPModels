#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <cmath>
#include <numbers>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Image;

namespace WaterRenderTests
{
namespace
{
constexpr auto waterViewSize = 256;
constexpr auto poolHalf = 1.6f;
constexpr auto poolDepth = 0.5f;
constexpr auto floorMaterial = 0;
constexpr auto waterMaterial = 1;
constexpr auto darkMaterial = 2;

struct PoolView final : GPUView
{
    PoolView(const Model& model, const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , options(optionsToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, waterViewSize, waterViewSize});
        camera.yaw = 0.f;
        camera.pitch = 1.1f;
        camera.distance = 3.f;

        auto sun = PunctualLight {};
        sun.direction = normalize(Vec3 {0.2f, -1.f, 0.1f});
        sun.intensity = 0.7f;
        replaceLights(gpuModel, {sun});
        gpuModel.usesDefaultLightRig = false;
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    Image at(float seconds)
    {
        options.timeSeconds = seconds;
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

void addPrimitive(Model& model, Primitive primitive)
{
    auto& mesh = model.meshes.emplace_back();
    mesh.primitives.add(std::move(primitive));

    auto& node = model.nodes.emplace_back();
    node.meshIndex = static_cast<int>(model.meshes.size()) - 1;
    model.scenes[0].roots.add(static_cast<int>(model.nodes.size()) - 1);
}

void addLevelSquare(Model& model, float y, int material)
{
    auto primitive = Primitive {};
    primitive.materialIndex = material;
    appendParallelogram(primitive,
                        {-poolHalf, y, poolHalf},
                        {2.f * poolHalf, 0.f, 0.f},
                        {0.f, 0.f, -2.f * poolHalf});
    addPrimitive(model, std::move(primitive));
}

void addDarkTiles(Model& model)
{
    constexpr auto across = 16;
    constexpr auto side = 2.f * poolHalf / across;

    auto primitive = Primitive {};
    primitive.materialIndex = darkMaterial;

    for (int row = 0; row < across; ++row)
        for (int column = row % 2; column < across; column += 2)
            appendParallelogram(primitive,
                                {-poolHalf + side * static_cast<float>(column),
                                 -poolDepth + 0.002f,
                                 poolHalf - side * static_cast<float>(row)},
                                {side, 0.f, 0.f},
                                {0.f, 0.f, -side});

    addPrimitive(model, std::move(primitive));
}

Model pool(bool withSurface)
{
    auto model = Model {};
    model.scenes.emplace_back();
    model.defaultScene = 0;

    auto tiles = Material {};
    tiles.metallicFactor = 0.f;
    tiles.baseColourFactor = {0.6f, 0.6f, 0.6f, 1.f};
    model.materials.add(tiles);

    auto water = Material {};
    water.metallicFactor = 0.f;
    water.roughnessFactor = 0.f;
    water.ior = 1.33f;
    water.transmission = TransmissionLayer {.factor = 1.f};
    water.volume = VolumeLayer {.thicknessFactor = poolDepth};
    model.materials.add(water);

    addLevelSquare(model, -poolDepth, floorMaterial);

    if (withSurface)
    {
        auto dark = tiles;
        dark.baseColourFactor = {0.05f, 0.15f, 0.3f, 1.f};
        model.materials.add(dark);
        addDarkTiles(model);
        addLevelSquare(model, 0.f, waterMaterial);
    }

    model.bounds.include(Vec3 {-poolHalf, -poolDepth, -poolHalf});
    model.bounds.include(Vec3 {poolHalf, 0.f, poolHalf});
    return model;
}

RenderOptions stillPool()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.environmentIntensity = 0.f;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

RenderOptions ripplingPool()
{
    auto options = stillPool();
    options.waterMaterials = {waterMaterial};
    options.water.enabled = true;
    options.water.areaMinimum = {-poolHalf, -poolHalf};
    options.water.areaMaximum = {poolHalf, poolHalf};
    options.water.causticFocus = 4.f;
    options.water.rings.add({.centre = {0.4f, 0.2f}});
    return options;
}

struct FloorLight
{
    float mean = 0.f;
    float spread = 0.f;
};

float linearGreen(const Image& image, int x, int y)
{
    return std::pow(image.at(x, y).g, 2.2f);
}

FloorLight lightOnFloor(const Image& image)
{
    auto total = 0.f;
    auto squares = 0.f;
    auto count = 0.f;

    for (int y = waterViewSize / 6; y < waterViewSize * 5 / 6; ++y)
        for (int x = waterViewSize / 6; x < waterViewSize * 5 / 6; ++x)
        {
            auto value = linearGreen(image, x, y);
            total += value;
            squares += value * value;
            count += 1.f;
        }

    auto mean = total / count;
    auto variance = std::max(squares / count - mean * mean, 0.f);
    return {mean, std::sqrt(variance) / std::max(mean, 1e-6f)};
}

std::string describe(const FloorLight& light)
{
    return eacp::Strings::format(
        "mean {:.4f}, spread {:.3f}", light.mean, light.spread);
}

void checkWaterGolden(const Image& image, std::string_view name)
{
    GoldenImages::saveRender(image, name);

    if (!GoldenImages::loadGolden(GoldenImages::backendFamily(), name).isValid()
        && !GoldenImages::updatingGoldens())
    {
        eacp::Console::print(
            eacp::Strings::format("{}: no golden yet, compared nothing", name));
        return;
    }

    check(GoldenImages::matchesGolden(image, name));
}
} // namespace
} // namespace WaterRenderTests

using namespace WaterRenderTests;

auto tCausticsOnFloor = test("Water/causticsMoveAndKeepTheLight") = []
{
    if (!Device::shared().isValid() || !drawsLargeShaders())
        return;

    auto still = PoolView {pool(false), stillPool()};
    auto rippling = PoolView {pool(false), ripplingPool()};
    auto flat = still.at(2.f);
    auto first = rippling.at(2.f);
    auto later = rippling.at(3.f);

    if (!flat.isValid() || !first.isValid())
        return;

    GoldenImages::saveRender(first, "WaterCaustics");
    auto flatLight = lightOnFloor(flat);
    auto causticLight = lightOnFloor(first);

    check(flatLight.spread < 0.04f, "an even floor: " + describe(flatLight));
    check(causticLight.spread > 0.15f, "caustics on it: " + describe(causticLight));

    constexpr auto moments = 6;
    auto mean = 0.f;

    for (int i = 0; i < moments; ++i)
        mean += lightOnFloor(rippling.at(5.3f * static_cast<float>(i))).mean
                / static_cast<float>(moments);

    check(std::abs(mean / flatLight.mean - 1.f) < 0.05f,
          eacp::Strings::format(
              "no light gained or lost: {:.4f} -> {:.4f}", flatLight.mean, mean));
    check(changedFraction(first, later, 0.02f) > 0.2f, "they move");
};

auto tCausticsStayInPool = test("Water/leavesWhatIsNotUnderItAlone") = []
{
    if (!Device::shared().isValid() || !drawsLargeShaders())
        return;

    auto still = PoolView {pool(false), stillPool()};
    auto flat = still.at(2.f);

    auto below = ripplingPool();
    below.water.level = -poolDepth - 0.1f;
    auto lowWater = PoolView {pool(false), below};
    check(changedFraction(flat, lowWater.at(2.f), 0.f) == 0.f,
          "a floor above the water is lit as before");

    auto beside = ripplingPool();
    beside.water.areaMinimum = {20.f, 20.f};
    beside.water.areaMaximum = {21.f, 21.f};
    auto farWater = PoolView {pool(false), beside};
    check(changedFraction(flat, farWater.at(2.f), 0.f) == 0.f,
          "and so is one outside its rectangle");
};

auto tRippledSurface = test("Water/ripplesOnlyTheMarkedMaterials") = []
{
    if (!Device::shared().isValid() || !drawsLargeShaders())
        return;

    auto lit = stillPool();
    lit.environmentIntensity = 1.f;
    auto rippled = ripplingPool();
    rippled.environmentIntensity = 1.f;

    auto render = [](const RenderOptions& options)
    {
        auto view = PoolView {pool(true), options};
        view.renderer.setEnvironment(EnvironmentLighting::neutral());
        return view.at(2.f);
    };

    auto flat = render(lit);
    auto water = render(rippled);

    auto off = rippled;
    off.water.enabled = false;
    check(changedFraction(flat, render(off), 0.f) == 0.f,
          "disabled water changes nothing");

    auto calm = rippled;
    calm.water.waveHeight = 0.f;
    calm.water.rings.clear();
    check(changedFraction(flat, render(calm), 0.01f) == 0.f,
          "nor does water with no waves");

    auto unmarked = rippled;
    unmarked.waterMaterials.clear();
    unmarked.water.causticStrength = 0.f;
    check(changedFraction(flat, render(unmarked), 0.f) == 0.f,
          "nor waves on no material");

    auto surfaceOnly = rippled;
    surfaceOnly.water.causticStrength = 0.f;
    auto moved = changedFraction(flat, render(surfaceOnly), 0.02f);
    check(moved > 0.03f,
          eacp::Strings::format("the surface ripples: {:.3f} changed", moved));
    checkWaterGolden(water, "RipplingWater");
};
