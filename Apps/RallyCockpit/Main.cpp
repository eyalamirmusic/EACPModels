#include "CockpitView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto file = std::optional<eacp::FilePath> {};
    auto capture = EACPModels::Controls::CaptureOptions {};

    auto cli = eacp::Args::Parser {
        "RallyCockpit",
        "A rally car's cockpit on a wet forest road on an overcast, misty day."};
    addCaptureOptions(cli, capture);
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (capture.isWanted())
    {
        auto view = RallyCockpitDemo::CockpitView {file};
        return renderCapture(
            view, view.settings, view.resolution, capture, "RallyCockpit");
    }

    auto options = eacp::Graphics::WindowOptions {.title = "Rally Cockpit",
                                                  .width = 1280,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<RallyCockpitDemo::CockpitView>(options,
                                                                         file);
}
