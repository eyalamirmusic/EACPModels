#include "CharacterView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto file = std::optional<eacp::FilePath> {};
    auto clip = 1;

    auto cli = eacp::Args::Parser {
        "AnimatedCharacter",
        "Plays the clips of a skinned, morphing glTF character."};
    cli.option("--clip", clip, "the clip to start with, counted from 1").atLeast(1);
    cli.positional(file, "model", "optional .glb or .gltf character to open");

    auto capture = EACPModels::Controls::CaptureOptions {};
    addCaptureOptions(cli, capture);

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (capture.isWanted())
    {
        auto view = AnimatedCharacterDemo::CharacterView {file, clip - 1};
        return renderCapture(
            view, view.settings, view.resolution, capture, "AnimatedCharacter");
    }

    auto options = eacp::Graphics::WindowOptions {.title = "Animated Character",
                                                  .width = 1024,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 320};

    return eacp::Graphics::runWindowedApp<AnimatedCharacterDemo::CharacterView>(
        options, file, clip - 1);
}
