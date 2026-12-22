#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/GPU/GPU.h>

#include <cmath>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Image;

namespace ParticleRenderTests
{
namespace
{
constexpr auto viewSize = 192;

struct ParticleSceneView final : GPUView
{
    ParticleSceneView(const Model& model, const RenderOptions& optionsToUse)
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
        setBounds({0.f, 0.f, viewSize, viewSize});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

void addPlane(Model& model, float y, float left, float right)
{
    auto primitive = Primitive {};
    primitive.materialIndex = 0;

    for (auto corner: {Vec3 {left, y, 2.f},
                       Vec3 {right, y, 2.f},
                       Vec3 {right, y, -2.f},
                       Vec3 {left, y, -2.f}})
    {
        auto vertex = Vertex {};
        vertex.position = corner;
        vertex.normal = {0.f, 1.f, 0.f};
        vertex.tangent = {1.f, 0.f, 0.f, 1.f};
        primitive.vertices.add(vertex);
        primitive.bounds.include(corner);
    }

    primitive.indices.add({0u, 1u, 2u, 0u, 2u, 3u});
    auto& mesh = model.meshes.emplace_back();
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));

    auto& node = model.nodes.emplace_back();
    node.meshIndex = static_cast<int>(model.meshes.size()) - 1;
    model.scenes[0].roots.add(static_cast<int>(model.nodes.size()) - 1);
}

// A floor, and a roof over its left half.
Model halfRoofedRoom()
{
    auto model = Model {};
    auto material = Material {};
    material.doubleSided = true;
    material.metallicFactor = 0.f;
    model.materials.add(material);
    model.scenes.emplace_back();
    model.defaultScene = 0;
    addPlane(model, -1.4f, -2.f, 2.f);
    addPlane(model, 1.4f, -2.f, 0.f);
    return model;
}

RenderOptions darkOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.environmentIntensity = 0.f;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    options.timeSeconds = 4.f;
    return options;
}

Blocks::ParticleField moteField(Blocks::ParticleStyle style)
{
    auto field = Blocks::ParticleField {};
    field.style = style;
    field.halfExtents = {1.4f, 1.f, 0.8f};
    field.count = 1500;
    field.minSize = 0.03f;
    field.maxSize = 0.08f;
    return field;
}

float meanBrightness(const Image& image, int firstX, int endX)
{
    auto total = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = firstX; x < endX; ++x)
        {
            auto pixel = image.at(x, y);
            total += (pixel.r + pixel.g + pixel.b) / 3.f;
        }

    return total / static_cast<float>(image.height() * (endX - firstX));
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

void saveImage(const Image& image, const std::string& name)
{
    auto directory =
        eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Particles";
    eacp::Files::createDirectories(directory);
    image.save(directory / (name + ".png"));
}

void checkParticlesAddTo(const RenderOptions& options, const std::string& name)
{
    auto view = ParticleSceneView {halfRoofedRoom(), options};
    auto without = view.renderFrame();

    auto fresh = ParticleSceneView {halfRoofedRoom(), options};
    fresh.options.particles.add(moteField(Blocks::ParticleStyle::Emissive));
    auto with = fresh.renderFrame();
    saveImage(with, name);

    check(meanBrightness(with, 0, viewSize)
              > meanBrightness(without, 0, viewSize) + 0.02f,
          name + ": a field adds light");

    auto empty = ParticleSceneView {halfRoofedRoom(), options};
    empty.options.particles.add(Blocks::ParticleField {.count = 0});
    check(largestDifference(empty.renderFrame(), without) == 0.f,
          name + ": an empty one changes nothing");
}
} // namespace
} // namespace ParticleRenderTests

using namespace ParticleRenderTests;

auto tParticlesEveryPath = test("Particles/addToTheSceneOnEveryPath") = []
{
    if (!Device::shared().isValid() || !drawsLargeShaders())
        return;

    checkParticlesAddTo(darkOptions(), "ScenePass");

    auto multisampled = darkOptions();
    multisampled.sampleCount = 4;
    checkParticlesAddTo(multisampled, "Multisampled");

    auto temporal = darkOptions();
    temporal.temporalAntialiasing.enabled = true;
    checkParticlesAddTo(temporal, "Temporal");

    auto upscaled = darkOptions();
    upscaled.renderScale = 0.6f;
    checkParticlesAddTo(upscaled, "Upscaled");
};

auto tDustInShafts = test("Particles/dustGlintsOnlyWhereTheSunReaches") = []
{
    if (!Device::shared().isValid() || !drawsLargeShaders())
        return;

    auto options = darkOptions();
    options.shadows.enabled = true;
    options.particles.add(moteField(Blocks::ParticleStyle::Lit));

    auto view = ParticleSceneView {halfRoofedRoom(), options};
    auto sun = PunctualLight {};
    sun.direction = {0.f, -1.f, 0.f};
    sun.intensity = 6.f;
    view.gpuModel.lights.clear();
    view.gpuModel.lights.add(sun);

    auto image = view.renderFrame();
    saveImage(image, "DustUnderAHalfRoof");

    view.options.particles.clear();
    auto bare = view.renderFrame();

    auto margin = viewSize / 12;
    auto addedIn = [&](int first, int end)
    { return meanBrightness(image, first, end) - meanBrightness(bare, first, end); };
    auto shaded = addedIn(0, viewSize / 2 - margin);
    auto sunlit = addedIn(viewSize / 2 + margin, viewSize);
    check(sunlit > 0.02f, "motes in the sun glint");
    check(shaded < sunlit * 0.1f, "motes under the roof do not");
};
