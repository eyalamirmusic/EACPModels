#include "LitSceneView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto file = std::optional<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "LitScene",
        "A room lit by punctual lights with shadows, and a camera fly-through."};
    cli.positional(
        file, "scene", "optional .glb, .gltf, .obj or .blend scene to open");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    auto options = eacp::Graphics::WindowOptions {.title = "Lit Scene",
                                                  .width = 1100,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 320};

    return eacp::Graphics::runWindowedApp<LitSceneDemo::LitSceneView>(options, file);
}
