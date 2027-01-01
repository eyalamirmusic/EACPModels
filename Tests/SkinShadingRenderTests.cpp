#include "DeviceHelpers.h"
#include "GoldenImages.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/Shading/Eye.h>
#include <EACPModelsBlocks/Shading/Hair.h>
#include <EACPModelsBlocks/Shading/Skin.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsRender/Shaders/SkinShading.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <string_view>

using namespace nano;

namespace SkinShadingTests
{
namespace
{
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

constexpr auto pictureSide = 256.f;
constexpr auto ballRadius = 0.05f;
constexpr auto quarterTurn = std::numbers::pi_v<float> / 2.f;
constexpr auto sunLux = 3.f;

struct WrapProbeKernel final : GPU::ComputeProgram
{
    WrapProbeKernel() { compile(); }

    void define() override
    {
        auto index = threadId();
        auto points = inputs.read4(index);
        write(results,
              index,
              GPU::float4(SkinShading::wrappedLight(tables, points.x(), points.y()),
                          SkinShading::wrappedLight(tables, points.z(), points.w()),
                          0.f,
                          0.f));
    }

    GPU::Uniform<GPU::InputBuffer> tables;
    GPU::Uniform<GPU::InputBuffer> inputs;
    GPU::Uniform<GPU::OutputBuffer> results;

    EACP_SHADER(tables, inputs, results)
};

struct WrapView final : GPU::GPUView
{
    explicit WrapView(const Model& model)
        : gpuModel(GpuModel::upload(model))
    {
        setSampleCount(1);
        options.sampleCount = 1;
        options.skinDiffusion = false;
        options.environmentIntensity = 0.f;
        options.tonemapper = Tonemapper::Clamp;
        options.clearColor = {0.f, 0.f, 0.f, 1.f};
        camera.yaw = 0.f;
        camera.pitch = 0.f;
        camera.frame(gpuModel.bounds);
        renderer.setEnvironment(EnvironmentLighting::neutral());
        setBounds({0.f, 0.f, pictureSide, pictureSide});
    }

    void render(GPU::Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

Material paleSkin(float scatterScale = 1.f)
{
    auto material = Material {};
    material.baseColourFactor = {0.8f, 0.8f, 0.8f, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.6f;
    material.surface.model = SurfaceModel::Skin;
    material.surface.skinScatterRadius =
        material.surface.skinScatterRadius * scatterScale;
    return material;
}

Model lonePrimitive(const Primitive& primitive, const Material& material)
{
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

Model ball(const Material& material, float radius = ballRadius)
{
    auto sphere = makeUvSphere(
        {.radius = radius, .segments = 96, .rings = 48, .materialIndex = 0});
    return lonePrimitive(sphere, material);
}

void addLight(Model& model, const Light& light, const TRS& placement)
{
    model.lights.add(light);

    auto node = Node {};
    node.local = placement;
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

TRS turnedAboutUp(float yaw)
{
    auto placement = TRS {};
    placement.rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, yaw);
    return placement;
}

// At a quarter turn it shines along -X, so the terminator is the picture's
// middle column and the dark side its left half.
void addTurnedSun(Model& model, float yaw = quarterTurn)
{
    addLight(model,
             {.type = LightType::Directional, .intensity = sunLux},
             turnedAboutUp(yaw));
}

Image pictureOf(WrapView& view, std::string_view name)
{
    auto image = view.renderToImage(1.f);
    check(image.isValid(), name);
    if (image.isValid())
        GoldenImages::saveRender(image, name);
    return image;
}

Image pictureOf(const Model& model, std::string_view name)
{
    auto view = WrapView {model};
    return pictureOf(view, name);
}

Image shadowedPictureOf(const Model& model, std::string_view name)
{
    auto view = WrapView {model};
    view.options.shadows.enabled = true;
    return pictureOf(view, name);
}

float linearChannel(float encoded)
{
    return encoded <= 0.04045f ? encoded / 12.92f
                               : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
}

// The mean light of a few rows around the picture's middle, `across` from the
// centre in widths of the picture.
Vec3 lightAcross(const Image& image, float across)
{
    constexpr auto rows = 4;
    auto x = std::clamp(
        static_cast<int>((across + 0.5f) * static_cast<float>(image.width())),
        0,
        image.width() - 1);
    auto sum = Vec3 {};

    for (int row = -rows; row < rows; ++row)
    {
        auto pixel = image.at(x, image.height() / 2 + row);
        sum = sum
              + Vec3 {linearChannel(pixel.r),
                      linearChannel(pixel.g),
                      linearChannel(pixel.b)};
    }

    return sum / static_cast<float>(rows * 2);
}

// Of the dark side, from just past the terminator.
Vec3 lightPastTerminator(const Image& image)
{
    auto sum = Vec3 {};

    for (int column = 3; column < 24; ++column)
        sum = sum + lightAcross(image, -static_cast<float>(column) / pictureSide);

    return sum;
}

Light lampOf(LightType type)
{
    auto light = Light {.type = type, .intensity = sunLux};

    if (type == LightType::Rect)
    {
        light.width = 0.02f;
        light.height = 0.02f;
    }

    return light;
}

void checkReddensPastTerminator(LightType type, std::string_view name)
{
    auto lit = [&](const Material& material, std::string_view suffix)
    {
        auto model = ball(material);
        auto placement = turnedAboutUp(quarterTurn);
        if (type != LightType::Directional)
            placement.translation = {1.f, 0.f, 0.f};
        addLight(model, lampOf(type), placement);
        return pictureOf(model, std::string {name} + std::string {suffix});
    };

    auto skin = lightPastTerminator(lit(paleSkin(), "Skin"));
    check(skin.x > 0.01f, name);
    check(skin.x > skin.y * 1.5f && skin.y > skin.z, name);

    auto standard = paleSkin();
    standard.surface.model = SurfaceModel::Standard;
    auto plain = lightPastTerminator(lit(standard, "Standard"));
    check(plain.x < skin.x * 0.2f, name);
    check(std::abs(plain.x - plain.z) < 1e-4f, name);
}

Image litWall(const Material& material, float yaw, std::string_view name)
{
    auto wall = Primitive {};
    wall.materialIndex = 0;
    appendParallelogram(wall, {-1.f, -1.f, 0.f}, {2.f, 0.f, 0.f}, {0.f, 2.f, 0.f});
    wall.bounds = {{-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}};

    auto model = lonePrimitive(wall, material);
    addTurnedSun(model, yaw);
    return pictureOf(model, name);
}

TextureSlot addRipples(Model& model)
{
    constexpr auto side = 64;
    auto encoded = [](float value)
    {
        return static_cast<std::uint8_t>(std::lround((value * 0.5f + 0.5f) * 255.f));
    };

    auto image = ImageData {};
    image.width = side;
    image.height = side;

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            auto phase = (static_cast<float>(x) + 0.5f) / 16.f;
            auto slope = 0.4f * std::sin(phase * 2.f * std::numbers::pi_v<float>);

            for (auto channel: {encoded(slope),
                                encoded(0.f),
                                encoded(std::sqrt(1.f - slope * slope)),
                                std::uint8_t {255}})
                image.rgba.add(channel);
        }

    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = model.images.size() - 1});

    auto slot = TextureSlot {};
    slot.textureIndex = model.textures.size() - 1;
    return slot;
}

// The part of an eye's texture coordinates its uv picture spreads over a
// channel: the iris and a little white.
constexpr auto firstPicturedUv = 0.3f;
constexpr auto picturedUvs = 0.4f;
constexpr auto irisAngle = 0.5f;

// Large enough for half a pixel to be well within what the checks allow.
constexpr auto paintedSide = 1024.f;

// Each texel's own coordinates, u in red and v in green.
TextureSlot addUvPicture(Model& model)
{
    constexpr auto side = 512;
    auto encoded = [](int texel)
    {
        auto uv = (static_cast<float>(texel) + 0.5f) / static_cast<float>(side);
        auto along = std::clamp((uv - firstPicturedUv) / picturedUvs, 0.f, 1.f);
        return static_cast<std::uint8_t>(std::lround(along * 255.f));
    };

    auto image = ImageData {};
    image.width = side;
    image.height = side;

    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            for (auto channel:
                 {encoded(x), encoded(y), std::uint8_t {0}, std::uint8_t {255}})
                image.rgba.add(channel);

    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = model.images.size() - 1});

    auto slot = TextureSlot {};
    slot.textureIndex = model.textures.size() - 1;
    return slot;
}

Material plainEye(float whiteness = 1.f)
{
    auto material = Material {};
    material.baseColourFactor = {whiteness, whiteness, whiteness, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.5f;
    material.surface.model = SurfaceModel::Eye;
    return material;
}

// Facing +Z, v down it as in glTF, its bitangents either way.
Model eyeCard(const Material& material, float bitangentSign = 1.f)
{
    auto card = Primitive {};
    card.materialIndex = 0;

    for (auto corner: {Vec2 {-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}})
    {
        auto vertex = Vertex {};
        vertex.position = {corner.x, corner.y, 0.f};
        vertex.normal = {0.f, 0.f, 1.f};
        vertex.tangent = {1.f, 0.f, 0.f, bitangentSign};
        vertex.uv0 = {corner.x * 0.5f + 0.5f, 0.5f - corner.y * 0.5f};
        card.vertices.add(vertex);
        card.bounds.include(vertex.position);
    }

    for (auto index: {0u, 1u, 2u, 0u, 2u, 3u})
        card.indices.add(index);

    return lonePrimitive(card, material);
}

Vec2 eyeballUv(float angle, float around)
{
    auto reach = std::min(angle / irisAngle * 0.15f, 0.5f);
    return {0.5f + std::cos(around) * reach, 0.5f - std::sin(around) * reach};
}

Vec3 eyeballDirection(float angle, float around)
{
    return {std::sin(angle) * std::cos(around),
            std::sin(angle) * std::sin(around),
            std::cos(angle)};
}

// The front of a ball looking along +Z, the iris irisAngle around its pole.
Model eyeball(const Material& material)
{
    constexpr auto rings = 40;
    constexpr auto segments = 64;
    auto shell = Primitive {};
    shell.materialIndex = 0;

    for (int ring = 0; ring <= rings; ++ring)
        for (int segment = 0; segment <= segments; ++segment)
        {
            auto angle = 1.8f * static_cast<float>(ring) / rings;
            auto around = 2.f * std::numbers::pi_v<float>
                          * static_cast<float>(segment) / segments;
            auto outwards = Vec3 {std::cos(angle) * std::cos(around),
                                  std::cos(angle) * std::sin(around),
                                  -std::sin(angle)};
            auto sideways = Vec3 {-std::sin(around), std::cos(around), 0.f};
            auto tangent = outwards * std::cos(around) - sideways * std::sin(around);

            auto vertex = Vertex {};
            vertex.normal = eyeballDirection(angle, around);
            vertex.position = vertex.normal * ballRadius;
            vertex.tangent = {tangent.x, tangent.y, tangent.z, 1.f};
            vertex.uv0 = eyeballUv(angle, around);
            shell.vertices.add(vertex);
            shell.bounds.include(vertex.position);
        }

    for (int ring = 0; ring < rings; ++ring)
        for (int segment = 0; segment < segments; ++segment)
        {
            auto here = static_cast<std::uint32_t>(ring * (segments + 1) + segment);
            auto below = here + segments + 1;
            for (auto index: {here, below, below + 1, here, below + 1, here + 1})
                shell.indices.add(index);
        }

    return lonePrimitive(shell, material);
}

Mat4 viewProjectionOf(const WrapView& view)
{
    return view.camera.viewProjectionMatrix(1.f);
}

// With the eye's x along +X and its y, which follows v, down.
Vec2 refractedUv(const Vec2& uv, const Vec3& point, const Vec3& eye)
{
    auto view = normalize(eye - point);
    auto offset = Blocks::irisRefraction(Blocks::defaultIrisShape,
                                         {uv.x - 0.5f, uv.y - 0.5f},
                                         {view.x, -view.y, view.z});
    return {uv.x + offset.x, uv.y + offset.y};
}

Model withUvPicture(Model model)
{
    model.materials[0].baseColourTexture = addUvPicture(model);
    return model;
}

// An eye with its texture coordinates painted on it and the same one in white,
// both in ambient light too weak to clip: what one sends over what the other
// does is the paint.
struct PaintedEye final
{
    explicit PaintedEye(const Model& model)
        : painted(withUvPicture(model))
        , white(model)
    {
        for (auto* view: {&painted, &white})
        {
            view->options.environmentIntensity = 0.06f;
            view->setBounds({0.f, 0.f, paintedSide, paintedSide});
        }
    }

    void lookFrom(float yaw, float pitch, std::string_view name)
    {
        for (auto* view: {&painted, &white})
        {
            view->camera.yaw = yaw;
            view->camera.pitch = pitch;
        }

        paintedImage = pictureOf(painted, name);
        whiteImage = pictureOf(white, std::string {name} + "White");
    }

    Vec2 uvAt(const Vec3& point) const
    {
        auto viewProjection = viewProjectionOf(painted);
        auto paint = pixelAt(paintedImage, viewProjection, point);
        auto light = pixelAt(whiteImage, viewProjection, point);
        auto along = [](float some, float all)
        { return linearChannel(some) / std::max(linearChannel(all), 1e-4f); };
        return {firstPicturedUv + along(paint.r, light.r) * picturedUvs,
                firstPicturedUv + along(paint.g, light.g) * picturedUvs};
    }

    Vec3 eye() const { return painted.camera.eyePosition(); }

    WrapView painted;
    WrapView white;
    Image paintedImage;
    Image whiteImage;
};

void checkUvSeen(const PaintedEye& eye,
                 const Vec3& point,
                 const Vec2& expected,
                 std::string_view name)
{
    auto seen = eye.uvAt(point);
    check(std::abs(seen.x - expected.x) < 0.006f
              && std::abs(seen.y - expected.y) < 0.006f,
          std::string {name} + ": " + std::to_string(seen.x) + ", "
              + std::to_string(seen.y) + " against " + std::to_string(expected.x)
              + ", " + std::to_string(expected.y));
}

void addStudioLight(Model& model, const Vec3& direction, float size)
{
    auto light = Light {.type = LightType::Rect, .intensity = sunLux};
    light.width = size;
    light.height = size;

    auto placement = turnedAboutUp(std::atan2(direction.x, direction.z));
    placement.translation = direction;
    addLight(model, light, placement);
}

Material auburnHair()
{
    auto material = Material {};
    material.baseColourFactor = {0.6f, 0.12f, 0.03f, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.3f;
    material.doubleSided = true;
    material.surface.model = SurfaceModel::Hair;
    material.surface.hairShift = 0.08f;
    return material;
}

// Strands that come over the top of a head towards the viewer and go on down,
// root first: a quarter turn of them from the middle either way.
Model curvedCard(const Material& material)
{
    constexpr auto rows = 96;
    auto card = Primitive {};
    card.materialIndex = 0;

    for (int row = 0; row <= rows; ++row)
    {
        auto along = static_cast<float>(row) / static_cast<float>(rows);
        auto angle = quarterTurn * (1.f - along * 2.f) * 0.95f;
        auto outwards = Vec3 {0.f, std::sin(angle), std::cos(angle)};

        for (auto side: {-1.f, 1.f})
        {
            auto vertex = Vertex {};
            vertex.position = outwards * ballRadius + Vec3 {side * 0.02f, 0.f, 0.f};
            vertex.normal = outwards;
            vertex.tangent = {0.f, -outwards.z, outwards.y, 1.f};
            card.vertices.add(vertex);
            card.bounds.include(vertex.position);
        }
    }

    for (unsigned row = 0; row < rows; ++row)
        for (auto corner: {0u, 2u, 1u, 1u, 2u, 3u})
            card.indices.add(row * 2 + corner);

    return lonePrimitive(card, material);
}

Model flatCard(const Material& material)
{
    auto card = Primitive {};
    card.materialIndex = 0;
    appendParallelogram(card, {-1.f, -1.f, 0.f}, {2.f, 0.f, 0.f}, {0.f, 2.f, 0.f});
    card.bounds = {{-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}};
    return lonePrimitive(card, material);
}

// The picture's brightest row down its middle, the top one 0.
template <typename LightOf>
int brightestRow(const Image& image, LightOf&& lightOf)
{
    auto brightest = 0;

    for (int y = 0; y < image.height(); ++y)
        if (lightOf(image.width() / 2, y) > lightOf(image.width() / 2, brightest))
            brightest = y;

    return brightest;
}

// The mean over the middle half of the picture, which a flat card covers.
float meanLight(const Image& image)
{
    auto sum = 0.f;
    auto count = 0;

    for (int y = image.height() / 4; y < image.height() * 3 / 4; ++y)
        for (int x = image.width() / 4; x < image.width() * 3 / 4; ++x)
        {
            sum += linearChannel(image.at(x, y).r);
            ++count;
        }

    return sum / static_cast<float>(count);
}

Material hashedHair(float alpha)
{
    auto material = auburnHair();
    material.baseColourFactor.w = alpha;
    material.alphaMode = AlphaMode::Mask;
    material.alphaCutoff = 0.5f;
    material.surface.hairAlpha = HairAlpha::Hashed;
    return material;
}

// Dim, as the temporal resolve weighs bright pixels less than dark ones: what is
// left of a brighter card would look like less of it.
RenderOptions ambientLight(bool resolved)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.environmentIntensity = 0.1f;
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    options.temporalAntialiasing.enabled = resolved;
    return options;
}

// The share of each card that is left after as many temporally resolved frames.
float resolvedCoverage(float alpha, int frames)
{
    auto lightOf = [&](float ofAlpha)
    {
        auto view = WrapView {flatCard(hashedHair(ofAlpha))};
        view.options = ambientLight(true);
        auto image = Image {};

        for (int frame = 0; frame < frames; ++frame)
            image = view.renderToImage(1.f);

        GoldenImages::saveRender(image, "HairCoverage" + std::to_string(ofAlpha));
        return meanLight(image);
    };

    return lightOf(alpha) / std::max(lightOf(1.f), 1e-4f);
}

// How far pixels stand out from the two beside them and the two above and below,
// over the middle half of the picture: 0 for an even one, 1 for a checkerboard.
float pixelAlternation(const Image& image, float contrast)
{
    auto sum = 0.f;
    auto count = 0;

    for (int y = image.height() / 4; y < image.height() * 3 / 4; ++y)
        for (int x = image.width() / 4; x < image.width() * 3 / 4; ++x)
        {
            auto around = image.at(x - 1, y).g + image.at(x + 1, y).g
                          + image.at(x, y - 1).g + image.at(x, y + 1).g;
            sum += std::abs(image.at(x, y).g - around * 0.25f);
            ++count;
        }

    return sum / (static_cast<float>(count) * contrast);
}

// A card of even, sparse hair in focus before a bright backdrop far behind it.
float patternLeftInHair(float alpha, bool focuses, float renderScale = 1.f)
{
    constexpr auto frames = 40;
    auto pictureOf = [&](float ofAlpha)
    {
        auto view = WrapView {flatCard(hashedHair(ofAlpha))};
        view.options = ambientLight(renderScale == 1.f);
        view.options.clearColor = {0.5f, 0.5f, 0.5f, 1.f};
        view.options.upscaling.enabled = renderScale < 1.f;
        view.options.renderScale = renderScale;
        auto& focus = view.options.depthOfField;
        focus.enabled = focuses;
        focus.focusDistance = view.camera.distance;
        focus.focalLength = 0.2f;
        focus.fNumber = 1.4f;
        auto image = Image {};

        for (int frame = 0; frame < frames; ++frame)
            image = view.renderToImage(1.f);

        return image;
    };

    auto middleOf = [](const Image& image)
    { return image.at(image.width() / 2, image.height() / 2).g; };
    auto sparse = pictureOf(alpha);
    auto contrast = middleOf(pictureOf(0.f)) - middleOf(pictureOf(1.f));
    check(contrast > 0.2f, std::to_string(contrast));
    GoldenImages::saveRender(sparse,
                             "HairPattern" + std::to_string(alpha)
                                 + (focuses ? "Focused" : "")
                                 + (renderScale < 1.f ? "Upscaled" : ""));
    return pixelAlternation(sparse, contrast);
}

// eacp's own upscaler in place of the platform's while it lives, as on Android.
struct FallbackUpscaler final
{
    FallbackUpscaler() { GPU::Device::shared().setUpscalerFallback(true); }
    ~FallbackUpscaler() { GPU::Device::shared().setUpscalerFallback(wasForced); }

    bool wasForced = GPU::Device::shared().isUpscalerFallbackForced();
};

// What a phone's 1080 x 2400 screen draws of reducedRenderPixelBudget.
constexpr auto phoneRenderScale = 0.6f;

// The picture a phone without an upscaler of its own ends up with.
Image hairOnPhone(const Model& model, std::optional<bool> plainHair = true)
{
    constexpr auto frames = 40;
    auto fallback = FallbackUpscaler {};
    auto view = WrapView {model};
    view.options = ambientLight(false);
    view.options.clearColor = {0.5f, 0.5f, 0.5f, 1.f};
    view.options.renderScale = phoneRenderScale;
    view.options.plainHairUnderFallbackUpscaler = plainHair;
    auto image = Image {};

    for (int frame = 0; frame < frames; ++frame)
        image = view.renderToImage(1.f);

    return image;
}

// Strands one texel wide and as far apart, `meanAlpha` of a card seen from afar.
Model strandCard(float meanAlpha)
{
    constexpr auto side = 1024;
    auto material = hashedHair(1.f);
    material.baseColourTexture.textureIndex = 0;
    auto model = flatCard(material);
    auto strand = static_cast<std::uint8_t>(std::lround(meanAlpha * 2.f * 255.f));
    auto image = ImageData {};
    image.width = side;
    image.height = side;

    for (int texel = 0; texel < side * side; ++texel)
    {
        for (int channel = 0; channel < 3; ++channel)
            image.rgba.add(255);

        image.rgba.add(texel % 2 == 0 ? strand : std::uint8_t {0});
    }

    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = 0});
    return model;
}
} // namespace
} // namespace SkinShadingTests

using namespace SkinShadingTests;

auto tWrapLookup = test("SkinShading/theShaderReadsTheTableAsTheCpuDoes") = []
{
    if (!RenderTestHelpers::hasDevice())
        return;

    auto points = Vector<Vec4> {};
    for (auto curvature: {-0.5f, 0.f, 0.003f, 0.02f, 0.17f, 0.6f, 1.f, 3.f})
        for (int step = 0; step <= 40; ++step)
        {
            auto nDotL = -1.25f + 2.5f * static_cast<float>(step) / 40.f;
            points.add(Vec4 {nDotL, curvature, -nDotL, curvature * 0.37f});
        }

    auto& device = GPU::Device::shared();
    auto results = Vector<Vec4>(points.size());
    auto bytes = static_cast<std::int64_t>(sizeof(Vec4)) * results.size();
    auto tables =
        device.makeBuffer(shadingTableRecords(), GPU::BufferUsage::Storage);
    auto inputs = device.makeBuffer(points, GPU::BufferUsage::Storage);
    auto outputs = device.makeBuffer(bytes, GPU::BufferUsage::Storage);

    auto probe = WrapProbeKernel {};
    probe.prepare();
    check(probe.isValid());
    probe.tables = tables;
    probe.inputs = inputs;
    probe.results = outputs;

    DeviceHelpers::recordAndWait([&](auto& pass)
                                 { pass.dispatch(probe, points.size()); });
    outputs.read(results.data(), bytes);

    auto largest = 0.f;
    for (int index = 0; index < points.size(); ++index)
    {
        const auto& point = points[index];
        const auto& read = results[index];
        largest = std::max({largest,
                            std::abs(read.x - skinWrapAt(point.x, point.y)),
                            std::abs(read.y - skinWrapAt(point.z, point.w))});
    }

    check(largest < 1e-4f, std::to_string(largest));
};

auto tWrapCurvature = test("SkinShading/verticesKnowHowTheSurfaceCurves") = []
{
    for (auto radius: {0.008f, 0.09f})
    {
        auto sphere = makeUvSphere({.radius = radius});
        auto curvatures = vertexCurvatures(sphere);
        auto furthest = 0.f;
        for (auto index: sphere.indices)
            furthest =
                std::max(furthest, std::abs(curvatures[index] * radius - 1.f));
        check(furthest < 0.01f, std::to_string(furthest));
    }

    auto hollow = makeUvSphere({.radius = 1.f});
    for (auto& vertex: hollow.vertices)
        vertex.normal = vertex.normal * -1.f;
    check(vertexCurvatures(hollow)[100] < -0.99f);

    auto wall = Primitive {};
    appendParallelogram(wall, {}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f});
    for (auto curvature: vertexCurvatures(wall))
        check(curvature == 0.f);
};

auto tWrapReddens = test("SkinShading/everyKindOfLightReddensTheTerminator") = []
{
    if (!drawsLargeShaders())
        return;

    checkReddensPastTerminator(LightType::Directional, "SkinWrapSun");
    checkReddensPastTerminator(LightType::Point, "SkinWrapPoint");
    checkReddensPastTerminator(LightType::Spot, "SkinWrapSpot");
    checkReddensPastTerminator(LightType::Rect, "SkinWrapRect");
};

auto tWrapRadius = test("SkinShading/aLargerScatterRadiusSoftensMore") = []
{
    if (!drawsLargeShaders())
        return;

    auto pastTerminator = [](float scatterScale, std::string_view name)
    {
        auto model = ball(paleSkin(scatterScale));
        addTurnedSun(model);
        return lightPastTerminator(pictureOf(model, name));
    };

    auto none = pastTerminator(0.f, "SkinWrapRadiusNone");
    auto usual = pastTerminator(1.f, "SkinWrapRadiusUsual");
    auto wide = pastTerminator(3.f, "SkinWrapRadiusWide");

    for (int channel = 0; channel < 3; ++channel)
    {
        check(usual[channel] > none[channel] * 1.5f);
        check(wide[channel] > usual[channel] * 1.5f);
    }
};

auto tWrapFlat = test("SkinShading/aFlatWallStaysLambertian") = []
{
    if (!drawsLargeShaders())
        return;

    auto black = paleSkin(10.f);
    black.baseColourFactor = {0.f, 0.f, 0.f, 1.f};

    for (auto yaw: {0.4f, 1.f, 1.35f})
    {
        auto shine = lightAcross(litWall(black, yaw, "SkinWrapWallShine"), 0.f);
        auto lit = lightAcross(litWall(paleSkin(10.f), yaw, "SkinWrapWall"), 0.f);

        auto reflectance = Blocks::defaultSkinSpecular.reflectance;
        auto away = 1.f - std::cos(yaw * 0.5f);
        auto fresnel = reflectance + (1.f - reflectance) * std::pow(away, 5.f);
        auto expected = sunLux * std::cos(yaw) * (1.f - fresnel) * 0.8f
                        / std::numbers::pi_v<float>;

        for (int channel = 0; channel < 3; ++channel)
            check(std::abs(lit[channel] - shine[channel] - expected)
                      < 0.006f + expected * 0.01f,
                  std::to_string(lit[channel] - shine[channel]) + " against "
                      + std::to_string(expected));
    }
};

auto tWrapShadow = test("SkinShading/itsOwnShadowLeavesNoDarkLine") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = ball(paleSkin());
    addTurnedSun(model);
    auto open = pictureOf(model, "SkinWrapUnshadowed");
    auto shadowed = shadowedPictureOf(model, "SkinWrapShadowed");

    auto darker = 0.f;
    auto brightestSoFar = 0.f;
    auto deepestDip = 0.f;

    for (int column = -40; column <= 40; ++column)
    {
        auto across = static_cast<float>(column) / pictureSide;
        auto light = lightAcross(shadowed, across).x;
        darker = std::max(darker, lightAcross(open, across).x - light);
        deepestDip = std::max(deepestDip, brightestSoFar - light);
        brightestSoFar = std::max(brightestSoFar, light);
    }

    check(darker < 0.003f, std::to_string(darker));
    check(deepestDip < 0.002f, std::to_string(deepestDip));
};

auto tWrapShade = test("SkinShading/anotherThingsShadowHidesTheWrappedLight") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = ball(paleSkin());
    auto screen = Primitive {};
    screen.materialIndex = 0;
    appendParallelogram(
        screen, {0.1f, -0.1f, 0.1f}, {0.f, 0.f, -0.2f}, {0.f, 0.2f, 0.f});
    screen.bounds = {{0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    model.meshes[0].primitives.add(screen);
    model.meshes[0].bounds = {{-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    model.bounds = model.meshes[0].bounds;
    addTurnedSun(model);

    auto open = lightPastTerminator(pictureOf(model, "SkinWrapScreenOpen"));
    auto shaded = lightPastTerminator(shadowedPictureOf(model, "SkinWrapScreen"));
    check(open.x > 0.003f);
    check(shaded.x < open.x * 0.05f, std::to_string(shaded.x / open.x));
};

auto tWrapUnits = test("SkinShading/theSceneMayBeInAnyUnit") = []
{
    if (!drawsLargeShaders())
        return;

    auto inMetres = ball(paleSkin());
    addTurnedSun(inMetres);
    auto metres = pictureOf(inMetres, "SkinWrapMetres");

    auto inCentimetres = ball(paleSkin(), ballRadius * 100.f);
    addTurnedSun(inCentimetres);
    auto view = WrapView {inCentimetres};
    view.options.worldUnitsPerMetre = 100.f;
    auto centimetres = pictureOf(view, "SkinWrapCentimetres");

    auto scaledToMetres = ball(paleSkin(), ballRadius * 100.f);
    scaledToMetres.nodes[0].local.scale = {0.01f, 0.01f, 0.01f};
    scaledToMetres.bounds = inMetres.bounds;
    addTurnedSun(scaledToMetres);
    auto scaled = pictureOf(scaledToMetres, "SkinWrapScaledNode");

    for (const auto& other: {centimetres, scaled})
    {
        auto difference = GoldenImages::compareImages(metres, other, 2);
        check(difference.overThresholdFraction < 0.002f, difference.describe());
    }
};

auto tWrapDetail = test("SkinShading/poresShowLeastInTheRed") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = ball(paleSkin());
    model.materials[0].detail =
        DetailLayer {.normalTexture = addRipples(model), .tiling = 6.f};
    addTurnedSun(model, 1.f);
    auto image = pictureOf(model, "SkinWrapPores");

    auto contrast = Vec3 {};
    for (int column = -30; column < 30; ++column)
    {
        auto here = lightAcross(image, static_cast<float>(column) / pictureSide);
        auto next = lightAcross(image, static_cast<float>(column + 2) / pictureSide);

        for (int channel = 0; channel < 3; ++channel)
            contrast[channel] += std::abs(next[channel] - here[channel]);
    }

    check(contrast.x < contrast.y * 0.9f && contrast.y < contrast.z * 0.95f,
          std::to_string(contrast.x) + " " + std::to_string(contrast.y) + " "
              + std::to_string(contrast.z));
};

auto tEyeRefraction = test("SkinShading/anIrisShiftsAsTheCorneaBendsTheView") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto eighthTurn = quarterTurn / 2.f;

    for (auto bitangentSign: {1.f, -1.f})
    {
        auto eye = PaintedEye {eyeCard(plainEye(), bitangentSign)};

        auto seenFrom = [&](float yaw, float pitch, std::string_view name)
        {
            eye.lookFrom(yaw, pitch, name);
            auto expected = refractedUv({0.5f, 0.5f}, {}, eye.eye());
            checkUvSeen(eye, {}, expected, name);
            return expected;
        };

        auto straight = seenFrom(0.f, 0.f, "EyeCardFront");
        auto fromRight = seenFrom(eighthTurn, 0.f, "EyeCardFromRight");
        auto fromAbove = seenFrom(0.f, eighthTurn, "EyeCardFromAbove");

        check(std::abs(straight.x - 0.5f) < 1e-4f);
        check(fromRight.x < 0.46f);
        check(fromAbove.y > 0.54f);
    }
};

auto tEyeballRefraction = test("SkinShading/aRoundEyeRefractsByWhereItLooks") = []
{
    if (!drawsLargeShaders())
        return;

    auto eye = PaintedEye {eyeball(plainEye())};

    for (auto yaw: {0.f, 0.75f})
    {
        eye.lookFrom(yaw, 0.f, yaw > 0.f ? "EyeballTurned" : "EyeballFront");

        for (auto around: {0.3f, 1.9f, 3.5f, 5.f})
        {
            constexpr auto angle = 0.3f;
            auto point = eyeballDirection(angle, around) * ballRadius;
            auto expected = refractedUv(eyeballUv(angle, around), point, eye.eye());
            checkUvSeen(eye, point, expected, std::to_string(around));
        }
    }
};

auto tEyeRing = test("SkinShading/aDarkRingEndsTheIris") = []
{
    if (!drawsLargeShaders())
        return;

    auto view = WrapView {eyeCard(plainEye())};
    view.options.environmentIntensity = 0.06f;
    auto image = pictureOf(view, "EyeRing");

    auto lightAt = [&](float reach)
    {
        auto point = Vec3 {reach * 2.f, 0.f, 0.f};
        return linearChannel(pixelAt(image, viewProjectionOf(view), point).g);
    };

    auto middle = lightAt(0.f);
    auto ring = lightAt(0.15f);
    auto white = lightAt(0.25f);
    check(middle > 0.1f, std::to_string(middle));
    check(ring < middle * 0.6f, std::to_string(ring / middle));
    check(ring < white * 0.6f, std::to_string(ring / white));
};

auto tEyeCatchlight = test("SkinShading/aStudioLightLeavesACatchlight") = []
{
    if (!drawsLargeShaders())
        return;

    auto towardsLight = normalize(Vec3 {0.6f, 0.f, 0.8f});
    auto lit = [&](bool hasCornea, std::string_view name)
    {
        auto material = plainEye(0.f);
        if (hasCornea)
            material.clearcoat =
                ClearcoatLayer {.factor = 1.f, .roughnessFactor = 0.02f};
        auto model = eyeball(material);
        addStudioLight(model, towardsLight, 0.2f);
        auto view = WrapView {model};
        auto image = pictureOf(view, name);
        auto eye = normalize(view.camera.eyePosition());
        auto lightAt = [&](const Vec3& normal)
        {
            auto pixel = pixelAt(image, viewProjectionOf(view), normal * ballRadius);
            return linearChannel(pixel.g);
        };
        return Vec2 {lightAt(normalize(towardsLight + eye)),
                     lightAt(normalize(towardsLight - eye * 0.1f))};
    };

    auto bare = lit(false, "EyeWithoutCornea");
    auto wet = lit(true, "EyeCatchlight");
    check(wet.x > 0.1f, std::to_string(wet.x));
    check(wet.x > bare.x * 20.f, std::to_string(bare.x));
    check(wet.y < wet.x * 0.05f, std::to_string(wet.y));
};

auto tEyeCaustic = test("SkinShading/theIrisGlowsAwayFromTheLight") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = eyeball(plainEye());
    addTurnedSun(model, 0.9f);
    auto view = WrapView {model};
    auto image = pictureOf(view, "EyeCaustic");

    auto lightAt = [&](float angle)
    {
        auto point = eyeballDirection(angle, 0.f) * ballRadius;
        return linearChannel(pixelAt(image, viewProjectionOf(view), point).g);
    };

    auto away = lightAt(-0.32f);
    auto towards = lightAt(0.32f);
    check(away > towards * 1.2f,
          std::to_string(away) + " against " + std::to_string(towards));
    check(lightAt(-0.8f) < lightAt(0.8f));
};

auto tEyeShade = test("SkinShading/anEyeLiesInItsLidsShadow") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = eyeball(plainEye());
    auto lid = Primitive {};
    lid.materialIndex = 0;
    appendParallelogram(
        lid, {0.1f, -0.1f, 0.1f}, {0.f, 0.f, -0.2f}, {0.f, 0.2f, 0.f});
    lid.bounds = {{0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    model.meshes[0].primitives.add(lid);
    model.meshes[0].bounds = {{-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    model.bounds = model.meshes[0].bounds;
    addTurnedSun(model);

    constexpr auto overTheWhite = 0.085f;
    auto open = lightAcross(pictureOf(model, "EyeLidOpen"), overTheWhite);
    auto shaded =
        lightAcross(shadowedPictureOf(model, "EyeLidShadow"), overTheWhite);
    check(open.y > 0.02f, std::to_string(open.y));
    check(shaded.y < open.y * 0.05f, std::to_string(shaded.y));
};

// What TRT adds is the picture with it less the picture without; what is blue
// without it is R, as the strands take the blue out of all else.
auto tHairHighlights = test("SkinShading/hairHasTwoHighlightsApart") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = curvedCard(auburnHair());
    addTurnedSun(model, 0.f);
    auto view = WrapView {model};
    view.options.reducedHair = true;
    auto white = pictureOf(view, "HairReduced");
    view.options.reducedHair = false;
    auto both = pictureOf(view, "HairBothHighlights");

    auto redAt = [](const Image& image, int x, int y)
    { return linearChannel(image.at(x, y).r); };
    auto first = [&](int x, int y) { return linearChannel(white.at(x, y).b); };
    auto second = [&](int x, int y)
    { return redAt(both, x, y) - redAt(white, x, y); };

    auto firstRow = brightestRow(white, first);
    auto secondRow = brightestRow(white, second);
    auto rows = std::to_string(firstRow) + " and " + std::to_string(secondRow);
    check(first(white.width() / 2, firstRow) > 0.02f, rows);
    check(second(white.width() / 2, secondRow) > 0.02f, rows);
    check(firstRow > secondRow + 8, rows + ": R is nearer the tips");
};

TRS shiningFrom(const Vec3& direction)
{
    auto placement = TRS {};
    placement.rotation =
        Quat::fromAxisAngle({0.f, 1.f, 0.f}, std::atan2(direction.x, direction.z))
        * Quat::fromAxisAngle({1.f, 0.f, 0.f}, -std::asin(direction.y));
    return placement;
}

// Half occluded, as hair is among its own strands.
Model brownHairCard(const Vec3& colour)
{
    auto material = auburnHair();
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.roughnessFactor = 0.5f;
    auto model = flatCard(material);

    auto image = ImageData {};
    image.width = 1;
    image.height = 1;
    for (auto channel: {128, 255, 255, 255})
        image.rgba.add(static_cast<std::uint8_t>(channel));
    model.images.add(image);
    model.textures.add(TextureRef {.imageIndex = 0});
    model.materials[0].occlusionTexture.textureIndex = 0;
    return model;
}

// In degrees: 0 is red, 60 yellow.
float hueOf(const Vec3& colour)
{
    return 60.f * (colour.y - colour.z) / (colour.x - colour.z);
}

// Within 5 degrees, and no more saturated, lit by the surroundings or by as much
// light from the eight corners around it.
auto tHairHue = test("SkinShading/brownHairKeepsItsHueInEvenLight") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto brown = Vec3 {0.111f, 0.052f, 0.026f};
    auto surrounded = WrapView {brownHairCard(brown)};
    surrounded.options.environmentIntensity = 2.f;
    auto ambient = lightAcross(pictureOf(surrounded, "HairEvenAmbient"), 0.f);

    auto model = brownHairCard(brown);
    for (auto x: {-1.f, 1.f})
        for (auto y: {-1.f, 1.f})
            for (auto z: {-1.f, 1.f})
                addLight(model,
                         {.type = LightType::Directional, .intensity = 1.f},
                         shiningFrom(normalize(Vec3 {x, y, z})));
    auto direct = lightAcross(pictureOf(model, "HairEvenLights"), 0.f);

    for (const auto& light: {ambient, direct})
    {
        auto found = std::to_string(light.x) + ", " + std::to_string(light.y) + ", "
                     + std::to_string(light.z);
        check(light.x > 0.01f, found);
        check(std::abs(hueOf(light) - hueOf(brown)) < 5.f, found);
        check(light.x / light.z < brown.x / brown.z * 1.05f, found);
    }
};

// Of a head's curve, in degrees, how much is at least half as bright as the
// brightest. Black hair only mirrors.
float highlightWidth(const Vec3& lightFrom, std::string_view name)
{
    auto material = auburnHair();
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.roughnessFactor = 0.5f;
    auto model = curvedCard(material);
    addLight(model,
             {.type = LightType::Directional, .intensity = 8.f},
             shiningFrom(normalize(lightFrom)));
    auto view = WrapView {model};
    auto image = pictureOf(view, name);

    auto light = Array<float, 161> {};
    auto brightest = 0.f;
    for (int degree = 0; degree <= 160; ++degree)
    {
        auto angle = static_cast<float>(degree - 80) * quarterTurn / 90.f;
        auto place = Vec3 {0.f, std::sin(angle), std::cos(angle)} * ballRadius;
        light[degree] =
            linearChannel(pixelAt(image, viewProjectionOf(view), place).g);
        brightest = std::max(brightest, light[degree]);
    }

    check(brightest > 0.002f, std::to_string(brightest));
    auto isBright = [&](float value) { return value > brightest * 0.5f; };
    return static_cast<float>(std::count_if(light.begin(), light.end(), isBright));
}

auto tHairStreak = test("SkinShading/theRimLightsStreakIsNarrow") = []
{
    if (!drawsLargeShaders())
        return;

    auto rim = highlightWidth({0.7f, 0.5f, -0.5f}, "HairRimStreak");
    auto front = highlightWidth({0.3f, 0.7f, 0.7f}, "HairFrontStreak");
    check(rim > 1.f && rim < 36.f, std::to_string(rim) + " degrees");
    check(front > 1.f && front < 22.f, std::to_string(front) + " degrees");
};

// The back of a brown head under one soft box, down its middle, 2 degrees apart.
Array<Vec3, 71> lightDownBrownHead(const Vec3& boxFrom, std::string_view name)
{
    auto material = auburnHair();
    material.baseColourFactor = {0.111f, 0.052f, 0.026f, 1.f};
    material.roughnessFactor = 0.5f;
    auto model = curvedCard(material);
    addStudioLight(model, normalize(boxFrom), 0.5f);
    auto view = WrapView {model};
    auto image = pictureOf(view, name);

    auto light = Array<Vec3, 71> {};
    for (int i = 0; i < light.size(); ++i)
    {
        auto angle = static_cast<float>(i * 2 - 70) * quarterTurn / 90.f;
        auto place = Vec3 {0.f, std::sin(angle), std::cos(angle)} * ballRadius;
        auto pixel = pixelAt(image, viewProjectionOf(view), place);
        light[i] = {
            linearChannel(pixel.r), linearChannel(pixel.g), linearChannel(pixel.b)};
    }

    return light;
}

// At most half as bright again as the hair's own red, at least 1.6 times as much red
// as blue and within 8 degrees of its hue.
auto tHairFromBehind = test("SkinShading/aRimLightLeavesBrownHairBrown") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto brown = Vec3 {0.111f, 0.052f, 0.026f};
    auto light = lightDownBrownHead({0.3f, 0.5f, 0.8f}, "HairRimFromBehind");
    auto brightest = Vec3 {};
    auto sum = 0.f;
    auto steepest = 0.f;

    for (int i = 0; i < light.size(); ++i)
    {
        sum += light[i].x;
        if (light[i].x > brightest.x)
            brightest = light[i];
        if (i > 0)
            steepest = std::max(steepest, std::abs(light[i].x - light[i - 1].x));
    }

    auto mean = sum / static_cast<float>(light.size());
    auto found = std::to_string(brightest.x) + ", " + std::to_string(brightest.y)
                 + ", " + std::to_string(brightest.z) + ", mean "
                 + std::to_string(mean) + ", steepest " + std::to_string(steepest);
    check(brightest.x > mean * 1.5f, found);
    check(brightest.x < brown.x * 1.5f, found);
    check(brightest.x > brightest.z * 1.6f, found);
    check(std::abs(hueOf(brightest) - hueOf(brown)) < 8.f, found);
    check(steepest < brightest.x * 0.2f, found);
};

// A soft box has no shadow map, and its light came through the head as pale
// patches.
auto tHairThroughHead = test("SkinShading/aSoftBoxDoesNotShineThroughAHead") = []
{
    if (!drawsLargeShaders())
        return;

    auto brightestOf = [](const Array<Vec3, 71>& light)
    {
        auto brightest = 0.f;
        for (const auto& colour: light)
            brightest = std::max(brightest, colour.x);
        return brightest;
    };

    auto far =
        brightestOf(lightDownBrownHead({0.2f, 0.2f, -0.9f}, "HairBoxBeyondHead"));
    auto near =
        brightestOf(lightDownBrownHead({0.3f, 0.5f, 0.8f}, "HairBoxThisSide"));
    check(far < near * 0.5f,
          std::to_string(far) + " against " + std::to_string(near));
};

auto tHairRim = test("SkinShading/backlitHairGlows") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto behind = quarterTurn * 1.9f;
    auto lit = [](const Material& material, bool hasSun, std::string_view name)
    {
        auto model = curvedCard(material);
        addLight(model,
                 {.type = LightType::Directional, .intensity = hasSun ? 0.3f : 0.f},
                 turnedAboutUp(behind));
        auto view = WrapView {model};
        view.options.environmentIntensity = 0.05f;
        view.options.shadows.enabled = true;
        return lightAcross(pictureOf(view, name), 0.f).x;
    };

    auto unlit = lit(auburnHair(), false, "HairNoSun");
    auto glowing = lit(auburnHair(), true, "HairBacklit");
    check(glowing > unlit * 3.f && glowing > 0.05f,
          std::to_string(glowing) + " against " + std::to_string(unlit));

    auto standard = auburnHair();
    standard.surface.model = SurfaceModel::Standard;
    auto plain = lit(standard, true, "HairBacklitStandard");
    check(glowing > plain * 3.f, std::to_string(plain));
};

auto tHairShadow = test("SkinShading/hairDarkensWithTheHairOverIt") = []
{
    if (!drawsLargeShaders())
        return;

    // Behind a sheet of hair as far towards the sun as `depth`.
    auto lightUnder = [](float depth, std::string_view name)
    {
        auto card = Primitive {};
        card.materialIndex = 0;
        appendParallelogram(
            card, {-0.05f, -0.05f, 0.f}, {0.1f, 0.f, 0.f}, {0.f, 0.1f, 0.f});
        appendParallelogram(card,
                            {depth * 2.f - 0.05f, -0.05f, depth},
                            {0.1f, 0.f, 0.f},
                            {0.f, 0.1f, 0.f});
        card.bounds = {{-0.05f, -0.05f, 0.f}, {0.05f, 0.05f, 0.01f}};
        auto model = lonePrimitive(card, auburnHair());
        addTurnedSun(model, std::atan(2.f));
        return lightAcross(shadowedPictureOf(model, name), -0.25f).x;
    };

    auto shallow = lightUnder(0.0025f, "HairShadowShallow");
    auto deep = lightUnder(0.02f, "HairShadowDeep");
    check(shallow > 0.02f, std::to_string(shallow));
    check(deep < shallow * 0.5f,
          std::to_string(deep) + " against " + std::to_string(shallow));
};

auto tHairMaterial = test("SkinShading/hashedHairNeedsNoBlending") = []
{
    auto material = hashedHair(0.5f);
    material.alphaMode = AlphaMode::Blend;
    material.anisotropy = AnisotropyLayer {.strength = 0.7f};
    auto model = GpuModel::upload(flatCard(material));

    if (!model.isValid())
        return;

    check(model.materials[0].alphaMode == AlphaMode::Mask);
    auto features = pbrFeaturesFor(model,
                                   model.materials[0],
                                   PbrEnvironment::neutral(),
                                   GPU::PixelFormat::RGBA16Float);
    check(features.surfaceModel == SurfaceModel::Hair && !features.anisotropy);
};

auto tHairSpread = test("SkinShading/sparseHairIsNeverFarFromAStrand") = []
{
    constexpr auto side = 48;
    auto thresholdAt = [](int x, int y, std::uint32_t frame)
    {
        auto pixel =
            Vec2 {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
        return Blocks::hairResolvedAlphaThreshold(pixel, 1.2f, frame);
    };

    for (auto frame: {0u, 1u, 7u, 1000u})
    {
        auto furthest = 0.f;
        auto below = 0;

        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                auto lowest = 1.f;

                for (int near = 0; near < 9; ++near)
                    lowest = std::min(
                        lowest, thresholdAt(x + near % 3, y + near / 3, frame));

                furthest = std::max(furthest, lowest);
                below += thresholdAt(x, y, frame) < 0.3f ? 1 : 0;
            }

        check(furthest < 0.25f, std::to_string(furthest));
        check(std::abs(static_cast<float>(below) / (side * side) - 0.3f) < 0.02f,
              std::to_string(below));
    }
};

auto tHairCoverage = test("SkinShading/resolvedHairCoversAsItsAlphaSays") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto alpha: {0.3f, 0.6f})
    {
        auto coverage = resolvedCoverage(alpha, 16);
        check(std::abs(coverage - alpha) < 0.05f,
              std::to_string(coverage) + " for " + std::to_string(alpha));
    }
};

auto tHairPattern = test("SkinShading/resolvedHairShowsNoDots") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto alpha: {0.3f, 0.6f})
    {
        auto pattern = patternLeftInHair(alpha, false);
        check(pattern < 0.03f,
              std::to_string(pattern) + " for " + std::to_string(alpha));
    }
};

auto tHairFocusPattern = test("SkinShading/depthOfFieldBringsNoDotsBack") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto alpha: {0.3f, 0.6f})
    {
        auto pattern = patternLeftInHair(alpha, true);
        check(pattern < 0.03f,
              std::to_string(pattern) + " for " + std::to_string(alpha));
    }
};

auto tHairUpscaledPattern =
    test("SkinShading/depthOfFieldBringsNoDotsToUpscaledHair") = []
{
    if (!drawsLargeShaders())
        return;

    auto pattern = patternLeftInHair(0.5f, true, 0.5f);
    check(pattern < 0.02f, std::to_string(pattern));
};

auto tHairOnPhone = test("SkinShading/hairOnAPhoneShowsNoDots") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto alpha: {0.3f, 0.45f, 0.6f, 0.8f})
    {
        auto image = hairOnPhone(flatCard(hashedHair(alpha)));
        GoldenImages::saveRender(image, "HairOnPhone" + std::to_string(alpha));
        auto pattern = pixelAlternation(image, 0.5f);
        check(pattern < 0.005f,
              std::to_string(pattern) + " for " + std::to_string(alpha));
    }
};

auto tHairOnPhoneDefault =
    test("SkinShading/reducedDevicesCutHairPlainlyUnderTheFallback") = []
{
    if (!drawsLargeShaders())
        return;

    auto isReduced = qualityForThisDevice() == DeviceQuality::Reduced;
    auto model = flatCard(hashedHair(0.6f));
    auto unset = pixelAlternation(hairOnPhone(model, std::nullopt), 0.5f);
    auto hashed = pixelAlternation(hairOnPhone(model, false), 0.5f);
    check(hashed > 0.01f, std::to_string(hashed));
    check(isReduced ? unset < 0.005f : unset == hashed, std::to_string(unset));
};

auto tHairFromAfar = test("SkinShading/plainlyCutHairStaysWholeFromAfar") = []
{
    if (!drawsLargeShaders())
        return;

    auto lightOf = [](float meanAlpha)
    { return meanLight(hairOnPhone(strandCard(meanAlpha))); };

    auto bare = lightOf(0.f);
    auto whole = lightOf(0.5f);
    check(bare - whole > 0.1f, std::to_string(bare - whole));
    check(std::abs(lightOf(0.42f) - whole) < 0.01f);
    check(std::abs(lightOf(0.15f) - bare) < 0.01f);
};

auto tHairCutoff = test("SkinShading/hairIsCutOffWithoutATemporalResolve") = []
{
    if (!drawsLargeShaders())
        return;

    auto lightOf = [](float alpha)
    {
        auto view = WrapView {flatCard(hashedHair(alpha))};
        view.options = ambientLight(false);
        return meanLight(view.renderToImage(1.f));
    };

    auto whole = lightOf(1.f);
    check(whole > 0.02f, std::to_string(whole));
    check(std::abs(lightOf(0.6f) - whole) < 1e-3f);
    check(lightOf(0.4f) < 1e-3f);
};

auto tHairPrepass = test("SkinShading/theGBufferHasTheSameStrands") = []
{
    if (!drawsLargeShaders())
        return;

    auto view = WrapView {flatCard(hashedHair(0.5f))};
    view.options = ambientLight(true);
    auto image = view.renderToImage(1.f);
    const auto* motion = view.renderer.gBuffer().getMotion();
    check(motion != nullptr && motion->width() == image.width());
    if (motion == nullptr || motion->width() != image.width())
        return;

    auto texels = Vector<std::uint16_t> {};
    texels.resize(image.width() * image.height() * 4, 0);
    motion->read(texels.data());
    auto drawn = 0;
    auto different = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto inPrepass = texels[(y * image.width() + x) * 4 + 3] != 0;
            auto inPicture = image.at(x, y).r > 0.02f;
            drawn += inPrepass ? 1 : 0;
            different += inPrepass != inPicture ? 1 : 0;
        }

    check(drawn > 1000, std::to_string(drawn));
    check(different * 100 < drawn,
          std::to_string(different) + " of " + std::to_string(drawn));
};
