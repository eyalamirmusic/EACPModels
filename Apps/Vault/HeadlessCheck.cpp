#include "HeadlessCheck.h"

#include "VaultView.h"

#include <EACPModelsBlocks/Bloom/BloomPrograms.h>
#include <EACPModelsBlocks/Exposure/ExposurePrograms.h>
#include <EACPModelsBlocks/Focus/DepthOfFieldPrograms.h>
#include <EACPModelsBlocks/Quality/DeviceLimits.h>
#include <EACPModelsBlocks/Temporal/TemporalResolveProgram.h>
#include <EACPModelsBlocks/Trace/CameraRays.h>
#include <EACPModelsBlocks/Trace/HitShading.h>
#include <EACPModelsBlocks/Trace/RayQueryTraceKernels.h>
#include <EACPModelsBlocks/Trace/SurfaceRays.h>
#include <EACPModelsBlocks/Trace/TraceComposite.h>
#include <EACPModelsBlocks/Trace/TraceDenoiser.h>
#include <EACPModelsBlocks/Trace/TraceResolve.h>
#include <EACPModelsBlocks/Trace/TraceSurfaces.h>
#include <EACPModelsBlocks/Volumetrics/LightShaftPrograms.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Time.h>

#include <algorithm>

namespace VaultDemo
{
namespace
{
constexpr auto skippedExitCode = 77;
constexpr auto checkWidth = 480;
constexpr auto checkHeight = 270;
constexpr auto checkpoints = 6;
constexpr auto settleFrames = 3;
constexpr auto changeTolerance = 0.06f;
constexpr auto blownOutBrightness = 0.97f;

// Whether this build compiled each library's shader set ahead of time: not
// where eacp precompiles nothing (cross-compiling for iOS, Android or the
// web, or EACP_PRECOMPILE_SHADERS off), where every program compiles from
// source and nothing is required.
constexpr bool doesBuildPrecompileRenderShaders()
{
#if defined(EACP_MODELS_RENDER_PRECOMPILED)
    return true;
#else
    return false;
#endif
}

constexpr bool doesBuildPrecompileBlocksShaders()
{
#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
    return true;
#else
    return false;
#endif
}

struct Exposure
{
    float mean = 0.f;
    float blownOut = 0.f;
};

Exposure measureExposure(const Graphics::Image& image)
{
    auto result = Exposure {};

    if (!image.isValid())
        return result;

    auto total = 0.0;
    auto blown = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto value = brightness(image.at(x, y));
            total += value;
            blown += value > blownOutBrightness ? 1 : 0;
        }

    auto count = static_cast<float>(image.width() * image.height());
    result.mean = static_cast<float>(total) / count;
    result.blownOut = static_cast<float>(blown) / count;
    return result;
}

void saveFrame(const Graphics::Image& image,
               const std::optional<FilePath>& directory,
               const std::string& label)
{
    if (!directory || !image.isValid())
        return;

    Files::createDirectories(*directory);
    image.save(*directory / Strings::format("Vault-{}.png", label));
}

void report(const std::string& line, bool passed)
{
    Console::print(Strings::format("  {:<64} [{}]", line, passed ? "PASS" : "FAIL"));
}

int countMaterials(const Model& model, bool (*has)(const Material&))
{
    return static_cast<int>(std::ranges::count_if(model.materials, has));
}

int countLights(const Vector<PunctualLight>& lights, LightType type)
{
    return static_cast<int>(std::ranges::count_if(
        lights, [type](const PunctualLight& light) { return light.type == type; }));
}

int countCompressedImages(const Model& model)
{
    return static_cast<int>(std::ranges::count_if(
        model.images,
        [](const ImageData& image) { return image.compressed.has_value(); }));
}

struct LoadedProgram
{
    std::string name;
    bool precompiled = false;
};

template <typename Kernel>
LoadedProgram loadKernel(const std::string& name)
{
    auto kernel = Kernel {};
    kernel.prepare();
    return {name, kernel.isPrecompiled() && kernel.pipeline().isValid()};
}

template <typename Program>
LoadedProgram loadPass(const std::string& name, GPU::TextureFormat format)
{
    auto program = Program {};
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(format);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    program.prepare(descriptor);
    return {name, program.isPrecompiled() && program.pipeline().isValid()};
}

// The blocks' programs the renderer runs around the scene (temporal
// resolve, auto-exposure, bloom, light shafts, depth of field) and the trace
// kernels the vault's ray-traced lighting runs: prepared as their owners
// prepare them.
Vector<LoadedProgram> loadBlocksPrograms()
{
    using namespace EACPModels::Blocks;
    constexpr auto hdr = GPU::TextureFormat::RGBA16Float;

    return {
        loadPass<TemporalResolveProgram>("TemporalResolveProgram", hdr),
        loadPass<LuminanceMeasureProgram>("LuminanceMeasureProgram", hdr),
        loadPass<LuminanceReduceProgram>("LuminanceReduceProgram", hdr),
        loadPass<ExposureAdaptProgram>("ExposureAdaptProgram",
                                       GPU::TextureFormat::R32Float),
        loadPass<BloomDownsampleProgram>("BloomDownsampleProgram", hdr),
        loadPass<BloomUpsampleProgram>("BloomUpsampleProgram", hdr),
        loadKernel<CameraRayKernel>("CameraRayKernel"),
        loadKernel<RayQueryClosestHitKernel>("RayQueryClosestHitKernel"),
        loadKernel<RayQueryAnyHitKernel>("RayQueryAnyHitKernel"),
        loadKernel<TemporalAccumulationKernel>("TemporalAccumulationKernel"),
        loadKernel<AtrousKernel>("AtrousKernel"),
        loadKernel<SignalToTextureKernel>("SignalToTextureKernel"),
        loadKernel<TraceCompositeKernel>("TraceCompositeKernel"),
        loadKernel<GBufferSurfaceKernel>("GBufferSurfaceKernel"),
        loadKernel<HitSurfaceKernel>("HitSurfaceKernel"),
        loadKernel<ReflectionRayKernel>("ReflectionRayKernel"),
        loadKernel<ShadowRayKernel>("ShadowRayKernel"),
        loadKernel<OcclusionRayKernel>("OcclusionRayKernel"),
        loadKernel<ReflectionShadingKernel>("ReflectionShadingKernel"),
        loadKernel<RadianceResolveKernel>("RadianceResolveKernel"),
        loadKernel<VisibilityResolveKernel>("VisibilityResolveKernel"),
        loadKernel<TracedLightingComposeKernel>("TracedLightingComposeKernel"),
        loadPass<LightShaftMarchProgram>("LightShaftMarchProgram", hdr),
        loadPass<LightShaftCompositeProgram>("LightShaftCompositeProgram", hdr),
        loadPass<DepthOfFieldProgram>("DepthOfFieldProgram", hdr),
    };
}

// Every program counts where the build precompiles its library's set; one
// that compiled from source there is one the set missed (on D3D12, a
// variant PrecompiledVariants.h does not list).
bool checkPrecompiled(const VaultView& view)
{
    auto passed = true;
    auto required = doesBuildPrecompileRenderShaders();
    auto fromSource = 0;
    auto programs = view.renderer.describePrecompilation();

    for (const auto& program: programs)
    {
        if (program.precompiled)
            continue;

        ++fromSource;
        Console::print(Strings::format(
            "  {} compiled from source: {}", program.program, program.variant));
    }

    auto rendererPassed = !required || fromSource == 0;
    passed = passed && rendererPassed;
    report(Strings::format("{} of {} renderer pipelines precompiled{}",
                           programs.size() - fromSource,
                           programs.size(),
                           required ? "" : " (none required)"),
           rendererPassed);

    auto blocksRequired = doesBuildPrecompileBlocksShaders();
    auto blocks = loadBlocksPrograms();
    auto blocksFromSource = Vector<std::string> {};

    for (const auto& program: blocks)
        if (!program.precompiled)
            blocksFromSource.add(program.name);

    auto blocksPassed = !blocksRequired || blocksFromSource.empty();
    passed = passed && blocksPassed;
    report(Strings::format("{} of {} blocks programs and trace kernels "
                           "precompiled{}",
                           blocks.size() - blocksFromSource.size(),
                           blocks.size(),
                           blocksRequired ? "" : " (none required)"),
           blocksPassed);

    for (const auto& name: blocksFromSource)
        Console::print(Strings::format("  {} compiled from source", name));

    return passed;
}

// The frame as the app shows it at that moment of the loop: the history
// started afresh, then drawn until temporal antialiasing has settled.
Graphics::Image settledFrame(VaultView& view, float time)
{
    view.showLoopAt(time);
    auto image = Graphics::Image {};

    for (int frame = 0; frame < settleFrames; ++frame)
        image = view.renderToImage(1.f);

    return image;
}

// The same moment drawn at half of each side and rebuilt by the upscaler:
// a picture as bright as the full-scale one, at the output's size.
bool checkHalfScale(VaultView& view,
                    float time,
                    const std::optional<FilePath>& saveDirectory)
{
    view.setFixedRenderScale(0.5f);
    auto image = settledFrame(view, time);
    view.setFixedRenderScale(std::nullopt);

    const auto& upscaling = view.renderer.temporalUpscaling();
    auto input = upscaling.getInputSize();
    auto exposure = measureExposure(image);
    saveFrame(image, saveDirectory, "half-scale");

    Console::print(Strings::format("  half scale: {}x{} upscaled by the {} "
                                   "upscaler, mean {:.3f}",
                                   input.width,
                                   input.height,
                                   upscaling.isNative() ? "native" : "fallback",
                                   exposure.mean));

    return image.isValid() && upscaling.getResult() != nullptr
           && input == Blocks::UpscaleSize {checkWidth / 2, (checkHeight + 1) / 2}
           && exposure.mean > 0.03f && exposure.mean < 0.6f;
}
} // namespace

int runCheck(const std::optional<FilePath>& file,
             const std::optional<FilePath>& saveDirectory)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("Vault --check: no GPU device");
        return 1;
    }

    if (EACPModels::Blocks::isWarpOnArm64())
    {
        Console::print("Vault --check: skipped, WARP on ARM64 crashes on its "
                       "shaders");
        return skippedExitCode;
    }

    auto view = VaultView {file};
    view.setBounds(
        {0.f, 0.f, static_cast<float>(checkWidth), static_cast<float>(checkHeight)});

    if (!view.isLoaded())
    {
        Console::print(Strings::format("Vault --check: {}", view.loadError()));
        Console::print("Vault --check: FAIL");
        return 1;
    }

    const auto& model = view.vault.getModel();
    const auto& lights = view.vault.getGpuModel().lights;
    auto duration = view.loopDuration();

    Console::print(Strings::format(
        "Vault --check: {}, {} node(s), {} light(s), loop {:.2f} s, {} quality",
        view.sceneName,
        model.nodes.size(),
        lights.size(),
        duration,
        qualityName(view.quality)));

    for (const auto& warning: model.warnings)
        Console::print(Strings::format("  warning: {}", warning));

    auto passed = true;
    auto expect = [&](bool condition, const std::string& line)
    {
        report(line, condition);
        passed = passed && condition;
    };

    expect(view.hasFlyThrough() && duration > 0.f,
           Strings::format("an animated camera and {} clip(s)",
                           view.vault.clipCount()));
    expect(countLights(lights, LightType::Rect) == 2
               && countLights(lights, LightType::Spot) >= 5,
           Strings::format("{} rect and {} spot light(s)",
                           countLights(lights, LightType::Rect),
                           countLights(lights, LightType::Spot)));

    auto anisotropic = countMaterials(model,
                                      [](const Material& material)
                                      { return material.anisotropy.has_value(); });
    auto iridescent = countMaterials(model,
                                     [](const Material& material)
                                     { return material.iridescence.has_value(); });
    auto dispersive = countMaterials(
        model, [](const Material& material) { return material.dispersion > 0.f; });
    auto translucent =
        countMaterials(model,
                       [](const Material& material)
                       { return material.diffuseTransmission.has_value(); });
    auto coated = countMaterials(model,
                                 [](const Material& material)
                                 { return material.clearcoat.has_value(); });
    expect(anisotropic > 0 && iridescent > 0 && dispersive > 0 && translucent > 0
               && coated > 0,
           Strings::format("layered: {} anisotropic, {} iridescent, "
                           "{} dispersive, {} translucent, {} coated",
                           anisotropic,
                           iridescent,
                           dispersive,
                           translucent,
                           coated));

    auto compressed = countCompressedImages(model);
    expect(!model.images.empty() && compressed == model.images.size(),
           Strings::format(
               "{} of {} images block-compressed", compressed, model.images.size()));

    if (!view.hasFlyThrough())
    {
        Console::print("Vault --check: FAIL");
        return 1;
    }

    auto previous = Graphics::Image {};

    for (int step = 0; step < checkpoints; ++step)
    {
        auto time = duration * (static_cast<float>(step) + 0.5f) / checkpoints;
        auto image = settledFrame(view, time);
        auto exposure = measureExposure(image);
        auto spread = image.isValid() ? brightnessSpread(image) : 0.f;
        auto moved =
            step == 0 ? 1.f : changedFraction(previous, image, changeTolerance);
        auto settled = view.renderer.temporalAntialiasing().didReadHistory()
                       && view.renderer.autoExposure().getResult() != nullptr;
        saveFrame(image, saveDirectory, Strings::format("t{:04.1f}", time));

        expect(image.isValid() && settled && spread > 0.04f && exposure.mean > 0.03f
                   && exposure.mean < 0.6f && exposure.blownOut < 0.03f
                   && moved > 0.05f,
               Strings::format("t={:5.2f}: mean {:.3f} blown {:.2f}% moved {:.0f}%",
                               time,
                               exposure.mean,
                               exposure.blownOut * 100.f,
                               moved * 100.f));
        previous = image;
    }

    expect(view.renderer.shadowFrame().hasMaps(),
           "the spot lights drew shadow maps");
    expect(view.renderer.tracedLighting().result() != nullptr,
           "reflections, shadows and occlusion were ray traced");
    expect(view.renderer.lightShafts().getResult() != nullptr,
           "the spots lit the haze");
    expect(view.renderer.depthOfField().getResult() != nullptr,
           "the fly-through focused on an exhibit");
    expect(checkPrecompiled(view), "programs loaded as the build compiled them");
    expect(checkHalfScale(view, duration * 0.5f, saveDirectory),
           "drawn at half scale and upscaled");

    Console::print(Strings::format("Vault --check: {}", passed ? "PASS" : "FAIL"));
    return passed ? 0 : 1;
}

int runBenchmark(const std::optional<FilePath>& file)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("Vault --bench: no GPU device");
        return 1;
    }

    auto view = VaultView {file};
    view.setBounds(
        {0.f, 0.f, static_cast<float>(checkWidth), static_cast<float>(checkHeight)});

    if (!view.isLoaded())
    {
        Console::print(Strings::format("Vault --bench: {}", view.loadError()));
        return 1;
    }

    auto importMilliseconds =
        Time::millisecondsPerRun(0, 3, [] { std::ignore = importVault(); });
    Console::print(Strings::format(
        "Vault --bench: Vault.glb imported, textures transcoded: {:.1f} ms",
        importMilliseconds));

    view.followFlyThrough();
    auto milliseconds = Time::millisecondsPerRun(
        2, 10, [&] { std::ignore = view.renderToImage(1.f); });
    Console::print(Strings::format(
        "Vault --bench: {}x{} off-screen frame with read-back: {:.2f} ms "
        "({:.0f} fps)",
        checkWidth,
        checkHeight,
        milliseconds,
        milliseconds > 0.0 ? 1000.0 / milliseconds : 0.0));
    return 0;
}
} // namespace VaultDemo
