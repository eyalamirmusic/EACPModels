#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/TemporaryFile.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <chrono>
#include <optional>
#include <string>

namespace ViewerDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

namespace
{
struct ViewerFiles
{
    std::optional<FilePath> model;
    std::optional<FilePath> environment;

    // A folder (or file) to watch in place of `model`: the live-link folder.
    std::optional<FilePath> watch;
    FilePath blender;
    bool shadows = false;
    bool temporal = false;

    bool empty() const { return !model && !environment; }
};

LiveModelOptions liveOptionsFor(const ViewerFiles& files)
{
    auto options = LiveModelOptions {};
    options.blend.blender.explicitPath = files.blender;
    return options;
}

template <typename Paths>
ViewerFiles sortFiles(const Paths& files)
{
    auto sorted = sortAssetFiles(files);
    auto viewerFiles = ViewerFiles {};
    viewerFiles.model = sorted.firstModel();
    viewerFiles.environment = sorted.firstEnvironment();
    return viewerFiles;
}
} // namespace

struct ViewerView final : TouchNavigable<GPU::GPUView>
{
    explicit ViewerView(const ViewerFiles& initialFiles = {}, int samples = 4)
        : live(liveOptionsFor(initialFiles))
    {
        setSampleCount(1);
        options.sampleCount = samples;
        options.shadows.enabled = initialFiles.shadows;
        options.temporalAntialiasing.enabled = initialFiles.temporal;
        options.autoExposure.enabled = initialFiles.temporal;
        setHandlesMouseEvents(true);
        setGrabsFocusOnMouseDown(true);
        setAcceptsFileDrops(true);

        live.onUpdate = [this](const LiveModelUpdate& update)
        { modelUpdated(update); };
        live.onError = [this](const std::string& error) { reportError(error); };

        if (initialFiles.watch)
            watch(*initialFiles.watch);
        else if (initialFiles.model)
            openModelFile(*initialFiles.model);

        if (live.getShownPath().empty())
            showModel(makeColouredCube(), false);

        if (initialFiles.environment)
            loadEnvironmentFile(*initialFiles.environment);
    }

    const Model& model() const { return shown.getModel(); }
    const GpuModel& gpuModel() const { return shown.getGpuModel(); }

    void showModel(const Model& modelToShow, bool keepCamera)
    {
        auto clip = keepCamera ? shown.getPlayer().getClip() : 0;

        shown.setModel(modelToShow);
        playClip(clip);

        if (!keepCamera)
            camera.frame(gpuModel().bounds);

        updateContinuous();
        repaint();
    }

    // A reload keeps the camera (and the clip), so an edit saved in Blender
    // shows up where the user was looking.
    void modelUpdated(const LiveModelUpdate& update)
    {
        showModel(update.model, update.reloaded);

        if (update.reloaded)
            ++reloadCount;

        Console::print(Strings::format("Viewer: {} {}",
                                       update.reloaded ? "reloaded" : "showing",
                                       update.path.str()));

        if (auto* window = getWindow())
            window->setTitle(Strings::format("Blender Model Viewer - {}",
                                             update.path.fileName()));
    }

    void reportError(const std::string& error)
    {
        ++errorCount;
        Console::print(Strings::format("Viewer: failed to load {}", error));
    }

    void watch(const FilePath& fileOrFolder)
    {
        live.open(fileOrFolder);
        Console::print(Strings::format("Viewer: watching {}", fileOrFolder.str()));
    }

    // The file is watched from then on: saving it again reloads it.
    void openModelFile(const FilePath& path)
    {
        live.open(path);

        if (live.isConverting())
            Console::print(Strings::format("Viewer: exporting {} through Blender",
                                           path.fileName()));
    }

    void playClip(int clip)
    {
        if (!shown.hasAnimations())
        {
            shown.refreshPose();
            return;
        }

        auto count = shown.clipCount();
        auto wrappedClip = wrapIndex(clip, count);
        auto& player = shown.getPlayer();
        player.play(wrappedClip);
        player.setLooping(true);
        shown.refreshPose();

        const auto& name = model().animations[wrappedClip].name;
        Console::print(Strings::format("Viewer: clip {}/{} {}",
                                       wrappedClip + 1,
                                       count,
                                       name.empty() ? "(unnamed)" : name));
    }

    void togglePlayback()
    {
        if (!shown.hasAnimations())
            return;

        shown.getPlayer().togglePlaying();
        updateContinuous();
    }

    // Temporal antialiasing settles over frames, and auto-exposure adapts
    // over time, so either keeps the view drawing as playback does.
    void updateContinuous()
    {
        auto playing = shown.hasAnimations() && shown.getPlayer().isPlaying();
        setContinuous(playing || options.temporalAntialiasing.enabled
                      || options.autoExposure.enabled);
    }

    void update(Threads::FrameTime time) override
    {
        shown.update(static_cast<float>(time.delta));

        if (time.delta > 0.0)
            options.autoExposure.deltaSeconds = static_cast<float>(time.delta);
    }

    void loadFiles(const ViewerFiles& files)
    {
        if (files.model)
            openModelFile(*files.model);

        if (files.environment)
            loadEnvironmentFile(*files.environment);
    }

    bool loadEnvironmentFile(const FilePath& path)
    {
        auto image = loadHdr(path);

        if (!image)
        {
            Console::print(Strings::format("Viewer: failed to load environment {}",
                                           path.str()));
            return false;
        }

        renderer.setEnvironment(EnvironmentLighting::fromHdr(*image));
        options.showSky = true;
        Console::print(Strings::format("Viewer: environment {}", path.fileName()));
        repaint();
        return true;
    }

    void openFilePicker()
    {
        auto pickerOptions = Apps::FilePickerOptions {};
        pickerOptions.allowedExtensions = pickerExtensions();
        pickerOptions.title = "Open glTF, OBJ or .blend Model or HDR Environment";
        pickerOptions.allowMultiple = true;

        Apps::chooseFilesAsync(pickerOptions,
                               [this](const Vector<std::string>& chosen)
                               { loadFiles(sortFiles(chosen)); });
    }

    void mouseDown(const Graphics::MouseEvent& event) override
    {
        if (isReframeClick(event))
        {
            camera.frame(gpuModel().bounds);
            repaint();
        }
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
        if (event.keyCode == Graphics::KeyCode::R)
        {
            camera.frame(gpuModel().bounds);
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::L)
        {
            options.unlit = !options.unlit;
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::O)
        {
            openFilePicker();
        }
        else if (event.keyCode == Graphics::KeyCode::B)
        {
            options.showSky = !options.showSky;
            Console::print(Strings::format(
                "Viewer: background {}", options.showSky ? "sky" : "clear colour"));
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::S)
        {
            options.shadows.enabled = !options.shadows.enabled;
            Console::print(Strings::format("Viewer: shadows {}",
                                           options.shadows.enabled ? "on" : "off"));
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::Equals)
        {
            changeExposure(0.5f);
        }
        else if (event.keyCode == Graphics::KeyCode::Minus)
        {
            changeExposure(-0.5f);
        }
        else if (event.keyCode == Graphics::KeyCode::Space)
        {
            togglePlayback();
        }
        else if (event.keyCode == Graphics::KeyCode::N)
        {
            playClip(shown.getPlayer().getClip() + 1);
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::T)
        {
            options.tonemapper = nextTonemapper(options.tonemapper);
            Console::print(Strings::format("Viewer: tonemapper {}",
                                           tonemapperName(options.tonemapper)));
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::G)
        {
            options.bloom.enabled = !options.bloom.enabled;
            Console::print(Strings::format("Viewer: bloom {}",
                                           options.bloom.enabled ? "on" : "off"));
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::A)
        {
            auto& temporal = options.temporalAntialiasing;
            temporal.enabled = !temporal.enabled;
            Console::print(Strings::format("Viewer: temporal antialiasing {}",
                                           temporal.enabled ? "on" : "off"));
            updateContinuous();
            repaint();
        }
        else if (event.keyCode == Graphics::KeyCode::E)
        {
            options.autoExposure.enabled = !options.autoExposure.enabled;
            Console::print(
                Strings::format("Viewer: auto-exposure {}",
                                options.autoExposure.enabled ? "on" : "off"));
            updateContinuous();
            repaint();
        }
        else
        {
            passKeyOn();
        }
    }

    bool fileDragEnter(const Vector<std::string>& files, Graphics::Point) override
    {
        return !sortAssetFiles(files).empty();
    }

    bool fileDragMove(const Vector<std::string>& files, Graphics::Point) override
    {
        return !sortAssetFiles(files).empty();
    }

    void filesDropped(const Vector<std::string>& files, Graphics::Point) override
    {
        loadFiles(sortFiles(files));
    }

    void changeExposure(float stops)
    {
        options.exposure = stepExposure(options.exposure, stops);
        Console::print(Strings::format("Viewer: exposure {:.3f}", options.exposure));
        repaint();
    }

    void render(GPU::Frame& frame) override
    {
        renderer.render(frame, gpuModel(), camera, options, shown.deformation());
    }

    AnimatedModel shown;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    LiveModel live;
    int reloadCount = 0;
    int errorCount = 0;
};

float coverageOf(const Graphics::Image& image, const RenderOptions& options)
{
    return image.isValid()
               ? measureCoverage(image, displayedBackground(options)).fraction
               : 0.f;
}

// Passes when the corner shows the background and the model covers a visible
// part of the frame. The centre alone is not required to be lit: a model
// with a hole there (AlphaMaskAndBlend's mask cut-out) shows the background.
int runCheck(const ViewerFiles& files)
{
    constexpr auto minimumLitFraction = 0.02f;

    if (!GPU::Device::shared().isValid())
    {
        Console::print("Viewer --check: no GPU device");
        return 1;
    }

    auto view = ViewerView {files, 4};
    view.options.showSky = false;
    view.setBounds({0.f, 0.f, 256.f, 256.f});

    auto image = view.renderToImage(1.f);

    if (!image.isValid())
    {
        Console::print("Viewer --check: renderToImage returned an invalid image");
        return 1;
    }

    auto background = displayedBackground(view.options);
    auto center = image.at(image.width() / 2, image.height() / 2);
    auto corner = image.at(2, 2);
    auto centerLit = !isNearRgb(center, background, 0.03f);
    auto cornerClear = isNearRgb(corner, background, 0.03f);
    auto coverage = coverageOf(image, view.options);
    auto passed = cornerClear && coverage >= minimumLitFraction;

    Console::print(
        Strings::format("Viewer --check: {}x{} center=({:.2f},{:.2f},{:.2f}){} "
                        "corner=({:.2f},{:.2f},{:.2f}) lit={:.1f}% [{}]",
                        image.width(),
                        image.height(),
                        center.r,
                        center.g,
                        center.b,
                        centerLit ? "" : " (background: a hole in the model)",
                        corner.r,
                        corner.g,
                        corner.b,
                        coverage * 100.f,
                        passed ? "PASS" : "FAIL"));

    return passed ? 0 : 1;
}

bool showsModel(const Model& shown, const Model& expected)
{
    return shown.meshes.size() == expected.meshes.size()
           && shown.materials.size() == expected.materials.size()
           && shown.bounds == expected.bounds;
}

// Hot reload, headless: the Viewer shows a copy of `first`, the camera is
// moved, then the copy is overwritten with `second`, half of it first. The
// half-written file must leave the model and camera alone, and the complete
// one must replace the model within two seconds with the camera untouched.
int runCheckReload(const FilePath& first, const FilePath& second)
{
    constexpr auto maximumLatencyMs = 2000.0;
    constexpr auto minimumLitFraction = 0.02f;

    if (!GPU::Device::shared().isValid())
    {
        Console::print("Viewer --check-reload: no GPU device");
        return 1;
    }

    auto expected = importModel(second);

    if (!expected.model)
    {
        Console::print(Strings::format("Viewer --check-reload: {}", expected.error));
        return 1;
    }

    auto folder = eacp::TemporaryFile {};
    Files::createDirectories(folder.path());
    auto shown = folder.path() / ("live" + first.extension());
    Files::copyFile(first, shown);

    auto files = ViewerFiles {};
    files.model = shown;
    auto view = ViewerView {files, 1};
    view.options.showSky = false;
    view.setBounds({0.f, 0.f, 256.f, 256.f});

    if (view.live.getShownPath() != shown)
    {
        Console::print("Viewer --check-reload: the first model did not load");
        return 1;
    }

    view.camera.orbit(60.f, -25.f);
    view.camera.dolly(0.8f);
    view.camera.pan(12.f, -7.f, 256.f);
    auto cameraBefore = view.camera;

    auto bytes = Files::readFile(second);
    Files::writeFile(shown, std::string_view {bytes}.substr(0, bytes.size() / 2));

    auto partialSeen = Threads::runEventLoopUntil(
        [&] { return view.errorCount > 0 || view.reloadCount > 0; },
        Time::MS {5000});
    auto partialIgnored = partialSeen && view.errorCount > 0 && view.reloadCount == 0
                          && view.camera.hasSameViewAs(cameraBefore);

    auto sinceWrite = Time::Stopwatch {};
    Files::writeFile(shown, bytes);
    auto reloaded = Threads::runEventLoopUntil([&] { return view.reloadCount > 0; },
                                               Time::MS {5000});
    auto latencyMs = sinceWrite.elapsedMilliseconds();

    auto cameraKept = view.camera.hasSameViewAs(cameraBefore);
    auto modelReplaced = showsModel(view.model(), *expected.model);

    view.camera.frame(view.gpuModel().bounds);
    auto coverage = coverageOf(view.renderToImage(1.f), view.options);

    auto passed = partialIgnored && reloaded && latencyMs < maximumLatencyMs
                  && cameraKept && modelReplaced && coverage >= minimumLitFraction;

    Console::print(Strings::format(
        "Viewer --check-reload: partial write ignored={} reloaded={} in {:.0f} ms "
        "camera kept={} model replaced={} lit={:.1f}% [{}]",
        partialIgnored,
        reloaded,
        latencyMs,
        cameraKept,
        modelReplaced,
        coverage * 100.f,
        passed ? "PASS" : "FAIL"));

    return passed ? 0 : 1;
}

double epochMilliseconds()
{
    using Milliseconds = std::chrono::duration<double, std::milli>;
    return Milliseconds {std::chrono::system_clock::now().time_since_epoch()}
        .count();
}

// Live link, headless: watches `folder` while something else (Blender with
// the eacp_live_link add-on, driven by Tools/blender/measure_live_link.py)
// exports into it. The first model shown frames the camera, which is then
// moved; each of the next `reloads` exports must reload in place with the
// camera untouched and no failed import (the add-on renames finished files
// into place). Every update prints its wall-clock time, in milliseconds since
// the epoch, so the driver can subtract the time it saved at.
int runCheckLiveLink(const FilePath& folder, int reloads)
{
    constexpr auto minimumLitFraction = 0.02f;
    constexpr auto timeout = Time::MS {120000};

    if (!GPU::Device::shared().isValid())
    {
        Console::print("Viewer --check-live-link: no GPU device");
        return 1;
    }

    auto files = ViewerFiles {};
    files.watch = folder;
    auto view = ViewerView {files, 1};
    view.options.showSky = false;
    view.setBounds({0.f, 0.f, 256.f, 256.f});

    auto updates = 0;
    auto camerasKept = true;
    auto cameraBefore = std::optional<OrbitCamera> {};

    view.live.onUpdate = [&](const LiveModelUpdate& update)
    {
        auto at = epochMilliseconds();
        view.modelUpdated(update);
        ++updates;

        auto kept = update.reloaded && cameraBefore
                    && view.camera.hasSameViewAs(*cameraBefore);

        if (update.reloaded && !kept)
            camerasKept = false;

        Console::print(Strings::format(
            "Viewer --check-live-link: update {} {} at {:.1f} camera kept={}",
            updates,
            update.reloaded ? "reloaded" : "showing",
            at,
            kept));

        if (!cameraBefore)
        {
            view.camera.orbit(60.f, -25.f);
            view.camera.dolly(0.8f);
            cameraBefore = view.camera;
        }
    };

    Console::print(Strings::format(
        "Viewer --check-live-link: ready, expecting {} reloads", reloads));

    auto finished = Threads::runEventLoopUntil(
        [&] { return view.reloadCount >= reloads || view.errorCount > 0; }, timeout);

    auto coverage = coverageOf(view.renderToImage(1.f), view.options);

    auto passed = finished && view.reloadCount == reloads && view.errorCount == 0
                  && camerasKept && coverage >= minimumLitFraction;

    Console::print(Strings::format(
        "Viewer --check-live-link: {} updates, {} reloads, {} failed imports, "
        "camera kept={} lit={:.1f}% [{}]",
        updates,
        view.reloadCount,
        view.errorCount,
        camerasKept,
        coverage * 100.f,
        passed ? "PASS" : "FAIL"));

    return passed ? 0 : 1;
}
} // namespace ViewerDemo

int main(int argc, char** argv)
{
    auto checkOnly = false;
    auto checkReload = false;
    auto liveLink = false;
    auto checkLiveLinkReloads = 0;
    auto shadows = false;
    auto temporal = false;
    auto watch = eacp::FilePath {};
    auto blender = eacp::FilePath {};
    auto paths = eacp::Vector<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {"Viewer", "Interactive glTF 2.0 model viewer."};
    cli.flag("--check", checkOnly, "render headlessly and verify output, no window");
    cli.flag("--check-reload",
             checkReload,
             "headless hot-reload check: overwrite a copy of the first model "
             "with the second");
    cli.flag("--live-link",
             liveLink,
             "watch the eacp_live_link add-on's default export folder");
    cli.option("--check-live-link",
               checkLiveLinkReloads,
               "headless live-link check: watch the live-link (or --watch) "
               "folder until this many exports have reloaded in place");
    cli.option("--watch", watch, "a folder (or model file) to watch and reload");
    cli.flag("--shadows", shadows, "start with shadows on (S toggles them)");
    cli.flag("--temporal",
             temporal,
             "start with temporal antialiasing and auto-exposure on (A and E "
             "toggle them)");
    cli.option("--blender",
               blender,
               "the Blender executable for opening .blend files "
               "(default: EACP_MODELS_BLENDER, PATH, standard installs)");
    cli.positional(
        paths,
        "files",
        "optional .glb, .gltf, .obj or .blend model and .hdr environment");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (checkReload)
    {
        if (paths.size() != 2)
        {
            eacp::Console::print("Viewer --check-reload needs two model files");
            return 1;
        }

        return ViewerDemo::runCheckReload(paths[0], paths[1]);
    }

    auto files = ViewerDemo::sortFiles(paths);

    if (files.empty())
        files.model = EACPModels::bundledAssetFile("MultiMaterial.glb");

    files.blender = blender;
    files.shadows = shadows;
    files.temporal = temporal;

    if (liveLink)
        files.watch = EACPModels::defaultLiveLinkFolder();
    else if (!watch.empty())
        files.watch = watch;

    if (checkLiveLinkReloads > 0)
        return ViewerDemo::runCheckLiveLink(
            files.watch.value_or(EACPModels::defaultLiveLinkFolder()),
            checkLiveLinkReloads);

    if (checkOnly)
        return ViewerDemo::runCheck(files);

    auto options = eacp::Graphics::WindowOptions {.title = "Blender Model Viewer",
                                                  .width = 1024,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 320};

    return eacp::Graphics::runWindowedApp<ViewerDemo::ViewerView>(options, files);
}
