#include "FightAssets.h"
#include "OverclockView.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

using namespace OverclockDemo;

namespace
{
int printMoves(const RehearsalPlan& plan)
{
    auto street = FightAssets::street();
    auto vesperModel = FightAssets::vesper();
    auto wardenModel = FightAssets::warden();
    auto batonModel = FightAssets::baton();

    if (!street.model || !vesperModel.model || !wardenModel.model
        || !batonModel.model)
    {
        Console::print("Overclock: a model did not load");
        return 1;
    }

    auto fight = assembleFight(std::move(*street.model),
                               std::move(*vesperModel.model),
                               std::move(*wardenModel.model),
                               std::move(*batonModel.model));
    auto poser = FightPoser {fight.model, fight.characters, plan};

    if (const auto* captured = poser.getCapturedFight())
    {
        poser.performShare(0, 1);
        Console::print(describeCapturedFight(poser));
        return captured->findFaults().empty() ? 0 : 1;
    }

    Console::print(poser.describeMoves() + describeClearances(poser));
    return 0;
}

int printMoveCatalogue()
{
    auto moves = FightAssets::moves();

    if (!moves.model)
    {
        Console::print("Overclock: the takes did not load");
        return 1;
    }

    for (int i = 0; i < moves.model->animations.size(); ++i)
        Console::print(describeTake(moves.model->animations[i].name,
                                    analyseTake(MotionTake {*moves.model, i})));

    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    auto checkMoves = false;
    auto listMoves = false;
    auto rehearsedTakes = std::string {};
    auto mirrored = false;
    auto captured = false;
    auto quality = std::optional<OverclockQuality> {};
    auto still = StillSettings {};
    auto sequence = SequenceSettings {};
    auto size = std::string {"1280x720"};
    auto startSeconds = 0.f;
    auto settingsOpen = false;
    auto frames = 0;
    auto settings = BenchSettings {};

    auto cli = Args::Parser {
        "Overclock", "A martial-arts loop in a street that is only half there."};
    cli.option("--still",
               still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option("--at", startSeconds, "seconds into the loop to start, or to draw");
    cli.option("--frames",
               frames,
               "frames to settle for --still (60); without it, time this many "
               "in the window, print a summary and quit");
    addSequenceOptions(cli, sequence);
    cli.option(
        "--size", size, "the window's, the still's or the sequence's size as WxH");
    cli.option("--quality", quality, "Performance, High or Ultra");
    cli.flag("--settings-open",
             settingsOpen,
             "start with the on-screen settings panel open");
    cli.flag("--check-moves",
             checkMoves,
             "print how close the fight's contacts are and how still its feet "
             "stand, and exit; with --captured, those of the captured fight");
    cli.flag("--list-moves",
             listMoves,
             "print the strikes, the still moments and the planted feet in each "
             "motion-capture take, and exit");
    cli.option("--rehearse",
               rehearsedTakes,
               "play motion-capture takes instead of the fight: Vesper's, then "
               "after a comma the first Warden's, or one for both");
    cli.flag("--mirror", mirrored, "swap left and right in the rehearsed takes");
    cli.flag("--captured",
             captured,
             "play the fight made of motion capture, so far its first seconds");
    addBenchOptions(cli, settings);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    auto rehearsal = std::optional {RehearsalPlan {}};

    if (captured)
        rehearsal = planCapturedFight();
    else if (!rehearsedTakes.empty())
        rehearsal = planRehearsal(
            rehearsedTakes, mirrored ? TakeSide::Mirrored : TakeSide::AsPerformed);

    if (!rehearsal)
        return 2;

    if (checkMoves)
        return printMoves(captured ? *rehearsal : RehearsalPlan {});

    if (listMoves)
        return printMoveCatalogue();

    if (frames > 0)
        still.frames = frames;

    auto sized = withSize(still, size);

    if (!sized)
    {
        Console::print("Overclock: --size wants WxH, as 1280x720");
        return 2;
    }

    auto drawnQuality = quality.value_or(overclockQualityForThisDevice());

    if (!still.output.empty())
    {
        sized->withControls = settingsOpen;
        auto view =
            OverclockView {drawnQuality, settings, 0.0, settingsOpen, *rehearsal};

        if (!view.loading.finishNow())
            return 1;

        view.jumpTo(startSeconds - sized->seconds());
        auto code = renderStill(view, *sized, "Overclock");
        Console::print("Overclock --still: "
                       + describeSceneDraws(view.renderer.lastSceneDraws()));
        return code;
    }

    if (sequence.isWanted())
    {
        if (!settings.renderScale && !settings.autoScale)
            settings.renderScale = 1.f;

        auto view =
            OverclockView {drawnQuality, settings, sequence.from, false, *rehearsal};

        if (!view.loading.finishNow())
            return 1;

        sequence.to = sequence.to.value_or(static_cast<float>(loopSeconds));
        sequence.width = sized->width;
        sequence.height = sized->height;
        return renderSequence(view, sequence, "Overclock");
    }

    settings.frames = frames;
    auto options = Graphics::WindowOptions {.title = "Overclock",
                                            .width = sized->width,
                                            .height = sized->height,
                                            .minWidth = 480,
                                            .minHeight = 270};

    return runBenchedAppIfReady<OverclockView>(
        options,
        settings,
        [](const OverclockView& view) { return view.loading.isLoaded(); },
        drawnQuality,
        settings,
        startSeconds,
        settingsOpen,
        *rehearsal);
}
