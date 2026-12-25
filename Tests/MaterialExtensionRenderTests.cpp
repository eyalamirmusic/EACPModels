#include "GoldenImages.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace RenderTestHelpers;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace
{
int addImage(Model& model, int width, int height, const Array<std::uint8_t, 4>& rgba)
{
    auto image = ImageData {};
    image.width = width;
    image.height = height;

    for (int i = 0; i < width * height; ++i)
        for (auto channel: rgba)
            image.rgba.add(channel);

    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = model.images.size() - 1});
    return model.textures.size() - 1;
}

TextureSlot slotOf(int texture)
{
    auto slot = TextureSlot {};
    slot.textureIndex = texture;
    return slot;
}
} // namespace

auto tLayoutShares = test("MaterialMaps/oneLayerPerDistinctTexture") = []
{
    auto model = Model {};
    auto small = addImage(model, 2, 4, {255, 0, 0, 255});
    auto large = addImage(model, 8, 2, {0, 255, 0, 255});
    model.images.add(ImageData {});
    model.textures.add(TextureRef {.imageIndex = model.images.size() - 1});
    auto broken = model.textures.size() - 1;

    auto material = Material {};
    material.specular = SpecularLayer {};
    material.specular->texture = slotOf(small);
    material.specular->colourTexture = slotOf(small);
    material.clearcoat = ClearcoatLayer {};
    material.clearcoat->roughnessTexture = slotOf(large);
    material.transmission = TransmissionLayer {};
    material.transmission->texture = slotOf(broken);

    auto layout = materialMapLayout(model, material);
    check(layout.textures == Vector<int> {small, large});
    check(layout.layers[indexOf(MaterialMap::specular)] == 0);
    check(layout.layers[indexOf(MaterialMap::specularColour)] == 0);
    check(layout.layers[indexOf(MaterialMap::clearcoat)] == -1);
    check(layout.layers[indexOf(MaterialMap::clearcoatRoughness)] == 1);
    check(layout.layers[indexOf(MaterialMap::transmission)] == -1,
          "an undecodable image is left out");
    check(layout.width == 8 && layout.height == 4, "the largest of each side");

    auto pixels = materialMapPixels(model, layout);
    check(pixels.size() == 8 * 4 * 4 * 2);
    if (pixels.size() == 8 * 4 * 4 * 2)
    {
        check(pixels[0] == 255 && pixels[1] == 0, "layer 0 is the red map");
        check(pixels[8 * 4 * 4] == 0 && pixels[8 * 4 * 4 + 1] == 255,
              "layer 1 is the green map");
    }
};

auto tLayoutEmpty = test("MaterialMaps/emptyWithoutExtensionTextures") = []
{
    auto model = Model {};
    addImage(model, 1, 1, {255, 255, 255, 255});

    auto material = Material {};
    material.baseColourTexture = slotOf(0);
    material.clearcoat = ClearcoatLayer {.factor = 1.f};

    auto layout = materialMapLayout(model, material);
    check(layout.empty());
    check(std::all_of(layout.layers.begin(),
                      layout.layers.end(),
                      [](int layer) { return layer == -1; }));
};

auto tFeatures = test("MaterialMaps/variantsFollowTheExtensions") = []
{
    auto model = GpuModel {};
    auto environment = PbrEnvironment::neutral();
    auto format = GPU::PixelFormat::RGBA16Float;
    auto featuresOf = [&](const GpuMaterial& material)
    { return pbrFeaturesFor(model, material, environment, format); };

    auto material = GpuMaterial {};
    check(featuresOf(material) == PbrFeatures {}, "no extension, no variant");

    material.extensions.ior = 1.33f;
    material.extensions.clearcoatFactor = 0.f;
    check(featuresOf(material) == PbrFeatures {}, "ior and a zero coat are free");

    material.extensions.specular = true;
    material.extensions.clearcoatFactor = 0.5f;
    material.extensions.transmissionFactor = 1.f;
    material.extensions.volume = true;
    auto features = featuresOf(material);
    check(features.specularExtension && features.clearcoat);
    check(features.transmission && features.volume);

    material.extensions.transmissionFactor = 0.f;
    check(!featuresOf(material).volume, "a volume needs transmission");

    material.unlit = true;
    features = featuresOf(material);
    check(!features.specularExtension && !features.clearcoat);
};

auto tLayeredMaps = test("MaterialMaps/layeredTexturesTakeLayers") = []
{
    auto model = Model {};
    auto colour = addImage(model, 2, 2, {200, 100, 50, 255});
    auto data = addImage(model, 2, 2, {128, 255, 0, 255});

    auto material = Material {};
    material.sheen = SheenLayer {};
    material.sheen->colourTexture = slotOf(colour);
    material.anisotropy = AnisotropyLayer {.strength = 1.f};
    material.anisotropy->texture = slotOf(data);
    material.iridescence = IridescenceLayer {};
    material.iridescence->thicknessTexture = slotOf(data);
    material.diffuseTransmission = DiffuseTransmissionLayer {};
    material.diffuseTransmission->colourTexture = slotOf(colour);
    material.height = HeightLayer {.texture = slotOf(data), .scale = 0.004f};

    auto layout = materialMapLayout(model, material);
    check(layout.textures == Vector<int> {colour, data});
    check(layout.layers[indexOf(MaterialMap::sheenColour)] == 0);
    check(layout.layers[indexOf(MaterialMap::anisotropy)] == 1);
    check(layout.layers[indexOf(MaterialMap::iridescenceThickness)] == 1);
    check(layout.layers[indexOf(MaterialMap::diffuseTransmissionColour)] == 0);
    check(layout.layers[indexOf(MaterialMap::height)] == 1);
    check(layout.layers[indexOf(MaterialMap::sheenRoughness)] == -1);
};

auto tHeightMap = test("MaterialMaps/heightMapTakesTheLastLayerSlot") = []
{
    check(indexOf(MaterialMap::height) == materialMapCount - 1);
    check(materialMapUvMatrices == 8, "map 14 needs an eighth matrix");

    auto model = Model {};
    auto height = addImage(model, 4, 4, {90, 90, 90, 255});

    auto material = Material {};
    material.height = HeightLayer {.texture = slotOf(height), .scale = 0.002f};

    auto layout = materialMapLayout(model, material);
    check(layout.textures == Vector<int> {height});
    check(layout.layers[indexOf(MaterialMap::height)] == 0);
};

auto tParallaxFeature = test("MaterialMaps/parallaxNeedsAHeightMapAndScale") = []
{
    auto model = Model {};
    auto height = addImage(model, 2, 2, {128, 128, 128, 255});

    auto material = Material {};
    model.materials.add(material);

    material.height = HeightLayer {.texture = slotOf(height), .scale = 0.003f};
    model.materials.add(material);

    material.height->scale = 0.f;
    model.materials.add(material);

    material.height = HeightLayer {.scale = 0.003f};
    model.materials.add(material);

    auto gpuModel = GpuModel::upload(model);
    if (!gpuModel.isValid())
        return;

    auto environment = PbrEnvironment::neutral();
    auto format = GPU::PixelFormat::RGBA16Float;
    auto featuresOf = [&](int index)
    {
        return pbrFeaturesFor(
            gpuModel, gpuModel.materials[index], environment, format);
    };

    check(!featuresOf(0).parallax, "no height layer");
    check(featuresOf(1).parallax, "a height map with a scale");
    check(gpuModel.materials[1].extensions.heightScale == 0.003f);
    check(!featuresOf(2).parallax, "a zero scale is flat");
    check(!featuresOf(3).parallax, "a scale without a map");

    auto unlit = gpuModel.materials[1];
    unlit.unlit = true;
    check(!pbrFeaturesFor(gpuModel, unlit, environment, format).parallax);
};

auto tLayeredFeatures = test("MaterialMaps/layeredVariantsFollowTheLayers") = []
{
    auto model = Model {};
    auto material = Material {};
    material.sheen = SheenLayer {};
    material.anisotropy = AnisotropyLayer {};
    material.iridescence = IridescenceLayer {};
    material.diffuseTransmission = DiffuseTransmissionLayer {};
    material.dispersion = 0.5f;
    model.materials.add(material);

    material.sheen->colourFactor = {0.5f, 0.2f, 0.1f};
    material.anisotropy->strength = 0.6f;
    material.iridescence->factor = 1.f;
    material.diffuseTransmission->factor = 0.4f;
    material.flakes = FlakeLayer {.coverage = 0.3f};
    model.materials.add(material);

    material.transmission = TransmissionLayer {.factor = 1.f};
    material.volume = VolumeLayer {.thicknessFactor = 1.f};
    model.materials.add(material);

    auto gpuModel = GpuModel::upload(model);
    if (!gpuModel.isValid())
        return;

    auto environment = PbrEnvironment::neutral();
    auto format = GPU::PixelFormat::RGBA16Float;
    auto featuresOf = [&](int index)
    {
        return pbrFeaturesFor(
            gpuModel, gpuModel.materials[index], environment, format);
    };

    check(featuresOf(0) == PbrFeatures {}, "layers at their defaults are free");

    auto features = featuresOf(1);
    check(features.sheen && features.anisotropy && features.iridescence);
    check(features.diffuseTransmission && features.flakes);
    check(!features.dispersion, "dispersion needs a volume");
    check(featuresOf(2).dispersion);
};

namespace
{
struct ExtensionView final : GPUView
{
    ExtensionView(const Model& model, float zoom, float environmentIntensity)
        : gpuModel(GpuModel::upload(model))
    {
        setSampleCount(1);
        options.sampleCount = 1;
        options.environmentIntensity = environmentIntensity;
        camera.frame(gpuModel.bounds);
        camera.yaw = 0.f;
        camera.pitch = 0.f;
        camera.distance *= zoom;
        renderer.setEnvironment(EnvironmentLighting::neutral());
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

Image renderModel(const Model& model,
                  float width,
                  float height,
                  float zoom = 1.f,
                  float environmentIntensity = 1.f)
{
    auto view = ExtensionView {model, zoom, environmentIntensity};
    view.setBounds({0.f, 0.f, width, height});
    return view.renderToImage(1.f);
}

Model sphereModel(const Material& material)
{
    auto primitive = makeUvSphere({.radius = 1.f, .materialIndex = 0});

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

// A directional light turned by yaw about +Y from shining along -Z, which is
// from the camera's side.
void addSun(Model& model, float yaw)
{
    auto light = Light {};
    light.type = LightType::Directional;
    light.intensity = 3.f;
    model.lights.add(light);

    auto node = Node {};
    node.local.rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, yaw);
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

constexpr auto sphereImageSize = 96.f;

// Each render is also written to GoldenOutput/<backend>/ to look at.
Image renderSphere(const Model& model,
                   std::string_view name,
                   float environmentIntensity = 1.f)
{
    auto image = renderModel(
        model, sphereImageSize, sphereImageSize, 1.f, environmentIntensity);
    if (image.isValid())
        GoldenImages::saveRender(image, name);
    return image;
}

Image renderSphere(const Material& material,
                   std::string_view name,
                   float environmentIntensity = 1.f)
{
    return renderSphere(sphereModel(material), name, environmentIntensity);
}

// The pixels within a fraction of the image's size from its centre, all on
// the framed sphere for a fraction up to about a third.
Vector<Color> centrePixels(const Image& image, float fraction)
{
    auto pixels = Vector<Color> {};
    auto radius = fraction * static_cast<float>(image.width());
    auto centreX = static_cast<float>(image.width()) * 0.5f;
    auto centreY = static_cast<float>(image.height()) * 0.5f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto dx = static_cast<float>(x) + 0.5f - centreX;
            auto dy = static_cast<float>(y) + 0.5f - centreY;
            if (dx * dx + dy * dy <= radius * radius)
                pixels.add(image.at(x, y));
        }

    return pixels;
}

Vector<Color> spherePixels(const Image& image)
{
    return centrePixels(image, 0.2f);
}

Color meanOf(const Vector<Color>& pixels)
{
    auto sum = Color {0.f, 0.f, 0.f, 1.f};

    for (const auto& pixel: pixels)
        sum = {sum.r + pixel.r, sum.g + pixel.g, sum.b + pixel.b, 1.f};

    auto scale = 1.f / static_cast<float>(std::max(pixels.size(), 1));
    return {sum.r * scale, sum.g * scale, sum.b * scale, 1.f};
}

Color centreDiscMean(const Image& image)
{
    return meanOf(centrePixels(image, 0.1f));
}

Color brightestOf(const Vector<Color>& pixels)
{
    auto brightest = Color {0.f, 0.f, 0.f, 1.f};

    for (const auto& pixel: pixels)
        if (luminance(pixel) > luminance(brightest))
            brightest = pixel;

    return brightest;
}

float brightestLuminance(const Image& image)
{
    return luminance(brightestOf(spherePixels(image)));
}

Material dielectric(const Vec4& colour, float roughness)
{
    auto material = Material {};
    material.baseColourFactor = colour;
    material.metallicFactor = 0.f;
    material.roughnessFactor = roughness;
    return material;
}

Material blackMirror()
{
    return dielectric({0.f, 0.f, 0.f, 1.f}, 0.f);
}
} // namespace

auto tDefaultsUnchanged = test("MaterialExtensionRender/defaultsShadeAsWithout") = []
{
    if (!drawsLargeShaders())
        return;

    auto plain = dielectric({0.8f, 0.3f, 0.2f, 1.f}, 0.4f);
    auto extended = plain;
    extended.specular = SpecularLayer {};
    extended.clearcoat = ClearcoatLayer {};
    extended.transmission = TransmissionLayer {};

    auto before = renderSphere(plain, "ExtensionsAbsent");
    auto after = renderSphere(extended, "ExtensionsAtDefaults");
    check(before.isValid() && after.isValid());

    auto comparison = GoldenImages::compareImages(after, before, 2);
    check(comparison.sizesMatch);
    check(comparison.maxError <= 2, comparison.describe());
};

auto tSpecularZero =
    test("MaterialExtensionRender/specularZeroRemovesReflections") = []
{
    if (!drawsLargeShaders())
        return;

    auto unlitReflection = blackMirror();
    unlitReflection.specular = SpecularLayer {.factor = 0.f};

    auto reflecting =
        brightestLuminance(renderSphere(blackMirror(), "BlackDielectric"));
    auto dark = brightestLuminance(renderSphere(unlitReflection, "SpecularZero"));
    check(reflecting > 0.2f, "a black dielectric still reflects");
    check(dark < 0.05f, "with no specular it is black");
};

auto tSpecularMap = test("MaterialExtensionRender/specularMapAlphaScales") = []
{
    if (!drawsLargeShaders())
        return;

    auto material = blackMirror();
    material.specular = SpecularLayer {};
    auto model = sphereModel(material);
    auto transparent = addImage(model, 4, 4, {255, 255, 255, 0});
    model.materials[0].specular->texture = slotOf(transparent);

    check(brightestLuminance(renderSphere(model, "SpecularMapZero")) < 0.05f,
          "a zero alpha in the specular map removes reflections");
};

auto tSpecularColour = test("MaterialExtensionRender/specularColourTints") = []
{
    if (!drawsLargeShaders())
        return;

    auto material = blackMirror();
    material.specular = SpecularLayer {.colourFactor = {1.f, 1.f, 0.f}};
    auto image = renderSphere(material, "SpecularYellow");

    auto headOn = centreDiscMean(image);
    check(headOn.r > 0.03f && headOn.b < headOn.r * 0.5f,
          "a yellow tint keeps blue out of the head-on reflection");
};

auto tIor = test("MaterialExtensionRender/higherIorReflectsMore") = []
{
    if (!drawsLargeShaders())
        return;

    auto withIor = [](float ior, std::string_view name)
    {
        auto material = blackMirror();
        material.ior = ior;
        return luminance(centreDiscMean(renderSphere(material, name)));
    };

    auto air = withIor(1.f, "Ior1");
    auto glass = withIor(1.5f, "Ior1.5");
    auto diamond = withIor(2.42f, "Ior2.42");
    check(air < 0.02f, "an ior of 1 reflects nothing head on");
    check(glass > air + 0.01f);
    check(diamond > glass + 0.02f);
};

auto tClearcoat = test("MaterialExtensionRender/clearcoatAddsASharpReflection") = []
{
    if (!drawsLargeShaders())
        return;

    auto base = dielectric({0.5f, 0.02f, 0.01f, 1.f}, 0.8f);
    auto coated = base;
    coated.clearcoat = ClearcoatLayer {.factor = 1.f, .roughnessFactor = 0.03f};

    auto plain = brightestLuminance(renderSphere(base, "ClearcoatAbsent"));
    auto shiny = brightestLuminance(renderSphere(coated, "Clearcoat"));
    check(shiny > plain + 0.1f, "the coat mirrors the studio lights");
};

auto tVolume = test("MaterialExtensionRender/volumeAttenuationTints") = []
{
    if (!drawsLargeShaders())
        return;

    auto glass = dielectric({1.f, 1.f, 1.f, 1.f}, 0.f);
    glass.transmission = TransmissionLayer {.factor = 1.f};

    auto tinted = glass;
    tinted.volume = VolumeLayer {.thicknessFactor = 1.f,
                                 .attenuationDistance = 0.25f,
                                 .attenuationColour = {1.f, 0.2f, 0.2f}};

    auto clear = centreDiscMean(renderSphere(glass, "ThinGlass"));
    auto red = centreDiscMean(renderSphere(tinted, "RedVolume"));
    check(std::abs(clear.r - clear.g) < 0.1f, "thin glass passes the grey studio");
    check(red.r > red.g + 0.15f, "a red volume turns what it passes red");
};

auto tTransmissionReplacesDiffuse =
    test("MaterialExtensionRender/transmissionHidesTheBase") = []
{
    if (!drawsLargeShaders())
        return;

    auto opaque = dielectric({1.f, 0.f, 0.f, 1.f}, 0.5f);
    auto glass = opaque;
    glass.transmission = TransmissionLayer {.factor = 1.f};

    auto masked = sphereModel(glass);
    auto none = addImage(masked, 2, 2, {0, 0, 0, 255});
    masked.materials[0].transmission->texture = slotOf(none);

    auto opaqueImage = renderSphere(opaque, "OpaqueRed");
    auto comparison = GoldenImages::compareImages(
        renderSphere(masked, "TransmissionMapZero"), opaqueImage, 2);
    check(comparison.maxError <= 2,
          "a zero transmission map leaves the opaque base: "
              + comparison.describe());

    // Lit only by a sun behind the camera: the opaque sphere shows its red
    // base. The transmissive one has none, but as in glTF-Sample-Viewer the
    // sun still passes through it, a dimmer red glow from its rough lobe.
    auto litFrom = [](const Material& material, float lightYaw)
    {
        auto model = sphereModel(material);
        addSun(model, lightYaw);
        return model;
    };

    auto front =
        centreDiscMean(renderSphere(litFrom(opaque, 0.f), "OpaqueSunFront", 0.f));
    auto through = centreDiscMean(
        renderSphere(litFrom(glass, 0.f), "TransmissiveSunFront", 0.f));
    check(front.r > 0.3f, "the sun lights the opaque base");
    check(through.r < front.r * 0.5f,
          "full transmission replaces the diffuse base the sun lights");
    check(through.r > through.g + 0.1f, "a sun in front passes through the glass");

    auto behind = centreDiscMean(renderSphere(
        litFrom(glass, std::numbers::pi_v<float>), "TransmissiveSunBehind", 0.f));
    check(behind.r > through.r + 0.1f, "a sun behind shines through");
};

namespace
{
int addStripes(Model& model, int stripes)
{
    auto image = ImageData {};
    image.width = stripes * 4;
    image.height = 4;

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto shade = std::uint8_t((x / 4) % 2 == 0 ? 230 : 20);
            for (auto channel: Array<std::uint8_t, 4> {shade, shade, shade, 255})
                image.rgba.add(channel);
        }

    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = model.images.size() - 1});
    return model.textures.size() - 1;
}

Image renderStripedSphere(std::optional<std::uint8_t> height, std::string_view name)
{
    auto material = dielectric({1.f, 1.f, 1.f, 1.f}, 0.8f);
    auto model = sphereModel(material);
    model.materials[0].baseColourTexture = slotOf(addStripes(model, 16));

    if (height)
        model.materials[0].height = HeightLayer {
            .texture =
                slotOf(addImage(model, 4, 4, {*height, *height, *height, 255})),
            .scale = 0.15f};

    return renderSphere(model, name);
}
} // namespace

auto tParallaxShifts = test("MaterialExtensionRender/parallaxShiftsTheTexture") = []
{
    if (!drawsLargeShaders())
        return;

    auto flat = renderStripedSphere(std::nullopt, "ParallaxNone");
    auto atSurface = renderStripedSphere(255, "ParallaxWhiteHeight");
    auto sunken = renderStripedSphere(0, "ParallaxBlackHeight");
    check(flat.isValid() && atSurface.isValid() && sunken.isValid());

    auto unchanged = compareImages(atSurface, flat, 2);
    check(unchanged.maxError <= 2, "a white height map is the surface itself");

    auto shifted = compareImages(sunken, flat, 16);
    check(shifted.overThresholdFraction > 0.05f, shifted.describe());

    auto facing =
        luminance(centreDiscMean(sunken)) - luminance(centreDiscMean(flat));
    check(std::abs(facing) < 0.05f, "facing the eye, the ray goes straight down");
};
