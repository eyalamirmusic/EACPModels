#include "BlocksSceneView.h"

#include <eacp/Core/App/Args.h>

namespace
{
using BlocksSceneDemo::SceneSettings;
using BlocksSceneDemo::SceneShadowKind;

SceneSettings makeSettingsWithShadows(SceneShadowKind kind)
{
    auto settings = SceneSettings {};
    settings.shadowKind = kind;
    return settings;
}

template <SceneShadowKind kind>
struct OrbitingSceneView final : BlocksSceneDemo::BlocksSceneView
{
    OrbitingSceneView()
        : BlocksSceneView(makeSettingsWithShadows(kind))
    {
        setOrbiting(true);
    }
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

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    auto options = eacp::Graphics::WindowOptions {.title = "Blocks Scene",
                                                  .width = 1100,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 320};

    if (cascades)
        return eacp::Graphics::runWindowedApp<
            OrbitingSceneView<SceneShadowKind::Cascades>>(options);

    return eacp::Graphics::runWindowedApp<
        OrbitingSceneView<SceneShadowKind::SingleMap>>(options);
}
