#include "TempleView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace SunkenTempleDemo
{
namespace
{
constexpr auto orbitSensitivity = 0.35f;
constexpr auto focusReach = 60.f;

// A stirring hand grows with its distance, to leave a wake as wide on the
// screen.
constexpr auto stirRadiusPerUnit = 0.035f;
constexpr auto smallestStirRadius = 0.14f;
constexpr auto largestStirRadius = 0.45f;
constexpr auto stirDepthPerRadius = 1.f;

float stirRadiusAt(float distance)
{
    return std::clamp(
        distance * stirRadiusPerUnit, smallestStirRadius, largestStirRadius);
}

// The courtyard and the way in, above the paving and under the clouds.
Bounds flyableSpace()
{
    auto space = Bounds {};
    space.include(Vec3 {-8.4f, 0.5f, -8.f});
    space.include(Vec3 {8.4f, 14.f, 22.f});
    return space;
}

Bounds courtyard()
{
    auto bounds = Bounds {};
    bounds.include(Vec3 {-6.f, 0.f, -9.f});
    bounds.include(Vec3 {6.f, 5.f, 5.f});
    return bounds;
}

const char* onOff(bool on)
{
    return on ? "on" : "off";
}

// Tracing without ray queries takes a desktop hundreds of milliseconds a
// frame at Full's grid: T still turns it on.
bool templeStartsRayTraced(DeviceQuality quality)
{
    auto runsAtFullGrid = quality == DeviceQuality::Full;
    return rayTracingIsAffordable(quality)
           && (!runsAtFullGrid || GPU::Device::shared().supportsRayQueries());
}

// How many whole drops have come due, keeping the rest for later.
int takeDue(float& due, float perSecond, float seconds)
{
    due += perSecond * seconds;
    auto whole = std::floor(due);
    due -= whole;
    return static_cast<int>(whole);
}

struct OpenedTemple
{
    Model model;
    SolidScene solids;
    // Why it is a material grid instead, or empty.
    std::string error;
};

OpenedTemple openTemple()
{
    auto result = importBundledGltf(templeAsset());
    auto opened = OpenedTemple {};

    if (result.model)
        opened.model = gatherRepeats(std::move(*result.model));
    else
    {
        opened.model = makeMaterialGrid();
        opened.error = result.error;
    }

    opened.solids = SolidScene {opened.model};
    return opened;
}
} // namespace

TempleView::TempleView(DeviceQuality qualityToUse,
                       const BenchSettings& benchSettings)
    : quality(qualityToUse)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    setContinuous(true);

    navigation.sensitivity = orbitSensitivity;
    navigation.room = flyableSpace();

    options = makeTempleOptions(quality, pool);
    setRayTracedLighting(
        options, startsRayTraced(benchSettings, templeStartsRayTraced(quality)));
    resolution.applyBenchSettings(benchSettings);
    addSettingsToggles();
    readout.applyBenchSettings(benchSettings);
    readout.adaptQuality(
        quality,
        benchSettings,
        makeRayTracingSwitch(renderer,
                             options,
                             [this](bool on)
                             { setRayTracedLighting(options, on); }));
    addLoading();
    loading.applyBenchSettings(benchSettings);
}

void TempleView::addLoading()
{
    auto scene = std::make_shared<Model>();

    loading.addWork(
        "Finding the temple",
        openTemple,
        [this, scene](OpenedTemple opened)
        {
            loaded = opened.error.empty();
            solids = std::move(opened.solids);
            *scene = std::move(opened.model);

            if (!loaded)
                Console::print(Strings::format("SunkenTemple: {}", opened.error));
        },
        4.f);
    loading.add("Raising the stones", [this, scene] { showModel(*scene); });
    loading.add("Gathering the storm", [this, scene] { startWeather(*scene); });
    loading.addWork(
        "Waiting for the dawn",
        [] { return Blocks::Atmosphere {skyFor(momentAt(0.f), {})}; },
        [this](const Blocks::Atmosphere& dawn)
        {
            sky = makeOwned<LiveSky>(dawn);
            startScene();
        });
    loading.isSceneComplete = [this] { return isSkyDone(); };
}

void TempleView::showModel(const Model& model)
{
    gpuModel = GpuModel::upload(model);
    darkenReflectedStone(gpuModel);
    openCrownsToReflections(gpuModel, model);
    glyphs = GlyphGlow {gpuModel, model};
    reflectedHaze = ReflectedHaze {gpuModel, model};
    letPlantsSway(gpuModel, model);
    reframe();
}

void TempleView::startWeather(const Model& model)
{
    pool = findPool(model);
    weather = makeOwned<TempleWeather>(model, pool, quality);
    floating = FloatingPlants {model, weather->getWaterfallLanding()};
}

void TempleView::startScene()
{
    options.waterSurface = makeTempleOptions(quality, pool).waterSurface;
    options.waterSurface.enabled = loaded;

    if (loaded)
        weather->attachTo(options);

    ripples.setSettings(makePoolRipples(quality, pool));
    jumpTo(0.f);
}

// The first frame drawn bakes the sky, unless its textures could not be made.
bool TempleView::isSkyDone() const
{
    auto* lighting = renderer.atmosphereLighting();
    return lighting == nullptr || lighting->isBaked() || !lighting->isValid();
}

void TempleView::drawRepeatably(SkyBuilding building)
{
    sky->building = building;
}

void TempleView::cut()
{
    renderer.resetTemporalHistory();
    refocusAtOnce = true;
}

void TempleView::jumpTo(float seconds)
{
    loopTime = wrapToLoop(seconds);
    auto moment = momentAt(loopTime + hourOffset);
    applyMoment(options, moment);
    sky->jumpTo(skyFor(moment, cloudOffset));
    applySkyToMist(options, sky->getAtmosphere());
    weather->jumpTo(moment, hourOf(loopTime));
    weather->light(gpuModel, options, keyLight, sky->getAtmosphere());
    renderer.setAtmosphereNow(sky->getAtmosphere());
    cut();
    updateTitle();
}

void TempleView::followFlight()
{
    following = true;
    cut();
    updateTitle();
}

void TempleView::useOrbitCamera()
{
    if (!following)
        return;

    orbit.distance = 7.f;
    orbit.lookAlong(currentCamera());
    keepWithinLimits(orbit, navigation);
    following = false;
}

void TempleView::reframe()
{
    orbit.frame(courtyard(), {.yaw = 0.f, .pitch = 0.18f, .zoom = 0.7f});
    keepWithinLimits(orbit, navigation);
}

void TempleView::showCourtyard()
{
    following = false;
    reframe();
    cut();
    updateTitle();
}

float TempleView::hourOf(float seconds) const
{
    return wrapToLoop(seconds + hourOffset);
}

SceneCamera TempleView::currentCamera() const
{
    return following ? flightCameraAt(loopTime) : orbit.sceneCamera();
}

std::string TempleView::statusLine() const
{
    return Strings::format("Sunken Temple - {} camera - {:.0f} / {:.0f} s{}",
                           following ? "flight" : "orbit",
                           loopTime,
                           loopSeconds,
                           playing ? "" : " (hour stopped)");
}

void TempleView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void TempleView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate())
        return;

    auto timing = readout.timeUpdate();
    auto seconds = static_cast<float>(std::max(time.delta, 0.0));

    if (seconds > 0.f)
        options.autoExposure.deltaSeconds = seconds;

    auto loopStep = playing ? seconds : 0.f;
    loopTime = wrapToLoop(loopTime + loopStep);

    auto moment = momentAt(loopTime + hourOffset);
    applyMoment(options, moment);
    glyphs.apply(gpuModel, moment);
    options.exposure *= exposureCompensation;
    options.timeSeconds += seconds;
    options.waterSurface.secondsSinceSurfacing =
        following ? secondsSinceSurfacing(loopTime, pool.level) : -1.f;
    cloudOffset = cloudOffset + cloudDrift(moment, seconds);

    followSky(moment);
    pendingWaterSeconds += seconds;
    weather->advance(moment, hourOf(loopTime), loopStep, ripples);
    weather->light(gpuModel, options, keyLight, sky->getAtmosphere());
    reflectedHaze.apply(gpuModel, options);
    weather->showFrom(currentCamera().eye, pool, options);
    weather->strikeBefore(currentCamera().eye);
    breakTheSurface(seconds);
    options.wind = windFor(moment);
    floating.update(moment, seconds);
    focusOn(currentCamera(), seconds);
    updateTitle();
}

void TempleView::followSky(const TempleMoment& moment)
{
    if (sky->follow(skyFor(moment, cloudOffset)))
        renderer.setAtmosphere(sky->getAtmosphere());

    applySkyToMist(options, sky->getAtmosphere());
}

// The camera going in or coming out sets the water lapping at its lens.
void TempleView::breakTheSurface(float seconds)
{
    constexpr auto reach = 0.45f;
    constexpr auto dropsPerSecond = 16.f;
    auto camera = currentCamera();
    auto nearness = 1.f - std::abs(camera.eye.y - pool.level) / reach;

    if (nearness <= 0.f || !pool.contains(camera.eye))
        return;

    auto ahead = camera.eye + normalize(camera.forward()) * 0.25f;
    auto lapping = takeDue(cameraDropsDue, dropsPerSecond, seconds);

    for (int i = 0; i < lapping; ++i)
        ripples.addDrop(
            {ahead.x + random.get(-0.4f, 0.4f), ahead.z + random.get(-0.4f, 0.4f)},
            random.get(0.1f, 0.17f),
            random.get(0.03f, 0.055f) * nearness);
}

// The flight's lens pulls focus to what stands in the middle of the picture
// over a fraction of a second; the orbit camera keeps everything sharp.
void TempleView::focusOn(const SceneCamera& shown, float seconds)
{
    constexpr auto focusPullPerSecond = 7.f;
    auto& lens = options.depthOfField;
    lens.enabled = wantsDepthOfField && following && loaded;

    if (!lens.enabled)
        return;

    auto aim = Ray {shown.eye, normalize(shown.forward())};
    auto target = solids.firstHit(aim, focusReach)
                      .value_or(length(flightTargetAt(loopTime) - shown.eye));
    auto toSurface = pool.level - shown.eye.y;

    // From under it, what shows in the surface or through it lies on it; a
    // lens about to break it looks beyond.
    constexpr auto breakingThrough = 0.45f;

    if (toSurface > breakingThrough && aim.direction.y > 0.05f)
        target = std::min(target, toSurface / aim.direction.y);

    auto pull = refocusAtOnce ? 1.f : std::min(focusPullPerSecond * seconds, 1.f);
    lens.focusDistance += (target - lens.focusDistance) * pull;
    refocusAtOnce = false;
}

void TempleView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    auto timing = readout.timeRender();
    resolution.apply(options, frame.pixelSize());

    if (loaded)
    {
        {
            auto pass = frame.beginCompute("Ripples");
            ripples.advance(pass, std::exchange(pendingWaterSeconds, 0.f));
        }

        weather->simulate(frame);
    }

    options.waterSurface.ripples = ripples.getField();

    auto afloat = ModelDeformation {};
    afloat.nodeWorldMatrices = floating.getNodeMatrices();
    renderer.render(frame, gpuModel, currentCamera(), options, afloat);
}

Ray TempleView::rayThrough(const Graphics::Point& point) const
{
    auto bounds = getLocalBounds();
    auto camera = currentCamera();
    auto tangent = std::tan(0.5f * camera.verticalFov);
    auto across =
        (2.f * (point.x - bounds.x) / bounds.w - 1.f) * bounds.w / bounds.h;
    auto up = 1.f - 2.f * (point.y - bounds.y) / bounds.h;
    auto inView = Vec3 {across * tangent, up * tangent, -1.f};
    auto world = camera.view.inverted();
    return {camera.eye, normalize(transformPoint(world, inView) - camera.eye)};
}

std::optional<TempleView::WaterTouch>
    TempleView::waterUnder(const Graphics::Point& point) const
{
    auto ray = rayThrough(point);

    if (!loaded || std::abs(ray.direction.y) < 1e-4f)
        return {};

    auto distance = (pool.level - ray.origin.y) / ray.direction.y;
    auto touched = ray.pointAt(distance);

    if (distance <= 0.f || !pool.contains(touched) || solids.firstHit(ray, distance))
        return {};

    return WaterTouch {{touched.x, touched.z}, stirRadiusAt(distance)};
}

void TempleView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
        return followFlight();

    if (event.button != Graphics::MouseButton::Left || isPanDrag(event))
        return;

    lastTouch = waterUnder(event.pos);
    stirring = lastTouch.has_value();

    if (!stirring)
        return;

    auto depth = lastTouch->radius * stirDepthPerRadius;
    ripples.addDrop(lastTouch->position, lastTouch->radius, depth);
    floating.disturb(lastTouch->position, lastTouch->radius, depth);
}

void TempleView::mouseDragged(const Graphics::MouseEvent& event)
{
    if (stirring)
    {
        auto touch = waterUnder(event.pos);

        if (touch && lastTouch)
        {
            auto depth = touch->radius * stirDepthPerRadius;
            ripples.addStroke(
                lastTouch->position, touch->position, touch->radius, depth);
            floating.disturb(touch->position, touch->radius, 0.4f * depth);
        }

        lastTouch = touch;
        return;
    }

    useOrbitCamera();
    dragOrbitCamera(orbit, event, getLocalBounds().h, navigation);
    updateTitle();
}

void TempleView::mouseUp(const Graphics::MouseEvent&)
{
    stirring = false;
}

void TempleView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(orbit, event, navigation);
}

void TempleView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale > 0.f)
    {
        useOrbitCamera();
        magnifyOrbitCamera(orbit, event, navigation);
    }
}

void TempleView::setMist(bool on)
{
    options.fog.enabled = on;
    options.lightShafts.enabled = on;
}

void TempleView::chooseRayTracing(bool on)
{
    setRayTracedLighting(options, on);
    readout.keepChosenRayTracing();
}

void TempleView::addSettingsToggles()
{
    settings.addToggle(
        "Ray tracing",
        [this] { return options.anyRayTracing(); },
        [this](bool on) { chooseRayTracing(on); });
    settings.addToggle(
        "Mist",
        [this] { return options.fog.enabled; },
        [this](bool on) { setMist(on); });
}

void TempleView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    if (event.keyCode == Num1)
        jumpTo(dawnSeconds);
    else if (event.keyCode == Num2)
        jumpTo(stormSeconds);
    else if (event.keyCode == Num3)
        jumpTo(duskSeconds);
    else if (event.keyCode == Num4)
        jumpTo(nightSeconds);
    else if (event.keyCode == Space)
        playing = !playing;
    else if (event.keyCode == F && following)
        useOrbitCamera();
    else if (event.keyCode == F)
        followFlight();
    else if (event.keyCode == R)
        showCourtyard();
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
        setMist(!options.fog.enabled);
    else if (event.keyCode == D)
        wantsDepthOfField = !wantsDepthOfField;
    else if (event.keyCode == Equals)
        exposureCompensation = stepExposure(exposureCompensation, 0.5f);
    else if (event.keyCode == Minus)
        exposureCompensation = stepExposure(exposureCompensation, -0.5f);
    else if (event.keyCode == U)
        resolution.cycle();
    else if (event.keyCode == Y)
        readout.toggle();
    else
        return passKeyOn();

    settings.refresh();
    Console::print(Strings::format(
        "SunkenTemple: shadows {}, bloom {}, TAA {}, auto-exposure {}, grading {}, "
        "ray tracing {}, mist {}, depth of field {}, exposure {:.2f}, render "
        "scale {}",
        onOff(options.shadows.enabled),
        onOff(options.bloom.enabled),
        onOff(options.temporalAntialiasing.enabled),
        onOff(options.autoExposure.enabled),
        onOff(options.colourGrading.enabled),
        onOff(options.anyRayTracing()),
        onOff(options.fog.enabled),
        onOff(wantsDepthOfField),
        exposureCompensation,
        resolution.modeName()));
    updateTitle();
}
} // namespace SunkenTempleDemo
