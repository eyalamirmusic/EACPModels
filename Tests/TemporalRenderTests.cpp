#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/Codegen/PackedScalars.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Maths::nearlyEqual;
using RenderTestHelpers::centreOf;

namespace TemporalRenderTests
{
namespace
{
constexpr auto temporalViewSize = 96;

struct TemporalView final : GPUView
{
    TemporalView(const Model& model, const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , options(optionsToUse)
    {
        setSampleCount(1);
        camera.frame(gpuModel.bounds);
        camera.yaw = 0.f;
        camera.pitch = 0.f;
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    Image renderFrame()
    {
        auto side = static_cast<float>(size);
        setBounds({0.f, 0.f, side, side});
        return renderToImage(1.f);
    }

    Image renderFrames(int count)
    {
        auto image = Image {};

        for (int i = 0; i < count; ++i)
            image = renderFrame();

        return image;
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    int size = temporalViewSize;
};

RenderOptions flatOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.environmentIntensity = 0.f;
    options.clearColor = {0.02f, 0.02f, 0.02f, 1.f};
    return options;
}

RenderOptions withTemporal(RenderOptions options)
{
    options.temporalAntialiasing.enabled = true;
    return options;
}

Material flatMaterial()
{
    auto material = Material {};
    material.baseColourFactor = {0.8f, 0.8f, 0.8f, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.6f;
    material.unlit = true;
    return material;
}

// A 1.6 x 1.6 quad in the z = 0 plane facing +Z, turned about Z by roll so
// its edges cross the pixel grid at a slant.
Model rolledQuadModel(const Material& material, float roll = 0.f)
{
    constexpr auto h = 0.8f;
    auto corners = Array<Vec3, 4> {
        Vec3 {-h, -h, 0.f}, Vec3 {h, -h, 0.f}, Vec3 {h, h, 0.f}, Vec3 {-h, h, 0.f}};

    auto primitive = Primitive {};
    primitive.materialIndex = 0;

    for (const auto& corner: corners)
    {
        auto vertex = Vertex {};
        vertex.position = corner;
        vertex.normal = {0.f, 0.f, 1.f};
        vertex.tangent = {1.f, 0.f, 0.f, 1.f};
        primitive.vertices.add(vertex);
        primitive.bounds.include(corner);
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
    node.local.rotation = Quat::fromAxisAngle({0.f, 0.f, 1.f}, roll);
    model.nodes.add(node);

    auto scene = Scene {};
    scene.roots.add(0);
    model.scenes.add(scene);
    model.defaultScene = 0;
    return model;
}

float brightnessOf(const Color& colour)
{
    return (colour.r + colour.g + colour.b) / 3.f;
}

// Pixels part way between the background and the quad: what an antialiased
// edge is made of, and what a single sample a pixel leaves none of.
int partlyCoveredPixels(const Image& image, float background, float surface)
{
    auto count = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto share =
                (brightnessOf(image.at(x, y)) - background) / (surface - background);

            if (share > 0.15f && share < 0.85f)
                ++count;
        }

    return count;
}

Vector<Vec4> readTexels(const GPU::Texture& texture)
{
    auto count = texture.width() * texture.height();
    auto raw = Vector<std::uint16_t> {};
    raw.resize(count * 4, 0);
    texture.read(raw.data());

    auto texels = Vector<Vec4> {};

    for (int i = 0; i < count; ++i)
        texels.add({eacp::GPU::halfToFloat(raw[i * 4]),
                    eacp::GPU::halfToFloat(raw[i * 4 + 1]),
                    eacp::GPU::halfToFloat(raw[i * 4 + 2]),
                    eacp::GPU::halfToFloat(raw[i * 4 + 3])});

    return texels;
}

Vec4 texelAt(const Vector<Vec4>& texels, const GPU::Texture& texture, int x, int y)
{
    return texels[y * texture.width() + x];
}

void saveForInspection(const Image& image, std::string_view name)
{
    auto directory =
        eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Temporal";
    eacp::Files::createDirectories(directory);
    image.save(directory / (std::string(name) + ".png"));
}

bool isNear(const Color& colour, const Vec3& expected, float allowed)
{
    return std::abs(colour.r - expected.x) <= allowed
           && std::abs(colour.g - expected.y) <= allowed
           && std::abs(colour.b - expected.z) <= allowed;
}

} // namespace
} // namespace TemporalRenderTests

using namespace TemporalRenderTests;

auto tGBufferSurface =
    test("GBuffer/holdsTheNormalRoughnessAndDepthOfWhatIsDrawn") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = flatOptions();
    options.gBuffer = true;
    auto view = TemporalView {rolledQuadModel(flatMaterial()), options};
    view.renderFrames(2);

    const auto& gBuffer = view.renderer.gBuffer();
    check(gBuffer.isValid());
    if (!gBuffer.isValid())
        return;

    check(gBuffer.getWidth() == temporalViewSize
          && gBuffer.getHeight() == temporalViewSize);

    const auto& surface = *gBuffer.getSurface();
    const auto& motion = *gBuffer.getMotion();
    auto surfaces = readTexels(surface);
    auto motions = readTexels(motion);

    auto centre =
        texelAt(surfaces, surface, temporalViewSize / 2, temporalViewSize / 2);
    check(nearlyEqual(centre.z, 1.f, 1e-2f), "the quad faces the camera");
    check(nearlyEqual(centre.w, 0.6f, 1e-2f), "its roughness");

    auto corner = texelAt(surfaces, surface, 1, 1);
    check(corner.x == 0.f && corner.y == 0.f && corner.z == 0.f,
          "nothing drawn has no normal");

    auto centreMotion =
        texelAt(motions, motion, temporalViewSize / 2, temporalViewSize / 2);
    check(std::abs(centreMotion.x) < 1e-4f && std::abs(centreMotion.y) < 1e-4f,
          "a still camera leaves no motion");
    check(nearlyEqual(
              centreMotion.z, view.camera.distance, 1e-2f * view.camera.distance),
          eacp::Strings::format("the view depth: {:.3f} for {:.3f}",
                                centreMotion.z,
                                view.camera.distance));
    check(centreMotion.w == 1.f);
    check(texelAt(motions, motion, 1, 1).w == 0.f);
};

auto tGBufferMotion = test("GBuffer/motionIsHowFarTheCameraMovedThePoint") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = flatOptions();
    options.gBuffer = true;
    auto view = TemporalView {rolledQuadModel(flatMaterial()), options};
    view.renderFrame();

    auto previous = view.camera.viewProjectionMatrix(1.f);
    view.camera.target.x += 0.1f;
    view.renderFrame();
    auto current = view.camera.viewProjectionMatrix(1.f);

    const auto& motion = *view.renderer.gBuffer().getMotion();
    auto motions = readTexels(motion);
    auto measured =
        texelAt(motions, motion, temporalViewSize / 2, temporalViewSize / 2);

    auto point = Vec4 {view.camera.target.x, 0.f, 0.f, 1.f};
    auto expected = Blocks::getMotionInUv(current * point, previous * point);
    check(expected.x < -0.01f, "the camera moved right, so the quad moved left");
    check(nearlyEqual(measured.x, expected.x, 2e-3f)
              && nearlyEqual(measured.y, expected.y, 2e-3f),
          eacp::Strings::format("motion ({:.4f}, {:.4f}) for ({:.4f}, {:.4f})",
                                measured.x,
                                measured.y,
                                expected.x,
                                expected.y));

    view.renderer.resetTemporalHistory();
    view.renderFrame();
    motions = readTexels(motion);
    auto afterReset =
        texelAt(motions, motion, temporalViewSize / 2, temporalViewSize / 2);
    check(std::abs(afterReset.x) < 1e-4f, "a reset forgets the last frame");
};

auto tReappearingMotion = test("GBuffer/whatReappearsHasNoMotionOfItsOwn") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = flatOptions();
    options.gBuffer = true;
    auto view = TemporalView {rolledQuadModel(flatMaterial()), options};
    auto& world = view.gpuModel.instances[0].worldMatrix;
    auto shown = world;
    auto offCentre = temporalViewSize / 2 + temporalViewSize / 8;

    auto offCentreMotion = [&]
    {
        view.renderFrame();
        const auto& motion = *view.renderer.gBuffer().getMotion();
        return texelAt(readTexels(motion), motion, offCentre, offCentre);
    };

    world = shown * Mat4::scale({1e-4f, 1e-4f, 1e-4f});
    check(offCentreMotion().w == 0.f, "vanished");

    world = shown;
    auto returned = offCentreMotion();
    check(returned.w == 1.f, "back");
    check(std::abs(returned.x) < 1e-4f && std::abs(returned.y) < 1e-4f);

    world = shown * Mat4::scale({0.9f, 0.9f, 0.9f});
    check(std::abs(offCentreMotion().x) > 1e-3f, "one still drawn keeps its own");
};

auto tTemporalEdges = test("Temporal/antialiasesEdgesOverFrames") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = rolledQuadModel(flatMaterial(), 0.3f);
    auto plainView = TemporalView {model, flatOptions()};
    auto plain = plainView.renderFrame();
    auto temporalView = TemporalView {model, withTemporal(flatOptions())};
    auto first = temporalView.renderFrame();
    auto settled = temporalView.renderFrames(24);

    check(plain.isValid() && settled.isValid());
    if (!plain.isValid() || !settled.isValid())
        return;

    saveForInspection(plain, "EdgesWithoutTemporal");
    saveForInspection(settled, "EdgesWithTemporal");

    auto background = brightnessOf(plain.at(1, 1));
    auto surface = brightnessOf(centreOf(plain));
    auto hard = partlyCoveredPixels(plain, background, surface);
    auto soft = partlyCoveredPixels(settled, background, surface);
    check(soft > hard + 40,
          eacp::Strings::format(
              "partly covered pixels: {} without, {} with", hard, soft));

    check(std::abs(brightnessOf(centreOf(settled)) - surface) < 2.f / 255.f,
          "the inside converges to what it was");
    check(std::abs(brightnessOf(settled.at(1, 1)) - background) < 2.f / 255.f,
          "so does the background");
    check(partlyCoveredPixels(first, background, surface) <= hard + 4,
          "the first frame has no history to blend");

    const auto& temporal = temporalView.renderer.temporalAntialiasing();
    check(temporal.getResult() != nullptr && temporal.didReadHistory());
    check(!plainView.renderer.gBuffer().isValid(), "no G-buffer while it is off");
    check(plainView.renderer.temporalAntialiasing().getResult() == nullptr);

    temporalView.renderer.resetTemporalHistory();
    temporalView.renderFrame();
    check(!temporal.didReadHistory(), "a reset starts the history again");
    temporalView.renderFrame();
    check(temporal.didReadHistory());
};

auto tTemporalSharpen = test("Temporal/sharpeningSteepensEdgesWithoutHalos") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = rolledQuadModel(flatMaterial(), 0.3f);
    auto softView = TemporalView {model, withTemporal(flatOptions())};
    auto soft = softView.renderFrames(24);
    auto sharpOptions = withTemporal(flatOptions());
    sharpOptions.temporalAntialiasing.sharpness = 1.f;
    auto sharpView = TemporalView {model, sharpOptions};
    auto sharp = sharpView.renderFrames(24);

    check(soft.isValid() && sharp.isValid());
    if (!soft.isValid() || !sharp.isValid())
        return;

    saveForInspection(sharp, "EdgesWithTemporalSharpened");

    check(!softView.renderer.temporalAntialiasing().didSharpen(),
          "no sharpening without a sharpness");
    check(sharpView.renderer.temporalAntialiasing().didSharpen());

    auto background = brightnessOf(soft.at(1, 1));
    auto surface = brightnessOf(centreOf(soft));
    auto softEdge = partlyCoveredPixels(soft, background, surface);
    auto sharpEdge = partlyCoveredPixels(sharp, background, surface);
    check(sharpEdge < softEdge,
          eacp::Strings::format(
              "partly covered pixels: {} soft, {} sharpened", softEdge, sharpEdge));

    auto overshoots = 0;

    for (int y = 0; y < sharp.height(); ++y)
        for (int x = 0; x < sharp.width(); ++x)
        {
            auto value = brightnessOf(sharp.at(x, y));
            if (value < background - 2.f / 255.f || value > surface + 2.f / 255.f)
                ++overshoots;
        }

    check(overshoots == 0,
          eacp::Strings::format("{} pixels ring past the edge", overshoots));
    check(std::abs(brightnessOf(centreOf(sharp)) - surface) < 2.f / 255.f,
          "flat areas are left alone");
};

auto tTemporalWithBloom = test("Temporal/worksBesideBloomMsaaAndExposure") = []
{
    if (!drawsLargeShaders())
        return;

    auto material = flatMaterial();
    material.unlit = false;
    material.emissiveFactor = {1.f, 0.8f, 0.6f};
    material.emissiveStrength = 3.f;

    auto options = withTemporal(flatOptions());
    options.sampleCount = 4;
    options.bloom.enabled = true;
    options.autoExposure.enabled = true;
    options.colourGrading.enabled = true;
    options.colourGrading.saturation = 0.8f;

    auto view = TemporalView {rolledQuadModel(material, 0.2f), options};
    auto image = view.renderFrames(6);
    check(image.isValid());
    check(view.renderer.temporalAntialiasing().getResult() != nullptr);
    check(view.renderer.bloom().hasResult());
    check(view.renderer.autoExposure().hasResult());

    if (image.isValid())
        saveForInspection(image, "EverythingOn");
};

auto tExposureTarget = test("Exposure/autoExposurePutsAnEvenSceneAtTheKey") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = flatOptions();
    options.clearColor = {0.05f, 0.05f, 0.05f, 1.f};
    options.autoExposure.enabled = true;

    auto view = TemporalView {Model {}, options};
    auto image = view.renderFrame();
    check(image.isValid());
    if (!image.isValid())
        return;

    check(view.renderer.autoExposure().hasResult());
    check(view.renderer.autoExposure().getNumLevels() == 4, "64, 16, 4, 1");

    auto key = linearToSrgb(0.18f);
    check(isNear(centreOf(image), {key, key, key}, 2.5f / 255.f),
          eacp::Strings::format("{:.4f} for {:.4f}", centreOf(image).r, key));

    view.options.clearColor = {0.5f, 0.5f, 0.5f, 1.f};
    auto brighter = view.renderFrame();

    auto settings = options.autoExposure;
    auto adapted = Blocks::adaptLuminance(0.05f, 0.5f, settings);
    auto expected = linearToSrgb(std::min(0.5f * 0.18f / adapted, 1.f));
    check(
        isNear(centreOf(brighter), {expected, expected, expected}, 2.5f / 255.f),
        eacp::Strings::format("one frame after the light came up: {:.4f} for {:.4f}",
                              centreOf(brighter).r,
                              expected));

    view.options.autoExposure.enabled = false;
    auto manual = view.renderFrame();
    auto plain = linearToSrgb(0.5f);
    check(isNear(centreOf(manual), {plain, plain, plain}, 2.5f / 255.f));
    check(!view.renderer.autoExposure().hasResult());
};

auto tGradingOnScreen = test("Grading/theTonemapGradesAsTheReferenceDoes") = []
{
    if (!Device::shared().isValid())
        return;

    auto options = flatOptions();
    options.clearColor = {0.2f, 0.3f, 0.1f, 1.f};

    auto view = TemporalView {Model {}, options};
    auto plain = view.renderFrame();
    auto displayed =
        Vec3 {linearToSrgb(0.2f), linearToSrgb(0.3f), linearToSrgb(0.1f)};
    check(isNear(centreOf(plain), displayed, 2.f / 255.f), "ungraded");

    auto grading = Blocks::ColourGradingSettings {};
    grading.enabled = true;
    grading.lift = {0.05f, 0.f, 0.02f};
    grading.gamma = {1.2f, 1.f, 0.9f};
    grading.gain = {0.9f, 1.1f, 1.f};
    grading.saturation = 0.7f;
    grading.contrast = 1.2f;
    view.options.colourGrading = grading;
    auto graded = view.renderFrame();

    auto expected = Blocks::gradeColour(displayed, grading);
    check(isNear(centreOf(graded), expected, 2.5f / 255.f),
          eacp::Strings::format(
              "({:.3f}, {:.3f}, {:.3f}) for ({:.3f}, {:.3f}, {:.3f})",
              centreOf(graded).r,
              centreOf(graded).g,
              centreOf(graded).b,
              expected.x,
              expected.y,
              expected.z));
};

auto tFogOnSurfaces = test("Fog/surfacesFadeIntoTheFogWithDistance") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = TemporalView {rolledQuadModel(flatMaterial()), flatOptions()};
    auto plain = view.renderFrame();
    auto grey = linearToSrgb(0.8f);
    check(isNear(centreOf(plain), {grey, grey, grey}, 2.5f / 255.f));

    auto fog = Blocks::FogSettings {};
    fog.haze.colour = {0.1f, 0.4f, 0.9f};
    fog.haze.start = 0.f;
    fog.haze.density = 0.3f;
    fog.haze.heightFalloff = 0.f;
    fog.sunFromLight = false;

    view.options.fog = fog;
    auto disabled = view.renderFrame();
    auto plainCentre = centreOf(plain);
    check(isNear(centreOf(disabled),
                 {plainCentre.r, plainCentre.g, plainCentre.b},
                 0.f),
          "disabled fog changes nothing");

    view.options.fog.enabled = true;
    auto fogged = view.renderFrame();
    saveForInspection(fogged, "FoggedQuad");

    auto amount = 1.f - std::exp(-fog.haze.density * view.camera.distance);
    auto linear = lerp(Vec3 {0.8f, 0.8f, 0.8f}, fog.haze.colour, amount);
    auto expected = Vec3 {
        linearToSrgb(linear.x), linearToSrgb(linear.y), linearToSrgb(linear.z)};
    check(isNear(centreOf(fogged), expected, 3.f / 255.f),
          eacp::Strings::format(
              "({:.3f}, {:.3f}, {:.3f}) for ({:.3f}, {:.3f}, {:.3f})",
              centreOf(fogged).r,
              centreOf(fogged).g,
              centreOf(fogged).b,
              expected.x,
              expected.y,
              expected.z));

    view.options.fog.haze.density = 20.f;
    auto dense = view.renderFrame();
    auto fogOnScreen =
        Vec3 {linearToSrgb(0.1f), linearToSrgb(0.4f), linearToSrgb(0.9f)};
    check(isNear(centreOf(dense), fogOnScreen, 3.f / 255.f),
          "far enough in, only the fog is seen");
};

namespace UpscalingRenderTests
{
namespace
{
enum class UpscalePath
{
    fallback,
    native
};

// Forces eacp's fallback upscaler, or lifts it, while it lives.
struct ForcedUpscalePath final
{
    explicit ForcedUpscalePath(UpscalePath path)
        : wasForced(Device::shared().isUpscalerFallbackForced())
    {
        Device::shared().setUpscalerFallback(path == UpscalePath::fallback);
    }

    ~ForcedUpscalePath() { Device::shared().setUpscalerFallback(wasForced); }

    bool wasForced;
};

bool canUpscale(UpscalePath path)
{
    return Device::shared().isValid()
           && (path == UpscalePath::fallback
               || Device::shared().supportsNativeUpscaling());
}

std::string nameOf(UpscalePath path)
{
    return path == UpscalePath::fallback ? "Fallback" : "Native";
}

RenderOptions atHalfScale(RenderOptions options)
{
    options.renderScale = 0.5f;
    return options;
}

float meanBrightnessError(const Image& a, const Image& b)
{
    auto total = 0.f;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            total += std::abs(brightnessOf(a.at(x, y)) - brightnessOf(b.at(x, y)));

    return total / static_cast<float>(std::max(a.width() * a.height(), 1));
}

float bilinearBrightness(const Image& image, float x, float y)
{
    auto at = [&](int px, int py)
    {
        return brightnessOf(image.at(std::clamp(px, 0, image.width() - 1),
                                     std::clamp(py, 0, image.height() - 1)));
    };

    auto left = static_cast<int>(std::floor(x));
    auto top = static_cast<int>(std::floor(y));
    auto fx = x - static_cast<float>(left);
    auto fy = y - static_cast<float>(top);
    auto upper = at(left, top) * (1.f - fx) + at(left + 1, top) * fx;
    auto lower = at(left, top + 1) * (1.f - fx) + at(left + 1, top + 1) * fx;
    return upper * (1.f - fy) + lower * fy;
}

// The mean error against reference of small stretched to its size bilinearly.
float stretchedError(const Image& small, const Image& reference)
{
    auto scale =
        static_cast<float>(small.width()) / static_cast<float>(reference.width());
    auto total = 0.f;

    for (int y = 0; y < reference.height(); ++y)
        for (int x = 0; x < reference.width(); ++x)
        {
            auto sx = (static_cast<float>(x) + 0.5f) * scale - 0.5f;
            auto sy = (static_cast<float>(y) + 0.5f) * scale - 0.5f;
            total += std::abs(bilinearBrightness(small, sx, sy)
                              - brightnessOf(reference.at(x, y)));
        }

    return total
           / static_cast<float>(std::max(reference.width() * reference.height(), 1));
}
} // namespace
} // namespace UpscalingRenderTests

using namespace UpscalingRenderTests;

auto tUpscalingConverges =
    test("Upscaling/halfScaleConvergesToTheFullResolutionImage") = []
{
    auto model = rolledQuadModel(flatMaterial(), 0.3f);

    for (auto path: {UpscalePath::fallback, UpscalePath::native})
    {
        if (!canUpscale(path))
            continue;

        auto forced = ForcedUpscalePath {path};
        auto referenceView = TemporalView {model, withTemporal(flatOptions())};
        auto reference = referenceView.renderFrames(24);
        auto upscaledView = TemporalView {model, atHalfScale(flatOptions())};
        auto upscaled = upscaledView.renderFrames(24);
        auto halfView = TemporalView {model, flatOptions()};
        halfView.size = temporalViewSize / 2;
        auto half = halfView.renderFrame();

        check(reference.isValid() && upscaled.isValid() && half.isValid());
        if (!reference.isValid() || !upscaled.isValid() || !half.isValid())
            return;

        saveForInspection(upscaled, "UpscaledHalfScale" + nameOf(path));

        check(upscaled.width() == reference.width()
                  && upscaled.height() == reference.height(),
              "the upscaled image is the output's size");

        const auto& upscaling = upscaledView.renderer.temporalUpscaling();
        check(upscaling.getResult() != nullptr);
        check(upscaling.getInputSize()
              == Blocks::UpscaleSize {temporalViewSize / 2, temporalViewSize / 2});
        check(upscaling.isNative() == (path == UpscalePath::native));
        check(upscaledView.renderer.temporalAntialiasing().getResult() == nullptr,
              "upscaling takes temporal antialiasing's place");

        auto error = meanBrightnessError(upscaled, reference);
        auto stretched = stretchedError(half, reference);
        check(error < 0.01f && error < stretched,
              eacp::Strings::format("{}: mean error {:.4f}, stretched {:.4f}",
                                    nameOf(path),
                                    error,
                                    stretched));
    }
};

auto tUpscalingMultisampled =
    test("Upscaling/takesMultisamplingsPlaceUntilFullScale") = []
{
    auto model = rolledQuadModel(flatMaterial(), 0.3f);
    auto multisampled = flatOptions();
    multisampled.sampleCount = 4;

    for (auto path: {UpscalePath::fallback, UpscalePath::native})
    {
        if (!canUpscale(path))
            continue;

        auto forced = ForcedUpscalePath {path};
        auto view = TemporalView {model, multisampled};
        auto reference = view.renderFrame();
        auto fullSamples = view.renderer.hdrSampleCount();

        view.options = atHalfScale(multisampled);
        auto upscaled = view.renderFrames(24);

        check(reference.isValid() && upscaled.isValid());
        if (!reference.isValid() || !upscaled.isValid())
            return;

        saveForInspection(upscaled, "UpscaledMultisampled" + nameOf(path));

        check(view.renderer.hdrSampleCount() == 1,
              "the upscaled scene is single-sampled");
        check(view.renderer.temporalUpscaling().getResult() != nullptr);

        auto error = meanBrightnessError(upscaled, reference);
        check(error < 0.01f,
              eacp::Strings::format("{}: mean error {:.4f}", nameOf(path), error));

        view.options = multisampled;
        auto restored = view.renderFrame();
        check(view.renderer.hdrSampleCount() == fullSamples,
              "full scale restores the app's MSAA");
        check(meanBrightnessError(restored, reference) == 0.f, "and its picture");
    }
};

auto tUpscalingEverything =
    test("Upscaling/drawsWithTracingShaftsAndDepthOfField") = []
{
    if (!drawsLargeShaders())
        return;

    auto material = flatMaterial();
    material.unlit = false;

    auto options = atHalfScale(flatOptions());
    options.environmentIntensity = 1.f;
    options.shadows.enabled = true;
    options.rtReflections = true;
    options.rtShadows = true;
    options.rtAo = true;
    options.lightShafts.enabled = true;
    options.depthOfField.enabled = true;
    options.bloom.enabled = true;

    auto view = TemporalView {rolledQuadModel(material, 0.2f), options};
    auto image = view.renderFrames(6);

    check(image.isValid());
    if (!image.isValid())
        return;

    saveForInspection(image, "UpscaledEverythingOn");

    check(image.width() == temporalViewSize);
    check(view.renderer.temporalUpscaling().getResult() != nullptr);
    check(view.renderer.depthOfField().getResult() != nullptr);

    const auto* motion = view.renderer.gBuffer().getMotion();
    check(motion != nullptr && motion->width() == temporalViewSize / 2,
          "the G-buffer is drawn at the input size");

    auto centre = brightnessOf(centreOf(image));
    check(std::isfinite(centre) && centre > 0.02f,
          eacp::Strings::format("centre brightness {:.3f}", centre));

    view.options = withTemporal(view.options);
    view.options.renderScale = 1.f;
    view.renderFrames(2);
    check(view.renderer.temporalUpscaling().getResult() == nullptr,
          "full scale drops the upscaler");
    check(view.renderer.temporalAntialiasing().getResult() != nullptr);
};
