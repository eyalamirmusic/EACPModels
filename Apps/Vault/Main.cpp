#include "Benchmark.h"
#include "VaultView.h"

#include <eacp/Core/App/Args.h>

#include <utility>

int main(int argc, char** argv)
{
    auto benchmark = false;
    auto file = std::optional<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "Vault", "A cinematic loop through a collector's vault at night."};
    cli.flag("--bench", benchmark, "time the import and a frame headlessly");
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    auto width = 1280;
    auto height = 720;
    auto quality = std::optional<VaultDemo::VaultQuality> {};
    auto settings = VaultDemo::BenchSettings {};
    cli.option("--frames",
               settings.frames,
               "time this many frames in the window, print a summary and quit");
    cli.option("--width", width, "window width in points");
    cli.option("--height", height, "window height in points");
    cli.option("--quality", quality, "Full or Reduced");
    EACPModels::Render::addBenchOptions(cli, settings);

    auto still = EACPModels::Render::StillSettings {};
    cli.option("--still",
               still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.flag("--settings-open",
             still.withControls,
             "draw the settings panel, open, into the --still");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (benchmark)
        return VaultDemo::runBenchmark(file);

    if (!still.output.empty())
    {
        still.width = width;
        still.height = height;

        if (settings.frames > 0)
            still.frames = std::exchange(settings.frames, 0);

        auto view = VaultDemo::VaultView {
            file, quality.value_or(VaultDemo::qualityForThisDevice()), settings};

        if (!view.loading.finishNow())
            return 1;

        view.settings.setOpen(still.withControls);
        return EACPModels::Render::renderStill(view, still, "Vault");
    }

    auto options = eacp::Graphics::WindowOptions {.title = "The Vault",
                                                  .width = width,
                                                  .height = height,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return EACPModels::Render::runBenchedAppIfReady<VaultDemo::VaultView>(
        options,
        settings,
        [](const VaultDemo::VaultView& view) { return view.loading.isLoaded(); },
        file,
        quality.value_or(VaultDemo::qualityForThisDevice()),
        settings);
}
