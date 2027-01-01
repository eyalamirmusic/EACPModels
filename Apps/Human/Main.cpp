#include "HumanView.h"
#include "MovementReport.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

#include <algorithm>

using namespace HumanDemo;

int main(int argc, char** argv)
{
    auto start = HumanStart {};
    auto camera = std::string {"cuts"};
    auto withoutBreathing = false;
    auto withoutGaze = false;
    auto withoutHands = false;
    auto withoutHair = false;
    auto withoutSkinSpread = false;
    auto report = false;
    auto capture = Controls::CaptureOptions {};
    auto sequence = SequenceSettings {};

    auto cli =
        Args::Parser {"Human", "One person stands, looks about and walks around."};
    cli.option("--at", start.at, "seconds into the loop to start, or to draw");
    cli.option("--camera",
               camera,
               "cuts, the sequence's own, body, portrait, three-quarter or feet");
    cli.flag("--no-breathing", withoutBreathing, "start without breath and sway");
    cli.flag("--no-gaze", withoutGaze, "start without gaze and blinks");
    cli.flag("--no-hands", withoutHands, "start without living fingers");
    cli.flag("--no-hair", withoutHair, "start with the hair hanging still");
    cli.flag("--no-skin-spread",
             withoutSkinSpread,
             "draw skin without light spreading under it");
    cli.flag("--no-dof", start.bench.noDepthOfField, "draw without depth of field");
    cli.flag("--no-taa", start.bench.noTemporalAntialiasing, "draw without TAA");
    cli.flag("--no-shadows", start.bench.noShadows, "draw without shadow maps");
    cli.flag("--report", report, "print how the feet and knees do, and exit");
    cli.option("--bench",
               start.bench.frames,
               "time this many frames from --at on, off-screen at --size, print a "
               "summary and exit");
    addCaptureOptions(cli, capture);
    addSequenceOptions(cli, sequence);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (withoutSkinSpread)
        start.skinDiffusion = false;

    start.layers = {.breathing = !withoutBreathing,
                    .gaze = !withoutGaze,
                    .hands = !withoutHands,
                    .hair = !withoutHair};

    if (camera == "body")
        start.heldShot = Shot::Body;
    else if (camera == "portrait")
        start.heldShot = Shot::Portrait;
    else if (camera == "three-quarter")
        start.heldShot = Shot::ThreeQuarter;
    else if (camera == "feet")
        start.heldShot = Shot::Feet;
    else if (camera != "cuts")
    {
        Console::print("Human: --camera wants cuts, body, portrait, three-quarter "
                       "or feet");
        return 2;
    }

    if (report)
    {
        auto view = HumanView {start};

        if (!view.loading.finishNow())
            return 1;

        reportMovement(view);
        return 0;
    }

    if (capture.isWanted())
    {
        start.at = std::max(start.at - capture.still.seconds(), 0.f);
        auto view = HumanView {start};
        return renderCapture(view, view.settings, view.resolution, capture, "Human");
    }

    auto sized = withSize(StillSettings {}, capture.size);

    if (!sized)
    {
        Console::print("Human: --size wants WxH, as 1280x720");
        return 2;
    }

    if (sequence.isWanted())
    {
        start.at = sequence.from;
        auto view = HumanView {start};
        auto fullSize = BenchSettings {};
        fullSize.renderScale = 1.f;
        view.resolution.applyBenchSettings(fullSize);

        if (!view.loading.finishNow())
            return 1;

        sequence.to = sequence.to.value_or(sequenceSeconds());
        sequence.width = sized->width;
        sequence.height = sized->height;
        return renderSequence(view, sequence, "Human");
    }

    auto options = Graphics::WindowOptions {.title = "Human",
                                            .width = sized->width,
                                            .height = sized->height,
                                            .minWidth = 480,
                                            .minHeight = 270};

    start.bench.offscreen = start.bench.isTimed();

    if (start.bench.isTimed())
        start.bench.renderScale = 1.f;

    return runBenchedAppIfReady<HumanView>(
        options,
        start.bench,
        [](const HumanView& view) { return view.loading.isLoaded(); },
        start);
}
