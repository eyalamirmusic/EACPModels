#include "BlocksSceneView.h"

#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
#include <EACPModelsUI/EACPModelsUI.h>
#endif

#include <eacp/Core/App/Args.h>

namespace
{
using BlocksSceneDemo::SceneSettings;
using BlocksSceneDemo::SceneShadowKind;

struct OrbitingSceneView final : BlocksSceneDemo::BlocksSceneView
{
    explicit OrbitingSceneView(const SceneSettings& settingsToUse)
        : BlocksSceneView(settingsToUse)
    {
        setOrbiting(true);
    }

#ifdef BLOCKS_SCENE_HAS_SETTINGS_OVERLAY
    EACPModels::Controls::SettingsOverlay overlay {*this, resolution};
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
