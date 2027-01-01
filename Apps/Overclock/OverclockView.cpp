#include "OverclockView.h"

#include "FightAssets.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace OverclockDemo
{
OverclockView::OverclockView(OverclockQuality qualityToUse,
                             const BenchSettings& benchSettings,
                             double startSeconds,
                             bool settingsOpen,
                             const RehearsalPlan& plan)
    : quality(qualityToUse)
    , options(makeFightOptions(qualityToUse))
    , resolution(overclockPixelBudget(qualityToUse))
    , bench("Overclock", benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    navigation.sensitivity = 0.5f;
    options.effects = {&circuit};
    addLoading(startSeconds, plan);
    loading.applyBenchSettings(benchSettings);
    setContinuous(true);
    applySettings(benchSettings);
    settings.setOpen(settingsOpen);
}

void OverclockView::addLoading(double startSeconds, const RehearsalPlan& plan)
{
    struct Imported
    {
        Model street;
        Model vesper;
        Model warden;
        Model baton;
    };

    auto imported = std::make_shared<Imported>();

    auto keepIn = [this, imported](Model Imported::* part)
    {
        return [this, imported, part](ImportResult result)
        {
            if (result.model)
                (*imported).*part = std::move(*result.model);
            else
                loading.fail(result.error);
        };
    };

    loading.addWork(
        "Wetting the street", FightAssets::street, keepIn(&Imported::street));
    loading.addWork(
        "Calling Vesper", FightAssets::vesper, keepIn(&Imported::vesper));
    loading.addWork(
        "Waking the Wardens", FightAssets::warden, keepIn(&Imported::warden));
    loading.addWork(
        "Handing out batons", FightAssets::baton, keepIn(&Imported::baton));
    loading.addWork(
        "Squaring up",
        [imported]
        {
            return assembleFight(std::move(imported->street),
                                 std::move(imported->vesper),
                                 std::move(imported->warden),
                                 std::move(imported->baton));
        },
        [this, plan](FightModel loaded)
        {
            scene.emplace(std::move(loaded), quality, plan);

            if (auto faults = scene->findFaults(); !faults.empty())
                loading.fail("The captured fight does not work out:\n" + faults);

            renderer.setReflectionProbe(streetReflections(quality));
        },
        4.f);

    if (plan.isFight)
        addPerforming();

    loading.addWork(
        "Lighting the lamps",
        [] { return Blocks::Atmosphere {blueHourSky()}; },
        [this](const Blocks::Atmosphere& atmosphere)
        {
            mistUnder(options, atmosphere);
            renderer.setAtmosphereNow(atmosphere);
        });

    loading.onLoaded = [this, startSeconds]
    {
        heldAtStart = getWindow() != nullptr;
        jumpTo(startSeconds);
    };

    // Asked once all else is ready, as the screen is about to go.
    loading.isSceneComplete = [this]
    {
        heldAtStart = false;
        return true;
    };
}

void OverclockView::addPerforming()
{
    // Under four seconds of the whole loop in each.
    constexpr auto shares = 24;
    constexpr auto weightInAll = 8.f;

    for (int i = 0; i < shares; ++i)
        loading.addWork(
            "Fighting it out",
            [this, i]
            {
                scene->performShare(i, shares);
                return true;
            },
            [](bool) {},
            weightInAll / shares);
}

void OverclockView::applySettings(const BenchSettings& benchSettings)
{
    applyBenchSettings(options, benchSettings);
    options.rtReflections = false;
    options.rtShadows = false;
    options.rtAo = false;
    options.rtGlobalIllumination = false;
    resolution.applyBenchSettings(benchSettings);
    settings.setVisible(!benchSettings.isTimed());
    readout.applyBenchSettings(benchSettings);
    readout.adaptQuality(qualityForThisDevice(), benchSettings);
    wantsFullScreen = benchSettings.fullScreen;
    wantsDepthOfField = !benchSettings.noDepthOfField;
}

void OverclockView::jumpTo(double secondsToShow)
{
    seconds = loopTime(secondsToShow);

    if (scene)
        scene->showAt(seconds);

    cut();
    updateTitle();
}

void OverclockView::cut()
{
    renderer.resetTemporalHistory();
    shot = currentShot();
}

const CapturedPair* OverclockView::getCapturedPair() const
{
    return scene ? scene->getCapturedPair() : nullptr;
}

CameraShot OverclockView::currentShot() const
{
    if (!flying)
    {
        if (const auto* pair = getCapturedPair())
            return rehearsalShotAt(*pair, seconds);

        return FightCameras::at(seconds);
    }

    auto free = CameraShot {};
    free.camera = orbit.sceneCamera();
    free.camera.nearPlane = 0.05f;
    free.camera.farPlane = 400.f;
    free.name = "Free camera";
    return free;
}

void OverclockView::followShot()
{
    auto before = std::exchange(shot, currentShot()).index;

    if (shot.index != before)
        renderer.resetTemporalHistory();
}

void OverclockView::showShot(int wanted)
{
    if (getCapturedPair() != nullptr)
        return;

    flying = false;
    jumpTo(FightCameras::secondsAt(wrapIndex(wanted, FightCameras::shotCount())));
}

void OverclockView::setFreeCamera(bool free)
{
    if (free == flying)
        return;

    if (free)
    {
        orbit.distance = shot.focusDistance;
        orbit.verticalFov = shot.camera.verticalFov;
        orbit.lookAlong(shot.camera);
    }

    flying = free;
    cut();
    updateTitle();
}

void OverclockView::updateTitle()
{
    auto title = withTouchNavigationHint("Overclock - " + std::string {shot.name}
                                         + (playing ? "" : " (paused)"));

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void OverclockView::update(Threads::FrameTime time)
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

void OverclockView::updateScene(Threads::FrameTime time)
{
    auto passed = std::max(time.delta, 0.0);

    if (passed > 0.0)
        frameSeconds = static_cast<float>(passed);

    options.autoExposure.deltaSeconds = frameSeconds;

    if (!scene)
        return;

    seconds = loopTime(seconds + (playing && !heldAtStart ? passed : 0.0));
    options.timeSeconds = static_cast<float>(seconds);
    scene->showAt(seconds);
    followShot();
    updateTitle();
}

void OverclockView::render(GPU::Frame& frame)
{
    if (auto* window = getWindow(); window != nullptr && wantsFullScreen)
    {
        window->setFullScreen(true);
        wantsFullScreen = false;
    }

    if (!loading.canRender(frame))
        return;

    auto timing = readout.timeRender();
    auto pixelSize = frame.pixelSize();
    resolution.apply(options, pixelSize);

    if (!bench.isActive())
        return renderScene(frame);

    bench.beginRender();
    renderScene(frame);
    bench.endRender(describeDrawnFrame(renderer, options, pixelSize),
                    renderer.lastSceneDraws());
}

void OverclockView::renderScene(GPU::Frame& frame)
{
    if (!scene)
    {
        frame.beginPass({});
        return;
    }

    auto pictureHeight = frame.pixelSize().y;
    setLens(options, shot, pictureHeight);
    setShutter(options, frameSeconds, pictureHeight);
    options.depthOfField.enabled &= wantsDepthOfField;
    auto streetTime = scene->streetTimeAt(seconds);
    circuit.settings.wipeCentre = circuitCentreAt(streetTime);
    showCircuitAt(circuit.settings, streetTime, shot.camera.eye);
    circuit.settings.tints = fighterTintsAt(streetTime);

    if (auto patch = circuitPatchAt(streetTime); patch.radius > 0.f)
    {
        circuit.settings.wipeCentre = patch.centre;
        circuit.settings.wipeRadius = patch.radius;
    }

    options.particles = wallDustAt(streetTime);

    for (const auto& glow: scene->shardGlowAt(streetTime))
        options.particles.add(glow);

    auto pictureWidth = frame.pixelSize().x;
    renderer.render(frame,
                    scene->getGpuModel(),
                    framedFor(shot.camera, pictureWidth, pictureHeight),
                    options,
                    scene->deformation());
}

void OverclockView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
        setFreeCamera(false);
}

void OverclockView::mouseDragged(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded())
        return;

    setFreeCamera(true);
    dragOrbitCamera(orbit, event, getLocalBounds().h, navigation);
    followShot();
}

void OverclockView::mouseWheel(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded())
        return;

    setFreeCamera(true);
    wheelOrbitCamera(orbit, event, navigation);
    followShot();
}

void OverclockView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded() || event.magnifyScale <= 0.f)
        return;

    setFreeCamera(true);
    magnifyOrbitCamera(orbit, event, navigation);
    followShot();
}

void OverclockView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto keyed = digitKeyIndex(event.keyCode);

    if (keyed >= 0 && keyed < FightCameras::shotCount())
        showShot(keyed);
    else if (event.keyCode == LeftArrow)
        showShot(FightCameras::shotAt(seconds) - 1);
    else if (event.keyCode == RightArrow)
        showShot(FightCameras::shotAt(seconds) + 1);
    else if (event.keyCode == Space)
        playing = !playing;
    else if (event.keyCode == C)
        setFreeCamera(!flying);
    else if (!changeSetting(event.keyCode))
        return passKeyOn();

    updateTitle();
}

bool OverclockView::changeSetting(std::uint16_t keyCode)
{
    using namespace Graphics::KeyCode;

    auto toggle = [](bool& setting) { setting = !setting; };

    if (keyCode == S)
        toggle(options.shadows.enabled);
    else if (keyCode == G)
        toggle(options.bloom.enabled);
    else if (keyCode == D)
        toggle(wantsDepthOfField);
    else if (keyCode == M)
        toggle(options.motionBlur.enabled);
    else if (keyCode == H)
        toggle(options.fog.enabled);
    else if (keyCode == U)
        resolution.cycle();
    else
        return false;

    settings.refresh();
    return true;
}
} // namespace OverclockDemo
