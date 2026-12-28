#include "WorkshopView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace ClockworkWorkshopDemo
{
namespace
{
constexpr auto workshopExposure = 1.6f;
constexpr auto workshopTonemapper = Tonemapper::AcesHill;
constexpr auto workshopEnvironmentIntensity = 2.f;
constexpr auto defaultTowardsMoon = Vec3 {0.8f, 0.5f, 0.1f};

// Bloom added over the scene from what is brighter than the threshold: the
// flames, the bulb and the orrery's sun carry a warm halo, while the
// lamp-lit desk, the moonlit window and the dark corners, all well below it,
// stay as they are. Five levels keep the halo close to its source.
Blocks::BloomSettings workshopBloom()
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.25f;
    bloom.radius = 1.f;
    bloom.mipCount = 4;
    bloom.threshold = 8.f;
    bloom.softKnee = 0.5f;
    return bloom;
}

// Flicker as a sum of a few waves, each a whole number of cycles per loop so
// that the loop stays seamless, and offset per candle.
float candleFlicker(float loopFraction, int candle)
{
    struct Wave
    {
        float cycles = 0.f;
        float depth = 0.f;
    };

    constexpr auto waves =
        std::array {Wave {37.f, 0.07f}, Wave {83.f, 0.05f}, Wave {151.f, 0.035f}};
    constexpr auto tau = 2.f * std::numbers::pi_v<float>;

    auto amount = 1.f;
    auto offset = 1.7f * static_cast<float>(candle + 1);

    for (const auto& wave: waves)
        amount +=
            wave.depth
            * std::sin(tau * wave.cycles * loopFraction + offset * wave.cycles);

    return amount;
}

// Ray-traced occlusion reaching about a hand's span: the gaps between gears,
// under the desk's clutter and into the room's corners, without the 7 m room
// greying itself over.
constexpr auto workshopAoRadius = 0.35f;

Vec3 towardsMoon(const Vector<PunctualLight>& lights)
{
    for (const auto& light: lights)
        if (light.type == LightType::Directional)
            return -light.direction;

    return defaultTowardsMoon;
}

// The mouse moves the orbit camera a third as far as the library's default,
// and never closer than a margin to the room's walls, floor and ceiling:
// Assets/src/Workshop.py's ROOM_HALF_X, ROOM_HALF_Y and ROOM_HEIGHT, with
// glTF's Y up.
constexpr auto workshopOrbitSensitivity = 0.35f;
constexpr auto workshopWallMargin = 0.25f;

Bounds workshopRoom()
{
    auto room = Bounds {};
    room.include(Vec3 {-3.5f, 0.f, -3.f});
    room.include(Vec3 {3.5f, 3.2f, 3.f});
    return insetBounds(room, workshopWallMargin);
}
} // namespace

ImportResult importWorkshop()
{
    return importBundledGltf("Workshop.glb");
}

WorkshopView::WorkshopView(const std::optional<FilePath>& file)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);

    options.shadows.enabled = true;
    options.exposure = workshopExposure;
    options.tonemapper = workshopTonemapper;
    options.showSky = true;
    options.environmentIntensity = workshopEnvironmentIntensity;
    options.bloom = workshopBloom();
    enableRayTracedLighting(options, quality, workshopAoRadius);
    setRayTracing(rayTracingIsAffordable(quality));
    addSettings();

    navigation.sensitivity = workshopOrbitSensitivity;

    if (!file)
        navigation.room = workshopRoom();

    addLoading(file);
}

void WorkshopView::addLoading(const std::optional<FilePath>& file)
{
    auto name = file ? file->fileName() : std::string {"Workshop.glb"};

    loading.addWork(
        "Opening the workshop",
        [file] { return file ? importModel(*file) : importWorkshop(); },
        [this, name](ImportResult result) { showModel(std::move(result), name); },
        3.f);

    // The moon is read on the worker, and nothing changes it meanwhile.
    loading.addWork(
        "Lighting the candles",
        [this]
        { return makeNightEnvironment(towardsMoon(workshop.getGpuModel().lights)); },
        [this](const HdrImage& night)
        {
            renderer.setEnvironment(EnvironmentLighting::fromHdr(night));
            startScene();
        });
}

void WorkshopView::addSettings()
{
    settings.onResolutionChange = [this] { updateContinuous(); };
    settings.addToggle(
        "Ray tracing",
        [this] { return options.anyRayTracing(); },
        [this](bool on)
        {
            setRayTracing(on);
            updateTitle();
        });
}

void WorkshopView::updateContinuous()
{
    setContinuous(workshop.hasAnimations() || resolution.upscales());
}

void WorkshopView::showModel(ImportResult result, const std::string& name)
{
    if (!result.model)
    {
        error = Strings::format("failed to load {}: {}", name, result.error);
        Console::print(Strings::format("ClockworkWorkshop: {}", error));
        sceneName = "Material grid (the workshop did not load)";
        navigation.room.reset();
        workshop.setModel(makeMaterialGrid());
        return;
    }

    sceneName = name;
    workshop.setModel(std::move(*result.model));
}

void WorkshopView::startScene()
{
    camera.reset(workshop.getModel(), workshop.getGpuModel().bounds);

    if (!isLoaded())
        return repaint();

    steadyLights = workshop.getGpuModel().lights;

    if (workshop.hasAnimations())
    {
        workshop.getPlayer().setLooping(true);
        workshop.getPlayer().play(0);
        workshop.refreshPose();
    }

    keepWithinLimits(camera.orbit, navigation);
    updateContinuous();
    flickerCandles();
    printScene();
    updateTitle();
    repaint();
}

void WorkshopView::printScene() const
{
    Console::print(
        Strings::format("ClockworkWorkshop: {} with {} light(s), {} clip(s){}",
                        sceneName,
                        steadyLights.size(),
                        workshop.clipCount(),
                        camera.hasSceneCamera() ? " and a camera" : ""));

    auto slots = assignShadowSlots(steadyLights);

    for (int i = 0; i < steadyLights.size(); ++i)
        Console::print(
            Strings::format("  {}: {} light, {:.2f}{}",
                            i + 1,
                            lightTypeName(steadyLights[i].type),
                            steadyLights[i].intensity,
                            slots[i].kind == ShadowKind::None ? "" : ", shadowed"));
}

bool WorkshopView::isLoaded() const
{
    return error.empty();
}

const std::string& WorkshopView::loadError() const
{
    return error;
}

float WorkshopView::loopDuration() const
{
    return workshop.hasAnimations() ? workshop.getPlayer().getClipDuration(0) : 0.f;
}

float WorkshopView::loopTime() const
{
    return workshop.hasAnimations() ? workshop.getPlayer().getTime() : 0.f;
}

void WorkshopView::cut()
{
    renderer.resetTemporalHistory();
}

void WorkshopView::setRayTracing(bool on)
{
    setRayTracedLighting(options, on);
    options.temporalAntialiasing.enabled = on;
    options.sampleCount = on ? 1 : RenderOptions {}.sampleCount;
}

void WorkshopView::flickerCandles()
{
    auto& lights = workshop.getGpuModel().lights;
    auto duration = loopDuration();
    auto fraction = duration > 0.f ? loopTime() / duration : 0.f;
    auto candle = 0;

    for (int i = 0; i < lights.size() && i < steadyLights.size(); ++i)
    {
        if (steadyLights[i].type != LightType::Point)
            continue;

        lights[i].intensity =
            steadyLights[i].intensity * candleFlicker(fraction, candle++);
    }
}

SceneCamera WorkshopView::currentCamera() const
{
    return camera.current(workshop.getModel(), workshop.nodeWorlds());
}

std::string WorkshopView::statusLine() const
{
    auto cameraName = camera.isFollowing() ? "fly-through" : "orbit";
    auto playing = workshop.hasAnimations() && workshop.getPlayer().isPlaying();
    return Strings::format("Clockwork Workshop - {} camera{} - {:.1f} / {:.0f} s{}",
                           cameraName,
                           options.anyRayTracing() ? " - ray traced" : "",
                           loopTime(),
                           loopDuration(),
                           playing ? "" : " (paused)");
}

void WorkshopView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void WorkshopView::useOrbitCamera()
{
    if (camera.isFollowing())
        cut();

    camera.takeOver(workshop.getModel(), workshop.nodeWorlds());
    keepWithinLimits(camera.orbit, navigation);
}

void WorkshopView::reframe()
{
    camera.stopFollowing();
    camera.orbit.frame(workshop.getGpuModel().bounds);
    keepWithinLimits(camera.orbit, navigation);
    cut();
}

void WorkshopView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate() || !workshop.hasAnimations()
        || !workshop.getPlayer().isPlaying())
        return;

    workshop.update(static_cast<float>(time.delta));
    flickerCandles();
    updateTitle();
}

void WorkshopView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    resolution.apply(options, frame.pixelSize());
    renderer.render(frame,
                    workshop.getGpuModel(),
                    currentCamera(),
                    options,
                    workshop.deformation());
}

void WorkshopView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
    {
        reframe();
        repaint();
    }
}

void WorkshopView::mouseDragged(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    dragOrbitCamera(camera.orbit, event, getLocalBounds().h, navigation);
    updateTitle();
    repaint();
}

void WorkshopView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(camera.orbit, event, navigation);
    repaint();
}

void WorkshopView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale > 0.f)
    {
        useOrbitCamera();
        magnifyOrbitCamera(camera.orbit, event, navigation);
        repaint();
    }
}

void WorkshopView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    if (event.keyCode == Space && workshop.hasAnimations())
        workshop.getPlayer().togglePlaying();
    else if (event.keyCode == F)
    {
        camera.toggle(workshop.getModel(), workshop.nodeWorlds());
        keepWithinLimits(camera.orbit, navigation);
        cut();
    }
    else if (event.keyCode == R)
        reframe();
    else if (event.keyCode == T)
        setRayTracing(!options.anyRayTracing());
    else if (event.keyCode == S)
        options.shadows.enabled = !options.shadows.enabled;
    else if (event.keyCode == G)
        options.bloom.enabled = !options.bloom.enabled;
    else if (event.keyCode == A)
        options.temporalAntialiasing.enabled = !options.temporalAntialiasing.enabled;
    else if (event.keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (event.keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (event.keyCode == U)
        resolution.cycle();
    else
        return passKeyOn();

    settings.refresh();
    updateTitle();
    repaint();
}
} // namespace ClockworkWorkshopDemo
