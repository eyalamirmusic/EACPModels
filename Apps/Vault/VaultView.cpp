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
// and never closer than a margin to the room's walls, floor and ceiling.
constexpr auto vaultOrbitSensitivity = 0.35f;
constexpr auto vaultWallMargin = 0.25f;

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
    , bench("Vault", benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);

    navigation.sensitivity = vaultOrbitSensitivity;

    if (!file)
        navigation.room = insetBounds(vaultRoom(), vaultWallMargin);

    // Temporal antialiasing settles over frames and auto-exposure adapts
    // over time, so the view draws continuously even while paused.
    setContinuous(true);
    setRayTracing(startsRayTraced(benchSettings, rayTracingIsAffordable(quality)));
    applyBenchSettings(benchSettings);
    addLoading(file);
    loading.applyBenchSettings(benchSettings);
}

void VaultView::addLoading(const std::optional<FilePath>& file)
{
    auto name = file ? file->fileName() : std::string {"Vault.glb"};

    loading.addWork(
        "Opening the vault",
        [file] { return file ? importModel(*file) : importVault(); },
        [this, name](ImportResult result) { showModel(std::move(result), name); },
        3.f);

    loading.addWork("Lighting the exhibits",
                    makeVaultNight,
                    [this](const HdrImage& night)
                    {
                        renderer.setEnvironment(EnvironmentLighting::fromHdr(night));
                        startScene();
                    });
}

void VaultView::applyBenchSettings(const BenchSettings& benchToApply)
{
    Render::applyBenchSettings(options, benchToApply);
    resolution.applyBenchSettings(benchToApply);
    settings.addToggle(
        "Ray tracing",
        [this] { return options.anyRayTracing(); },
        [this](bool on) { chooseRayTracing(on); });

    if (navigation.room)
    {
        renderer.setReflectionProbe(vaultReflectionProbe());
        wantsReflectionProbe = !benchToApply.noReflectionProbe;
        settings.addToggle(
            "Reflection probe",
            [this] { return wantsReflectionProbe; },
            [this](bool on) { wantsReflectionProbe = on; });
    }

    settings.addToggle(
        "Light shafts",
        [this] { return options.lightShafts.enabled; },
        [this](bool on) { options.lightShafts.enabled = on; });
    settings.setVisible(!benchToApply.isTimed());
    readout.applyBenchSettings(benchToApply);
    readout.adaptQuality(
        quality,
        benchToApply,
        makeRayTracingSwitch(
            renderer, options, [this](bool on) { setRayTracing(on); }));
    wantsFullScreen = benchToApply.fullScreen;
    wantsDepthOfField = !benchToApply.noDepthOfField;
}

void VaultView::showModel(ImportResult result, const std::string& name)
{
    if (!result.model)
    {
        error = Strings::format("failed to load {}: {}", name, result.error);
        Console::print(Strings::format("Vault: {}", error));
        sceneName = "Material grid (the vault did not load)";
        navigation.room.reset();
        wantsReflectionProbe = false;
        renderer.clearReflectionProbe();
        vault.setModel(makeMaterialGrid());
        return;
    }

    sceneName = name;
    vault.setModel(std::move(*result.model));
}

void VaultView::startScene()
{
    camera.reset(vault.getModel(), vault.getGpuModel().bounds);

    if (!isLoaded())
        return repaint();

    if (vault.hasAnimations())
    {
        vault.getPlayer().setLooping(true);
        vault.getPlayer().play(0);
        vault.refreshPose();
    }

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

void VaultView::chooseRayTracing(bool on)
{
    setRayTracing(on);
    readout.keepChosenRayTracing();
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
    auto title = withTouchNavigationHint(statusLine());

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
    if (!loading.canUpdate())
        return;

    auto timing = readout.timeUpdate();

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

    if (!loading.canRender(frame))
        return;

    auto timing = readout.timeRender();
    auto pixelSize = frame.pixelSize();
    resolution.apply(options, pixelSize);

    if (bench.isActive())
    {
        bench.beginRender();
        renderScene(frame);
        bench.endRender(describeDrawnFrame(renderer, options, pixelSize),
                        renderer.lastSceneDraws());
    }
    else
        renderScene(frame);

    reportDrawnFrame(describeDrawnFrame(renderer, options, pixelSize));
}

void VaultView::renderScene(GPU::Frame& frame)
{
    auto shown = currentCamera();
    focusOn(shown);
    options.reflectionProbe = wantsReflectionProbe && !options.anyRayTracing();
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

void VaultView::reportDrawnFrame(const BenchFrame& drawn)
{
    if (drawn == reportedFrame)
        return;

    reportedFrame = drawn;
    Console::print(Strings::format("Vault: render scale {}: {}",
                                   resolution.modeName(),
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

    if (!loading.isLoaded())
        return passKeyOn();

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
        chooseRayTracing(!options.anyRayTracing());
    else if (event.keyCode == H)
        options.lightShafts.enabled = !options.lightShafts.enabled;
    else if (event.keyCode == D)
        wantsDepthOfField = !wantsDepthOfField;
    else if (event.keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (event.keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (event.keyCode == U)
        resolution.cycle();
    else if (event.keyCode == Y)
        readout.toggle();
    else
        return passKeyOn();

    settings.refresh();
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
        resolution.modeName()));
    updateTitle();
}
} // namespace VaultDemo
