#include <EACPModelsRender/RenderResolution.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Graphics/Graphics.h>

#include <stdexcept>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Controls;

namespace
{
struct SteppedView final : eacp::GPU::GPUView
{
    SteppedView()
    {
        setBounds({0.f, 0.f, 320.f, 180.f});
        loading.add("one", [this] { log += "1"; });
        loading.add("two", [this] { log += "2"; });
    }

    std::string log;
    LoadingScreen loading {*this, "Stepped"};
};

struct OverlaidView final : eacp::Graphics::View
{
    OverlaidView()
    {
        setHandlesMouseEvents(true);
        setBounds({0.f, 0.f, 800.f, 600.f});
        settings.refresh();
    }

    bool showsSettings() { return settings.getHost().isVisible(); }
    bool showsReadout() { return readout.getHost().isVisible(); }

    bool answersOnSettings()
    {
        return hitTest(settings.getHost().getBounds().center()) != this;
    }

    Render::RenderResolution resolution {Render::DeviceQuality::Full};
    SettingsOverlay settings {*this, resolution};
    FrameReadout readout {*this, resolution, settings};
};
} // namespace

auto tScreenCovers = test("LoadingScreen/overlaysWaitUntilTheyAreUncovered") = []
{
    auto view = OverlaidView {};
    check(view.showsSettings() && view.answersOnSettings());

    setOverlaysCovered(view, true);
    view.settings.setOpen(true);
    view.settings.setVisible(true);
    view.readout.show(true);
    check(!view.showsSettings() && !view.answersOnSettings());
    check(!view.showsReadout());

    setOverlaysCovered(view, false);
    check(view.showsSettings() && view.answersOnSettings());
    check(view.settings.isOpen() && view.showsReadout());
};

auto tScreenKeepsHidden = test("LoadingScreen/hiddenOverlaysStayHiddenAfterIt") = []
{
    auto view = OverlaidView {};
    setOverlaysCovered(view, true);
    view.settings.setVisible(false);
    setOverlaysCovered(view, false);
    check(!view.showsSettings() && !view.answersOnSettings());
    check(!view.showsReadout());
};

auto tScreenOffscreen = test("LoadingScreen/loadsAtTheFirstFrameWithoutAWindow") = []
{
    auto view = SteppedView {};
    eacp::Threads::runEventLoopFor(eacp::Time::MS {40});
    check(view.log.empty() && !view.loading.isLoaded());

    check(view.loading.canUpdate());
    check(view.log == "12");
    check(view.loading.isLoaded() && !view.loading.isShown());
};

auto tScreenTimed = test("LoadingScreen/aTimedRunLoadsAtOnce") = []
{
    auto untimed = SteppedView {};
    untimed.loading.applyBenchSettings({});
    check(!untimed.loading.isLoaded());

    auto timed = SteppedView {};
    auto bench = Render::BenchSettings {};
    bench.frames = 10;
    timed.loading.applyBenchSettings(bench);
    check(timed.log == "12" && timed.loading.isLoaded());
};

auto tScreenFails = test("LoadingScreen/aViewThatFailedToLoadIsNeverLoaded") = []
{
    auto view = SteppedView {};
    auto timesLoaded = 0;
    view.loading.onLoaded = [&] { ++timesLoaded; };
    view.loading.add("three", [] { throw std::runtime_error {"broken"}; });

    check(!view.loading.finishNow());
    check(view.log == "12" && view.loading.getError() == "broken");
    check(!view.loading.isLoaded() && !view.loading.canUpdate());
    check(!view.loading.finishNow() && timesLoaded == 0);
};

auto tScreenFocus = test("LoadingScreen/aPressOnItAsksForNoFocus") = []
{
    auto host = LoadingHost {"Title"};
    check(!host.getProperties().grabsFocusOnMouseDown);
    check(host.getProperties().handlesMouseEvents);
};

auto tPanelProgress = test("LoadingScreen/theBarNeverRunsAheadOfItsStep") = []
{
    auto panel = LoadingPanel {"Title"};
    panel.showStep("Reading", 0.f, 0.5f);

    for (int i = 0; i < 1200; ++i)
        panel.advance(1.f / 60.f);

    auto crept = panel.getShownProgress();
    check(crept > 0.2f && crept < 0.5f);

    panel.showStep("Lighting", 0.5f, 1.f);
    check(panel.getShownProgress() == crept);

    for (int i = 0; i < 60; ++i)
        panel.advance(1.f / 60.f);

    check(panel.getShownProgress() > 0.499f && panel.getShownProgress() < 1.f);

    panel.showComplete();
    check(panel.getShownProgress() == 1.f);
};
