#include <EACPModelsRender/AdaptiveQuality.h>
#include <EACPModelsRender/RenderResolution.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <functional>
#include <optional>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;

namespace
{
const auto phonePixels = eacp::Graphics::Point {2560.f, 1440.f};

struct AdaptedApp
{
    explicit AdaptedApp(const BenchSettings& settings = {}, bool startsTraced = true)
        : traced(startsTraced)
    {
        resolution.applyBenchSettings(settings);
        resolution.update(phonePixels);
        drawnTraced = traced;
        adaptive.start(DeviceQuality::Reduced,
                       settings,
                       {.isOn = [this] { return traced; },
                        .turnOff = [this] { switchTo(false); },
                        .turnOn = [this] { switchTo(true); },
                        .isWaiting = [this] { return drawnTraced != traced; }});
    }

    void draw(double seconds, double gpuMilliseconds)
    {
        auto interval = gpuMilliseconds > 16.0 ? 33.3 : 16.7;
        drawFor(seconds,
                [=](bool)
                {
                    return FrameTimes {
                        .interval = interval, .cpu = 2.0, .gpu = gpuMilliseconds};
                });
    }

    // With no GPU times, as in some browsers.
    void drawUntimed(double seconds, double traced, double untraced)
    {
        drawFor(seconds,
                [=](bool isTraced)
                {
                    return FrameTimes {.interval = isTraced ? traced : untraced,
                                       .cpu = 2.0};
                });
    }

    void drawWithBusyCpu(double seconds)
    {
        drawFor(seconds,
                [](bool) { return FrameTimes {.interval = 33.3, .cpu = 28.0}; });
    }

    // With no GPU times, by whether the picture is traced and at Auto's whole
    // scale.
    void drawByScale(double seconds,
                     const std::function<double(bool, bool)>& intervalFor)
    {
        drawFor(seconds,
                [&](bool isTraced)
                {
                    auto isWhole = resolution.getAutoShare() > 0.99f;
                    return FrameTimes {.interval = intervalFor(isTraced, isWhole),
                                       .cpu = 2.0};
                });
    }

    void drawUntilRayTracingDrops(double interval)
    {
        for (int frame = 0; frame < 3000 && traced; ++frame)
            drawFrame({.interval = interval, .cpu = 2.0});
    }

    void switchTo(bool on)
    {
        traced = on;
        waitLeft = switchMilliseconds;
        ++switches;
    }

    void choose(bool on)
    {
        switchTo(on);
        adaptive.keepChosenRayTracing();
    }

    float scale() const { return resolution.scaleFor({2560, 1440}); }

    RenderResolution resolution {DeviceQuality::Reduced};
    AdaptiveQuality adaptive {resolution};
    bool traced;
    bool drawnTraced = false;
    double switchMilliseconds = 0.0;
    double waitLeft = 0.0;
    int switches = 0;
    std::optional<double> tracedPixelBudget;

private:
    using FrameTimes = Blocks::QualityGovernor::FrameTimes;

    template <typename FrameFor>
    void drawFor(double seconds, const FrameFor& frameFor)
    {
        for (auto passed = 0.0; passed < seconds * 1000.0;)
        {
            auto frame = frameFor(drawnTraced);
            drawFrame(frame);
            passed += frame.interval;
        }
    }

    void drawFrame(const FrameTimes& frame)
    {
        adaptive.addFrame(frame);

        if (waitLeft <= 0.0)
            drawnTraced = traced;

        if (tracedPixelBudget)
            resolution.setPixelBudget(
                drawnTraced ? *tracedPixelBudget
                            : renderPixelBudgetFor(DeviceQuality::Reduced));

        resolution.update(phonePixels);
        waitLeft -= frame.interval;
    }
};

bool isNear(float a, float b)
{
    return eacp::Maths::nearlyEqual(a, b, 0.001f);
}
} // namespace

auto tAdaptiveDefault =
    test("AdaptiveQuality/isOnAtReducedUnlessSomethingIsHeld") = []
{
    check(startsAdaptive(DeviceQuality::Reduced, {}));
    check(!startsAdaptive(DeviceQuality::Full, {}));
    check(startsAdaptive(DeviceQuality::Full, {.adaptiveQuality = true}));
    check(startsAdaptive(DeviceQuality::Reduced, {.autoScale = true}));

    for (const auto& settings: {BenchSettings {.frames = 100},
                                BenchSettings {.renderScale = 0.5f},
                                BenchSettings {.noUpscale = true},
                                BenchSettings {.rayTracing = true},
                                BenchSettings {.noRayTracing = true},
                                BenchSettings {.noAdaptiveQuality = true}})
        check(!startsAdaptive(DeviceQuality::Reduced, settings));
};

auto tAdaptiveSteps = test("AdaptiveQuality/dropsTheScaleThenTheRayTracing") = []
{
    auto app = AdaptedApp {};
    check(isNear(app.scale(), 0.5f));

    app.draw(6.0, 30.0);
    check(isNear(app.scale(), 0.375f) && app.traced);

    app.draw(60.0, 30.0);
    check(isNear(app.scale(), 1.f / 3.f), "no lower than an upscaler makes up for");
    check(!app.traced && app.adaptive.hasDroppedRayTracing());

    app.draw(300.0, 3.0);
    check(isNear(app.scale(), 0.5f));
    check(!app.traced, "never back by itself");
};

auto tAdaptiveScaleChoice = test("AdaptiveQuality/aChosenResolutionIsKept") = []
{
    auto app = AdaptedApp {{}, false};
    app.resolution.setFixedScale(0.75f);
    app.draw(60.0, 30.0);
    check(isNear(app.scale(), 0.75f));

    app.resolution.setAuto();
    app.draw(60.0, 30.0);
    check(isNear(app.scale(), 1.f / 3.f), "Auto follows the frame rate again");
};

auto tAdaptiveTraceChoice = test("AdaptiveQuality/chosenRayTracingIsKept") = []
{
    auto app = AdaptedApp {{}, false};
    app.draw(5.0, 3.0);
    app.choose(true);
    app.draw(60.0, 30.0);
    check(app.traced && isNear(app.scale(), 1.f / 3.f));

    auto held = AdaptedApp {{.rayTracing = true, .adaptiveQuality = true}};
    held.draw(60.0, 30.0);
    check(held.traced && isNear(held.scale(), 1.f / 3.f));
};

auto tAdaptiveTraceBack =
    test("AdaptiveQuality/rayTracingComesBackWhenItsDropDidNotHelp") = []
{
    constexpr auto capped = 1000.0 / 30.0;

    for (auto switchMilliseconds: {0.0, 5000.0})
    {
        auto app = AdaptedApp {};
        app.switchMilliseconds = switchMilliseconds;
        app.drawUntilRayTracingDrops(capped);
        check(!app.traced && app.adaptive.hasDroppedRayTracing());

        app.drawUntimed(12.0, capped, capped);
        check(app.traced && !app.adaptive.hasDroppedRayTracing());
        check(isNear(app.scale(), 0.5f));
        check(app.switches == 2);
    }
};

auto tAdaptiveTraceBudget =
    test("AdaptiveQuality/aBudgetThatFollowsTheRayTracingDoesNotEndTheTry") = []
{
    constexpr auto capped = 1000.0 / 30.0;

    for (auto switchMilliseconds: {0.0, 5000.0})
    {
        auto app = AdaptedApp {};
        app.switchMilliseconds = switchMilliseconds;
        app.tracedPixelBudget = 960.0 * 540.0;
        app.drawUntilRayTracingDrops(capped);
        check(!app.traced);

        app.drawUntimed(25.0, capped, capped);
        check(app.traced && isNear(app.scale(), 0.375f));
        check(app.switches == 2, "and waits before it tries again");
    }
};

auto tAdaptiveTraceFixed =
    test("AdaptiveQuality/rayTracingComesBackAtAFixedResolution") = []
{
    constexpr auto capped = 1000.0 / 30.0;
    auto app = AdaptedApp {};
    app.resolution.setFixedScale(0.75f);
    app.drawUntilRayTracingDrops(capped);
    check(!app.traced);

    app.drawUntimed(10.0, capped, capped);
    check(app.traced && isNear(app.scale(), 0.75f));
};

auto tAdaptiveTraceWait =
    test("AdaptiveQuality/aDropIsJudgedOnceItIsWhatIsDrawn") = []
{
    auto app = AdaptedApp {};
    app.switchMilliseconds = 10000.0;
    app.drawUntilRayTracingDrops(50.0);
    check(!app.traced && app.drawnTraced);

    auto scaleBefore = app.scale();
    app.drawUntimed(9.5, 50.0, 16.7);
    check(!app.traced && app.drawnTraced);
    check(isNear(app.scale(), scaleBefore), "nothing changes while it waits");

    app.drawUntimed(20.0, 50.0, 16.7);
    check(!app.traced && !app.drawnTraced && app.switches == 1);
    check(app.adaptive.hasDroppedRayTracing());

    app.drawUntimed(300.0, 33.3, 33.3);
    check(!app.traced && app.switches == 1, "a drop that helped is for good");
};

auto tAdaptiveTraceWhileOff =
    test("AdaptiveQuality/rayTracingChosenWhileItIsOffIsKept") = []
{
    auto app = AdaptedApp {};
    app.draw(1.0, 3.0);
    app.adaptive.setEnabled(false);
    app.choose(false);
    app.choose(true);
    app.adaptive.setEnabled(true);

    app.draw(60.0, 30.0);
    check(app.traced && isNear(app.scale(), 1.f / 3.f));
};

auto tAdaptiveTraceMidWait =
    test("AdaptiveQuality/rayTracingChosenDuringAWaitIsKept") = []
{
    for (auto turnsBackOn: {true, false})
    {
        auto app = AdaptedApp {};
        app.switchMilliseconds = 5000.0;
        app.drawUntilRayTracingDrops(50.0);
        app.drawUntimed(1.0, 50.0, 50.0);
        check(!app.traced && app.drawnTraced);

        app.choose(true);

        if (!turnsBackOn)
            app.choose(false);

        auto switches = app.switches;
        app.drawUntimed(120.0, 50.0, 50.0);
        check(app.traced == turnsBackOn && app.switches == switches);
        check(!app.adaptive.hasDroppedRayTracing());
    }
};

auto tAdaptiveTryBusyCpu =
    test("AdaptiveQuality/aBusyCpuDuringTheTryGivesRayTracingBack") = []
{
    constexpr auto capped = 1000.0 / 30.0;

    for (auto switchMilliseconds: {0.0, 2000.0})
    {
        auto app = AdaptedApp {};
        app.switchMilliseconds = switchMilliseconds;
        app.drawUntilRayTracingDrops(capped);
        check(!app.traced);

        app.drawWithBusyCpu(8.0);
        check(app.traced && !app.adaptive.hasDroppedRayTracing());
        check(isNear(app.scale(), 0.5f));

        for (int turn = 0; turn < 4; ++turn)
        {
            app.drawUntimed(3.0, capped, capped);
            app.drawWithBusyCpu(2.0);
        }

        check(app.traced && app.switches == 2, "and waits before it tries again");
    }
};

auto tAdaptiveTryResolution =
    test("AdaptiveQuality/aResolutionChosenDuringTheTryGetsTheCredit") = []
{
    constexpr auto capped = 1000.0 / 30.0;

    for (auto startScale: {std::optional<float> {}, std::optional<float> {1.f}})
    {
        auto app = AdaptedApp {};
        app.resolution.setFixedScale(startScale);
        app.drawUntilRayTracingDrops(capped);
        check(!app.traced);

        app.resolution.setFixedScale(0.5f);
        app.drawUntimed(60.0, 16.7, 16.7);
        check(app.traced && !app.adaptive.hasDroppedRayTracing());
        check(isNear(app.scale(), 0.5f) && app.switches == 2);
    }
};

auto tAdaptiveTryOff =
    test("AdaptiveQuality/turnedOffDuringTheTryItGivesRayTracingBack") = []
{
    constexpr auto capped = 1000.0 / 30.0;

    for (auto turnsBackOn: {false, true})
    {
        auto app = AdaptedApp {};
        app.drawUntilRayTracingDrops(capped);
        check(!app.traced);

        app.adaptive.setEnabled(false);
        app.adaptive.setEnabled(turnsBackOn);
        check(app.traced && !app.adaptive.hasDroppedRayTracing());
        check(isNear(app.scale(), 0.5f));

        app.drawUntimed(2.0, 16.7, 16.7);
        check(app.traced && app.switches == 2);

        app.drawUntilRayTracingDrops(capped);
        check(app.traced != turnsBackOn, "and may try again once it is on");
    }

    auto chosen = AdaptedApp {};
    chosen.drawUntilRayTracingDrops(capped);
    chosen.choose(false);
    chosen.adaptive.setEnabled(false);
    check(!chosen.traced, "but not where someone turned it off");
};

auto tAdaptiveScaleTryChoice =
    test("AdaptiveQuality/rayTracingChosenDuringAScaleTryStartsItAgain") = []
{
    auto intervalFor = [](bool isTraced, bool isWhole)
    { return isTraced ? (isWhole ? 60.0 : 50.0) : (isWhole ? 50.0 : 42.0); };

    auto app = AdaptedApp {{}, false};

    for (int frame = 0; frame < 3000 && isNear(app.scale(), 0.5f); ++frame)
        app.drawByScale(0.001, intervalFor);

    check(app.scale() < 0.49f);

    app.choose(true);
    app.drawByScale(20.0, intervalFor);
    check(app.traced && app.scale() < 0.49f, "the drop that helped is kept");
};

auto tAdaptiveOff = test("AdaptiveQuality/turnedOffItGivesTheScaleBack") = []
{
    auto app = AdaptedApp {};
    app.draw(6.0, 30.0);
    check(app.adaptive.describe() == "75%, GPU limited (GPU)");

    app.adaptive.setEnabled(false);
    check(app.adaptive.describe() == "off");
    check(isNear(app.scale(), 0.5f));

    app.draw(60.0, 30.0);
    check(isNear(app.scale(), 0.5f) && app.traced);
};
