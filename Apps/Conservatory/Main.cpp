#include "ConservatoryView.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

#include <algorithm>

using namespace ConservatoryDemo;

int main(int argc, char** argv)
{
    auto file = std::optional<FilePath> {};
    auto quality = std::optional<DeviceQuality> {};
    auto still = StillSettings {};
    auto sequence = SequenceSettings {};
    auto size = std::string {"1280x720"};
    auto tourTime = 0.f;
    auto holdTour = false;
    auto settingsOpen = false;
    auto frames = 0;
    auto settings = BenchSettings {};

    auto cli = Args::Parser {"Conservatory",
                             "A Victorian iron-and-glass palm house at blue hour."};
    cli.option("--still",
               still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option("--at", tourTime, "seconds into the 128 s tour to start, or to draw");
    cli.flag("--hold",
             holdTour,
             "keep the window's camera at --at while the scene moves on, to "
             "time one view");
    cli.option("--frames",
               frames,
               "frames to settle for --still (60); without it, time this many "
               "in the window, print a summary and quit");
    addSequenceOptions(cli, sequence);
    cli.option(
        "--size", size, "the window's, the still's or the sequence's size as WxH");
    cli.option("--quality", quality, "Full or Reduced");
    cli.flag("--settings-open",
             settingsOpen,
             "start with the on-screen settings panel open");
    addBenchOptions(cli, settings);
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (frames > 0)
        still.frames = frames;

    auto sized = withSize(still, size);

    if (!sized)
    {
        Console::print("Conservatory: --size wants WxH, as 1280x720");
        return 2;
    }

    auto drawnQuality = quality.value_or(qualityForThisDevice());

    if (!still.output.empty())
    {
        sized->withControls = settingsOpen;
        auto view = ConservatoryView {file, drawnQuality, settings};
        view.settings.setOpen(settingsOpen);
        view.startTourAt(tourTime - sized->seconds());
        auto code = renderStill(view, *sized, "Conservatory");
        Console::print("Conservatory --still: "
                       + describeSceneDraws(view.renderer.lastSceneDraws()));
        return code;
    }

    if (sequence.isWanted())
    {
        if (!settings.renderScale && !settings.autoScale)
            settings.renderScale = 1.f;

        auto view = ConservatoryView {file, drawnQuality, settings, sequence.from};
        sequence.to = sequence.to.value_or(view.tour.duration());
        sequence.width = sized->width;
        sequence.height = sized->height;
        return renderSequence(view, sequence, "Conservatory");
    }

    settings.frames = frames;
    auto options = Graphics::WindowOptions {.title = "The Conservatory",
                                            .width = sized->width,
                                            .height = sized->height,
                                            .minWidth = 480,
                                            .minHeight = 270};

    return runBenchedApp<ConservatoryView>(options,
                                           settings,
                                           file,
                                           drawnQuality,
                                           settings,
                                           tourTime,
                                           holdTour,
                                           settingsOpen);
}
