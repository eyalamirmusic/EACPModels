#include <EACPModelsRender/RenderResolution.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Graphics/Graphics.h>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace EACPModels::Controls;
using eacp::Graphics::Point;
using eacp::Graphics::View;

namespace
{
struct TimedView final : View
{
    TimedView() { setBounds({0.f, 0.f, 800.f, 600.f}); }

    void draw(Point pixels)
    {
        {
            auto timing = readout.timeUpdate();
        }

        auto timing = readout.timeRender();
        resolution.update(pixels);
    }

    RenderResolution resolution {DeviceQuality::Full};
    SettingsOverlay settings {*this, resolution};
    FrameReadout readout {*this, resolution, settings};
};
} // namespace

auto tReadoutHidden = test("FrameReadout/timesNothingUntilShown") = []
{
    auto view = TimedView {};
    check(!view.readout.isShown() && !view.readout.getHost().isVisible());

    for (int i = 0; i < 4; ++i)
        view.draw({800.f, 600.f});

    check(view.readout.getMonitor().interval().count == 0);

    view.readout.toggle();
    check(view.readout.isShown() && view.readout.getHost().isVisible());

    for (int i = 0; i < 4; ++i)
        view.draw({800.f, 600.f});

    check(view.readout.getMonitor().interval().count > 0);
};

auto tReadoutPlace = test("FrameReadout/sitsTopRightAndTakesNoPresses") = []
{
    auto view = TimedView {};
    view.readout.show(true);

    auto& host = view.readout.getHost();
    auto bounds = host.getBounds();
    check(bounds.x > 400.f && bounds.right() < 800.f);
    check(bounds.y < 100.f && bounds.h > 0.f);
    check(host.hitTest({5.f, 5.f}) == nullptr);
};

auto tReadoutResize = test("FrameReadout/aNewRenderSizeStartsAgain") = []
{
    auto view = TimedView {};
    view.readout.show(true);

    for (int i = 0; i < 5; ++i)
        view.draw({800.f, 600.f});

    check(view.readout.getMonitor().interval().count > 0);

    view.resolution.setFixedScale(0.5f);
    view.draw({800.f, 600.f});
    check(view.readout.getMonitor().interval().count == 0);

    auto lines = view.readout.describe();
    check(lines[lines.size() - 2] == "Drawing 400x300 (50%)");
    check(lines[lines.size() - 1] == "Output 800x600");
};

auto tReadoutAdaptive = test("FrameReadout/adaptsNothingWithoutAWindow") = []
{
    auto view = TimedView {};
    view.readout.adaptQuality(DeviceQuality::Reduced, {});
    check(view.readout.getAdaptiveQuality().isEnabled());

    for (int i = 0; i < 4; ++i)
        view.draw({800.f, 600.f});

    check(view.readout.getMonitor().interval().count == 0);
    check(view.resolution.getAutoShare() == 1.f);

    auto lines = view.readout.describe();
    check(lines[lines.size() - 3] == "Adaptive  100%, timing");
};

auto tReadoutBench = test("FrameReadout/benchSettingsShowItExceptOverABench") = []
{
    auto view = TimedView {};
    auto settings = BenchSettings {};
    view.readout.applyBenchSettings(settings);
    check(!view.readout.isShown());

    settings.frameTimes = true;
    view.readout.applyBenchSettings(settings);
    check(view.readout.isShown());

    settings.frames = 100;
    view.readout.applyBenchSettings(settings);
    check(!view.readout.isShown());
};
