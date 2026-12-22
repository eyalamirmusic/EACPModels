#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::isNearColor;

// Render smoke tests of the Khronos material models, from the front as the
// glTF-Sample-Viewer screenshots show them. Each render is also written to
// GoldenOutput/<backend>/<model>.png for comparing by eye.
#ifdef EACP_MODELS_SAMPLE_DIRECTORY
namespace
{
constexpr auto viewWidth = 640.f;
constexpr auto viewHeight = 480.f;

// The orbit angles, the framed distance scaled by zoom, and the device pixels
// per view point the image is read back at.
struct SampleShot
{
    float yaw = 0.f;
    float pitch = 0.f;
    float zoom = 1.f;
    float pixelScale = 1.f;
};

struct SampleView final : GPUView
{
    SampleView(const Model& model, const SampleShot& shot)
        : gpuModel(GpuModel::upload(model))
    {
        setSampleCount(1);
        camera.frame(gpuModel.bounds);
        camera.yaw = shot.yaw;
        camera.pitch = shot.pitch;
        camera.distance *= shot.zoom;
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

struct PixelPosition
{
    int x = 0;
    int y = 0;
};

float luminance(const Color& colour)
{
    return 0.2126f * colour.r + 0.7152f * colour.g + 0.0722f * colour.b;
}

float saturation(const Color& colour)
{
    return std::max({colour.r, colour.g, colour.b})
           - std::min({colour.r, colour.g, colour.b});
}

struct SampleRender
{
    Image image;
    Mat4 viewProjection;
    Color background;

    bool isValid() const { return image.isValid(); }

    PixelPosition pixelOf(const Vec3& world) const
    {
        auto clip = transformPoint(viewProjection, world);
        auto x = static_cast<int>((clip.x * 0.5f + 0.5f) * image.width());
        auto y = static_cast<int>((0.5f - clip.y * 0.5f) * image.height());
        return {std::clamp(x, 0, image.width() - 1),
                std::clamp(y, 0, image.height() - 1)};
    }

    // The mean colour of the pixels within radius of where world lands.
    Color at(const Vec3& world, int radius = 1) const
    {
        auto centre = pixelOf(world);
        return meanOf(pixelsBetween({centre.x - radius, centre.y - radius},
                                    {centre.x + radius, centre.y + radius}));
    }

    // The pixels of the screen rectangle around where the corners land.
    Vector<Color> pixelsInside(std::initializer_list<Vec3> corners) const
    {
        auto low = PixelPosition {image.width(), image.height()};
        auto high = PixelPosition {0, 0};

        for (const auto& corner: corners)
        {
            auto pixel = pixelOf(corner);
            low = {std::min(low.x, pixel.x), std::min(low.y, pixel.y)};
            high = {std::max(high.x, pixel.x), std::max(high.y, pixel.y)};
        }

        return pixelsBetween(low, high);
    }

    Vector<Color> pixelsAround(const Vec3& centre, float halfSize) const
    {
        return pixelsInside({centre - Vec3 {halfSize, halfSize, 0.f},
                             centre + Vec3 {halfSize, halfSize, 0.f}});
    }

    bool showsBackground(const Color& pixel) const
    {
        return isNearColor(pixel, background, 0.03f);
    }

    static Color meanOf(const Vector<Color>& pixels)
    {
        auto sum = Color {0.f, 0.f, 0.f, 1.f};

        for (const auto& pixel: pixels)
            sum = {sum.r + pixel.r, sum.g + pixel.g, sum.b + pixel.b, 1.f};

        auto count = std::max(1.f, static_cast<float>(pixels.size()));
        return {sum.r / count, sum.g / count, sum.b / count, 1.f};
    }

private:
    Vector<Color> pixelsBetween(const PixelPosition& low,
                                const PixelPosition& high) const
    {
        auto pixels = Vector<Color> {};

        for (int y = std::max(low.y, 0); y <= std::min(high.y, image.height() - 1);
             ++y)
            for (int x = std::max(low.x, 0);
                 x <= std::min(high.x, image.width() - 1);
                 ++x)
                pixels.add(image.at(x, y));

        return pixels;
    }
};

template <typename Predicate>
int countMatching(const Vector<Color>& pixels, Predicate&& matches)
{
    return static_cast<int>(std::count_if(pixels.begin(), pixels.end(), matches));
}

float meanSaturation(const Vector<Color>& pixels)
{
    auto sum = 0.f;

    for (const auto& pixel: pixels)
        sum += saturation(pixel);

    return sum / std::max(1.f, static_cast<float>(pixels.size()));
}

float luminanceRange(const Vector<Color>& pixels)
{
    auto lowest = 1.f;
    auto highest = 0.f;

    for (const auto& pixel: pixels)
    {
        lowest = std::min(lowest, luminance(pixel));
        highest = std::max(highest, luminance(pixel));
    }

    return highest - lowest;
}

std::optional<Model> loadSample(std::string_view relativePath)
{
    auto result = importGltf(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / relativePath);
    check(result.model.has_value(), result.error);
    return result.model;
}

std::optional<SampleRender> renderSample(std::string_view relativePath,
                                         std::string_view name,
                                         const SampleShot& shot = {})
{
    if (!drawsLargeShaders())
        return std::nullopt;

    auto model = loadSample(relativePath);
    if (!model)
        return std::nullopt;

    auto view = SampleView {*model, shot};
    view.setBounds({0.f, 0.f, viewWidth, viewHeight});

    auto render = SampleRender {};
    render.image = view.renderToImage(shot.pixelScale);
    render.viewProjection = view.camera.viewProjectionMatrix(viewWidth / viewHeight);
    render.background = displayedBackground(view.options);

    check(render.isValid(), name);
    if (!render.isValid())
        return std::nullopt;

    GoldenImages::saveRender(render.image, name);
    return render;
}

bool isRed(const Color& colour)
{
    return colour.r > 0.5f && colour.g < 0.35f && colour.b < 0.35f;
}

bool isGreen(const Color& colour)
{
    return colour.g > 0.4f && colour.g > colour.r + 0.15f
           && colour.g > colour.b + 0.15f;
}

bool isBlue(const Color& colour)
{
    return colour.b > 0.4f && colour.b > colour.r + 0.15f
           && colour.b > colour.g + 0.15f;
}

bool isCyan(const Color& colour)
{
    return colour.g > 0.4f && colour.b > 0.4f && colour.r < colour.g - 0.15f
           && colour.r < colour.b - 0.15f;
}

bool isInk(const Color& colour)
{
    return luminance(colour) < 0.06f;
}

// How much brighter a NormalTangentMirrorTest bump is above its centre than
// below it, and right of it than left of it.
struct Gradient
{
    float vertical = 0.f;
    float horizontal = 0.f;
};

Gradient bumpGradient(const SampleRender& render, float x, float y)
{
    constexpr auto offset = 0.06f;
    constexpr auto depth = 0.04f;

    auto brightness = [&](float dx, float dy)
    { return luminance(render.at({x + dx, y + dy, depth})); };

    return {brightness(0.f, offset) - brightness(0.f, -offset),
            brightness(offset, 0.f) - brightness(-offset, 0.f)};
}
} // namespace

auto tBoxTexturedRenders = test("KhronosRender/BoxTextured") = []
{
    auto render = renderSample("BoxTextured.glb", "BoxTextured", {0.6f, 0.45f});
    if (!render)
        return;

    check(!render->showsBackground(render->at({0.f, 0.f, 0.f})));
    check(render->showsBackground(render->image.at(2, 2)));
};

// Seven by seven spheres in front, metal at the top and dielectric at the
// bottom, smooth on the left and rough on the right.
auto tMetalRoughSpheresRenders = test("KhronosRender/MetalRoughSpheres") = []
{
    auto render = renderSample(
        "MetalRoughSpheres.glb", "MetalRoughSpheres", {0.f, 0.f, 0.62f});
    if (!render)
        return;

    auto sphereFront = [](int column, int row)
    { return Vec3 {-3.6f + 1.2f * column, 3.6f - 1.2f * row, 0.4f}; };

    auto litSpheres = 0;

    for (int row = 0; row < 7; ++row)
        for (int column = 0; column < 7; ++column)
            if (!render->showsBackground(render->at(sphereFront(column, row))))
                ++litSpheres;

    check(litSpheres == 49, "every sphere is drawn");
    check(render->showsBackground(render->image.at(2, 2)));

    auto smoothMetal = render->at(sphereFront(0, 0), 2);
    auto smoothDielectric = render->at(sphereFront(0, 6), 2);
    check(luminance(smoothDielectric) > luminance(smoothMetal) + 0.1f,
          "white dielectric is brighter than grey-reflecting metal");

    auto reflectionContrast = [&](int column)
    { return luminanceRange(render->pixelsAround(sphereFront(column, 0), 0.25f)); };

    check(reflectionContrast(0) > reflectionContrast(6) + 0.1f,
          "smooth metal mirrors its surroundings, rough metal blurs them");
};

// Each row of each half holds a real bump and three normal-mapped ones, the
// last two with mirrored UVs: with the supplied tangents used and the normal
// map read the glTF way up, all four are lit from the same side.
auto tNormalTangentMirrorRenders = test("KhronosRender/NormalTangentMirrorTest") = []
{
    auto render = renderSample(
        "NormalTangentMirrorTest.glb", "NormalTangentMirrorTest", {0.f, 0.f, 0.55f});
    if (!render)
        return;

    auto gradientAt = [&](float x, float y) { return bumpGradient(*render, x, y); };

    auto agrees = [](float mapped, float geometry)
    { return std::abs(geometry) < 0.04f || mapped * geometry > 0.f; };

    const auto halves = Array<Array<float, 4>, 2> {
        Array<float, 4> {-1.275f, -0.955f, -0.629f, -0.291f},
        Array<float, 4> {0.3f, 0.62f, 0.941f, 1.264f}};

    for (const auto& columns: halves)
    {
        for (int row = 0; row < 5; ++row)
        {
            auto y = 0.8f - 0.4f * row;
            auto geometry = gradientAt(columns[0], y);
            check(std::abs(geometry.vertical) > 0.1f, "the real bump is shaded");

            for (int column = 1; column < 4; ++column)
            {
                auto mapped = gradientAt(columns[column], y);
                check(agrees(mapped.vertical, geometry.vertical));
                check(agrees(mapped.horizontal, geometry.horizontal));
            }
        }
    }
};

// Five panels share one texture, an alpha ramp from 0 at the top to 1 at the
// bottom over blue and yellow stripes: opaque, blended, and masked at 0.25,
// 0.5 and 0.75. Wherever a panel is see-through, the pale marble behind it
// shows instead of the saturated stripes.
auto tAlphaBlendModeRenders = test("KhronosRender/AlphaBlendModeTest") = []
{
    auto render = renderSample(
        "AlphaBlendModeTest.glb", "AlphaBlendModeTest", {0.f, 0.25f, 0.62f, 2.f});
    if (!render)
        return;

    auto stripes = [&](float panel, float alphaLow, float alphaHigh)
    {
        auto heightOf = [](float alpha) { return 1.736f - 1.459f * alpha; };
        auto x = panel + 0.1f;
        auto pixels = render->pixelsInside({{x - 0.15f, heightOf(alphaLow), 0.f},
                                            {x + 0.15f, heightOf(alphaHigh), 0.f}});
        return meanSaturation(pixels);
    };

    auto shown = [](float value) { return value > 0.25f; };
    auto hidden = [](float value) { return value < 0.2f; };

    check(shown(stripes(-3.f, 0.05f, 0.2f)), "opaque ignores the alpha");
    check(hidden(stripes(-1.5f, 0.05f, 0.2f)), "blend fades out at the top");
    check(stripes(-1.5f, 0.8f, 0.95f) > stripes(-1.5f, 0.05f, 0.2f) + 0.1f,
          "blend shows the stripes where they are nearly opaque");
    check(hidden(stripes(0.f, 0.05f, 0.2f)) && shown(stripes(0.f, 0.3f, 0.5f)),
          "mask cuts off at 0.25");
    check(hidden(stripes(1.5f, 0.3f, 0.45f)) && shown(stripes(1.5f, 0.55f, 0.7f)),
          "mask cuts off at the default 0.5");
    check(hidden(stripes(3.f, 0.55f, 0.7f)) && shown(stripes(3.f, 0.8f, 0.95f)),
          "mask cuts off at 0.75");

    // The labels on the base hide a red cross under each green tick for a
    // renderer that blends an opaque material or fails to blend a blended one.
    auto labels = render->pixelsInside({{-3.29f, 0.095f, 0.285f},
                                        {3.29f, 0.095f, 0.285f},
                                        {-3.29f, -0.078f, 0.544f},
                                        {3.29f, -0.078f, 0.544f}});
    check(countMatching(labels, isRed) < 5, "no red cross shows");
    check(countMatching(labels, isGreen) > 40, "both green ticks show");
};

// The top row is offset into the green, blue and cyan quarters of the UV
// texture (yellow if the offset is lost). Below, a rotated, a scaled and an
// all-three arrow each points at its green marker, not at the yellow
// unsupported or red wrong-way ones.
auto tTextureTransformRenders = test("KhronosRender/TextureTransformTest") = []
{
    auto render = renderSample("TextureTransformTest/TextureTransformTest.gltf",
                               "TextureTransformTest",
                               {0.f, 0.f, 0.62f});
    if (!render)
        return;

    auto tileCorner = [&](float x) { return render->at({x - 0.3f, 0.85f, 0.f}, 2); };
    check(isGreen(tileCorner(-1.1f)), "offset U shows the green quarter");
    check(isBlue(tileCorner(0.f)), "offset V shows the blue quarter");
    check(isCyan(tileCorner(1.1f)), "offset UV shows the cyan quarter");

    auto arrowInkNear = [&](const Vec3& marker)
    { return countMatching(render->pixelsAround(marker, 0.16f), isInk); };

    auto rotationCorrect = arrowInkNear({-1.179f, -1.066f, 0.f});
    check(rotationCorrect > 20, "the rotated arrow reaches its green marker");
    check(arrowInkNear({-0.822f, -0.828f, 0.f}) < rotationCorrect / 4);
    check(arrowInkNear({-0.584f, -0.471f, 0.f}) < rotationCorrect / 4);

    auto scaleCorrect = arrowInkNear({0.0185f, -0.5685f, 0.f});
    check(scaleCorrect > 20, "the scaled arrow reaches its green marker");
    check(arrowInkNear({0.278f, -0.828f, 0.f}) < scaleCorrect / 4);

    check(arrowInkNear({1.03f, -0.8f, 0.f}) > 20,
          "the transformed arrow reaches its green marker");
};
#endif
