#include "CockpitView.h"
#include "Still.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

int main(int argc, char** argv)
{
    auto file = std::optional<eacp::FilePath> {};
    auto still = RallyCockpitDemo::StillSettings {};
    auto size = std::string {"1280x720"};

    auto cli = eacp::Args::Parser {
        "RallyCockpit",
        "A rally car's cockpit on a wet forest road on an overcast, misty day."};
    cli.option("--still",
               still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option("--frames", still.frames, "frames to advance for --still (60)")
        .atLeast(1);
    cli.option("--size", size, "the --still size as WxH (1280x720)");
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (!still.output.empty())
    {
        still.scene = file;
        auto sized = RallyCockpitDemo::withSize(still, size);

        if (!sized)
        {
            eacp::Console::print("RallyCockpit: --size wants WxH, as 1280x720");
            return 2;
        }

        return RallyCockpitDemo::renderStill(*sized);
    }

    auto options = eacp::Graphics::WindowOptions {.title = "Rally Cockpit",
                                                  .width = 1280,
                                                  .height = 720,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<RallyCockpitDemo::CockpitView>(options,
                                                                         file);
}
