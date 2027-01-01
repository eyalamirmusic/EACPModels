#include "HumanView.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace HumanDemo
{
namespace
{
constexpr auto simulationStep = 1.f / 60.f;
constexpr auto longestStep = 0.1f;

struct LoadedPerson
{
    ImportResult person;
    ImportResult moves;
};

LoadedPerson importPerson()
{
#ifdef HUMAN_LIGHT_ASSET
    constexpr auto personAsset = "HumanLight.glb";
#else
    constexpr auto personAsset = "Human.glb";
#endif

    return {.person = importBundledGltf(personAsset),
            .moves = importBundledGltf("HumanMoves.glb")};
}

const char* shotName(const std::optional<Shot>& shot)
{
    if (!shot)
        return "cuts of the sequence";

    switch (*shot)
    {
        case Shot::Body:
            return "full body";
        case Shot::Portrait:
            return "portrait";
        case Shot::ThreeQuarter:
            return "three-quarter";
        case Shot::Feet:
            return "feet";
    }

    return "";
}

bool isCloseUp(Shot shot)
{
    return shot == Shot::Portrait || shot == Shot::ThreeQuarter;
}

const char* onOrOff(bool on)
{
    return on ? "on" : "off";
}
} // namespace

HumanView::HumanView(const HumanStart& startToUse)
    : start(startToUse)
    , layers(startToUse.layers)
    , bench("Human", startToUse.bench)
{
    options.skinDiffusion = start.skinDiffusion;
    applyBenchSettings(options, start.bench);
    resolution.applyBenchSettings(start.bench);
    settings.setVisible(!start.bench.isTimed());
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    setContinuous(true);
    addLayerToggle("Breathing", &LifeLayers::breathing);
    addLayerToggle("Gaze", &LifeLayers::gaze);
    addLayerToggle("Hands", &LifeLayers::hands);
    addLayerToggle("Hair", &LifeLayers::hair);
    addScreenControls();
    addLoading();
    loading.applyBenchSettings(start.bench);

    if (GPU::AsyncPipelines::isSupported() && !start.bench.isTimed())
        pipelineRenderer.emplace();

    loading.isSceneComplete = [this] { return !pipelineRenderer; };
}

void HumanView::addLayerToggle(const std::string& name, bool LifeLayers::* layer)
{
    settings.addToggle(
        name,
        [this, layer] { return layers.*layer; },
        [this, layer](bool on) { layers.*layer = on; });
}

void HumanView::addScreenControls()
{
    controls.onCamera = [this] { cycleCamera(); };
    controls.onPause = [this] { togglePlaying(); };
    controls.onRestart = [this] { startOver(); };
    controls.setShown(!start.bench.isTimed());
    showControls();
}

void HumanView::showControls()
{
    auto shotOrAuto = start.heldShot ? shotName(start.heldShot) : "auto";
    controls.show(freeCamera ? "free" : shotOrAuto, playing);
}

// The list of resolutions makes the panel taller for a moment, which the picture
// does not follow.
void HumanView::layoutControls()
{
    controls.layout();

    if (freeCamera && freeCamera->reframeFor(windowShape()))
        renderer.resetTemporalHistory();

    if (isChoosingResolution(settings))
        return;

    auto before = std::exchange(panelBottom, openPanelBottom(settings));

    if (panelBottom != before)
        renderer.resetTemporalHistory();
}

void HumanView::addLoading()
{
    loading.addWork(
        "Reading the person",
        importPerson,
        [this](LoadedPerson loaded)
        {
            if (!loaded.person.model || !loaded.moves.model)
                return loading.fail(loaded.person.error + loaded.moves.error);

            auto model = makeStudio();
            firstPersonNode =
                appendModel(model, std::move(*loaded.person.model)).nodes;
            eyeNodes[0] = findNode(model, "eye_l", firstPersonNode);
            eyeNodes[1] = findNode(model, "eye_r", firstPersonNode);
            moves = std::move(*loaded.moves.model);
            stage.setModel(std::move(model));
        });

    loading.addWork("Lighting the studio",
                    makeStudioBounce,
                    [this](const HdrImage& sky)
                    { renderer.setEnvironment(EnvironmentLighting::fromHdr(sky)); });

    loading.addWork(
        "Learning to walk",
        [this]
        {
            return makeOwned<LivingPerson>(stage.getModel(), moves, firstPersonNode);
        },
        [this](OwningPointer<LivingPerson> ready)
        {
            person = std::move(ready);
            goTo(start.at);
        });
}

void HumanView::goTo(float seconds)
{
    person->setLayers(layers);
    person->restart();
    followedShot.reset();
    advance(0.f);

    for (auto left = seconds; left > 0.f; left -= simulationStep)
        advance(std::min(left, simulationStep));
}

void HumanView::advance(float deltaSeconds)
{
    person->setLayers(layers);
    person->advance(deltaSeconds, aim().eye);
    stage.showPose(person->pose());
    followPerson(deltaSeconds);
}

Shot HumanView::currentShot() const
{
    if (freeCamera)
        return freeCamera->shot;

    return start.heldShot.value_or(person->getShot());
}

Vec3 HumanView::followedTarget() const
{
    return {followed[0].value, followed[1].value, followed[2].value};
}

Vec3 HumanView::eyeCentre() const
{
    auto worlds = stage.nodeWorlds();
    return (transformPoint(worlds[eyeNodes[0]], {})
            + transformPoint(worlds[eyeNodes[1]], {}))
           * 0.5f;
}

Vec3 HumanView::shotTarget(Shot shot) const
{
    constexpr auto bodyHeight = 0.83f;
    constexpr auto feetHeight = 0.1f;

    // Below the eyes, which puts them a third of the picture from its top.
    constexpr auto belowEyes = Vec3 {0.f, 0.09f, 0.f};

    if (isCloseUp(shot))
        return eyeCentre() - belowEyes;

    const auto& ground = person->getPerformer().getRoot().position;
    return {ground.x, shot == Shot::Feet ? feetHeight : bodyHeight, ground.z};
}

void HumanView::followPerson(float deltaSeconds)
{
    constexpr auto bodySeconds = 0.2f;
    constexpr auto faceSeconds = 0.5f;
    constexpr auto freeSeconds = 0.08f;
    constexpr auto headingSeconds = 0.9f;

    auto shot = currentShot();
    const auto& root = person->getPerformer().getRoot();
    auto target = shotTarget(shot);
    auto shotSeconds = isCloseUp(shot) ? faceSeconds : bodySeconds;
    auto seconds = freeCamera ? freeSeconds : shotSeconds;
    auto wanted = Array<float, 3> {target.x, target.y, target.z};
    auto loops = !freeCamera && person->getTime() <= deltaSeconds;
    auto cuts = followedShot != shot || loops;
    followedShot = shot;

    for (int i = 0; i < 3; ++i)
    {
        if (cuts)
            followed[i].settle(wanted[i]);
        else
            followed[i].step(wanted[i], seconds, deltaSeconds);
    }

    if (!cuts)
        return followedHeading.step(root.heading, headingSeconds, deltaSeconds);

    followedHeading.settle(root.heading);
    renderer.resetTemporalHistory();
}

void HumanView::lightPerson()
{
    auto isFace = isCloseUp(currentShot());
    auto place = Footing {.position = {followed[0].value, 0.f, followed[2].value},
                          .heading = isFace ? followedHeading.value : 0.f};
    replaceLights(
        stage.getGpuModel(),
        studioLights(place, isFace ? LightPlan::Face : LightPlan::Body, quality));
}

float HumanView::Aim::verticalFov() const
{
    constexpr auto halfSensor = 12.f;
    return 2.f * std::atan(halfSensor / lens);
}

HumanView::Aim HumanView::Aim::fitted(const PictureFit& fit) const
{
    constexpr auto sensorHeight = 24.f;

    auto result = *this;
    result.lens *= fit.size;

    auto pictureHeight = length(target - eye) * sensorHeight / result.lens;
    auto rise = Vec3 {0.f, pictureHeight * fit.drop, 0.f};
    result.eye = eye + rise;
    result.target = target + rise;
    return result;
}

float HumanView::windowShape() const
{
    auto area = getLocalBounds();
    return std::max(area.w, 1.f) / std::max(area.h, 1.f);
}

// An upright window keeps three quarters of a shot's height as its width, and while
// the settings are open the shot fits between them and the buttons.
HumanView::PictureFit HumanView::pictureFit() const
{
    constexpr auto narrowestShot = 0.75f;
    constexpr auto smallestSize = 0.25f;

    auto area = getLocalBounds();

    if (area.w >= area.h)
        return {};

    auto isOpen = panelBottom > 0.f;
    auto above = isOpen ? panelBottom : 0.f;
    auto below = isOpen ? controls.coveredHeight() : 0.f;
    auto height = std::min(area.h - above - below, area.w / narrowestShot);

    return {.size = std::max(height / area.h, smallestSize),
            .drop = 0.5f * (above - below) / area.h};
}

HumanView::Aim HumanView::aim() const
{
    auto target = followedTarget();

    if (freeCamera)
    {
        auto camera = freeCamera->around(target);
        return {.eye = camera.eyePosition(),
                .target = target,
                .lens = freeCamera->lensAt(camera.distance),
                .fNumber = freeCamera->fNumberAt(camera.distance)};
    }

    auto facing = Footing {.position = target, .heading = followedHeading.value};

    switch (currentShot())
    {
        case Shot::Portrait:
            return {.eye = facing.toWorld({0.1f, 0.06f, 1.7f}),
                    .target = target,
                    .lens = 85.f,
                    .fNumber = 4.f};
        case Shot::ThreeQuarter:
            return {.eye = facing.toWorld({1.f, 0.05f, 1.32f}),
                    .target = target,
                    .lens = 85.f,
                    .fNumber = 4.f};
        case Shot::Feet:
            return {.eye = target + Vec3 {0.9f, 0.5f, 2.4f},
                    .target = target,
                    .lens = 85.f,
                    .fNumber = 8.f};
        case Shot::Body:
            break;
    }

    return {.eye = target + Vec3 {-1.2f, 0.45f, 6.9f},
            .target = target,
            .lens = 85.f,
            .fNumber = 4.f};
}

void HumanView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate() || pipelineRenderer)
        return;

    layoutControls();

    if (bench.isActive())
        bench.beginUpdate();

    if (playing)
        advance(std::min(static_cast<float>(time.delta), longestStep));

    if (bench.isActive())
        bench.endUpdate();

    updateTitle();
}

void HumanView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    resolution.apply(options, frame.pixelSize());

    if (pipelineRenderer)
        return buildPipelines(frame);

    if (!bench.isActive())
        return renderScene(frame, renderer);

    bench.beginRender();
    renderScene(frame, renderer);
    bench.endRender(describeDrawnFrame(renderer, options, frame.pixelSize()),
                    renderer.lastSceneDraws());
}

void HumanView::buildPipelines(GPU::Frame& frame)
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

void HumanView::renderScene(GPU::Frame& frame, Renderer& rendererToUse)
{
    auto shown = aim().fitted(pictureFit());
    auto& focus = options.depthOfField;
    focus.enabled = !start.bench.noDepthOfField;
    focus.focalLength = shown.lens * 0.001f;
    focus.fNumber = shown.fNumber;
    focus.focusDistance = focusDistance(shown);

    lightPerson();
    rendererToUse.render(
        frame,
        stage.getGpuModel(),
        cameraLookingAt(shown.eye, shown.target, shown.verticalFov()),
        options,
        stage.deformation());
}

float HumanView::focusDistance(const Aim& shown) const
{
    constexpr auto pupilAhead = 0.012f;

    auto forward = normalize(shown.target - shown.eye);
    auto depthTo = [&](const Vec3& point)
    { return dot(point - shown.eye, forward); };

    if (!isCloseUp(currentShot()))
        return depthTo(shown.target) - pupilAhead;

    if (!freeCamera)
        return depthTo(eyeCentre()) - pupilAhead;

    // The side of the head that faces the camera, which has the eyes only in front.
    constexpr auto headRadius = 0.09f;
    return depthTo(headCentre(headRadius)) - headRadius - pupilAhead;
}

Vec3 HumanView::headCentre(float behindEyes) const
{
    auto worlds = stage.nodeWorlds();
    auto towardsLeft = transformPoint(worlds[eyeNodes[0]], {})
                       - transformPoint(worlds[eyeNodes[1]], {});
    auto ahead = normalize(cross(towardsLeft, Vec3 {0.f, 1.f, 0.f}));
    return eyeCentre() - ahead * behindEyes;
}

// Takes over from the shot without a jump. The sequence's cuts wait until the
// viewer goes back to them.
OrbitCamera& HumanView::takeFreeCamera()
{
    if (freeCamera)
    {
        freeCamera->windowShape = windowShape();
        freeCamera->settleAt(followedTarget());
        return freeCamera->orbit;
    }

    auto from = aim();
    auto free = FreeCamera {.shot = currentShot(),
                            .isOfFace = isCloseUp(currentShot()),
                            .shotDistance = length(from.target - from.eye),
                            .shotFNumber = from.fNumber,
                            .lens = from.lens,
                            .windowShape = windowShape()};
    free.orbit.distance = free.shotDistance;
    free.orbit.lookAlong(cameraLookingAt(from.eye, from.target, from.verticalFov()));
    freeCamera = free;
    showControls();
    return freeCamera->orbit;
}

void HumanView::leaveFreeCamera()
{
    if (!freeCamera)
        return;

    freeCamera.reset();
    followedShot.reset();
    followPerson(0.f);
    showControls();
}

void HumanView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
        leaveFreeCamera();
}

void HumanView::mouseDragged(const Graphics::MouseEvent& event)
{
    // A pan would leave the person, whom the camera stays with.
    if (!loading.isLoaded() || isPanDrag(event))
        return;

    auto& orbit = takeFreeCamera();
    dragOrbitCamera(orbit, event, getLocalBounds().h);
}

void HumanView::mouseWheel(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded())
        return;

    auto& orbit = takeFreeCamera();
    wheelOrbitCamera(orbit, event);
}

void HumanView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (!loading.isLoaded() || event.magnifyScale <= 0.f)
        return;

    auto& orbit = takeFreeCamera();
    magnifyOrbitCamera(orbit, event);
}

void HumanView::cycleCamera()
{
    if (freeCamera)
        return leaveFreeCamera();

    if (!start.heldShot)
        start.heldShot = Shot::Body;
    else if (start.heldShot == Shot::Feet)
        start.heldShot.reset();
    else
        start.heldShot = static_cast<Shot>(static_cast<int>(*start.heldShot) + 1);

    followPerson(0.f);
    showControls();
}

void HumanView::togglePlaying()
{
    playing = !playing;
    showControls();
}

void HumanView::startOver()
{
    goTo(0.f);
}

void HumanView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto layer = digitKeyIndex(event.keyCode);

    if (event.keyCode == Space)
        togglePlaying();
    else if (event.keyCode == C)
        cycleCamera();
    else if (event.keyCode == R)
        startOver();
    else if (layer == 0)
        layers.breathing = !layers.breathing;
    else if (layer == 1)
        layers.gaze = !layers.gaze;
    else if (layer == 2)
        layers.hands = !layers.hands;
    else if (layer == 3)
        layers.hair = !layers.hair;
    else
        return passKeyOn();

    settings.refresh();
    updateTitle();
}

void HumanView::updateTitle()
{
    auto title =
        Strings::format("Human - {:.0f} s{} - camera: {} (C) - breathing {} (1), "
                        "gaze {} (2), hands {} (3), hair {} (4)",
                        person->getTime(),
                        playing ? "" : " [paused]",
                        freeCamera ? "free" : shotName(start.heldShot),
                        onOrOff(layers.breathing),
                        onOrOff(layers.gaze),
                        onOrOff(layers.hands),
                        onOrOff(layers.hair));

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}
} // namespace HumanDemo
