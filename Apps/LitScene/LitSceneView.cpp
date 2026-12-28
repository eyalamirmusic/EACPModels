#include "LitSceneView.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace LitSceneDemo
{
namespace
{
// Low enough that the punctual lights, and so their shadows, dominate.
constexpr auto roomEnvironmentIntensity = 0.15f;
constexpr auto roomExposure = 0.6f;

std::optional<FilePath> firstSceneFile(const Vector<std::string>& files)
{
    return sortAssetFiles(files).firstModel();
}
} // namespace

std::optional<FilePath> defaultSceneFile()
{
#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
    auto path = FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "LitRoom.glb";

    if (Files::isFile(path))
        return path;
#endif

    return bundledAssetFile("LitRoom.glb");
}

LitSceneView::LitSceneView(const std::optional<FilePath>& file)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    setAcceptsFileDrops(true);

    options.shadows.enabled = true;
    options.environmentIntensity = roomEnvironmentIntensity;
    options.exposure = roomExposure;
    settings.onResolutionChange = [this] { updateContinuous(); };
    settings.addToggle(
        "Shadows",
        [this] { return options.shadows.enabled; },
        [this](bool on)
        {
            options.shadows.enabled = on;
            updateTitle();
        });

    addLoading(file ? file : defaultSceneFile());
}

void LitSceneView::addLoading(const std::optional<FilePath>& file)
{
    loading.addWork(
        "Opening the room",
        [file] { return file ? importModel(*file) : ImportResult {}; },
        [this, file](ImportResult result)
        {
            if (!file || !showImported(std::move(result), *file))
                loadScene(makeMaterialGrid(),
                          "Material grid (no LitRoom.glb found)");
        },
        2.f);

    loading.addWork(
        "Lighting the room",
        [] { return makeNeutralEnvironment(); },
        [this](const HdrImage& neutral)
        { renderer.setEnvironment(EnvironmentLighting::fromHdr(neutral)); });
}

void LitSceneView::loadScene(Model newModel, const std::string& name)
{
    model = std::move(newModel);
    sceneName = name;
    gpuModel = GpuModel::upload(model);
    player.emplace(model);

    if (!model.animations.empty())
        player->play(0);

    camera.reset(model, gpuModel.bounds);
    updateContinuous();

    Console::print(Strings::format("LitScene: {} with {} light(s){}",
                                   sceneName,
                                   gpuModel.lights.size(),
                                   camera.hasSceneCamera() ? " and a camera" : ""));

    for (int i = 0; i < gpuModel.lights.size(); ++i)
        Console::print(Strings::format("  {}: {} light, {:.2f}",
                                       i + 1,
                                       lightTypeName(gpuModel.lights[i].type),
                                       gpuModel.lights[i].intensity));

    updateTitle();
    repaint();
}

bool LitSceneView::loadSceneFile(const FilePath& path)
{
    return showImported(importModel(path), path);
}

bool LitSceneView::showImported(ImportResult result, const FilePath& path)
{
    if (!result.model)
    {
        Console::print(Strings::format(
            "LitScene: failed to load {}: {}", path.str(), result.error));
        return false;
    }

    loadScene(std::move(*result.model), path.fileName());
    return true;
}

void LitSceneView::openFilePicker()
{
    auto pickerOptions = Apps::FilePickerOptions {};
    pickerOptions.allowedExtensions =
        pickerExtensions({.environments = false, .companions = false});
    pickerOptions.title = "Open a Scene";

    Apps::chooseFileAsync(pickerOptions,
                          [this](const std::optional<std::string>& chosen)
                          {
                              if (chosen)
                                  loadSceneFile(FilePath {*chosen});
                          });
}

bool LitSceneView::hasFlyThrough() const
{
    return camera.hasSceneCamera() && !model.animations.empty();
}

void LitSceneView::updateContinuous()
{
    setContinuous(hasFlyThrough() || resolution.upscales());
}

Vector<Mat4> LitSceneView::posedWorlds() const
{
    return player ? worldMatrices(model, player->evaluate(model))
                  : worldMatrices(model);
}

SceneCamera LitSceneView::currentCamera() const
{
    if (!camera.isFollowing())
        return camera.orbit.sceneCamera();

    auto worlds = posedWorlds();
    return camera.current(model, worlds);
}

void LitSceneView::toggleLightShadow(int lightIndex)
{
    if (lightIndex < 0 || lightIndex >= gpuModel.lights.size())
        return;

    auto& light = gpuModel.lights[lightIndex];
    light.castsShadows = !light.castsShadows;
    Console::print(Strings::format("LitScene: light {} {} shadows",
                                   lightIndex + 1,
                                   light.castsShadows ? "casts" : "casts no"));
}

std::string LitSceneView::statusLine() const
{
    auto cameraName = camera.isFollowing() ? "fly-through" : "orbit";
    auto time = player && hasFlyThrough() ? player->getTime() : 0.f;
    return Strings::format("Lit Scene - {} - {} camera {:.1f} s - shadows {}",
                           sceneName,
                           cameraName,
                           time,
                           options.shadows.enabled ? "on" : "off");
}

void LitSceneView::updateTitle()
{
    auto title = withTouchNavigationHint(statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void LitSceneView::useOrbitCamera()
{
    if (!camera.isFollowing())
        return;

    auto worlds = posedWorlds();
    camera.takeOver(model, worlds);
}

void LitSceneView::toggleFlyThrough()
{
    auto worlds = posedWorlds();
    camera.toggle(model, worlds);
}

void LitSceneView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate() || !player || !camera.isFollowing())
        return;

    player->update(static_cast<float>(time.delta));
    updateTitle();
}

void LitSceneView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    resolution.apply(options, frame.pixelSize());
    renderer.render(frame, gpuModel, currentCamera(), options);
}

void LitSceneView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
    {
        camera.stopFollowing();
        camera.orbit.frame(gpuModel.bounds);
        repaint();
    }
}

void LitSceneView::mouseDragged(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    dragOrbitCamera(camera.orbit, event, getLocalBounds().h);
    updateTitle();
    repaint();
}

void LitSceneView::mouseWheel(const Graphics::MouseEvent& event)
{
    useOrbitCamera();
    wheelOrbitCamera(camera.orbit, event);
    repaint();
}

void LitSceneView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (event.magnifyScale > 0.f)
    {
        useOrbitCamera();
        magnifyOrbitCamera(camera.orbit, event);
        repaint();
    }
}

void LitSceneView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto digit = digitKeyIndex(event.keyCode);

    if (digit >= 0)
        toggleLightShadow(digit);
    else if (event.keyCode == Space && player)
        player->togglePlaying();
    else if (event.keyCode == F)
        toggleFlyThrough();
    else if (event.keyCode == S)
        options.shadows.enabled = !options.shadows.enabled;
    else if (event.keyCode == E)
        options.environmentIntensity =
            options.environmentIntensity > 0.f ? 0.f : roomEnvironmentIntensity;
    else if (event.keyCode == Equals)
        options.exposure = stepExposure(options.exposure, 0.5f);
    else if (event.keyCode == Minus)
        options.exposure = stepExposure(options.exposure, -0.5f);
    else if (event.keyCode == R)
    {
        camera.stopFollowing();
        camera.orbit.frame(gpuModel.bounds);
    }
    else if (event.keyCode == U)
        resolution.cycle();
    else if (event.keyCode == O)
        openFilePicker();
    else
        return passKeyOn();

    settings.refresh();
    updateTitle();
    repaint();
}

bool LitSceneView::fileDragEnter(const Vector<std::string>& files, Graphics::Point)
{
    return firstSceneFile(files).has_value();
}

bool LitSceneView::fileDragMove(const Vector<std::string>& files, Graphics::Point)
{
    return firstSceneFile(files).has_value();
}

void LitSceneView::filesDropped(const Vector<std::string>& files, Graphics::Point)
{
    if (!loading.finishNow())
        return;

    if (auto path = firstSceneFile(files))
        loadSceneFile(*path);
}
} // namespace LitSceneDemo
