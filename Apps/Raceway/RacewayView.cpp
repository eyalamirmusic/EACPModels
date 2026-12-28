#include "RacewayView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace RacewayDemo
{
namespace
{
constexpr auto freeReach = 12.f;

const char* onOff(bool on)
{
    return on ? "on" : "off";
}

const char* nameOf(RaceViewpoint viewpoint)
{
    switch (viewpoint)
    {
        case RaceViewpoint::Automatic:
            return "Replay";
        case RaceViewpoint::Chase:
            return "Chase";
        case RaceViewpoint::Onboard:
            return "Onboard";
        case RaceViewpoint::Free:
            return "Free";
    }

    return "";
}

RaceViewpoint after(RaceViewpoint viewpoint)
{
    constexpr auto count = 4;
    return static_cast<RaceViewpoint>((static_cast<int>(viewpoint) + 1) % count);
}
} // namespace

RacewayView::RacewayView(RaceQuality qualityToUse,
                         const BenchSettings& benchSettings,
                         float startSeconds,
                         RaceViewpoint viewpointToUse,
                         bool settingsOpen)
    : quality(qualityToUse)
    , options(makeRaceOptions(qualityToUse))
    , resolution(racePixelBudget(qualityToUse))
    , bench("Raceway", benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    navigation.sensitivity = 0.5f;
    addLoading(startSeconds, viewpointToUse);
    loading.applyBenchSettings(benchSettings);
    setContinuous(true);
    applySettings(benchSettings);
    settings.setOpen(settingsOpen);
}

void RacewayView::addLoading(double startSeconds, RaceViewpoint firstViewpoint)
{
    struct Imported
    {
        Model circuit;
        Model cars;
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
        "Building the circuit", importCircuit, keepIn(&Imported::circuit));
    loading.addWork("Rolling out the cars", importCars, keepIn(&Imported::cars));
    loading.addWork(
        "Lining up the grid",
        [imported]
        {
            return lineUpRace(std::move(imported->circuit),
                              std::move(imported->cars));
        },
        [this](RaceModel loaded) { showRace(std::move(loaded)); },
        5.f);
    // Nothing moves the race meanwhile.
    loading.addWork(
        "Laying down rubber",
        [this] { return layTyreMarks(scene->getRace()); },
        [this](Blocks::SurfaceMarks marks) { tyreMarks = std::move(marks); });
    loading.addWork(
        "Waiting for golden hour",
        [] { return Blocks::Atmosphere {raceSky()}; },
        [this](const Blocks::Atmosphere& atmosphere) { lightRace(atmosphere); });

    loading.onLoaded = [this, startSeconds, firstViewpoint]
    { startRace(startSeconds, firstViewpoint); };

    // Asked once all else is ready, as the screen is about to go.
    loading.isSceneComplete = [this]
    {
        heldAtStart = false;
        return true;
    };
}

void RacewayView::showRace(RaceModel loaded)
{
    if (!loaded.race)
        return loading.fail("the circuit has no layout");

    scene.emplace(std::move(loaded));
    cameras.emplace(scene->getRace());
    effects = RaceEffects {scene->getRace(), quality};
}

void RacewayView::lightRace(const Blocks::Atmosphere& atmosphere)
{
    hazeUnder(options, atmosphere);
    sun.apply(scene->getGpuModel(), atmosphere.getKeyLight());
    renderer.setAtmosphereNow(atmosphere);
    carLights = CarLights {scene->getGpuModel(), quality};

    Console::print(Strings::format("Raceway: {} cars, a lap of {:.1f} s, {} quality",
                                   scene->getRace().getCarCount(),
                                   lapSeconds(),
                                   Miro::enumToString(quality)));
}

void RacewayView::startRace(double startSeconds, RaceViewpoint firstViewpoint)
{
    heldAtStart = getWindow() != nullptr;
    jumpTo(startSeconds);
    showFrom(firstViewpoint);
}

void RacewayView::applySettings(const BenchSettings& benchSettings)
{
    applyBenchSettings(options, benchSettings);
    resolution.applyBenchSettings(benchSettings);

    if (rayTracingIsAffordable())
        settings.addToggle(
            "Ray tracing",
            [this] { return options.anyRayTracing(); },
            [this](bool on) { setRayTracing(on); });

    settings.setVisible(!benchSettings.isTimed());
    wantsFullScreen = benchSettings.fullScreen;
    wantsDepthOfField = !benchSettings.noDepthOfField;
}

double RacewayView::lapSeconds() const
{
    return scene ? scene->getRace().getLapSeconds() : 1.0;
}

void RacewayView::jumpTo(double secondsToShow)
{
    seconds = wrapped(secondsToShow, lapSeconds());

    if (scene)
    {
        scene->showAt(seconds);
        effects.jumpTo(scene->getRace(), seconds);
    }

    cut();
    updateTitle();
}

void RacewayView::showFrom(RaceViewpoint wanted)
{
    if (wanted == RaceViewpoint::Free)
        useFreeCamera();

    viewpoint = wanted;
    cut();
    updateTitle();
}

void RacewayView::cut()
{
    renderer.resetTemporalHistory();
    shot = currentShot();
}

CameraShot RacewayView::currentShot() const
{
    if (!cameras)
        return {};

    if (viewpoint == RaceViewpoint::Chase)
        return cameras->chaseAt(seconds);

    if (viewpoint == RaceViewpoint::Onboard)
        return cameras->onboardAt(seconds);

    if (viewpoint == RaceViewpoint::Automatic)
        return cameras->at(seconds);

    auto free = CameraShot {};
    free.camera = orbit.sceneCamera();
    free.camera.nearPlane = 0.1f;
    free.camera.farPlane = 4000.f;
    free.name = "Free";
    return free;
}

void RacewayView::followShot()
{
    auto before = std::exchange(shot, currentShot()).index;

    if (shot.index != before)
        renderer.resetTemporalHistory();
}

void RacewayView::showShot(int wanted)
{
    auto count = cameras->shotCount();
    viewpoint = RaceViewpoint::Automatic;
    jumpTo(cameras->secondsAt((wanted + count) % count));
}

int RacewayView::shotKeyedBy(std::uint16_t keyCode) const
{
    constexpr auto tenth = 9;
    return keyCode == Graphics::KeyCode::Num0 ? tenth : digitKeyIndex(keyCode);
}

void RacewayView::useFreeCamera()
{
    if (viewpoint == RaceViewpoint::Free)
        return;

    orbit.distance = freeReach;
    orbit.verticalFov = shot.camera.verticalFov;
    orbit.lookAlong(shot.camera);
    viewpoint = RaceViewpoint::Free;
    cut();
    updateTitle();
}

void RacewayView::setRayTracing(bool on)
{
    setRaceRayTracing(options, on);
}

std::string RacewayView::statusLine() const
{
    auto isReplay = viewpoint == RaceViewpoint::Automatic;
    return Strings::format("Raceway - {}{}{}",
                           nameOf(viewpoint),
                           isReplay ? " - " + std::string {shot.name} : "",
                           playing ? "" : " (paused)");
}

void RacewayView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void RacewayView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate())
        return;

    if (!bench.isActive())
        return updateScene(time);

    bench.beginUpdate();
    updateScene(time);
    bench.endUpdate();
}

void RacewayView::updateScene(Threads::FrameTime time)
{
    auto passed = std::max(time.delta, 0.0);

    if (passed > 0.0)
        frameSeconds = static_cast<float>(passed);

    options.autoExposure.deltaSeconds = frameSeconds;

    if (!scene)
        return;

    auto moved = playing && !heldAtStart ? passed : 0.0;
    seconds = wrapped(seconds + moved, lapSeconds());
    options.timeSeconds = static_cast<float>(seconds);
    scene->showAt(seconds);
    effects.advance(scene->getRace(), seconds, static_cast<float>(moved));
    followShot();
    updateTitle();
}

void RacewayView::render(GPU::Frame& frame)
{
    if (auto* window = getWindow(); window != nullptr && wantsFullScreen)
    {
        window->setFullScreen(true);
        wantsFullScreen = false;
    }

    if (!loading.canRender(frame))
        return;

    auto pixelSize = frame.pixelSize();
    resolution.apply(options, pixelSize);

    if (!bench.isActive())
        return renderScene(frame);

    bench.beginRender();
    renderScene(frame);
    bench.endRender(describeDrawnFrame(renderer, options, pixelSize),
                    renderer.lastSceneDraws());
}

void RacewayView::renderScene(GPU::Frame& frame)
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
    options.motionBlur.enabled = wantsMotionBlur;
    effects.simulate(frame);
    options.particleSystem = &effects.getParticles();
    tyreMarks.setTime(seconds);
    options.surfaceMarks = &tyreMarks;
    carLights.apply(
        scene->getGpuModel(), scene->getRace(), scene->getMoment(), shot.camera.eye);
    renderer.render(
        frame, scene->getGpuModel(), shot.camera, options, scene->deformation());
}

void RacewayView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event) && viewpoint != RaceViewpoint::Automatic)
        showFrom(RaceViewpoint::Automatic);
}

void RacewayView::mouseDragged(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded())
        return;

    useFreeCamera();
    dragOrbitCamera(orbit, event, getLocalBounds().h, navigation);
    followShot();
}

void RacewayView::mouseWheel(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded())
        return;

    useFreeCamera();
    wheelOrbitCamera(orbit, event, navigation);
    followShot();
}

void RacewayView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded() || event.magnifyScale <= 0.f)
        return;

    useFreeCamera();
    magnifyOrbitCamera(orbit, event, navigation);
    followShot();
}

void RacewayView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto keyed = shotKeyedBy(event.keyCode);

    if (cameras && keyed >= 0 && keyed < cameras->shotCount())
        showShot(keyed);
    else if (cameras && event.keyCode == LeftArrow)
        showShot(cameras->shotAt(seconds) - 1);
    else if (cameras && event.keyCode == RightArrow)
        showShot(cameras->shotAt(seconds) + 1);
    else if (event.keyCode == Space)
        playing = !playing;
    else if (event.keyCode == C)
        showFrom(after(viewpoint));
    else if (changeSetting(event.keyCode))
        reportSettings();
    else
        return passKeyOn();

    updateTitle();
}

bool RacewayView::changeSetting(std::uint16_t keyCode)
{
    using namespace Graphics::KeyCode;

    auto toggle = [](bool& setting) { setting = !setting; };

    if (keyCode == T && rayTracingIsAffordable())
        setRayTracing(!options.anyRayTracing());
    else if (keyCode == S)
        toggle(options.shadows.enabled);
    else if (keyCode == G)
        toggle(options.bloom.enabled);
    else if (keyCode == A)
        toggle(options.temporalAntialiasing.enabled);
    else if (keyCode == E)
        toggle(options.autoExposure.enabled);
    else if (keyCode == D)
        toggle(wantsDepthOfField);
    else if (keyCode == M)
        toggle(wantsMotionBlur);
    else if (keyCode == H)
        toggle(options.fog.enabled);
    else if (keyCode == L)
        toggle(options.lens.enabled);
    else if (keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (keyCode == U)
        resolution.cycle();
    else
        return false;

    settings.refresh();
    return true;
}

void RacewayView::reportSettings() const
{
    Console::print(Strings::format(
        "Raceway: ray tracing {}, shadows {}, bloom {}, TAA {}, auto-exposure {}, "
        "depth of field {}, motion blur {}, haze {}, lens {}, exposure {:.2f}, "
        "render scale {}; {}",
        onOff(options.anyRayTracing()),
        onOff(options.shadows.enabled),
        onOff(options.bloom.enabled),
        onOff(options.temporalAntialiasing.enabled),
        onOff(options.autoExposure.enabled),
        onOff(wantsDepthOfField),
        onOff(wantsMotionBlur),
        onOff(options.fog.enabled),
        onOff(options.lens.enabled),
        options.exposure,
        resolution.modeName(),
        describeSceneDraws(renderer.lastSceneDraws())));
}
} // namespace RacewayDemo
