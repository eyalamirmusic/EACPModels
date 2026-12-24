#include "CockpitView.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

int main(int argc, char** argv)
{
    auto file = std::optional<eacp::FilePath> {};
    auto capture = EACPModels::Controls::CaptureOptions {};
    auto settings = EACPModels::Render::BenchSettings {};

    auto cli = eacp::Args::Parser {
        "RallyCockpit",
        "A rally car's cockpit on a wet forest road on an overcast, misty day."};
    addCaptureOptions(cli, capture);
    addComparisonOptions(cli, settings);
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    settings.renderScale = capture.renderScale;

    if (capture.isWanted())
    {
        auto view = RallyCockpitDemo::CockpitView {file, settings};
        return renderCapture(
            view, view.settings, view.resolution, capture, "RallyCockpit");
    }

    auto sized = EACPModels::Render::withSize(capture.still, capture.size);

    if (!sized)
    {
        eacp::Console::print("RallyCockpit: --size wants WxH, as 1280x720");
        return 2;
    }

    auto options = eacp::Graphics::WindowOptions {.title = "Rally Cockpit",
                                                  .width = sized->width,
                                                  .height = sized->height,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<RallyCockpitDemo::CockpitView>(
        options, file, settings);
}
