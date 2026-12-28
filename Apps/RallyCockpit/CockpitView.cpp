#include "CockpitView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <utility>

namespace RallyCockpitDemo
{
namespace
{
constexpr auto cockpitExposure = 1.f;
constexpr auto cockpitTonemapper = Tonemapper::AcesHill;
constexpr auto cockpitEnvironmentIntensity = 1.f;
constexpr auto defaultTowardsSun = Vec3 {-0.45f, 0.82f, 0.35f};
constexpr auto sunGlowShare = 0.05f;

// Ray-traced occlusion reaching about a hand's span: the footwell, the gaps
// round the switches and the seat's bolsters, without greying the forest.
constexpr auto cockpitAoRadius = 0.3f;

// Only the switch panel's lights are bright enough for a small halo.
Blocks::BloomSettings cockpitBloom()
{
    auto bloom = Blocks::BloomSettings {};
    bloom.enabled = true;
    bloom.intensity = 0.15f;
    bloom.radius = 1.f;
    bloom.mipCount = 4;
    bloom.threshold = 4.f;
    bloom.softKnee = 0.5f;
    return bloom;
}

// The mist's few shafts where the canopy opens: the fog carries the mist
// itself, so these only add a faint forward glow towards the hidden sun.
Blocks::LightShaftSettings cockpitShafts()
{
    auto shafts = Blocks::LightShaftSettings {};
    shafts.enabled = true;
    shafts.density = 0.006f;
    shafts.anisotropy = 0.3f;
    shafts.intensity = 0.8f;
    shafts.steps = 32;
    shafts.maxDistance = 150.f;
    return shafts;
}

const PunctualLight* findSun(const Vector<PunctualLight>& lights)
{
    for (const auto& light: lights)
        if (light.type == LightType::Directional)
            return &light;

    return nullptr;
}

Vec3 towardsSun(const Vector<PunctualLight>& lights)
{
    if (auto* sun = findSun(lights))
        return -sun->direction;

    return defaultTowardsSun;
}

// Grey-green overcast mist lying in the forest: the road stays readable for
// a hundred metres or so, the far trees fade, and it thins above the
// canopy. Its glow towards the sun takes the light's tint.
Blocks::FogSettings cockpitFog(const Vector<PunctualLight>& lights)
{
    auto fog = Blocks::FogSettings {};
    fog.enabled = true;
    fog.haze.colour = {0.22f, 0.25f, 0.23f};
    fog.haze.start = 10.f;
    fog.haze.density = 0.014f;
    fog.haze.heightFalloff = 0.12f;
    fog.haze.baseHeight = 0.f;
    fog.haze.sunExponent = 6.f;

    if (auto* sun = findSun(lights))
        fog.haze.sunColour = sun->colour * sunGlowShare;

    return fog;
}

Blocks::MotionBlurSettings cockpitMotionBlur()
{
    auto blur = Blocks::MotionBlurSettings {};
    blur.enabled = true;
    blur.shutterFraction = 0.35f;
    blur.samples = 10;
    blur.maxLengthPixels = 24.f;
    return blur;
}

Blocks::RainOnGlass cockpitRain()
{
    auto rain = Blocks::RainOnGlass {};
    rain.enabled = true;
    rain.coverage = 0.4f;
    rain.dropletSize = 0.008f;
    return rain;
}

// A cool, slightly green and harder overcast grade, a little desaturated.
Blocks::ColourGradingSettings cockpitGrade()
{
    auto grade = Blocks::ColourGradingSettings {};
    grade.enabled = true;
    grade.gain = {0.94f, 0.98f, 0.96f};
    grade.saturation = 0.9f;
    grade.contrast = 1.1f;
    return grade;
}
} // namespace

ImportResult importCockpit()
{
    return importBundledGltf("RallyCockpit.glb");
}

CockpitView::CockpitView(const std::optional<FilePath>& file,
                         const BenchSettings& benchSettings)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);

    options.shadows.enabled = true;
    options.exposure = cockpitExposure;
    options.tonemapper = cockpitTonemapper;
    options.showSky = true;
    options.environmentIntensity = cockpitEnvironmentIntensity;
    options.bloom = cockpitBloom();
    options.lightShafts = cockpitShafts();
    options.motionBlur = cockpitMotionBlur();
    options.rainOnGlass = cockpitRain();
    options.colourGrading = cockpitGrade();
    enableRayTracedLighting(options, quality, cockpitAoRadius);
    setRayTracing(
        startsRayTraced(benchSettings, heavySceneStartsRayTraced(quality)));
    resolution.applyBenchSettings(benchSettings);
    readout.applyBenchSettings(benchSettings);
    setContinuous(true);
    settings.addToggle(
        "Ray tracing",
        [this] { return options.anyRayTracing(); },
        [this](bool on)
        {
            chooseRayTracing(on);
            updateTitle();
        });
    readout.adaptQuality(
        quality,
        benchSettings,
        makeRayTracingSwitch(
            renderer, options, [this](bool on) { setRayTracing(on); }));

    addLoading(file);
    loading.applyBenchSettings(benchSettings);
}

void CockpitView::addLoading(const std::optional<FilePath>& file)
{
    auto name = file ? file->fileName() : std::string {"RallyCockpit.glb"};

    loading.addWork(
        "Climbing into the car",
        [file] { return file ? importModel(*file) : importCockpit(); },
        [this, name](ImportResult result) { showModel(std::move(result), name); },
        3.f);

    // The sun is read on the worker, and nothing changes it meanwhile.
    loading.addWork(
        "Clouding the sky",
        [this]
        {
            return makeOvercastEnvironment(towardsSun(cockpit.getGpuModel().lights));
        },
        [this](const HdrImage& sky)
        {
            renderer.setEnvironment(EnvironmentLighting::fromHdr(sky));
            startScene();
        });
}

void CockpitView::showModel(ImportResult result, const std::string& name)
{
    if (!result.model)
    {
        Console::print(Strings::format(
            "RallyCockpit: failed to load {}: {}", name, result.error));
        sceneName = "Material grid (the cockpit did not load)";
        cockpit.setModel(makeMaterialGrid());
        camera.reset(cockpit.getModel(), cockpit.getGpuModel().bounds);
        return;
    }

    sceneName = name;
    cockpit.setModel(std::move(*result.model));

    if (cockpit.hasAnimations())
    {
        cockpit.getPlayer().setLooping(true);
        cockpit.getPlayer().play(0);
        cockpit.refreshPose();
    }

    camera.reset(cockpit.getModel(), cockpit.getGpuModel().bounds);
    headLook.reset();
    headLook.anchorAtSceneCamera(cockpit.getModel(), cockpit.nodeWorlds());
    printScene();
}

void CockpitView::startScene()
{
    options.fog = cockpitFog(cockpit.getGpuModel().lights);
    updateTitle();
    repaint();
}

void CockpitView::printScene() const
{
    Console::print(Strings::format("RallyCockpit: {} with {} light(s), {} clip(s){}",
                                   sceneName,
                                   cockpit.getGpuModel().lights.size(),
                                   cockpit.clipCount(),
                                   camera.hasSceneCamera() ? " and a camera" : ""));
}

void CockpitView::toggleMist()
{
    auto on = !options.fog.enabled;
    options.fog.enabled = on;
    options.lightShafts.enabled = on;
}

void CockpitView::cut()
{
    renderer.resetTemporalHistory();
}

void CockpitView::setRayTracing(bool on)
{
    setRayTracedLighting(options, on);
    options.temporalAntialiasing.enabled = on;
    options.sampleCount = on ? 1 : RenderOptions {}.sampleCount;
}

void CockpitView::chooseRayTracing(bool on)
{
    setRayTracing(on);
    readout.keepChosenRayTracing();
}

SceneCamera CockpitView::currentCamera() const
{
    if (camera.isFollowing())
        return headLook.sceneCamera();

    return camera.current(cockpit.getModel(), cockpit.nodeWorlds());
}

std::string CockpitView::statusLine() const
{
    auto playing = cockpit.hasAnimations() && cockpit.getPlayer().isPlaying();
    return Strings::format("Rally Cockpit - {} camera{}{}",
                           camera.isFollowing() ? "onboard" : "orbit",
                           options.anyRayTracing() ? " - ray traced" : "",
                           playing ? "" : " (paused)");
}

void CockpitView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void CockpitView::useOrbitCamera()
{
    if (camera.isFollowing())
        cut();

    camera.takeOver(cockpit.getModel(), cockpit.nodeWorlds());
    keepWithinLimits(camera.orbit, navigation);
}

void CockpitView::reframe()
{
    camera.stopFollowing();
    camera.orbit.frame(cockpit.getGpuModel().bounds);
    keepWithinLimits(camera.orbit, navigation);
    cut();
}

void CockpitView::useOnboardCamera()
{
    camera.follow();
    cut();
}

void CockpitView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate())
        return;

    auto timing = readout.timeUpdate();
    auto seconds = static_cast<float>(time.delta);
    auto playing = !cockpit.hasAnimations() || cockpit.getPlayer().isPlaying();

    if (playing)
    {
        if (cockpit.hasAnimations())
            cockpit.update(seconds);

        options.timeSeconds += seconds;
    }

    headLook.anchorAtSceneCamera(cockpit.getModel(), cockpit.nodeWorlds());
    headLook.advance(seconds);
}

void CockpitView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    auto timing = readout.timeRender();
    resolution.apply(options, frame.pixelSize());
    renderer.render(frame,
                    cockpit.getGpuModel(),
                    currentCamera(),
                    options,
                    cockpit.deformation());
}

void CockpitView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
    {
        reframe();
        repaint();
    }
    else if (camera.isFollowing() && pressHeadLook(headLook, event))
        repaint();
}

void CockpitView::mouseUp(const Graphics::MouseEvent& event)
{
    if (releaseHeadLook(headLook, event))
        repaint();
}

void CockpitView::mouseDragged(const Graphics::MouseEvent& event)
{
    if (camera.isFollowing() && dragHeadLook(headLook, event))
        return repaint();

    useOrbitCamera();
    dragOrbitCamera(camera.orbit, event, getLocalBounds().h, navigation);
    updateTitle();
    repaint();
}

void CockpitView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(camera.orbit, event, navigation);
    repaint();
}

void CockpitView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale > 0.f)
    {
        useOrbitCamera();
        magnifyOrbitCamera(camera.orbit, event, navigation);
        repaint();
    }
}

void CockpitView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    if (event.keyCode == Space && cockpit.hasAnimations())
        cockpit.getPlayer().togglePlaying();
    else if (event.keyCode == F && !camera.isFollowing() && camera.hasSceneCamera())
        useOnboardCamera();
    else if (event.keyCode == F)
        useOrbitCamera();
    else if (event.keyCode == R)
        reframe();
    else if (event.keyCode == T)
        chooseRayTracing(!options.anyRayTracing());
    else if (event.keyCode == S)
        options.shadows.enabled = !options.shadows.enabled;
    else if (event.keyCode == M)
        toggleMist();
    else if (event.keyCode == B)
        options.motionBlur.enabled = !options.motionBlur.enabled;
    else if (event.keyCode == W)
        options.rainOnGlass.enabled = !options.rainOnGlass.enabled;
    else if (event.keyCode == A)
        options.temporalAntialiasing.enabled = !options.temporalAntialiasing.enabled;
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
    updateTitle();
    repaint();
}
} // namespace RallyCockpitDemo
