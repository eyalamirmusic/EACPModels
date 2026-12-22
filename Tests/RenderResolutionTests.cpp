#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;

auto tResolutionAuto = test("RenderResolution/autoKeepsWithinTheBudget") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    check(resolution.isAuto());
    check(resolution.getPixelBudget() == renderPixelBudgetFor(DeviceQuality::Full));

    for (auto size: {Blocks::UpscaleSize {1280, 720},
                     Blocks::UpscaleSize {2560, 1440},
                     Blocks::UpscaleSize {3840, 2160}})
        check(resolution.scaleFor(size)
              == renderScaleFor(DeviceQuality::Full, size.width, size.height));

    resolution.setPixelBudget(1600, 900);
    check(resolution.scaleFor({1600, 900}) == 1.f, "fits");
    check(
        eacp::Maths::nearlyEqual(resolution.scaleFor({2560, 1440}), 0.625f, 0.001f));
};

auto tResolutionApply = test("RenderResolution/applySetsTheScaleAndDescribesIt") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    auto options = RenderOptions {};
    check(resolution.describe() == "Auto", "nothing drawn yet");

    resolution.apply(options, {2560.f, 1440.f});
    check(options.renderScale == 1.f && !options.upscales());
    check(resolution.describe() == "Auto: 2560x1440 (100%)");

    resolution.choose(3);
    resolution.apply(options, {2560.f, 1440.f});
    check(options.upscales());
    check(resolution.getInputSize() == Blocks::UpscaleSize {1707, 960});
    check(resolution.describe() == "67%: 1707x960 (67%)");
};

auto tResolutionChoices = test("RenderResolution/cycleStepsThroughTheChoices") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    const auto& choices = renderResolutionChoices();
    check(choices.size() == 5);

    for (auto step = 1; step <= choices.size(); ++step)
    {
        resolution.cycle();
        auto expected = step % choices.size();
        check(resolution.choiceIndex() == expected);
        check(resolution.modeName() == choices[expected].name);
    }

    resolution.choose(99);
    check(resolution.isAuto(), "an index it does not list changes nothing");
};

auto tResolutionBench = test("RenderResolution/takesTheBenchScale") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    auto settings = BenchSettings {};
    settings.renderScale = 0.6f;
    resolution.applyBenchSettings(settings);
    check(resolution.getFixedScale() == 0.6f);
    check(resolution.choiceIndex() == -1);

    resolution.cycle();
    check(resolution.getFixedScale() == 0.5f, "the next one down");

    settings.autoScale = true;
    resolution.applyBenchSettings(settings);
    check(resolution.isAuto());

    resolution.setFixedScale(9.f);
    check(resolution.getFixedScale() == Blocks::maximumRenderScale);
};

auto tResolutionUpscales = test("RenderResolution/upscalesOnlyBelowFullScale") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    auto options = RenderOptions {};

    check(!resolution.upscales(), "nothing drawn yet");
    resolution.apply(options, {800.f, 600.f});
    check(!resolution.upscales(), "a window within the budget");
    resolution.setFixedScale(0.5f);
    check(resolution.upscales());
    resolution.setFixedScale(1.f);
    check(!resolution.upscales());
    resolution.setAuto();
    resolution.apply(options, {7680.f, 4320.f});
    check(resolution.upscales(), "a window beyond it");
};

auto tResolutionListener = test("RenderResolution/tellsWhenWhatItDrawsChanges") = []
{
    auto resolution = RenderResolution {DeviceQuality::Full};
    auto options = RenderOptions {};
    auto changes = 0;
    resolution.onChange = [&] { ++changes; };

    resolution.apply(options, {800.f, 600.f});
    check(changes == 1);
    resolution.apply(options, {800.f, 600.f});
    check(changes == 1);
    resolution.apply(options, {900.f, 600.f});
    check(changes == 2);
    resolution.cycle();
    check(changes == 3);
};
