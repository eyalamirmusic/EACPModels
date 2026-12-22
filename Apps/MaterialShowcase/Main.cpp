#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace MaterialShowcaseDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

namespace
{
using EnvironmentSource = NamedEnvironment;

struct ShowcaseInputs
{
    Vector<FilePath> models;
    Vector<FilePath> environments;
    bool startWithExtensions = false;
};

template <typename Paths>
ShowcaseInputs sortFiles(const Paths& files)
{
    auto sorted = sortAssetFiles(files);
    return {.models = sorted.models, .environments = sorted.environments};
}

PickableFiles showcasePickable()
{
    return {.obj = false, .blend = false};
}

void printGalleryLegend()
{
    Console::print("MaterialShowcase: KHR_materials_* gallery, left to right, "
                   "each sweeping from bottom to top:");

    for (int index = 0; index < galleryColumnCount; ++index)
    {
        auto column = galleryColumn(index);
        Console::print(Strings::format(
            "  {:<32} {}", extensionName(column), sweepDescription(column)));
    }
}
} // namespace

// The scenes N steps through: the metallic x roughness grid, the
// KHR_materials_* gallery, then each model opened, picked or dropped.
constexpr auto gridScene = 0;
constexpr auto extensionScene = 1;
constexpr auto firstModelScene = 2;

struct ShowcaseView final : TouchNavigable<GPU::GPUView>
{
    explicit ShowcaseView(const ShowcaseInputs& inputs = {}, int samples = 4)
        : environments(builtInEnvironments())
        , models(inputs.models)
    {
        setSampleCount(1);
        options.sampleCount = samples;
        options.showSky = true;
        setHandlesMouseEvents(true);
        setGrabsFocusOnMouseDown(true);
        setAcceptsFileDrops(true);
        settings.onResolutionChange = [this]
        { setContinuous(resolution.upscales()); };

        auto builtInCount = environments.size();

        for (const auto& path: inputs.environments)
            addEnvironmentFile(path);

        selectEnvironment(environments.size() > builtInCount ? builtInCount : 0);

        if (!models.empty())
            showScene(firstModelScene);
        else
            showScene(inputs.startWithExtensions ? extensionScene : gridScene);
    }

    int sceneCount() const { return firstModelScene + models.size(); }

    void showScene(int index)
    {
        sceneIndex = wrapIndex(index, sceneCount());

        if (sceneIndex == gridScene)
            showModel(makeMaterialGrid(gridSettings), "metallic x roughness grid");
        else if (sceneIndex == extensionScene)
            showExtensionGallery();
        else
            showModelScene(sceneIndex - firstModelScene);
    }

    void showExtensionGallery()
    {
        showModel(makeExtensionGallery(gallerySettings), "KHR_materials_* gallery");
        printGalleryLegend();
    }

    bool showsSphereSweep() const { return sceneIndex < firstModelScene; }

    // A sweep is a flat panel, seen square on and closer than the bounding
    // sphere framing, which leaves room to orbit a model.
    void frameCamera()
    {
        if (showsSphereSweep())
            camera.frame(gpuModel.bounds, {.yaw = 0.f, .pitch = 0.f, .zoom = 0.6f});
        else
            camera.frame(gpuModel.bounds);
    }

    // A model that no longer loads leaves the list.
    void showModelScene(int modelIndex)
    {
        if (loadModelFile(models[modelIndex]))
            return;

        models.erase(models.begin() + modelIndex);
        showScene(gridScene);
    }

    void showModel(const Model& model, const std::string& title)
    {
        gpuModel = GpuModel::upload(model);
        frameCamera();
        modelTitle = title;
        updateTitle();
        repaint();
    }

    bool loadModelFile(const FilePath& path)
    {
        auto result = importModel(path);

        if (!result.model)
        {
            Console::print(Strings::format("MaterialShowcase: failed to load {}: {}",
                                           path.str(),
                                           result.error));
            return false;
        }

        showModel(*result.model, path.fileName());
        return true;
    }

    bool addEnvironmentFile(const FilePath& path)
    {
        auto image = loadHdr(path);

        if (!image)
        {
            Console::print(Strings::format(
                "MaterialShowcase: failed to load environment {}", path.str()));
            return false;
        }

        environments.add(EnvironmentSource {path.fileName(), std::move(*image)});
        return true;
    }

    void selectEnvironment(int index)
    {
        if (environments.empty())
            return;

        environmentIndex = wrapIndex(index, environments.size());
        const auto& source = environments[environmentIndex];
        renderer.setEnvironment(EnvironmentLighting::fromHdr(source.image));
        Console::print(
            Strings::format("MaterialShowcase: environment {}", source.name));
        updateTitle();
        repaint();
    }

    void updateTitle()
    {
        if (auto* window = getWindow())
            window->setTitle(withTouchNavigationHint(
                Strings::format("Material Showcase - {} - {}",
                                modelTitle,
                                environments[environmentIndex].name)));
    }

    void loadFiles(const ShowcaseInputs& inputs)
    {
        if (!inputs.models.empty())
        {
            auto firstNew = models.size();
            models.addFrom(inputs.models);
            showScene(firstModelScene + firstNew);
        }

        auto added = false;

        for (const auto& path: inputs.environments)
            added = addEnvironmentFile(path) || added;

        if (added)
            selectEnvironment(environments.size() - 1);
    }

    void openFilePicker()
    {
        auto pickerOptions = Apps::FilePickerOptions {};
        pickerOptions.allowedExtensions = pickerExtensions(showcasePickable());
        pickerOptions.title = "Open HDR Environments or glTF Models";
        pickerOptions.allowMultiple = true;

        Apps::chooseFilesAsync(pickerOptions,
                               [this](const Vector<std::string>& chosen)
                               { loadFiles(sortFiles(chosen)); });
    }

    void mouseDown(const Graphics::MouseEvent& event) override
    {
        if (isReframeClick(event))
            reframe();
    }

    void mouseDragged(const Graphics::MouseEvent& event) override
    {
        if (dragOrbitCamera(camera, event, getLocalBounds().h))
            repaint();
    }

    void mouseWheel(const Graphics::MouseEvent& event) override
    {
        if (wheelOrbitCamera(camera, event))
            repaint();
    }

    void mouseMagnify(const Graphics::MouseEvent& event) override
    {
        if (magnifyOrbitCamera(camera, event))
            repaint();
    }

    void keyDown(const Graphics::KeyEvent& event) override
    {
        if (event.keyCode == Graphics::KeyCode::E)
            selectEnvironment(environmentIndex + 1);
        else if (event.keyCode == Graphics::KeyCode::G)
            showScene(gridScene);
        else if (event.keyCode == Graphics::KeyCode::X)
            showScene(extensionScene);
        else if (event.keyCode == Graphics::KeyCode::N)
            showScene(sceneIndex + 1);
        else if (event.keyCode == Graphics::KeyCode::R)
            reframe();
        else if (event.keyCode == Graphics::KeyCode::B)
            toggleSky();
        else if (event.keyCode == Graphics::KeyCode::I)
            toggleEnvironmentLight();
        else if (event.keyCode == Graphics::KeyCode::O)
            openFilePicker();
        else if (event.keyCode == Graphics::KeyCode::U)
            resolution.cycle();
        else if (event.keyCode == Graphics::KeyCode::T)
            nextTonemapperChoice();
        else if (event.keyCode == Graphics::KeyCode::Equals)
            changeExposure(0.5f);
        else if (event.keyCode == Graphics::KeyCode::Minus)
            changeExposure(-0.5f);
        else
            passKeyOn();
    }

    bool fileDragEnter(const Vector<std::string>& files, Graphics::Point) override
    {
        return acceptsAny(files);
    }

    bool fileDragMove(const Vector<std::string>& files, Graphics::Point) override
    {
        return acceptsAny(files);
    }

    void filesDropped(const Vector<std::string>& files, Graphics::Point) override
    {
        loadFiles(sortFiles(files));
    }

    static bool acceptsAny(const Vector<std::string>& files)
    {
        auto sorted = sortFiles(files);
        return !sorted.models.empty() || !sorted.environments.empty();
    }

    void reframe()
    {
        frameCamera();
        repaint();
    }

    void toggleSky()
    {
        options.showSky = !options.showSky;
        repaint();
    }

    void toggleEnvironmentLight()
    {
        options.environmentIntensity =
            options.environmentIntensity > 0.f ? 0.f : 1.f;
        Console::print(
            Strings::format("MaterialShowcase: environment light {}",
                            options.environmentIntensity > 0.f ? "on" : "off"));
        repaint();
    }

    void nextTonemapperChoice()
    {
        options.tonemapper = nextTonemapper(options.tonemapper);
        Console::print(Strings::format("MaterialShowcase: tonemapper {}",
                                       tonemapperName(options.tonemapper)));
        repaint();
    }

    void changeExposure(float stops)
    {
        options.exposure = stepExposure(options.exposure, stops);
        Console::print(
            Strings::format("MaterialShowcase: exposure {:.3f}", options.exposure));
        repaint();
    }

    void render(GPU::Frame& frame) override
    {
        resolution.apply(options, frame.pixelSize());
        renderer.render(frame, gpuModel, camera, options);
    }

    MaterialGridSettings gridSettings;
    ExtensionGallerySettings gallerySettings;
    Vector<EnvironmentSource> environments;
    int environmentIndex = 0;
    Vector<FilePath> models;
    int sceneIndex = gridScene;
    std::string modelTitle;
    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};
};

Graphics::WindowOptions showcaseWindowOptions()
{
    return {.title = "Material Showcase",
            .width = 1100,
            .height = 800,
            .minWidth = 480,
            .minHeight = 320};
}

// The view has no window while it is built, so the title naming its model and
// environment is set once the window holds it.
struct ShowcaseApp
{
    explicit ShowcaseApp(const ShowcaseInputs& inputs)
        : shown(showcaseWindowOptions(), inputs)
    {
        shown.view.updateTitle();
    }

    Graphics::ViewWindow<ShowcaseView> shown;
};
} // namespace MaterialShowcaseDemo

int main(int argc, char** argv)
{
    auto startWithExtensions = false;
    auto paths = eacp::Vector<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "MaterialShowcase",
        "PBR spheres sweeping metallic and roughness, and the KHR_materials_* "
        "extensions."};
    cli.flag("--extensions",
             startWithExtensions,
             "start on the KHR_materials_* gallery rather than the grid");
    cli.positional(paths,
                   "files",
                   "optional .hdr environments and .glb or .gltf models, shown "
                   "instead of the sphere grid; N steps through them");

    auto capture = EACPModels::Controls::CaptureOptions {};
    addCaptureOptions(cli, capture);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    auto inputs = MaterialShowcaseDemo::sortFiles(paths);
    inputs.startWithExtensions = startWithExtensions;

    if (capture.isWanted())
    {
        auto view = MaterialShowcaseDemo::ShowcaseView {inputs};
        return renderCapture(
            view, view.settings, view.resolution, capture, "MaterialShowcase");
    }

    return eacp::Apps::run<MaterialShowcaseDemo::ShowcaseApp>(inputs);
}
