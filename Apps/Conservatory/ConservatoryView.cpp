#include "ConservatoryView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <utility>

namespace ConservatoryDemo
{
namespace
{
constexpr auto orbitSensitivity = 0.4f;
constexpr auto orbitReach = 3.f;

const char* onOff(bool on)
{
    return on ? "on" : "off";
}
} // namespace

ConservatoryView::ConservatoryView(const std::optional<FilePath>& file,
                                   DeviceQuality qualityToUse,
                                   const BenchSettings& benchSettings,
                                   float tourSeconds,
                                   bool holdTour,
                                   bool settingsOpen)
    : quality(qualityToUse)
    , options(makeConservatoryOptions(qualityToUse))
    , bench("Conservatory", benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    navigation.sensitivity = orbitSensitivity;

    setContinuous(true);
    setRayTracing(
        startsRayTraced(benchSettings, heavySceneStartsRayTraced(quality)));
    applySettings(benchSettings);
    settings.setOpen(settingsOpen);
    addLoading(file, tourSeconds, holdTour);
    loading.applyBenchSettings(benchSettings);

    if (GPU::AsyncPipelines::isSupported() && !benchSettings.isTimed())
        pipelineRenderer.emplace();

    loading.isSceneComplete = [this] { return !pipelineRenderer; };
}

void ConservatoryView::addLoading(const std::optional<FilePath>& file,
                                  float tourSeconds,
                                  bool holdTour)
{
    auto name = file ? file->fileName() : conservatoryAsset();

    loading.addWork(
        "Opening the palm house",
        [file] { return file ? importModel(*file) : importConservatory(); },
        [this, name](ImportResult result) { showModel(std::move(result), name); },
        3.f);

    loading.addWork("Waiting for the blue hour",
                    makeConservatorySky,
                    [this](const HdrImage& sky)
                    { renderer.setEnvironment(EnvironmentLighting::fromHdr(sky)); });

    loading.add("Letting the fireflies out",
                [this, tourSeconds, holdTour]
                {
                    furnishScene();
                    startTourAt(tourSeconds);

                    if (holdTour)
                        heldTourSeconds = tourSeconds;
                });
}

void ConservatoryView::applySettings(const BenchSettings& benchSettings)
{
    applyBenchSettings(options, benchSettings);
    resolution.applyBenchSettings(benchSettings);
    settings.addToggle(
        "Ray tracing",
        [this] { return options.anyRayTracing(); },
        [this](bool on) { chooseRayTracing(on); });
    settings.setVisible(!benchSettings.isTimed());
    readout.applyBenchSettings(benchSettings);
    readout.adaptQuality(
        quality,
        benchSettings,
        makeRayTracingSwitch(
            renderer, options, [this](bool on) { setRayTracing(on); }));
    wantsFullScreen = benchSettings.fullScreen;
    wantsDepthOfField = !benchSettings.noDepthOfField;
    wantsGlobalIllumination = !benchSettings.noGlobalIllumination;
}

void ConservatoryView::showModel(ImportResult result, const std::string& name)
{
    if (!result.model)
    {
        Console::print(Strings::format(
            "Conservatory: failed to load {}: {}", name, result.error));
        sceneName = "Material grid (the conservatory did not load)";
        house.setModel(makeMaterialGrid());
        return;
    }

    sceneName = name;
    modelLoaded = true;
    house.setModel(std::move(*result.model));
}

void ConservatoryView::furnishScene()
{
    camera.reset(house.getModel(), house.getGpuModel().bounds);

    if (!modelLoaded)
        return;

    if (house.hasAnimations())
    {
        house.getPlayer().setLooping(true);
        house.getPlayer().play(0);
        house.refreshPose();
    }

    const auto& model = house.getModel();
    auto worlds = house.nodeWorlds();
    auto room = naveRoom(model, worlds);
    navigation.room =
        room.empty() ? std::optional<Bounds> {} : std::optional<Bounds> {room};
    particles = conservatoryParticles(model, worlds, quality);
    options.particles = particles;
    placeWater(options, model, worlds);
    tour.reset(model, worlds);
    cut();

    Console::print(Strings::format(
        "Conservatory: {} with {} light(s), {} clip(s), {} particle field(s), {} "
        "quality",
        sceneName,
        house.getGpuModel().lights.size(),
        house.clipCount(),
        particles.size(),
        qualityName(quality)));
}

void ConservatoryView::startTourAt(float secondsToStart)
{
    seconds = secondsToStart;
    heldTourSeconds.reset();
    touring = navigation.room.has_value();

    if (house.hasAnimations())
    {
        auto length = std::max(house.getPlayer().getClipDuration(0), 0.001f);
        house.getPlayer().setTime(secondsToStart
                                  - std::floor(secondsToStart / length) * length);
        house.refreshPose();
    }

    cut();
}

void ConservatoryView::holdFileView()
{
    touring = false;
    camera.follow();
    cut();
}

void ConservatoryView::cut()
{
    renderer.resetTemporalHistory();
}

SceneCamera ConservatoryView::currentCamera()
{
    if (!touring)
        return camera.current(house.getModel(), house.nodeWorlds());

    shownStop = tour.at(heldTourSeconds.value_or(sceneSeconds()),
                        house.getModel(),
                        house.nodeWorlds());
    return cameraLookingAt(shownStop.eye, shownStop.target, shownStop.verticalFov);
}

std::string ConservatoryView::statusLine() const
{
    auto where = touring                ? tour.nameAt(sceneSeconds())
                 : camera.isFollowing() ? std::string {"the file's view"}
                                        : std::string {"orbit camera"};
    return Strings::format(
        "The Conservatory - {}{}", where, playing ? "" : " (paused)");
}

void ConservatoryView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void ConservatoryView::useOrbitCamera()
{
    if (!touring && !camera.isFollowing())
        return;

    auto shown = currentCamera();
    touring = false;
    camera.stopFollowing();
    camera.orbit.distance = orbitReach;
    camera.orbit.verticalFov = shown.verticalFov;
    camera.orbit.lookAlong(shown);
    keepWithinLimits(camera.orbit, navigation);
}

void ConservatoryView::toggleTour()
{
    if (touring)
        return useOrbitCamera();

    touring = navigation.room.has_value();
    cut();
}

void ConservatoryView::setRayTracing(bool on)
{
    setRayTracedLighting(options, on, wantsGlobalIllumination);
}

void ConservatoryView::chooseRayTracing(bool on)
{
    setRayTracing(on);
    readout.keepChosenRayTracing();
}

void ConservatoryView::toggleGlobalIllumination()
{
    wantsGlobalIllumination = !wantsGlobalIllumination;
    setRayTracing(options.anyRayTracing());
}

void ConservatoryView::toggleParticles()
{
    options.particles =
        options.particles.empty() ? particles : Vector<Blocks::ParticleField> {};
}

void ConservatoryView::toggleHaze()
{
    options.fog.enabled = !options.fog.enabled;
    options.lightShafts.enabled = options.fog.enabled;
}

void ConservatoryView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate() || pipelineRenderer)
        return;

    auto timing = readout.timeUpdate();

    if (!bench.isActive())
        return updateScene(time);

    bench.beginUpdate();
    updateScene(time);
    bench.endUpdate();
}

void ConservatoryView::updateScene(Threads::FrameTime time)
{
    auto passed = std::max(time.delta, 0.0);
    auto elapsed = static_cast<float>(passed);

    if (elapsed > 0.f)
        options.autoExposure.deltaSeconds = elapsed;

    updateTitle();

    if (!playing)
        return;

    seconds += passed;
    options.timeSeconds = sceneSeconds();
    house.update(elapsed);
}

void ConservatoryView::render(GPU::Frame& frame)
{
    if (wantsFullScreen)
        enterFullScreen();

    if (!loading.canRender(frame))
        return;

    auto timing = readout.timeRender();
    auto pixelSize = frame.pixelSize();
    resolution.setPixelBudget(
        conservatoryPixelBudget(quality, renderer.drawsRayTracing(options)));
    resolution.apply(options, pixelSize);

    if (pipelineRenderer)
        return buildPipelines(frame);

    if (!bench.isActive())
        return renderScene(frame, renderer);

    bench.beginRender();
    renderScene(frame, renderer);
    bench.endRender(describeDrawnFrame(renderer, options, pixelSize),
                    renderer.lastSceneDraws());
}

void ConservatoryView::renderScene(GPU::Frame& frame, Renderer& rendererToUse)
{
    auto shown = currentCamera();
    focusOn(shown);
    rendererToUse.render(
        frame, house.getGpuModel(), shown, options, house.deformation());
}

void ConservatoryView::buildPipelines(GPU::Frame& frame)
{
    auto& device = GPU::Device::shared();
    auto requestedBefore = GPU::AsyncPipelines::stats(device).requested;

    {
        auto scope = GPU::AsyncPipelines::Scope {device};
        renderScene(frame, *pipelineRenderer);
    }

    auto stats = GPU::AsyncPipelines::stats(device);

    if (stats.pending() == 0 && stats.requested == requestedBefore)
        pipelineRenderer.reset();
}

// The tour pulls focus along its path; the other cameras keep everything
// sharp.
void ConservatoryView::focusOn(const SceneCamera& shown)
{
    options.depthOfField.enabled = wantsDepthOfField && touring;

    if (touring)
        options.depthOfField.focusDistance =
            std::max(depthOf(shown, shownStop.focus), shown.nearPlane);
}

void ConservatoryView::enterFullScreen()
{
    if (auto* window = getWindow())
    {
        window->setFullScreen(true);
        wantsFullScreen = false;
    }
}

void ConservatoryView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event) && !touring)
        toggleTour();
}

void ConservatoryView::mouseDragged(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    dragOrbitCamera(camera.orbit, event, getLocalBounds().h, navigation);
}

void ConservatoryView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(camera.orbit, event, navigation);
}

void ConservatoryView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale <= 0.f)
        return;

    useOrbitCamera();
    magnifyOrbitCamera(camera.orbit, event, navigation);
}

void ConservatoryView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto stop = digitKeyIndex(event.keyCode);

    if (stop >= 0 && stop < tour.stopCount())
        startTourAt(tour.secondsAt(stop));
    else if (event.keyCode == Space)
        playing = !playing;
    else if (event.keyCode == F)
        toggleTour();
    else if (event.keyCode == V)
        holdFileView();
    else if (changeSetting(event.keyCode))
        reportSettings();
    else
        return passKeyOn();

    updateTitle();
}

bool ConservatoryView::changeSetting(std::uint16_t keyCode)
{
    using namespace Graphics::KeyCode;

    auto toggle = [](bool& setting) { setting = !setting; };

    if (keyCode == T)
        chooseRayTracing(!options.anyRayTracing());
    else if (keyCode == I)
        toggleGlobalIllumination();
    else if (keyCode == P)
        toggleParticles();
    else if (keyCode == S)
        toggle(options.shadows.enabled);
    else if (keyCode == G)
        toggle(options.bloom.enabled);
    else if (keyCode == A)
        toggle(options.temporalAntialiasing.enabled);
    else if (keyCode == E)
        toggle(options.autoExposure.enabled);
    else if (keyCode == C)
        toggle(options.colourGrading.enabled);
    else if (keyCode == H)
        toggleHaze();
    else if (keyCode == D)
        toggle(wantsDepthOfField);
    else if (keyCode == L)
        toggle(options.lens.enabled);
    else if (keyCode == W)
        toggle(options.water.enabled);
    else if (keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (keyCode == U)
        resolution.cycle();
    else if (keyCode == Y)
        readout.toggle();
    else
        return false;

    settings.refresh();
    return true;
}

void ConservatoryView::reportSettings() const
{
    Console::print(Strings::format(
        "Conservatory: ray tracing {}, global illumination {}, particles {}, "
        "shadows {}, bloom {}, TAA {}, auto-exposure {}, grading {}, haze {}, "
        "depth of field {}, lens {}, water {}, exposure {:.2f}, render scale {}; {}",
        onOff(options.anyRayTracing()),
        onOff(options.rtGlobalIllumination),
        onOff(!options.particles.empty()),
        onOff(options.shadows.enabled),
        onOff(options.bloom.enabled),
        onOff(options.temporalAntialiasing.enabled),
        onOff(options.autoExposure.enabled),
        onOff(options.colourGrading.enabled),
        onOff(options.fog.enabled),
        onOff(wantsDepthOfField),
        onOff(options.lens.enabled),
        onOff(options.water.enabled),
        options.exposure,
        resolution.modeName(),
        describeSceneDraws(renderer.lastSceneDraws())));
}
} // namespace ConservatoryDemo
