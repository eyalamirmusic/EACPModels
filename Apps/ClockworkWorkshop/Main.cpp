#include "Bench.h"
#include "WorkshopView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto benchmark = false;
    auto file = std::optional<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "ClockworkWorkshop",
        "A cinematic loop through a candle-lit clockwork workshop at night."};
    cli.flag("--bench", benchmark, "time a frame headlessly");
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    auto capture = EACPModels::Controls::CaptureOptions {};
    addCaptureOptions(cli, capture);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (benchmark)
        return ClockworkWorkshopDemo::runBenchmark(file);

    if (capture.isWanted())
    {
        auto view = ClockworkWorkshopDemo::WorkshopView {file};
        return renderCapture(
            view, view.settings, view.resolution, capture, "ClockworkWorkshop");
    }

    auto options = eacp::Graphics::WindowOptions {.title = "Clockwork Workshop",
                                                  .width = 1280,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<ClockworkWorkshopDemo::WorkshopView>(
        options, file);
}
