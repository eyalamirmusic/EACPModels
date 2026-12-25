#include "GoldenScenes.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Turning ray tracing on and off in a renderer that is drawing: at once, and
// after the wait a device that builds pipelines in the background needs.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Image;

namespace TracingSwitchTests
{
namespace
{
using RenderTestHelpers::imageSize;

constexpr auto switchSettleFrames = 4;
constexpr auto longestWait = 200;

RenderOptions tracing(RenderOptions options, bool on)
{
    setRayTracedLighting(options, on);
    return options;
}

Model groundAndCubeHalfBehindGlass()
{
    auto glass = Material {};
    glass.roughnessFactor = 0.f;
    glass.metallicFactor = 0.f;
    glass.transmission = TransmissionLayer {1.f};

    auto primitive = Primitive {};
    appendParallelogram(
        primitive, {-1.5f, 0.f, 1.2f}, {1.5f, 0.f, 0.f}, {0.f, 1.5f, 0.f});

    auto model = makeGroundAndCube();
    model.materials.add(glass);
    primitive.materialIndex = model.materials.size() - 1;

    auto mesh = Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);

    auto node = Node {};
    node.meshIndex = model.meshes.size() - 1;
    model.nodes.add(node);
    return model;
}

SceneCamera raisedCamera()
{
    auto orbit = OrbitCamera {};
    orbit.target = {0.f, 0.5f, 0.f};
    orbit.yaw = 0.f;
    orbit.pitch = 0.25f;
    orbit.distance = 5.f;
    orbit.nearPlane = 0.05f;
    orbit.farPlane = 50.f;
    return orbit.sceneCamera();
}

OwningPointer<ModelImageView> makeView(const RenderOptions& options, bool waits)
{
    auto view = makeOwned<ModelImageView>(
        GpuModel::upload(groundAndCubeHalfBehindGlass()), raisedCamera(), options);
    view->renderer.setEnvironment(EnvironmentLighting::neutral());
    view->renderer.setWaitsForRayTracing(waits);
    return view;
}

Image drawFrames(ModelImageView& view, int frames = switchSettleFrames)
{
    auto image = Image {};

    for (int frame = 0; frame < frames; ++frame)
        image = view.renderImage(imageSize, imageSize);

    return image;
}

// Draws until the next frame shows the options, and says how many it took.
int waitForSwitch(ModelImageView& view)
{
    auto frames = 0;

    while (frames < longestWait
           && view.renderer.drawsRayTracing(view.options)
                  != view.options.anyRayTracing())
    {
        drawFrames(view, 1);
        ++frames;
    }

    return frames;
}

bool looksAlike(const Image& a, const Image& b)
{
    auto tolerance = ImageTolerance {};
    tolerance.meanError = 0.1f;
    tolerance.maxError = 32;
    return compareImages(a, b, tolerance.pixelThreshold).passes(tolerance);
}

// Without a G-buffer until ray tracing needs one, and with one all along.
Vector<RenderOptions> sceneOptions()
{
    auto plain = GoldenScenes::shadowOptions(true);
    auto withGBuffer = plain;
    withGBuffer.gBuffer = true;
    return {plain, withGBuffer};
}

void checkSwitch(RenderOptions from, RenderOptions to, bool waits)
{
    auto reference = makeView(to, waits);
    auto wanted = drawFrames(*reference);

    auto view = makeView(from, waits);
    drawFrames(*view);
    view->options = to;

    auto frames = waitForSwitch(*view);
    check(waits ? frames > 0 : frames == 0, "waits only when it should");
    check(frames < longestWait, "the wait ends");
    check(looksAlike(drawFrames(*view), wanted),
          "the picture is that of a renderer that started so");
}

// As the Vault does: its probe stands in for ray tracing.
RenderOptions tracingOrProbe(bool traces)
{
    auto options = tracing(GoldenScenes::shadowOptions(true), traces);
    options.environmentIntensity = 1.f;
    options.reflectionProbe = !traces;
    return options;
}

ReflectionProbeSettings sceneProbe()
{
    return {.position = {0.f, 1.6f, 0.9f}, .size = 32, .levels = 4};
}

OwningPointer<ModelImageView> makeProbedView(bool traces, bool waits)
{
    auto view = makeView(tracingOrProbe(traces), waits);
    view->renderer.setReflectionProbe(sceneProbe());
    return view;
}

Vector<float> readProbe(const Renderer& renderer)
{
    auto values = Vector<float> {};
    const auto* probe = renderer.reflectionProbe();

    if (probe == nullptr)
        return values;

    const auto& cube = probe->specularCube();

    for (int level = 0; level < cube.mipLevels(); ++level)
    {
        auto size = GPU::mipExtent(cube.width(), level);
        auto halves = Vector<std::uint16_t> {};
        halves.resize(size * size * 4);

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            cube.readSubresource(GPU::TextureRegion::wholeLevel(level, face),
                                 halves.data());

            for (auto half: halves)
                values.add(GPU::halfToFloat(half));
        }
    }

    return values;
}

float largestValueDifference(const Vector<float>& a, const Vector<float>& b)
{
    auto largest = 0.f;

    for (int i = 0; i < a.size(); ++i)
        largest = std::max(largest, std::abs(a[i] - b[i]));

    return largest;
}

void checkProbeOfUntracedStart(const ModelImageView& view, const Model& model)
{
    auto reference = makeProbedView(false, false);
    reference->gpuModel = GpuModel::upload(model);
    drawFrames(*reference, 1);

    auto wanted = readProbe(reference->renderer);
    auto captured = readProbe(view.renderer);
    check(!wanted.empty() && captured.size() == wanted.size(), "both are captured");

    if (captured.size() == wanted.size())
        check(largestValueDifference(captured, wanted) < 0.002f,
              "the probe is that of an untraced start");
}

// Up to the middle of a capture, which draws the traced picture meanwhile.
OwningPointer<ModelImageView> makeCapturingView()
{
    auto view = makeProbedView(true, true);
    drawFrames(*view);
    view->options = tracingOrProbe(false);
    drawFrames(*view, 4);
    check(view->renderer.drawsRayTracing(view->options), "still as before");
    check(view->renderer.reflectionProbe() == nullptr, "not captured yet");
    return view;
}

void checkCaptureFinishes(ModelImageView& view,
                          const Model& model = groundAndCubeHalfBehindGlass())
{
    check(waitForSwitch(view) < longestWait, "the wait ends");
    check(view.renderer.reflectionProbe() != nullptr, "with the probe captured");
    drawFrames(view, 1);
    checkProbeOfUntracedStart(view, model);
}
} // namespace
} // namespace TracingSwitchTests

using namespace TracingSwitchTests;

auto tSwitchAtOnce = test("TracingSwitch/showsAtOnceWithoutWaiting") = []
{
    auto change = TracingSwitch {false};
    auto off = tracing({}, false);
    auto on = tracing({}, true);

    check(!change.isWaiting(off));
    check(!change.show(off), "the first frame ends no wait");
    check(!change.isWaiting(on));
    check(!change.show(on));
};

auto tSwitchWaits = test("TracingSwitch/waitsUntilReady") = []
{
    auto change = TracingSwitch {true};
    auto off = tracing({}, false);
    auto on = tracing({}, true);

    check(!change.isWaiting(on), "the first frame shows what it is given");
    change.show(off);
    check(!change.isWaiting(off));
    check(change.isWaiting(on));
    check(!change.getShown().isOn());

    change.setTracingReady();
    check(change.isTracingReady());
    check(change.isWaiting(on), "the pipelines are still to come");

    change.setReady(true);
    check(!change.isWaiting(on));
    check(change.show(on), "a wait ended");
    check(change.getShown().isOn());
    check(change.isWaiting(off), "and the way back is a wait of its own");
};

auto tSwitchBack = test("TracingSwitch/switchingBackGivesTheWaitUp") = []
{
    auto change = TracingSwitch {true};
    auto off = tracing({}, false);
    auto on = tracing({}, true);
    change.show(off);
    change.setTracingReady();
    change.setReady(true);

    check(!change.isWaiting(off));
    check(!change.show(off), "no wait ended");
    check(change.isWaiting(on), "the next one starts again");
    check(!change.isTracingReady());
};

auto tSwitchHolds = test("TracingSwitch/holdsWhatChangesWithIt") = []
{
    auto change = TracingSwitch {true};
    auto off = tracing({}, false);
    off.sampleCount = 4;
    off.sampleShading = true;
    off.temporalAntialiasing.enabled = false;
    off.reflectionProbe = true;
    change.show(off);

    auto held = tracing({}, true);
    held.sampleCount = 1;
    held.sampleShading = false;
    held.temporalAntialiasing.enabled = true;
    held.reflectionProbe = false;
    held.exposure = 2.f;
    change.getShown().applyTo(held);

    check(!held.anyRayTracing());
    check(held.sampleCount == 4 && held.sampleShading);
    check(!held.temporalAntialiasing.enabled && held.reflectionProbe);
    check(held.exposure == 2.f, "the rest changes at once");
};

auto tSwitchPicture = test("TracingSwitch/endsAtThePictureOfAFreshRenderer") = []
{
    if (!drawsLargeShaders())
        return;

    for (const auto& options: sceneOptions())
    {
        for (auto waits: {false, true})
        {
            checkSwitch(tracing(options, false), tracing(options, true), waits);
            checkSwitch(tracing(options, true), tracing(options, false), waits);
        }
    }
};

auto tSwitchAntialiasing =
    test("TracingSwitch/changesTheSampleCountWithRayTracing") = []
{
    if (!drawsLargeShaders())
        return;

    auto off = tracing(GoldenScenes::shadowOptions(true), false);
    off.sampleCount = 4;
    auto on = tracing(off, true);
    on.sampleCount = 1;

    checkSwitch(off, on, true);
    checkSwitch(on, off, true);
};

auto tSwitchWaitingPicture = test("TracingSwitch/drawsAsBeforeWhileWaiting") = []
{
    if (!drawsLargeShaders())
        return;

    for (const auto& options: sceneOptions())
    {
        auto view = makeView(tracing(options, false), true);
        auto before = drawFrames(*view);
        auto draws = view->renderer.lastSceneDraws().draws;
        view->options = tracing(options, true);
        check(!view->renderer.drawsRayTracing(view->options));
        check(looksAlike(drawFrames(*view, 1), before));
        check(view->renderer.lastSceneDraws().draws == draws, "nothing is missing");
    }
};

auto tSwitchWaitingSamples =
    test("TracingSwitch/keepsTheSampleCountWhileWaiting") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto options: sceneOptions())
    {
        options.sampleCount = 4;
        auto view = makeView(tracing(options, false), true);
        auto before = drawFrames(*view);
        auto samples = view->renderer.hdrSampleCount();

        view->options = tracing(options, true);
        view->options.sampleCount = 1;
        auto waited = 0;

        while (waited < longestWait
               && !view->renderer.drawsRayTracing(view->options))
        {
            check(looksAlike(drawFrames(*view, 1), before), "the picture before");
            check(view->renderer.hdrSampleCount() == samples);
            ++waited;
        }

        check(waited > 0 && waited < longestWait, "there is a wait, and it ends");
    }
};

auto tSwitchBackPicture = test("TracingSwitch/switchesBackWhileWaiting") = []
{
    if (!drawsLargeShaders())
        return;

    for (const auto& options: sceneOptions())
    {
        auto off = tracing(options, false);
        auto on = tracing(options, true);
        auto traced = drawFrames(*makeView(on, true));

        auto view = makeView(off, true);
        auto before = drawFrames(*view);
        view->options = on;
        drawFrames(*view, 1);
        view->options = off;
        check(looksAlike(drawFrames(*view, 2), before), "back as it was");

        view->options = on;
        check(waitForSwitch(*view) < longestWait);
        check(looksAlike(drawFrames(*view), traced), "and on after all");
    }
};

auto tSwitchProbe = test("TracingSwitch/capturesTheProbeOfAnUntracedStart") = []
{
    if (!drawsLargeShaders())
        return;

    auto wanted = drawFrames(*makeProbedView(false, false));

    for (auto waits: {false, true})
    {
        auto view = makeProbedView(true, waits);
        drawFrames(*view);
        view->options = tracingOrProbe(false);
        auto frames = waitForSwitch(*view);
        check(waits ? frames > cubeFaceCount : frames == 0,
              "a wait takes a face a frame");
        drawFrames(*view, 1);
        checkProbeOfUntracedStart(*view, groundAndCubeHalfBehindGlass());

        const auto* probe = view->renderer.reflectionProbe();
        check(probe != nullptr && probe->captureCount() == 1, "in one capture");
        check(looksAlike(drawFrames(*view), wanted));
        check(probe != nullptr && !probe->holdsCaptureTargets());
    }
};

auto tSwitchProbeMeanwhile =
    test("TracingSwitch/drawsAsBeforeWhileCapturingTheProbe") = []
{
    if (!drawsLargeShaders())
        return;

    auto before = drawFrames(*makeProbedView(true, true));
    auto view = makeCapturingView();
    check(looksAlike(drawFrames(*view, 1), before));

    view->options = tracingOrProbe(true);
    check(looksAlike(drawFrames(*view, 2), before), "back as it was");
    check(view->renderer.reflectionProbe() == nullptr, "the capture is given up");

    view->options = tracingOrProbe(false);
    checkCaptureFinishes(*view);
};

auto tSwitchProbeResize = test("TracingSwitch/capturesTheProbeWhileResized") = []
{
    if (!drawsLargeShaders())
        return;

    auto view = makeCapturingView();
    view->renderImage(96, 64);
    checkCaptureFinishes(*view);
};

auto tSwitchProbeModel =
    test("TracingSwitch/capturesTheModelLoadedDuringACapture") = []
{
    if (!drawsLargeShaders())
        return;

    auto other = groundAndCubeHalfBehindGlass();
    other.materials[0].baseColourFactor = {0.9f, 0.2f, 0.1f, 1.f};

    auto view = makeCapturingView();
    view->gpuModel = GpuModel::upload(other);
    checkCaptureFinishes(*view, other);
};
