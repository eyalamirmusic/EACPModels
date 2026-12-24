#include "TempleView.h"
#include "Tools.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

int main(int argc, char** argv)
{
    auto settings = SunkenTempleDemo::HeadlessSettings {};
    auto benchmark = false;
    auto flightCheck = false;
    auto size = std::string {};

    auto cli = eacp::Args::Parser {
        "SunkenTemple", "A flooded jungle temple through a minute-long day."};
    cli.option("--still",
               settings.still,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option("--time", settings.seconds, "the --still's second of the loop (9)");
    cli.option("--hour",
               settings.hour,
               "the second of the loop whose light and weather --still shows, "
               "when not --time's");
    cli.option("--frames",
               settings.frames,
               "frames to advance for --still, or to time for --bench (120)")
        .atLeast(1);
    cli.option("--sequence",
               settings.sequence,
               "also write this many of --still's last frames, numbered (0)");
    cli.option(
        "--size", size, "the size as WxH (1280x720, or 1920x1080 for --bench)");
    cli.flag("--orbit", settings.fromOrbit, "draw --still from the orbit camera");
    cli.flag("--stir", settings.stir, "drag across the picture during --still");
    addComparisonOptions(cli, settings.drawing);
    cli.option("--render-scale",
               settings.drawing.renderScale,
               "a fixed render scale, 0.25 to 1, upscaled to the size");
    cli.flag("--reduced",
             settings.reduced,
             "the web's and phones' settings in --still and --bench");
    cli.flag("--bench", benchmark, "time frames off-screen through the loop");
    cli.flag("--check-flight",
             flightCheck,
             "measure how close the camera's flight comes to the stone");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (!settings.setSize(!size.empty() ? size
                          : benchmark   ? "1920x1080"
                                        : "1280x720"))
    {
        eacp::Console::print("SunkenTemple: --size wants WxH, as 1280x720");
        return 2;
    }

    if (flightCheck)
        return SunkenTempleDemo::checkFlight();

    if (benchmark)
        return SunkenTempleDemo::runBenchmark(settings);

    if (!settings.still.empty())
        return SunkenTempleDemo::renderStill(settings);

    auto options = eacp::Graphics::WindowOptions {.title = "Sunken Temple",
                                                  .width = settings.width,
                                                  .height = settings.height,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<SunkenTempleDemo::TempleView>(
        options, EACPModels::Render::qualityForThisDevice(), settings.drawing);
}
