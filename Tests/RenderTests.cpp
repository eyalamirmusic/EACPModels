#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsRender/Shaders/GBufferShader.h>
#include <EACPModelsRender/Shaders/PbrShader.h>
#include <EACPModelsRender/Shaders/ShadowCasterShader.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Platform/Platform.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace eacp::GPU;
using namespace RenderTestHelpers;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::isNearColor;

namespace
{
struct ModelRenderView final : GPUView
{
    ModelRenderView(const Model& model,
                    const OrbitCamera& cameraToUse,
                    const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , camera(cameraToUse)
        , options(optionsToUse)
    {
        setSampleCount(1);
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    void useTargetSamples(int samples)
    {
        setSampleCount(samples);
        options.targetSampleCount = sampleCount();
    }

    Image renderAt(int size)
    {
        setBounds({0.f, 0.f, static_cast<float>(size), static_cast<float>(size)});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

RenderOptions singleSampleOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    return options;
}

Image renderModel(const Model& model,
                  const OrbitCamera& camera,
                  const RenderOptions& options = singleSampleOptions(),
                  int size = 128)
{
    auto view = ModelRenderView {model, camera, options};
    return view.renderAt(size);
}

bool isBackground(const eacp::Graphics::Color& pixel, const RenderOptions& options)
{
    return isNearColor(pixel, displayedBackground(options), 0.03f);
}

struct QuadSpec
{
    float z = 0.f;
    Vec4 colour {1.f, 1.f, 1.f, 1.f};
    AlphaMode alphaMode = AlphaMode::Opaque;
};

EACPModels::Primitive makeQuad(float z, int materialIndex)
{
    constexpr auto half = 0.5f;
    auto primitive = EACPModels::Primitive {};
    primitive.materialIndex = materialIndex;

    const auto corners = EACPModels::Array<Vec3, 4> {
        {{-half, -half, z}, {half, -half, z}, {half, half, z}, {-half, half, z}}};

    for (const auto& corner: corners)
    {
        auto vertex = EACPModels::Vertex {};
        vertex.position = corner;
        vertex.normal = {0.f, 0.f, 1.f};
        primitive.vertices.add(vertex);
        primitive.bounds.include(corner);
    }

    primitive.indices.add({0u, 1u, 2u, 0u, 2u, 3u});
    return primitive;
}

Model makeQuadsModel(const Vector<QuadSpec>& quads)
{
    auto model = Model {};
    auto mesh = EACPModels::Mesh {};

    for (const auto& quad: quads)
    {
        auto material = EACPModels::Material {};
        material.baseColourFactor = quad.colour;
        material.alphaMode = quad.alphaMode;
        material.metallicFactor = 0.f;

        auto primitive = makeQuad(quad.z, static_cast<int>(model.materials.size()));
        mesh.bounds.include(primitive.bounds);
        mesh.primitives.add(std::move(primitive));
        model.materials.add(material);
    }

    model.bounds = mesh.bounds;
    model.meshes.add(std::move(mesh));

    auto node = EACPModels::Node {};
    node.meshIndex = 0;
    model.nodes.add(std::move(node));

    auto scene = EACPModels::Scene {};
    scene.roots.add(0);
    model.scenes.add(std::move(scene));
    model.defaultScene = 0;

    return model;
}

// A light of zero intensity, so the model has a light of its own and gets no
// default rig: only the environment lights it.
void addDarkLight(Model& model)
{
    auto light = EACPModels::Light {};
    light.type = LightType::Directional;
    light.intensity = 0.f;
    model.lights.add(light);

    auto node = EACPModels::Node {};
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(std::move(node));
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

RenderOptions linearReadbackOptions()
{
    auto options = singleSampleOptions();
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

eacp::Graphics::Color centrePixel(const Image& image)
{
    return image.at(image.width() / 2, image.height() / 2);
}

int opaquePixelCount(const Image& image)
{
    auto count = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (std::lround(image.at(x, y).a * 255.f) == 255)
                ++count;

    return count;
}

Vec3 linearOf(const eacp::Graphics::Color& pixel)
{
    return {srgbToLinear(pixel.r), srgbToLinear(pixel.g), srgbToLinear(pixel.b)};
}

bool nearLinear(const Vec3& actual, const Vec3& expected, float tolerance)
{
    return std::abs(actual.x - expected.x) <= tolerance
           && std::abs(actual.y - expected.y) <= tolerance
           && std::abs(actual.z - expected.z) <= tolerance;
}

EnvironmentSettings smallEnvironment()
{
    auto settings = EnvironmentSettings {};
    settings.cubeSize = 32;
    settings.specularSize = 16;
    settings.specularLevels = 4;
    settings.specularSampleCount = 64;
    settings.brdfLutSize = 32;
    settings.brdfLutSampleCount = 256;
    return settings;
}

HdrImage equirectOf(Vec3 (*radiance)(const Vec3&))
{
    auto image = HdrImage::filled(128, 64, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto uv = Vec2 {(x + 0.5f) / image.width, (y + 0.5f) / image.height};
            image.set(x, y, radiance(equirectDirection(uv)));
        }

    return image;
}

// The centre of a quad facing the camera, lit only by the given environment,
// read back as linear radiance.
Vec3 environmentLitCentre(const HdrImage& environment,
                          float metallic,
                          float roughness)
{
    auto model = makeQuadsModel({{0.f, {1.f, 1.f, 1.f, 1.f}, AlphaMode::Opaque}});
    model.materials[0].metallicFactor = metallic;
    model.materials[0].roughnessFactor = roughness;
    addDarkLight(model);

    auto view = ModelRenderView {model, frontCamera(), linearReadbackOptions()};
    view.renderer.setEnvironment(
        EnvironmentLighting::fromHdr(environment, smallEnvironment()));

    auto image = view.renderAt(64);
    check(image.isValid());
    if (!image.isValid())
        return {-1.f, -1.f, -1.f};

    return linearOf(centrePixel(image));
}

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
std::optional<Model> loadOwnAsset(std::string_view fileName)
{
    auto path = FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / fileName;
    auto result = importGltf(path);
    check(result.model.has_value(), result.error);
    return result.model;
}
#endif
} // namespace

auto tOrbitCameraFrameAndProjection =
    test("Render/OrbitCameraFrameAndProjection") = []
{
    auto bounds = Bounds {{-1.f, -2.f, -3.f}, {3.f, 2.f, 1.f}};
    auto camera = OrbitCamera {};
    camera.frame(bounds);

    check(length(camera.target - bounds.centre()) < 1e-4f);
    check(camera.distance > 0.f);
    check(camera.nearPlane > 0.f && camera.farPlane > camera.nearPlane);
    check(std::abs(length(camera.eyePosition() - camera.target) - camera.distance)
          < 1e-3f);

    auto yawBefore = camera.yaw;
    auto pitchBefore = camera.pitch;
    camera.orbit(24.f, -12.f);
    check(camera.yaw != yawBefore);
    check(camera.pitch != pitchBefore);
    check(std::abs(length(camera.eyePosition() - camera.target) - camera.distance)
          < 1e-3f);

    auto targetBefore = camera.target;
    camera.pan(30.f, 15.f, 400.f);
    check(length(camera.target - targetBefore) > 1e-4f);

    auto distanceBefore = camera.distance;
    camera.dolly(0.5f);
    check(camera.distance < distanceBefore);

    camera.frame(bounds);
    auto vp = camera.viewProjectionMatrix(1.f);
    auto clip = vp * Vec4 {camera.target.x, camera.target.y, camera.target.z, 1.f};
    check(clip.w > 0.f);

    auto ndc = Vec3 {clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
    check(std::abs(ndc.x) < 1e-3f);
    check(std::abs(ndc.y) < 1e-3f);
    check(ndc.z > 0.f && ndc.z < 1.f);
};

bool readsTextureThroughASampler(const Expr& expr)
{
    return expr.kind == ExprKind::TextureFunction && expr.sampler >= 0;
}

bool readsTextureOnItsOwn(const Expr& expr)
{
    return expr.kind == ExprKind::Sample || expr.kind == ExprKind::Fetch
           || expr.kind == ExprKind::TextureQuery
           || (expr.kind == ExprKind::TextureFunction && expr.sampler < 0);
}

// In Vulkan's GLSL a texture read both ways is two variables at one binding,
// which MoltenVK (the Android emulator on a Mac) turns into Metal that does not
// compile: "cannot reserve 'texture' resource location at index 5".
void checkEachTextureIsReadOneWay(const ShaderGraph& graph, const std::string& name)
{
    auto throughSampler = std::set<int> {};
    auto onItsOwn = std::set<int> {};

    for (auto node = 0; node < graph.nodeCount(); ++node)
    {
        const auto& expr = graph.expr(node);

        if (readsTextureThroughASampler(expr))
            throughSampler.insert(expr.index);

        if (readsTextureOnItsOwn(expr))
            onItsOwn.insert(expr.index);
    }

    check(!throughSampler.empty(), name + " samples through a SamplerBinding");

    for (auto slot: throughSampler)
        check(!onItsOwn.contains(slot),
              name + ": texture slot " + std::to_string(slot)
                  + " is sampled through a SamplerBinding and also fetched or "
                    "measured with dimensions(): pass its size in a uniform");
}

auto tTexturesReadOneWay =
    test("Render/noTextureIsBothSampledThroughASamplerAndMeasured") = []
{
    checkEachTextureIsReadOneWay(PbrShader {}.graph(), "PbrShader");
    checkEachTextureIsReadOneWay(PbrShader {PbrShadingRate::PerSample}.graph(),
                                 "PbrShader (per sample)");
    checkEachTextureIsReadOneWay(
        PbrShader {PbrShadingRate::PerPixel, PbrOutput::SkinLayers}.graph(),
        "PbrShader (skin layers)");
    checkEachTextureIsReadOneWay(GBufferShader {}.graph(), "GBufferShader");
    checkEachTextureIsReadOneWay(ShadowCasterShader {}.graph(),
                                 "ShadowCasterShader");
};

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
auto tCheckerCubeLitAndBackground = test("Render/CheckerCubeLitAndBackground") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto options = RenderOptions {};
    auto image = renderModel(*model, camera, options);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = image.at(image.width() / 2, image.height() / 2);
    auto corner = image.at(2, 2);

    check(!isBackground(center, options));
    check(isBackground(corner, options));
};

auto tMirroredNodeNotCulled = test("Render/MirroredNodeNotCulled") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("MirroredNode.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);
    camera.yaw = 0.f;
    camera.pitch = 0.f;

    auto options = RenderOptions {};
    auto image = renderModel(*model, camera, options);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = image.at(image.width() / 2, image.height() / 2);
    check(!isBackground(center, options));
    check(center.g > center.r + 0.15f && center.g > center.b + 0.15f);
};

auto tMultiMaterialDistinctColors = test("Render/MultiMaterialDistinctColors") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("MultiMaterial.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);
    camera.yaw = 0.f;
    camera.pitch = 0.f;

    auto image = renderModel(*model, camera);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto y = image.height() / 2;
    auto left = image.at(image.width() * 3 / 8, y);
    auto right = image.at(image.width() * 5 / 8, y);

    check(left.r > left.b + 0.25f);
    check(right.b > right.r + 0.25f);
};

auto tAlphaMaskCutout = test("Render/AlphaMaskCutout") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("AlphaMaskAndBlend.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);
    camera.yaw = 0.f;
    camera.pitch = 0.f;

    auto options = RenderOptions {};
    auto image = renderModel(*model, camera, options);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = image.at(image.width() / 2, image.height() / 2);
    check(isBackground(center, options));

    auto foundYellowBorder = false;
    auto y = image.height() / 2;

    for (int x = image.width() / 2 + 1; x < image.width() - 4; ++x)
    {
        auto pixel = image.at(x, y);

        if (pixel.r > 0.3f && pixel.g > 0.3f && pixel.r > pixel.b + 0.2f
            && pixel.g > pixel.b + 0.2f)
        {
            foundYellowBorder = true;
            break;
        }
    }

    check(foundYellowBorder);
};

auto tDoubleSidedBackfaceVisible = test("Render/DoubleSidedBackfaceVisible") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("DoubleSided.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);
    camera.yaw = eacp::Maths::pi;
    camera.pitch = 0.f;

    auto options = RenderOptions {};
    auto image = renderModel(*model, camera, options);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = image.at(image.width() / 2, image.height() / 2);
    check(!isBackground(center, options));
    check(center.g > center.r + 0.15f && center.b > center.r + 0.15f);
};

auto tBackgroundMatchesCpuTonemap = test("Render/BackgroundMatchesCpuTonemap") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    for (auto tonemapper:
         {Tonemapper::KhronosPbrNeutral, Tonemapper::AcesHill, Tonemapper::Clamp})
    {
        auto options = singleSampleOptions();
        options.clearColor = {0.35f, 0.12f, 0.04f, 1.f};
        options.exposure = 2.f;
        options.tonemapper = tonemapper;

        auto image = renderModel(*model, camera, options);
        check(image.isValid());
        if (!image.isValid())
            return;

        auto corner = image.at(2, 2);
        auto expected = displayedBackground(options);
        check(isNearColor(corner, expected, 0.02f), tonemapperName(tonemapper));
    }
};

auto tHighExposureSaturates = test("Render/HighExposureSaturatesInRange") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    for (auto tonemapper:
         {Tonemapper::KhronosPbrNeutral, Tonemapper::AcesHill, Tonemapper::Clamp})
    {
        auto options = singleSampleOptions();
        options.exposure = 1000.f;
        options.tonemapper = tonemapper;

        auto image = renderModel(*model, camera, options);
        check(image.isValid());
        if (!image.isValid())
            return;

        auto center = centrePixel(image);
        check(center.r > 0.9f && center.g > 0.9f && center.b > 0.9f,
              tonemapperName(tonemapper));
    }
};

auto tMultisampledHdrTarget = test("Render/MultisampledHdrTargetResolves") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto options = RenderOptions {};
    options.sampleCount = 4;

    auto view = ModelRenderView {*model, camera, options};
    auto image = view.renderAt(96);
    check(image.isValid());
    if (!image.isValid())
        return;

    if (Device::shared().supportsSampleCount(4))
        check(view.renderer.hdrSampleCount() == 4);

    check(!isBackground(centrePixel(image), options));
    check(isBackground(image.at(2, 2), options));
};

namespace
{
RenderOptions multisampledOptions(bool sampleShading, bool lumaWeightedResolve)
{
    auto options = RenderOptions {};
    options.sampleCount = 4;
    options.sampleShading = sampleShading;
    options.lumaWeightedResolve = lumaWeightedResolve;
    return options;
}
} // namespace

// The weighted resolve stores and expands the scene around the resolve: where
// a pixel's samples agree, which is nearly everywhere, it must come back as
// it went in, the background included.
auto tWeightedResolve =
    test("Render/LumaWeightedResolveKeepsWhatSamplesAgreeOn") = []
{
    if (!drawsLargeShaders() || !Device::shared().supportsSampleCount(4))
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto plain = renderModel(*model, camera, multisampledOptions(false, false), 96);
    auto weighted =
        renderModel(*model, camera, multisampledOptions(false, true), 96);
    check(plain.isValid() && weighted.isValid());
    if (!plain.isValid() || !weighted.isValid())
        return;

    auto comparison = compareImages(weighted, plain, 24);
    check(comparison.sizesMatch);
    check(comparison.meanError < 0.5f, comparison.describe());
    check(comparison.overThresholdFraction < 0.01f, comparison.describe());
    check(isBackground(weighted.at(2, 2), multisampledOptions(false, true)));
};

// Bloom needs the light an edge pixel holds, which a weighted resolve does
// not keep, so with bloom on the resolve is the plain one.
auto tWeightedWithBloom = test("Render/LumaWeightedResolveStandsAsideForBloom") = []
{
    if (!drawsLargeShaders() || !Device::shared().supportsSampleCount(4))
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto plain = multisampledOptions(false, false);
    plain.bloom.enabled = true;
    auto weighted = multisampledOptions(false, true);
    weighted.bloom.enabled = true;

    auto withPlain = renderModel(*model, camera, plain, 64);
    auto withWeighted = renderModel(*model, camera, weighted, 64);
    check(compareImages(withWeighted, withPlain, 0).maxError == 0);
};

// Shading each sample changes only pixels whose shading varies within them -
// the highlights and rims of the untextured spheres here - and leaves the
// flat-lit rest as it was.
auto tSampleShading = test("Render/SampleShadingChangesOnlyWhatVariesInAPixel") = []
{
    if (!drawsLargeShaders() || !Device::shared().supportsSampleCount(4))
        return;

    auto model = makeMaterialGrid();
    auto camera = OrbitCamera {};
    camera.frame(model.bounds);

    auto perPixel = renderModel(model, camera, multisampledOptions(false, true), 96);
    auto perSample = renderModel(model, camera, multisampledOptions(true, true), 96);
    check(perPixel.isValid() && perSample.isValid());
    if (!perPixel.isValid() || !perSample.isValid())
        return;

    auto comparison = compareImages(perSample, perPixel, 24);
    check(comparison.meanError < 1.5f, comparison.describe());
    check(comparison.overThresholdFraction < 0.02f, comparison.describe());

    if (Device::shared().supportsSampleRateShading())
        check(comparison.maxError > 0, comparison.describe());
};

// Neither multisampling option changes a single-sampled frame, which every
// golden image is.
auto tSingleSampled = test("Render/AntialiasingOptionsLeaveSingleSampledFrames") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto withOptions = multisampledOptions(true, true);
    withOptions.sampleCount = 1;
    auto withoutOptions = multisampledOptions(false, false);
    withoutOptions.sampleCount = 1;

    auto with = renderModel(*model, camera, withOptions, 64);
    auto without = renderModel(*model, camera, withoutOptions, 64);
    check(compareImages(with, without, 0).maxError == 0);
};

// Specular antialiasing changes glossy curved surfaces and nothing while off,
// which it is by default.
auto tSpecularAntialiasing = test("Render/SpecularAntialiasingWidensOnlyWhenOn") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeMaterialGrid();
    auto camera = OrbitCamera {};
    camera.frame(model.bounds);

    auto off = singleSampleOptions();
    off.specularAntialiasing = SpecularAntialiasing::off();
    auto on = singleSampleOptions();
    on.specularAntialiasing = SpecularAntialiasing {};

    auto byDefault = renderModel(model, camera, singleSampleOptions(), 96);
    auto unwidened = renderModel(model, camera, off, 96);
    auto widened = renderModel(model, camera, on, 96);

    check(compareImages(byDefault, unwidened, 0).maxError == 0);

    auto change = compareImages(widened, unwidened, 8);
    check(change.maxError > 0, change.describe());
    check(change.meanError < 4.f, change.describe());
};

auto tHdrTargetFollowsResize = test("Render/HdrTargetFollowsResize") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto view = ModelRenderView {*model, camera, singleSampleOptions()};

    auto small = view.renderAt(64);
    check(small.isValid());
    check(view.renderer.hdrTarget() != nullptr);
    if (view.renderer.hdrTarget() != nullptr)
        check(view.renderer.hdrTarget()->width() == 64);

    auto large = view.renderAt(160);
    check(large.isValid());
    if (!large.isValid())
        return;

    if (view.renderer.hdrTarget() != nullptr)
    {
        check(view.renderer.hdrTarget()->width() == 160);
        check(view.renderer.hdrTarget()->height() == 160);
    }

    check(!isBackground(centrePixel(large), view.options));
    check(isBackground(large.at(157, 157), view.options));
};

auto tReadbackIsOpaque =
    test("Render/ReadbackIsOpaqueForEveryTargetSampleCount") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    for (auto samples: {1, 4})
    {
        auto view = ModelRenderView {*model, camera, RenderOptions {}};
        view.useTargetSamples(samples);

        auto image = view.renderAt(64);
        check(image.isValid());
        if (!image.isValid())
            continue;

        check(opaquePixelCount(image) == image.width() * image.height(),
              "every pixel's alpha is 255");
        check(!isBackground(centrePixel(image), view.options));
    }
};

auto tSkyReplacesClearColour = test("Render/SkyReplacesClearColour") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = loadOwnAsset("CheckerCube.glb");
    if (!model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(model->bounds);

    auto skyColour = Vec3 {0.1f, 0.3f, 0.6f};
    auto options = linearReadbackOptions();
    options.showSky = true;

    auto view = ModelRenderView {*model, camera, options};
    view.renderer.setEnvironment(EnvironmentLighting::fromHdr(
        HdrImage::filled(64, 32, skyColour), smallEnvironment()));

    auto image = view.renderAt(96);
    check(image.isValid());
    if (!image.isValid())
        return;

    check(nearLinear(linearOf(image.at(2, 2)), skyColour, 0.03f));
    check(!nearLinear(linearOf(centrePixel(image)), skyColour, 0.03f));
};
#endif

auto tTonemapCurvesInRange = test("Render/TonemapCurvesInRange") = []
{
    for (auto tonemapper:
         {Tonemapper::KhronosPbrNeutral, Tonemapper::AcesHill, Tonemapper::Clamp})
    {
        auto previous = -1.f;

        for (auto value = 0.f; value < 20000.f; value = value * 1.5f + 0.001f)
        {
            auto mapped = tonemap({value, value, value}, tonemapper);
            check(mapped.x >= 0.f && mapped.x <= 1.f, tonemapperName(tonemapper));
            check(mapped.x >= previous - 1e-5f, tonemapperName(tonemapper));
            previous = mapped.x;
        }

        check(previous > 0.97f, tonemapperName(tonemapper));
        check(tonemap({}, tonemapper).x < 1e-3f, tonemapperName(tonemapper));
    }

    check(std::abs(khronosPbrNeutral({0.5f, 0.5f, 0.5f}).x - 0.5f) < 0.05f);
    check(std::abs(linearToSrgb(0.5f) - 0.7354f) < 1e-3f);
    check(std::abs(srgbToLinear(linearToSrgb(0.2f)) - 0.2f) < 1e-4f);
    check(linearToSrgb(-1.f) == 0.f);
    check(std::abs(linearToSrgb(4.f) - 1.f) < 1e-5f);
};

auto tBlendedQuadBlendsOverOpaque = test("Render/BlendedQuadBlendsOverOpaque") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeQuadsModel({
        {0.25f, {0.f, 0.f, 1.f, 0.5f}, AlphaMode::Blend},
        {-0.25f, {1.f, 0.f, 0.f, 1.f}, AlphaMode::Opaque},
    });

    auto image = renderModel(model, frontCamera(), flatUnlitOptions());
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = centrePixel(image);
    check(std::abs(center.r - linearToSrgb(0.5f)) < 0.05f);
    check(std::abs(center.b - linearToSrgb(0.5f)) < 0.05f);
    check(center.g < 0.05f);
};

auto tBlendedSortedBackToFront = test("Render/BlendedSortedBackToFront") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeQuadsModel({
        {0.25f, {0.f, 0.f, 1.f, 0.5f}, AlphaMode::Blend},
        {-0.25f, {1.f, 0.f, 0.f, 0.5f}, AlphaMode::Blend},
    });

    auto image = renderModel(model, frontCamera(), flatUnlitOptions());
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = centrePixel(image);
    check(std::abs(center.b - linearToSrgb(0.5f)) < 0.05f);
    check(std::abs(center.r - linearToSrgb(0.25f)) < 0.05f);
};

auto tOpaqueDepthWinsOverDrawOrder = test("Render/OpaqueNearestWins") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeQuadsModel({
        {-0.25f, {1.f, 0.f, 0.f, 1.f}, AlphaMode::Opaque},
        {0.25f, {0.f, 1.f, 0.f, 1.f}, AlphaMode::Opaque},
    });

    auto image = renderModel(model, frontCamera(), flatUnlitOptions());
    check(image.isValid());
    if (!image.isValid())
        return;

    auto center = centrePixel(image);
    check(center.g > 0.9f && center.r < 0.05f);
};

auto tConstantEnvironmentLambertian =
    test("Render/ConstantEnvironmentLightsLambertianToItsRadiance") = []
{
    if (!drawsLargeShaders())
        return;

    // A white dielectric adds a few percent of Fresnel-weighted specular on
    // top of the diffuse L; a constant environment never needs more.
    auto radiance = Vec3 {0.2f, 0.4f, 0.6f};
    auto centre = environmentLitCentre(HdrImage::filled(64, 32, radiance), 0.f, 1.f);
    check(nearLinear(centre, radiance, 0.04f));
    check(centre.x <= radiance.x * 1.08f + 0.01f);
};

auto tLinearEnvironmentIrradiance =
    test("Render/LinearEnvironmentIsCosineConvolvedOnTheGpu") = []
{
    if (!drawsLargeShaders())
        return;

    // Radiance 0.3 (1 + d.z): irradiance / pi at the camera-facing normal +Z
    // is 0.3 (1 + 2/3) = 0.5, and 0.3 (1 - 2/3) = 0.1 if the z band flipped.
    auto environment = equirectOf(
        [](const Vec3& direction)
        {
            auto value = 0.3f * (1.f + direction.z);
            return Vec3 {value, value, value};
        });

    auto centre = environmentLitCentre(environment, 0.f, 1.f);
    check(nearLinear(centre, {0.5f, 0.5f, 0.5f}, 0.05f));
};

auto tBrdfLutOrientation = test("Render/BrdfLutReadsRoughnessTopDown") = []
{
    if (!drawsLargeShaders())
        return;

    // A white metal facing the camera under a constant L reflects
    // L * (scale + bias) from the table: about L when smooth, much less when
    // rough. A table read upside down would swap the two.
    auto radiance = Vec3 {0.5f, 0.5f, 0.5f};
    auto environment = HdrImage::filled(64, 32, radiance);

    auto smooth = environmentLitCentre(environment, 1.f, 0.f);
    auto rough = environmentLitCentre(environment, 1.f, 1.f);

    check(nearLinear(smooth, radiance, 0.04f));
    check(smooth.x > rough.x + 0.1f);

    auto expectedRough = integrateSpecularBrdf(1.f, 1.f, 1024);
    auto roughTotal = (expectedRough.x + expectedRough.y) * radiance.x;
    check(std::abs(rough.x - roughTotal) < 0.06f);
};

auto tTracingAffordable =
    test("DeviceQuality/phonesTraceWithinABudgetSoftwareRasterisersDoNot") = []
{
    check(rayTracingIsAffordable(DeviceQuality::Full, false));
    check(rayTracingIsAffordable(DeviceQuality::Full, true));
    check(rayTracingIsAffordable(DeviceQuality::Reduced, false));
    check(!rayTracingIsAffordable(DeviceQuality::Reduced, true));

    auto expected = qualityForThisDevice() == DeviceQuality::Full
                    || !drawsOnSoftwareRasteriser();
    check(rayTracingIsAffordable() == expected);

    auto grid = reducedTraceGrid();
    check(grid.pixels() >= Blocks::minimumBudgetedTracePixels);
    check(reducedTraceBytes() <= Blocks::mobileTraceMemoryBudget);
    check(!tracedLightingFor(DeviceQuality::Reduced).occlusion);
    check(tracedLightingFor(DeviceQuality::Full).occlusion);

    auto options = RenderOptions {};
    enableRayTracedLighting(options, DeviceQuality::Reduced, 1.f);
    check(options.rtReflections && options.rtShadows && !options.rtAo);
    check(options.rayTracingTier.memoryBudgetBytes
          == Blocks::mobileTraceMemoryBudget);

    enableRayTracedLighting(options, DeviceQuality::Full, 1.f);
    check(options.rtAo && options.rayTracingTier.memoryBudgetBytes == 0);
};

auto tPersonOptions = test("DeviceQuality/aPersonIsDrawnWithoutMsaa") = []
{
    for (auto quality: {DeviceQuality::Full, DeviceQuality::Reduced})
    {
        auto options = personRenderOptions(quality);
        check(options.sampleCount == 1 && options.temporalAntialiasing.enabled);
        check(options.tonemapper == Tonemapper::AcesHill);
        check(options.multiscatterSpecular && options.shadows.enabled
              && options.screenOcclusion.enabled);
    }

    check(personRenderOptions(DeviceQuality::Reduced).shadows.spotMapSize
          < personRenderOptions(DeviceQuality::Full).shadows.spotMapSize);
};

auto tStartsRayTraced = test("DeviceQuality/heavyScenesStartTracedAtFullAlone") = []
{
    check(heavySceneStartsRayTraced(DeviceQuality::Full));
    check(!heavySceneStartsRayTraced(DeviceQuality::Reduced));

    for (auto appChoice: {false, true})
    {
        check(startsRayTraced(BenchSettings {}, appChoice) == appChoice);
        check(startsRayTraced(BenchSettings {.rayTracing = true}, appChoice));
        check(!startsRayTraced(BenchSettings {.noRayTracing = true}, appChoice));
    }
};

auto tGlobalIlluminationTier =
    test("DeviceQuality/globalIlluminationWhereAskedForAndTheTierTracesIt") = []
{
    auto options = RenderOptions {};
    check(!options.rtGlobalIllumination, "off by default");

    enableRayTracedLighting(options, DeviceQuality::Full, 1.f);
    check(!options.rtGlobalIllumination, "off unless asked for");

    enableRayTracedLighting(options, DeviceQuality::Full, 1.f, true);
    check(options.rtGlobalIllumination);

    setRayTracedLighting(options, false, true);
    check(!options.rtGlobalIllumination && !options.anyRayTracing());

    enableRayTracedLighting(options, DeviceQuality::Reduced, 1.f, true);
    check(!options.rtGlobalIllumination, "phones trace none");
};

auto tGlobalIlluminationSettings =
    test("RenderOptions/globalIlluminationReachesTheTracedLighting") = []
{
    auto options = RenderOptions {};
    check(!options.tracedLightingSettings().anyEnabled());

    options.rtGlobalIllumination = true;
    options.rtGlobalIlluminationReach = 7.f;
    options.rtGlobalIlluminationClamp = 3.f;
    options.rayTracingTier =
        Blocks::makeRayTracingTier(rayTracingProfileFor(DeviceQuality::Full));
    check(options.anyRayTracing());

    auto settings = options.tracedLightingSettings();
    check(settings.globalIllumination);
    check(!settings.reflections && !settings.shadows && !settings.occlusion);
    check(settings.globalIlluminationReach == 7.f);
    check(settings.globalIlluminationClamp == 3.f);
    check(Blocks::tracedSettingsWithinTier(settings).globalIllumination);

    options.rayTracingTier =
        Blocks::makeRayTracingTier(rayTracingProfileFor(DeviceQuality::Reduced));
    check(!Blocks::tracedSettingsWithinTier(options.tracedLightingSettings())
               .globalIllumination);
};

auto tQualityBudget = test("DeviceQuality/reducedQualityDrawsAboutAMegapixel") = []
{
    check(renderPixelBudgetFor(DeviceQuality::Full)
          == Blocks::defaultRenderPixelBudget);
    check(renderPixelBudgetFor(DeviceQuality::Reduced) == reducedRenderPixelBudget);
    check(reducedRenderPixelBudget >= 0.8e6 && reducedRenderPixelBudget <= 1.0e6);

    check(renderScaleFor(DeviceQuality::Reduced, 1280, 720) == 1.f, "fits");
    check(renderScaleFor(DeviceQuality::Full, 2560, 1440) == 1.f, "fits");

    auto phone = Blocks::UpscaleSize {3840, 2160};
    auto scale = renderScaleFor(DeviceQuality::Reduced, phone.width, phone.height);
    auto input = Blocks::getUpscaleInputSize(phone, scale);
    auto drawn = static_cast<double>(input.width) * input.height;
    check(scale < 0.5f);
    check(drawn <= reducedRenderPixelBudget * 1.01);
    check(drawn >= reducedRenderPixelBudget * 0.95);

    check(renderScaleFor(DeviceQuality::Full, phone.width, phone.height) > scale);
};
