#include "HeadlessCheck.h"
#include "WorkshopView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto checkOnly = false;
    auto benchmark = false;
    auto file = std::optional<eacp::FilePath> {};
    auto saveDirectory = std::optional<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "ClockworkWorkshop",
        "A cinematic loop through a candle-lit clockwork workshop at night."};
    cli.flag("--check", checkOnly, "render known frames headlessly and verify them");
    cli.flag("--bench", benchmark, "time a frame headlessly");
    cli.option("--save-frames",
               saveDirectory,
               "with --check, write the frames as PNGs here");
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (checkOnly)
        return ClockworkWorkshopDemo::runCheck(file, saveDirectory);

    if (benchmark)
        return ClockworkWorkshopDemo::runBenchmark(file);

    auto options = eacp::Graphics::WindowOptions {.title = "Clockwork Workshop",
                                                  .width = 1280,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<ClockworkWorkshopDemo::WorkshopView>(
        options, file);
}
