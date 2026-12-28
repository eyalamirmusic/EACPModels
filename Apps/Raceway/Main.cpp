#include "RacewayView.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

using namespace RacewayDemo;

int main(int argc, char** argv)
{
    auto quality = std::optional<RaceQuality> {};
    auto viewpoint = std::optional<RaceViewpoint> {};
    auto still = StillSettings {};
    auto sequence = SequenceSettings {};
    auto size = std::string {"1280x720"};
    auto startSeconds = 0.f;
    auto settingsOpen = false;
    auto frames = 0;
    auto settings = BenchSettings {};

    auto cli = Args::Parser {"Raceway", "A lap of a GT race at golden hour."};
    cli.option("--still",
               still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option("--at", startSeconds, "seconds into the lap to start, or to draw");
    cli.option("--frames",
               frames,
               "frames to settle for --still (60); without it, time this many "
               "in the window, print a summary and quit");
    addSequenceOptions(cli, sequence);
    cli.option(
        "--size", size, "the window's, the still's or the sequence's size as WxH");
    cli.option("--quality", quality, "Performance, High or Ultra");
    cli.option("--camera", viewpoint, "Automatic, Chase, Onboard or Free");
    cli.flag("--settings-open",
             settingsOpen,
             "start with the on-screen settings panel open");
    addBenchOptions(cli, settings);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (frames > 0)
        still.frames = frames;

    auto sized = withSize(still, size);

    if (!sized)
    {
        Console::print("Raceway: --size wants WxH, as 1280x720");
        return 2;
    }

    auto drawnQuality = quality.value_or(raceQualityForThisDevice());
    auto camera = viewpoint.value_or(RaceViewpoint::Automatic);

    if (!still.output.empty())
    {
        sized->withControls = settingsOpen;
        auto view = RacewayView {drawnQuality, settings, 0.f, camera, settingsOpen};

        if (!view.loading.finishNow())
            return 1;

        view.jumpTo(startSeconds - sized->seconds());
        auto code = renderStill(view, *sized, "Raceway");
        Console::print("Raceway --still: "
                       + describeSceneDraws(view.renderer.lastSceneDraws()));
        return code;
    }

    if (sequence.isWanted())
    {
        if (!settings.renderScale && !settings.autoScale)
            settings.renderScale = 1.f;

        auto view = RacewayView {drawnQuality, settings, sequence.from, camera};

        if (!view.loading.finishNow())
            return 1;

        sequence.to = sequence.to.value_or(static_cast<float>(view.lapSeconds()));
        sequence.width = sized->width;
        sequence.height = sized->height;
        return renderSequence(view, sequence, "Raceway");
    }

    settings.frames = frames;
    auto options = Graphics::WindowOptions {.title = "Raceway",
                                            .width = sized->width,
                                            .height = sized->height,
                                            .minWidth = 480,
                                            .minHeight = 270};

    return runBenchedAppIfReady<RacewayView>(
        options,
        settings,
        [](const RacewayView& view) { return view.loading.isLoaded(); },
        drawnQuality,
        settings,
        startSeconds,
        camera,
        settingsOpen);
}
