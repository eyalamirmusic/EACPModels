#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace RenderTestHelpers;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::countPixels;
using eacp::Testing::isNearColor;

namespace
{
constexpr auto frameSize = 160;
constexpr auto boundsMarginPixels = 3;

// "Pulse", which drives all eight targets at once: "Individuals", the first
// clip, happens to rest at its quarter points.
constexpr auto morphStressPulse = 2;

RenderOptions unlitOnBlack()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.unlit = true;
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

struct PosedModelView final : GPUView
{
    PosedModelView(const Model& model, const OrbitCamera& cameraToUse)
        : gpuModel(GpuModel::upload(model))
        , camera(cameraToUse)
        , options(unlitOnBlack())
    {
        setSampleCount(1);
    }

    void render(Frame& frame) override
    {
        auto deformation = posed.deformation();
        renderer.render(frame, gpuModel, camera, options, deformation);
    }

    Image renderPose(const Model& model, const Pose& pose)
    {
        posed.update(model, pose);
        setBounds({0.f,
                   0.f,
                   static_cast<float>(frameSize),
                   static_cast<float>(frameSize)});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    PoseDeformation posed;
};

struct ScreenRect
{
    float minX = 1e9f;
    float minY = 1e9f;
    float maxX = -1e9f;
    float maxY = -1e9f;

    bool contains(int x, int y, float margin) const
    {
        auto px = static_cast<float>(x);
        auto py = static_cast<float>(y);
        return px >= minX - margin && px <= maxX + margin && py >= minY - margin
               && py <= maxY + margin;
    }
};

ScreenRect projectedRect(const Bounds& bounds, const OrbitCamera& camera)
{
    auto rect = ScreenRect {};
    auto extent = static_cast<float>(frameSize);
    auto viewProjection = camera.viewProjectionMatrix(1.f);

    for (int corner = 0; corner < 8; ++corner)
    {
        auto clip = viewProjection
                    * Vec4 {corner & 1 ? bounds.maximum.x : bounds.minimum.x,
                            corner & 2 ? bounds.maximum.y : bounds.minimum.y,
                            corner & 4 ? bounds.maximum.z : bounds.minimum.z,
                            1.f};
        auto x = (clip.x / clip.w * 0.5f + 0.5f) * extent;
        auto y = (0.5f - clip.y / clip.w * 0.5f) * extent;
        rect.minX = std::min(rect.minX, x);
        rect.minY = std::min(rect.minY, y);
        rect.maxX = std::max(rect.maxX, x);
        rect.maxY = std::max(rect.maxY, y);
    }

    return rect;
}

int litPixelsOutside(const Image& image, const ScreenRect& rect)
{
    auto outside = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (isLitPixel(image.at(x, y))
                && !rect.contains(x, y, static_cast<float>(boundsMarginPixels)))
                ++outside;

    return outside;
}

int visiblyChangedPixels(const Image& a, const Image& b)
{
    auto changed = 0;

    for (int y = 0; y < std::min(a.height(), b.height()); ++y)
        for (int x = 0; x < std::min(a.width(), b.width()); ++x)
            if (!isNearColor(a.at(x, y), b.at(x, y), 0.1f))
                ++changed;

    return changed;
}

std::optional<Model> loadModel(const FilePath& path)
{
    auto result = importGltf(path);
    check(result.model.has_value(), result.error);
    return result.model;
}

// Renders a clip at a quarter, half and three quarters of its length: every
// frame keeps its lit pixels inside the pose's projected CPU bounds, and at
// least one differs from the rest pose by minimumChanged pixels.
void checkModelAnimates(const FilePath& path, int minimumChanged, int clipIndex = 0)
{
    if (!Device::shared().isValid())
        return;

    auto model = loadModel(path);
    if (!model)
        return;

    auto fileName = path.fileName();

    check(clipIndex < model->animations.size(), std::string {fileName});
    if (clipIndex >= model->animations.size())
        return;

    auto camera = OrbitCamera {};
    camera.frame(animationBounds(*model, clipIndex));
    camera.yaw = 0.6f;
    camera.pitch = 0.15f;

    auto view = PosedModelView {*model, camera};
    auto restModelPose = restPose(*model);
    auto rest = view.renderPose(*model, restModelPose);
    check(rest.isValid());
    if (!rest.isValid())
        return;

    auto restOutside = litPixelsOutside(
        rest, projectedRect(posedBounds(*model, restModelPose), camera));
    check(countPixels(rest, isLitPixel) > 0);
    check(restOutside == 0, std::to_string(restOutside));

    const auto& clip = model->animations[clipIndex];
    auto duration = animationDuration(clip);
    auto mostChanged = 0;

    for (int quarter = 1; quarter <= 3; ++quarter)
    {
        auto time = duration * 0.25f * static_cast<float>(quarter);
        auto pose = animatedPose(*model, clip, time);
        auto image = view.renderPose(*model, pose);
        check(image.isValid());
        if (!image.isValid())
            return;

        auto outside = litPixelsOutside(
            image, projectedRect(posedBounds(*model, pose), camera));
        check(outside == 0,
              std::string {fileName} + " t=" + std::to_string(time) + " outside "
                  + std::to_string(outside));
        check(countPixels(image, isLitPixel) > 0);
        mostChanged = std::max(mostChanged, visiblyChangedPixels(rest, image));
    }

    check(mostChanged >= minimumChanged,
          std::string {fileName} + " changed " + std::to_string(mostChanged));
}

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
void checkSampleAnimates(std::string_view fileName,
                         int minimumChanged,
                         int clipIndex = 0)
{
    checkModelAnimates(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / fileName,
                       minimumChanged,
                       clipIndex);
}
#endif

struct OverlayView final : GPUView
{
    OverlayView() { setSampleCount(1); }

    void render(Frame& frame) override
    {
        auto pass = frame.beginPass();
        auto options = SkeletonOverlayOptions {};
        options.colorFormat = eacp::GPU::pixelFormatFor(frame.drawableFormat());
        options.opacity = 1.f;
        overlay.draw(pass, bones, joints, camera.viewProjectionMatrix(1.f), options);
    }

    SkeletonOverlay overlay;
    OrbitCamera camera;
    Vector<BoneSegment> bones;
    Vector<Vec3> joints;
};
} // namespace

auto tSkeletonOverlayDrawsBones =
    test("AnimatedRender/skeletonOverlayDrawsBones") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = OverlayView {};
    view.camera.yaw = 0.f;
    view.camera.pitch = 0.f;
    view.camera.distance = 3.f;
    view.bones.add(BoneSegment {{-0.5f, 0.f, 0.f}, {0.5f, 0.f, 0.f}});
    view.joints.add(Vec3 {0.f, 0.8f, 0.f});
    view.setBounds(
        {0.f, 0.f, static_cast<float>(frameSize), static_cast<float>(frameSize)});

    auto image = view.renderToImage(1.f);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto centre = frameSize / 2;
    auto bone = SkeletonOverlayOptions {}.boneColour;
    auto boneColour = Color {bone.x, bone.y, bone.z, 1.f};
    check(isNearColor(image.at(centre, centre), boneColour, 0.05f));
    check(!isLitPixel(image.at(centre, centre + 20)));
    check(!isLitPixel(image.at(2, centre)));

    auto lit = countPixels(image, isLitPixel);
    check(lit > 60 && lit < 2000, std::to_string(lit));
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
auto tFoxAnimates = test("AnimatedRender/foxAnimatesInsideItsBounds") = []
{ checkSampleAnimates("Fox.glb", 200); };

auto tCesiumManAnimates =
    test("AnimatedRender/cesiumManAnimatesInsideItsBounds") = []
{ checkSampleAnimates("CesiumMan.glb", 200); };

auto tRiggedSimpleAnimates = test("AnimatedRender/riggedSimpleAnimates") = []
{ checkSampleAnimates("RiggedSimple.glb", 100); };

auto tSimpleSkinAnimates = test("AnimatedRender/simpleSkinAnimates") = []
{ checkSampleAnimates("SimpleSkin.gltf", 100); };

auto tMorphCubeAnimates = test("AnimatedRender/animatedMorphCubeAnimates") = []
{ checkSampleAnimates("AnimatedMorphCube.glb", 100); };

auto tMorphStressAnimates = test("AnimatedRender/morphStressTestAnimates") = []
{ checkSampleAnimates("MorphStressTest.glb", 50, morphStressPulse); };
#endif

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
auto tTwoBoneRigAnimates = test("AnimatedRender/twoBoneRigAnimates") = []
{
    checkModelAnimates(FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "TwoBoneRig.glb",
                       100);
};
#endif
