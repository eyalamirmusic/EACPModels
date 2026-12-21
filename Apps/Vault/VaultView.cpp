#include "VaultView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <utility>

namespace VaultDemo
{
namespace
{
int exhibitForKey(std::uint16_t keyCode)
{
    using namespace Graphics::KeyCode;

    constexpr auto keys =
        Array<std::uint16_t, 6> {Num1, Num2, Num3, Num4, Num5, Num6};

    for (int i = 0; i < static_cast<int>(keys.size()); ++i)
        if (keys[i] == keyCode)
            return i;

    return -1;
}

// The mouse moves the orbit camera a third as far as the library's default,
// and never closer than a margin to the room's walls, floor and ceiling:
// Assets/src/Vault.py's ROOM_HALF_X, ROOM_HALF_Y and ROOM_HEIGHT, with
// glTF's Y up.
constexpr auto vaultOrbitSensitivity = 0.35f;
constexpr auto vaultWallMargin = 0.25f;

Bounds vaultRoom()
{
    auto room = Bounds {};
    room.include(Vec3 {-4.f, 0.f, -3.2f});
    room.include(Vec3 {4.f, 3.6f, 3.2f});
    return insetBounds(room, vaultWallMargin);
}

const char* onOff(bool on)
{
    return on ? "on" : "off";
}
} // namespace

VaultView::VaultView(const std::optional<FilePath>& file,
                     VaultQuality qualityToUse,
                     const BenchSettings& benchSettings)
    : quality(qualityToUse)
    , options(makeVaultOptions(qualityToUse))
    , bench(benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    renderer.setEnvironment(makeVaultEnvironment());

    navigation.sensitivity = vaultOrbitSensitivity;

    if (!file)
        navigation.room = vaultRoom();

    auto loaded = file ? loadScene(importModel(*file), file->fileName())
                       : loadScene(importVault(), "Vault.glb");

    if (!loaded)
    {
        Console::print(Strings::format("Vault: {}", error));
        vault.setModel(makeMaterialGrid());
        navigation.room.reset();
        camera.reset(vault.getModel(), vault.getGpuModel().bounds);
        sceneName = "Material grid (the vault did not load)";
    }

    // Temporal antialiasing settles over frames and auto-exposure adapts
    // over time, so the view draws continuously even while paused.
    setContinuous(true);
    applyBenchSettings(benchSettings);
}

void VaultView::applyBenchSettings(const BenchSettings& benchToApply)
{
    fixedRenderScale =
        benchToApply.autoScale ? std::nullopt : benchToApply.renderScale;
    wantsFullScreen = benchToApply.fullScreen;

    if (benchToApply.noUpscale)
    {
        fixedRenderScale = 1.f;
        options.upscaling.enabled = false;
    }

    if (benchToApply.upscalerFallback)
        GPU::Device::shared().setUpscalerFallback(true);

    if (benchToApply.noRayTracing)
        setRayTracing(false);

    if (benchToApply.noLightShafts)
        options.lightShafts.enabled = false;

    if (benchToApply.noDepthOfField)
        wantsDepthOfField = false;

    if (benchToApply.noBloom)
        options.bloom.enabled = false;

    if (benchToApply.noTemporalAntialiasing)
        options.temporalAntialiasing.enabled = false;

    if (benchToApply.noShadows)
        options.shadows.enabled = false;

    if (benchToApply.noAutoExposure)
        options.autoExposure.enabled = false;
}

bool VaultView::loadScene(ImportResult result, const std::string& name)
{
    if (!result.model)
    {
        error = Strings::format("failed to load {}: {}", name, result.error);
        return false;
    }

    error.clear();
    sceneName = name;
    vault.setModel(std::move(*result.model));

    if (vault.hasAnimations())
    {
        vault.getPlayer().setLooping(true);
        vault.getPlayer().play(0);
        vault.refreshPose();
    }

    camera.reset(vault.getModel(), vault.getGpuModel().bounds);
    keepWithinLimits(camera.orbit, navigation);
    cut();

    const auto& lights = vault.getGpuModel().lights;
    Console::print(
        Strings::format("Vault: {} with {} light(s), {} clip(s){}, {} quality",
                        sceneName,
                        lights.size(),
                        vault.clipCount(),
                        camera.hasSceneCamera() ? " and a camera" : "",
                        qualityName(quality)));

    updateTitle();
    repaint();
    return true;
}

bool VaultView::isLoaded() const
{
    return error.empty();
}

const std::string& VaultView::loadError() const
{
    return error;
}

bool VaultView::hasFlyThrough() const
{
    return camera.hasSceneCamera() && vault.hasAnimations();
}

float VaultView::loopDuration() const
{
    return vault.hasAnimations() ? vault.getPlayer().getClipDuration(0) : 0.f;
}

float VaultView::loopTime() const
{
    return vault.hasAnimations() ? vault.getPlayer().getTime() : 0.f;
}

bool VaultView::showExhibit(int index)
{
    const auto& exhibits = vaultExhibits();

    if (index < 0 || index >= exhibits.size())
        return false;

    auto closeUp =
        exhibitCamera(vault.getModel(), vault.nodeWorlds(), exhibits[index]);

    if (!closeUp)
        return false;

    camera.stopFollowing();
    camera.orbit = *closeUp;
    keepWithinLimits(camera.orbit, navigation);
    cut();
    updateTitle();
    repaint();
    return true;
}

void VaultView::followFlyThrough()
{
    camera.follow();

    if (vault.hasAnimations())
        vault.getPlayer().resume();

    cut();
    updateTitle();
}

void VaultView::cut()
{
    renderer.resetTemporalHistory();
    refocusAtOnce = true;
}

void VaultView::setRayTracing(bool on)
{
    setRayTracedLighting(options, on);
}

// The fly-through pulls focus to the exhibit in the middle of the picture
// over a fraction of a second, at once after a cut, and holds it while none
// is; the orbit camera keeps everything sharp.
void VaultView::focusOn(const SceneCamera& shown)
{
    constexpr auto focusPullPerSecond = 6.f;
    auto& depthOfField = options.depthOfField;
    depthOfField.enabled = wantsDepthOfField && camera.isFollowing();

    if (!depthOfField.enabled)
        return;

    auto target = exhibitFocusDistance(vault.getModel(), vault.nodeWorlds(), shown);

    if (!target)
        return;

    auto pull = std::min(focusPullPerSecond * secondsSinceLastFrame, 1.f);
    depthOfField.focusDistance =
        refocusAtOnce ? *target
                      : depthOfField.focusDistance
                            + (*target - depthOfField.focusDistance) * pull;
    refocusAtOnce = false;
}

SceneCamera VaultView::currentCamera() const
{
    return camera.current(vault.getModel(), vault.nodeWorlds());
}

std::string VaultView::statusLine() const
{
    auto cameraName = camera.isFollowing() ? "fly-through" : "orbit";
    auto playing = vault.hasAnimations() && vault.getPlayer().isPlaying();
    return Strings::format("The Vault - {} camera - {:.1f} / {:.0f} s{}",
                           cameraName,
                           loopTime(),
                           loopDuration(),
                           playing ? "" : " (paused)");
}

void VaultView::updateTitle()
{
    auto title = statusLine();

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void VaultView::useOrbitCamera()
{
    if (camera.isFollowing())
        cut();

    camera.takeOver(vault.getModel(), vault.nodeWorlds());
    keepWithinLimits(camera.orbit, navigation);
}

void VaultView::update(Threads::FrameTime time)
{
    if (!bench.isActive())
        return updateScene(time);

    bench.beginUpdate();
    updateScene(time);
    bench.endUpdate();
}

void VaultView::updateScene(Threads::FrameTime time)
{
    secondsSinceLastFrame = static_cast<float>(std::max(time.delta, 0.0));

    if (time.delta > 0.0)
        options.autoExposure.deltaSeconds = static_cast<float>(time.delta);

    if (!vault.hasAnimations() || !vault.getPlayer().isPlaying())
        return;

    vault.update(static_cast<float>(time.delta));
    updateTitle();
}

void VaultView::render(GPU::Frame& frame)
{
    if (wantsFullScreen)
        enterFullScreen();

    auto pixelSize = frame.pixelSize();
    chooseRenderScale(pixelSize);

    if (bench.isActive())
    {
        bench.beginRender();
        renderScene(frame);
        bench.endRender(drawnFrame(pixelSize));
    }
    else
        renderScene(frame);

    reportDrawnFrame(drawnFrame(pixelSize));
}

void VaultView::renderScene(GPU::Frame& frame)
{
    auto shown = currentCamera();
    focusOn(shown);
    renderer.render(frame, vault.getGpuModel(), shown, options, vault.deformation());
}

void VaultView::enterFullScreen()
{
    if (auto* window = getWindow())
    {
        window->setFullScreen(true);
        wantsFullScreen = false;
    }
}

// Full quality draws about Blocks::defaultRenderPixelBudget pixels and
// upscales the rest; Reduced draws every pixel unless a scale is fixed.
void VaultView::chooseRenderScale(Graphics::Point pixelSize)
{
    if (fixedRenderScale)
        options.renderScale = *fixedRenderScale;
    else if (quality == VaultQuality::Full)
        options.renderScale = Blocks::getRenderScaleForPixelBudget(
            static_cast<int>(pixelSize.x), static_cast<int>(pixelSize.y));
    else
        options.renderScale = 1.f;
}

void VaultView::cycleRenderScale()
{
    if (!fixedRenderScale)
        fixedRenderScale = 1.f;
    else if (*fixedRenderScale > 0.875f)
        fixedRenderScale = 0.75f;
    else if (*fixedRenderScale > 0.625f)
        fixedRenderScale = 0.5f;
    else
        fixedRenderScale.reset();
}

std::string VaultView::describeRenderScale() const
{
    if (fixedRenderScale)
        return Strings::format("{:.2f}", *fixedRenderScale);

    return "auto";
}

BenchFrame VaultView::drawnFrame(Graphics::Point pixelSize) const
{
    auto drawn = BenchFrame {};
    drawn.output = {static_cast<int>(pixelSize.x), static_cast<int>(pixelSize.y)};
    drawn.input = drawn.output;
    drawn.upscales = options.upscales();

    if (drawn.upscales)
    {
        const auto& upscaling = renderer.temporalUpscaling();
        drawn.input = upscaling.getInputSize();
        drawn.renderScale = Blocks::clampRenderScale(options.renderScale);
        drawn.native = upscaling.isNative();
    }

    return drawn;
}

void VaultView::reportDrawnFrame(const BenchFrame& drawn)
{
    if (drawn == reportedFrame)
        return;

    reportedFrame = drawn;
    Console::print(Strings::format("Vault: render scale {}: {}",
                                   describeRenderScale(),
                                   describeBenchFrame(drawn)));
}

void VaultView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event) && hasFlyThrough())
        followFlyThrough();
}

void VaultView::mouseDragged(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    dragOrbitCamera(camera.orbit, event, getLocalBounds().h, navigation);
    updateTitle();
}

void VaultView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(camera.orbit, event, navigation);
}

void VaultView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale > 0.f)
    {
        useOrbitCamera();
        magnifyOrbitCamera(camera.orbit, event, navigation);
    }
}

void VaultView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (auto exhibit = exhibitForKey(event.keyCode); exhibit >= 0)
        showExhibit(exhibit);
    else if (event.keyCode == Space && vault.hasAnimations())
        vault.getPlayer().togglePlaying();
    else if (event.keyCode == F)
    {
        camera.toggle(vault.getModel(), vault.nodeWorlds());
        keepWithinLimits(camera.orbit, navigation);
        cut();
    }
    else if (event.keyCode == R)
    {
        camera.stopFollowing();
        camera.orbit.frame(vault.getGpuModel().bounds);
        keepWithinLimits(camera.orbit, navigation);
        cut();
    }
    else if (event.keyCode == S)
        options.shadows.enabled = !options.shadows.enabled;
    else if (event.keyCode == G)
        options.bloom.enabled = !options.bloom.enabled;
    else if (event.keyCode == A)
        options.temporalAntialiasing.enabled = !options.temporalAntialiasing.enabled;
    else if (event.keyCode == E)
        options.autoExposure.enabled = !options.autoExposure.enabled;
    else if (event.keyCode == C)
        options.colourGrading.enabled = !options.colourGrading.enabled;
    else if (event.keyCode == T)
        setRayTracing(!options.anyRayTracing());
    else if (event.keyCode == H)
        options.lightShafts.enabled = !options.lightShafts.enabled;
    else if (event.keyCode == D)
        wantsDepthOfField = !wantsDepthOfField;
    else if (event.keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (event.keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (event.keyCode == U)
        cycleRenderScale();
    else
        return passKeyOn();

    Console::print(Strings::format(
        "Vault: shadows {}, bloom {}, TAA {}, auto-exposure {}, grading {}, "
        "ray tracing {}, haze {}, depth of field {}, exposure {:.2f}, render "
        "scale {}",
        onOff(options.shadows.enabled),
        onOff(options.bloom.enabled),
        onOff(options.temporalAntialiasing.enabled),
        onOff(options.autoExposure.enabled),
        onOff(options.colourGrading.enabled),
        onOff(options.anyRayTracing()),
        onOff(options.lightShafts.enabled),
        onOff(wantsDepthOfField),
        options.exposure,
        describeRenderScale()));
    updateTitle();
}
} // namespace VaultDemo
