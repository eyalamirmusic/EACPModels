#include "HeadlessCheck.h"
#include "VaultView.h"

#include <eacp/Core/App/Args.h>

int main(int argc, char** argv)
{
    auto checkOnly = false;
    auto benchmark = false;
    auto file = std::optional<eacp::FilePath> {};
    auto saveDirectory = std::optional<eacp::FilePath> {};

    auto cli = eacp::Args::Parser {
        "Vault", "A cinematic loop through a collector's vault at night."};
    cli.flag("--check", checkOnly, "render known frames headlessly and verify them");
    cli.flag("--bench", benchmark, "time the import and a frame headlessly");
    cli.option("--save-frames",
               saveDirectory,
               "with --check, write the frames as PNGs here");
    cli.positional(file, "scene", "optional .glb or .gltf to open instead");

    auto width = 1280;
    auto height = 720;
    auto quality = std::optional<VaultDemo::VaultQuality> {};
    auto settings = VaultDemo::BenchSettings {};
    cli.option("--frames",
               settings.frames,
               "time this many frames in the window, print a summary and quit");
    cli.option("--warmup", settings.warmupFrames, "frames drawn before timing");
    cli.option("--width", width, "window width in points");
    cli.option("--height", height, "window height in points");
    cli.option("--render-scale",
               settings.renderScale,
               "a fixed render scale, 0.25 to 1, upscaled to the window");
    cli.flag("--auto-scale",
             settings.autoScale,
             "pick the render scale from the window's pixels (the default)");
    cli.flag("--no-upscale", settings.noUpscale, "draw every pixel, no upscaler");
    cli.flag("--upscaler-fallback",
             settings.upscalerFallback,
             "use eacp's compute upscaler, not the platform's");
    cli.option("--quality", quality, "Full or Reduced");
    cli.flag("--fullscreen", settings.fullScreen, "open full screen");
    cli.flag("--no-rt", settings.noRayTracing, "no ray-traced lighting");
    cli.flag("--no-shafts", settings.noLightShafts, "no light shafts");
    cli.flag("--no-dof", settings.noDepthOfField, "no depth of field");
    cli.flag("--no-bloom", settings.noBloom, "no bloom");
    cli.flag("--no-taa", settings.noTemporalAntialiasing, "no TAA");
    cli.flag("--no-shadows", settings.noShadows, "no shadow maps");
    cli.flag("--no-exposure", settings.noAutoExposure, "no auto-exposure");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (checkOnly)
        return VaultDemo::runCheck(file, saveDirectory);

    if (benchmark)
        return VaultDemo::runBenchmark(file);

    auto options = eacp::Graphics::WindowOptions {.title = "The Vault",
                                                  .width = width,
                                                  .height = height,
                                                  .minWidth = 480,
                                                  .minHeight = 270};

    return eacp::Graphics::runWindowedApp<VaultDemo::VaultView>(
        options,
        file,
        quality.value_or(VaultDemo::qualityForThisDevice()),
        settings);
}
