#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace
{
// A grey ambient of 0.3 from every direction, the old SH-only default these
// checks were tuned against.
EnvironmentLighting greyEnvironment()
{
    auto settings = EnvironmentSettings {};
    settings.cubeSize = 16;
    settings.specularSize = 8;
    settings.specularLevels = 4;
    settings.specularSampleCount = 32;
    settings.brdfLutSize = 32;
    settings.brdfLutSampleCount = 128;
    return EnvironmentLighting::fromHdr(HdrImage::filled(16, 8, {0.3f, 0.3f, 0.3f}),
                                        settings);
}

struct PbrRenderView final : GPUView
{
    PbrRenderView(const Model& model, const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , options(optionsToUse)
    {
        setSampleCount(1);
        camera.frame(gpuModel.bounds);
        camera.yaw = 0.f;
        camera.pitch = 0.f;
        renderer.setEnvironment(greyEnvironment());
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

constexpr auto imageSize = 128;

RenderOptions clampedOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    return options;
}

Image renderQuad(const Model& model, const RenderOptions& options = clampedOptions())
{
    auto view = PbrRenderView {model, options};
    auto size = static_cast<float>(imageSize);
    view.setBounds({0.f, 0.f, size, size});
    return view.renderToImage(1.f);
}

Color centreOf(const Image& image)
{
    return image.at(image.width() / 2, image.height() / 2);
}

RenderOptions withoutAmbient()
{
    auto options = clampedOptions();
    options.environmentIntensity = 0.f;
    return options;
}

Material greyMaterial()
{
    auto material = Material {};
    material.baseColourFactor = {0.8f, 0.8f, 0.8f, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.8f;
    return material;
}

// A 1.6 x 1.6 quad in the z = 0 plane facing +Z, u along +X, v along +Y, the
// tangent +X; every vertex carries the same uv1.
Model quadModel(const Material& material, const Vec2& uv1 = {})
{
    constexpr auto h = 0.8f;
    auto corners = Array<Vec3, 4> {
        Vec3 {-h, -h, 0.f}, Vec3 {h, -h, 0.f}, Vec3 {h, h, 0.f}, Vec3 {-h, h, 0.f}};
    auto uvs = Array<Vec2, 4> {
        Vec2 {0.f, 0.f}, Vec2 {1.f, 0.f}, Vec2 {1.f, 1.f}, Vec2 {0.f, 1.f}};

    auto primitive = Primitive {};
    primitive.materialIndex = 0;

    for (int i = 0; i < 4; ++i)
    {
        auto vertex = Vertex {};
        vertex.position = corners[i];
        vertex.normal = {0.f, 0.f, 1.f};
        vertex.tangent = {1.f, 0.f, 0.f, 1.f};
        vertex.uv0 = uvs[i];
        vertex.uv1 = uv1;
        primitive.vertices.add(vertex);
        primitive.bounds.include(corners[i]);
    }

    for (auto index: {0u, 1u, 2u, 0u, 2u, 3u})
        primitive.indices.add(index);

    auto mesh = Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);

    auto model = Model {};
    model.bounds = mesh.bounds;
    model.meshes.add(mesh);
    model.materials.add(material);

    auto node = Node {};
    node.meshIndex = 0;
    model.nodes.add(node);

    auto scene = Scene {};
    scene.roots.add(0);
    model.scenes.add(scene);
    model.defaultScene = 0;
    return model;
}

void addLight(Model& model, const Light& light, const Vec3& position)
{
    model.lights.add(light);

    auto node = Node {};
    node.local.translation = position;
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

Light pointLight(float candela)
{
    auto light = Light {};
    light.type = LightType::Point;
    light.intensity = candela;
    return light;
}

int addTexture(Model& model, int width, Vector<std::uint8_t> rgba)
{
    auto image = ImageData {};
    image.width = width;
    image.height = 1;
    image.rgba = std::move(rgba);
    model.images.add(std::move(image));

    auto sampler = Sampler {};
    sampler.minFilter = Filter::Nearest;
    sampler.magFilter = Filter::Nearest;
    sampler.mipFilter = MipFilter::Disabled;
    sampler.wrapS = Wrap::ClampToEdge;
    sampler.wrapT = Wrap::ClampToEdge;
    model.samplers.add(sampler);

    model.textures.add(
        TextureRef {model.images.size() - 1, model.samplers.size() - 1});
    return model.textures.size() - 1;
}

Vector<std::uint8_t> redThenBlue()
{
    auto pixels = Vector<std::uint8_t> {};
    for (auto value: {230, 20, 20, 255, 20, 20, 230, 255})
        pixels.add(static_cast<std::uint8_t>(value));
    return pixels;
}

Model redBlueQuad(const TextureTransform& transform, int texCoord, const Vec2& uv1)
{
    auto material = greyMaterial();
    material.unlit = true;
    material.baseColourFactor = {1.f, 1.f, 1.f, 1.f};

    auto model = quadModel(material, uv1);
    auto texture = addTexture(model, 2, redThenBlue());

    auto& slot = model.materials[0].baseColourTexture;
    slot.textureIndex = texture;
    slot.texCoord = texCoord;
    slot.transform = transform;
    slot.srgb = true;
    return model;
}

bool isRed(const Color& colour)
{
    return colour.r > colour.b + 0.4f && colour.r > colour.g + 0.4f;
}

bool isBlue(const Color& colour)
{
    return colour.b > colour.r + 0.4f && colour.b > colour.g + 0.4f;
}

Model normalMappedQuad(Array<std::uint8_t, 4> encodedNormal)
{
    auto model = quadModel(greyMaterial());
    auto pixels = Vector<std::uint8_t> {};
    for (auto value: encodedNormal)
        pixels.add(value);

    auto texture = addTexture(model, 1, std::move(pixels));
    model.materials[0].normalTexture.textureIndex = texture;

    auto sideLight = Light {};
    sideLight.type = LightType::Directional;
    sideLight.intensity = 3.f;
    model.lights.add(sideLight);

    auto node = Node {};
    node.local.rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 1.5707963f);
    node.lightIndex = 0;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
    return model;
}
} // namespace

auto tPbrDefaultRig = test("PbrRender/defaultRigWhenTheModelHasNoLights") = []
{
    if (!Device::shared().isValid())
        return;

    auto plain = GpuModel::upload(quadModel(greyMaterial()));
    check(plain.isValid());
    check(plain.usesDefaultLightRig);
    check(plain.lights.size() == 3);

    auto withLight = quadModel(greyMaterial());
    addLight(withLight, pointLight(10.f), {0.f, 0.f, 2.f});
    auto lit = GpuModel::upload(withLight);
    check(lit.isValid());
    check(!lit.usesDefaultLightRig);
    check(lit.lights.size() == 1);
};

auto tPbrPointLight = test("PbrRender/pointLightInFrontLightsTheQuad") = []
{
    if (!Device::shared().isValid())
        return;

    auto front = quadModel(greyMaterial());
    addLight(front, pointLight(20.f), {0.f, 0.f, 2.f});

    auto behind = quadModel(greyMaterial());
    addLight(behind, pointLight(20.f), {0.f, 0.f, -2.f});

    auto lit = renderQuad(front);
    auto unlit = renderQuad(behind);
    check(lit.isValid() && unlit.isValid());
    if (!lit.isValid() || !unlit.isValid())
        return;

    auto litCentre = centreOf(lit);
    auto unlitCentre = centreOf(unlit);
    check(brightness(litCentre) > 0.8f);
    check(brightness(litCentre) > brightness(unlitCentre) + 0.25f);
    check(!eacp::Testing::isNearColor(
        unlitCentre, displayedBackground(clampedOptions()), 0.03f));
};

auto tPbrSpotCone = test("PbrRender/spotLightLightsOnlyInsideItsCone") = []
{
    if (!Device::shared().isValid())
        return;

    auto spot = pointLight(20.f);
    spot.type = LightType::Spot;
    spot.innerConeAngle = 0.15f;
    spot.outerConeAngle = 0.2f;

    auto model = quadModel(greyMaterial());
    addLight(model, spot, {0.f, 0.f, 2.f});

    auto image = renderQuad(model, withoutAmbient());
    check(image.isValid());
    if (!image.isValid())
        return;

    auto inside = centreOf(image);
    auto outside = image.at(image.width() * 3 / 4, image.height() / 2);
    check(brightness(inside) > 0.6f);
    check(brightness(outside) < 0.15f);
};

auto tPbrEmissive = test("PbrRender/emissiveShowsWithoutLight") = []
{
    if (!Device::shared().isValid())
        return;

    auto material = greyMaterial();
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.emissiveFactor = {1.f, 0.f, 0.f};

    auto model = quadModel(material);
    addLight(model, pointLight(20.f), {0.f, 0.f, -2.f});

    auto image = renderQuad(model, withoutAmbient());
    check(image.isValid());
    if (!image.isValid())
        return;

    auto centre = centreOf(image);
    check(centre.r > 0.8f);
    check(centre.g < 0.15f && centre.b < 0.15f);
};

auto tPbrUvTransform = test("PbrRender/textureTransformPicksTheTexel") = []
{
    if (!Device::shared().isValid())
        return;

    auto leftHalf = TextureTransform {};
    leftHalf.scale = {0.5f, 1.f};
    auto rightHalf = leftHalf;
    rightHalf.offset = {0.5f, 0.f};

    auto red = renderQuad(redBlueQuad(leftHalf, 0, {}));
    auto blue = renderQuad(redBlueQuad(rightHalf, 0, {}));
    check(red.isValid() && blue.isValid());
    if (!red.isValid() || !blue.isValid())
        return;

    check(isRed(centreOf(red)));
    check(isBlue(centreOf(blue)));
};

auto tPbrUv1 = test("PbrRender/texCoordOneReadsTheSecondSet") = []
{
    if (!Device::shared().isValid())
        return;

    auto identity = TextureTransform {};
    auto fromUv0 = renderQuad(redBlueQuad(identity, 0, {0.75f, 0.5f}));
    auto fromUv1 = renderQuad(redBlueQuad(identity, 1, {0.75f, 0.5f}));
    check(fromUv0.isValid() && fromUv1.isValid());
    if (!fromUv0.isValid() || !fromUv1.isValid())
        return;

    check(isRed(fromUv0.at(imageSize / 4, imageSize / 2)));
    check(isBlue(fromUv1.at(imageSize / 4, imageSize / 2)));
};

auto tPbrNormalMap = test("PbrRender/normalMapTiltsTheShading") = []
{
    if (!Device::shared().isValid())
        return;

    auto tilted =
        renderQuad(normalMappedQuad({218, 128, 218, 255}), withoutAmbient());
    auto flat = renderQuad(normalMappedQuad({128, 128, 255, 255}), withoutAmbient());
    check(tilted.isValid() && flat.isValid());
    if (!tilted.isValid() || !flat.isValid())
        return;

    check(brightness(centreOf(tilted)) > brightness(centreOf(flat)) + 0.3f);
};

auto tPbrTwoChannelNormals = test("PbrRender/twoChannelNormalMapRebuildsZ") = []
{
    if (!Device::shared().isValid())
        return;

    auto tilted = renderQuad(normalMappedQuad({218, 128, 0, 255}), withoutAmbient());
    auto flat = renderQuad(normalMappedQuad({128, 128, 0, 255}), withoutAmbient());
    auto stored =
        renderQuad(normalMappedQuad({128, 128, 255, 255}), withoutAmbient());
    check(tilted.isValid() && flat.isValid() && stored.isValid());
    if (!tilted.isValid() || !flat.isValid() || !stored.isValid())
        return;

    check(brightness(centreOf(tilted)) > brightness(centreOf(flat)) + 0.3f);
    check(std::abs(brightness(centreOf(flat)) - brightness(centreOf(stored)))
              < 0.02f,
          "a blue of 0 rebuilds the flat normal");
};

auto tPbrCompressedBaseColour = test("PbrRender/blockCompressedBaseColourDraws") = []
{
    if (!Device::shared().isValid())
        return;

    auto material = greyMaterial();
    material.unlit = true;
    material.baseColourFactor = {1.f, 1.f, 1.f, 1.f};
    auto model = quadModel(material);

    auto image = ImageData {};
    image.width = 4;
    image.height = 4;
    image.compressed =
        CompressedImage {BlockFormat::BC1, 1, {0x1F, 0x00, 0x1F, 0x00, 0, 0, 0, 0}};
    model.images.add(std::move(image));
    model.textures.add(TextureRef {model.images.size() - 1, -1});

    auto& slot = model.materials[0].baseColourTexture;
    slot.textureIndex = model.textures.size() - 1;
    slot.srgb = true;

    auto rendered = renderQuad(model);
    check(rendered.isValid());
    if (rendered.isValid())
        check(isBlue(centreOf(rendered)));
};

namespace
{
// The first column right of the centre that is no longer the lit quad.
int quadRightEdge(const Image& image)
{
    auto y = image.height() / 2;

    for (int x = image.width() / 2; x < image.width(); ++x)
        if (brightness(image.at(x, y)) < 0.5f)
            return x;

    return image.width();
}

// The most any channel of any pixel lost from without to with.
float largestDarkening(const Image& without, const Image& with)
{
    auto largest = 0.f;

    for (int y = 0; y < without.height(); ++y)
        for (int x = 0; x < without.width(); ++x)
        {
            auto before = without.at(x, y);
            auto after = with.at(x, y);
            largest = std::max({largest,
                                before.r - after.r,
                                before.g - after.g,
                                before.b - after.b});
        }

    return largest;
}

void saveBloomRender(const Image& image, std::string_view name)
{
    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Bloom";
    eacp::Files::createDirectories(directory);
    image.save(directory / (std::string(name) + ".png"));
}
} // namespace

auto tPbrBloom = test("PbrRender/bloomGlowsAroundABrightEmitter") = []
{
    if (!Device::shared().isValid())
        return;

    auto material = greyMaterial();
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.emissiveFactor = {1.f, 0.9f, 0.7f};
    material.emissiveStrength = 30.f;

    auto model = quadModel(material);
    auto options = withoutAmbient();
    options.tonemapper = Tonemapper::KhronosPbrNeutral;
    auto off = renderQuad(model, options);

    options.bloom.enabled = true;
    auto on = renderQuad(model, options);

    check(off.isValid() && on.isValid());
    if (!off.isValid() || !on.isValid())
        return;

    saveBloomRender(off, "RendererBloomOff");
    saveBloomRender(on, "RendererBloomOn");

    auto edge = quadRightEdge(off);
    check(edge + 4 < off.width(), "the quad leaves a margin");
    if (edge + 4 >= off.width())
        return;

    auto y = off.height() / 2;
    auto glow = brightness(on.at(edge + 3, y));
    auto dark = brightness(off.at(edge + 3, y));
    check(glow > dark + 0.05f,
          eacp::Strings::format(
              "a glow past the edge: {:.3f} over {:.3f}", glow, dark));
    check(brightness(centreOf(on)) > 0.8f, "the emitter stays bright");

    auto darkened = largestDarkening(off, on);
    check(darkened <= 1.5f / 255.f,
          eacp::Strings::format("bloom only adds: a pixel lost {:.4f}", darkened));
};

auto tPbrBloomOff = test("PbrRender/bloomIsOffByDefault") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = PbrRenderView {quadModel(greyMaterial()), clampedOptions()};
    view.setBounds({0.f, 0.f, 32.f, 32.f});
    view.renderToImage(1.f);
    check(!view.options.bloom.enabled);
    check(!view.renderer.bloom().hasResult(), "no bloom drawn");
    check(view.renderer.bloom().getNumLevels() == 0, "no targets kept");

    view.options.bloom.enabled = true;
    view.renderToImage(1.f);
    check(view.renderer.bloom().hasResult());
    check(view.renderer.bloom().getLevelSizes()[0]
          == Blocks::BloomLevelSize {16, 16});
};

auto tPbrEnvironmentFallback = test("PbrRender/neutralEnvironmentIsConstantSh") = []
{
    auto neutral = PbrEnvironment::neutral();
    check(!neutral.hasSpecular());

    for (auto normal: {Vec3 {0.f, 1.f, 0.f}, Vec3 {0.6f, -0.8f, 0.f}})
    {
        auto value = neutral.irradiance.evaluate(normal);
        check(std::abs(value.x - 0.3f) < 1e-6f && std::abs(value.z - 0.3f) < 1e-6f);
    }
};
