#include "BlocksSceneView.h"

#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
#include <EACPModelsUI/EACPModelsUI.h>
#endif

#include <eacp/Core/App/Args.h>

#include <optional>

namespace
{
namespace GPU = eacp::GPU;

using BlocksSceneDemo::SceneSettings;
using BlocksSceneDemo::SceneShadowKind;

struct OrbitingSceneView final : BlocksSceneDemo::BlocksSceneView
{
#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
    explicit OrbitingSceneView(const SceneSettings& settingsToUse)
        : BlocksSceneView(settingsToUse)
    {
        loading.add("Setting the blocks in motion", [this] { setOrbiting(true); });
    }

    void update(eacp::Threads::FrameTime time) override
    {
        if (loading.canUpdate())
            BlocksSceneView::update(time);
    }

    void render(GPU::Frame& frame) override
    {
        if (!loading.canRender(frame))
            return;

        // On the web the pipelines the scene opens with build in the
        // background, with the loading page animating. Later ones, for a
        // changed resolution, hold the frame rather than leave draws out.
        auto scope = std::optional<GPU::AsyncPipelines::Scope> {};

        if (!hasOpeningPipelines())
            scope.emplace(GPU::Device::shared());

        BlocksSceneView::render(frame);
        hasDrawn = true;
    }

    void keyDown(const eacp::Graphics::KeyEvent& event) override
    {
        if (!loading.isLoaded())
            return passKeyOn();

        BlocksSceneView::keyDown(event);
    }

    bool hasOpeningPipelines()
    {
        if (!openingPipelinesBuilt)
            openingPipelinesBuilt =
                hasDrawn
                && GPU::AsyncPipelines::stats(GPU::Device::shared()).pending() == 0;

        return openingPipelinesBuilt;
    }

    bool hasDrawn = false;
    bool openingPipelinesBuilt = false;

    EACPModels::Controls::SettingsOverlay overlay {*this, resolution};

    // Last, over everything its steps use.
    EACPModels::Controls::LoadingScreen loading {*this, "Blocks Scene"};
#else
    explicit OrbitingSceneView(const SceneSettings& settingsToUse)
        : BlocksSceneView(settingsToUse)
    {
        setOrbiting(true);
    }
#endif
};
} // namespace

int main(int argc, char** argv)
{
    auto cascades = false;

    auto cli = eacp::Args::Parser {
        "BlocksScene",
        "A scene assembled from eacp-models-blocks: instanced meshes, a "
        "shadow map or cascaded shadows, stylised lighting, haze and a gradient "
        "sky."};
    cli.flag("--cascades",
             cascades,
             "shadow the whole field with cascades rather than one map");

#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
    auto capture = EACPModels::Controls::CaptureOptions {};
    addCaptureOptions(cli, capture);
#endif

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    auto settings = SceneSettings {};

    if (cascades)
        settings.shadowKind = SceneShadowKind::Cascades;

#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
    if (capture.isWanted())
    {
        auto view = OrbitingSceneView {settings};
        return renderCapture(
            view, view.overlay, view.resolution, capture, "BlocksScene");
    }
#endif

    auto options = eacp::Graphics::WindowOptions {.title = "Blocks Scene",
                                                  .width = 1100,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 320};

    return eacp::Graphics::runWindowedApp<OrbitingSceneView>(options, settings);
}
