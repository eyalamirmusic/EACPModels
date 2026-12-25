#include <EACPModelsRender/RenderResolution.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Graphics/Graphics.h>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace EACPModels::Controls;
using eacp::Graphics::MouseEvent;
using eacp::Graphics::MouseEventType;
using eacp::Graphics::Point;
using eacp::Graphics::View;

namespace
{
struct SceneView final : View
{
    SceneView()
    {
        setHandlesMouseEvents(true);
        setBounds({0.f, 0.f, 800.f, 600.f});
        overlay.refresh();
    }

    void mouseDown(const MouseEvent&) override { ++presses; }
    void mouseDragged(const MouseEvent&) override { ++drags; }

    int presses = 0;
    int drags = 0;
    RenderResolution resolution {DeviceQuality::Full};
    SettingsOverlay overlay {*this, resolution};
};

void send(View& view, Point position, MouseEventType type)
{
    auto event = MouseEvent {};
    event.pos = position;
    event.downPos = position;
    event.type = type;
    view.dispatchMouseEvent(event);
}

void click(View& view, Point position)
{
    send(view, position, MouseEventType::Down);
    send(view, position, MouseEventType::Dragged);
    send(view, position, MouseEventType::Up);
}

Point onView(SceneView& scene, const UI::Component& component)
{
    auto host = scene.overlay.getHost().getBounds();
    auto centre = component.getLocalBounds().center();
    auto inPanel = component.localPointToRoot(centre);
    return {host.x + inPanel.x, host.y + inPanel.y};
}
} // namespace

auto tOverlayOpens = test("SettingsOverlay/aClickOpensItWithoutReachingTheView") = []
{
    auto scene = SceneView {};
    auto& panel = scene.overlay.getHost().root;
    auto closed = scene.overlay.getHost().getBounds();

    click(scene, onView(scene, panel.button));
    check(scene.overlay.isOpen());
    check(scene.presses == 0 && scene.drags == 0);
    check(scene.overlay.getHost().getBounds().h > closed.h);

    click(scene, {600.f, 400.f});
    check(scene.presses == 1 && scene.drags == 1, "the view keeps the rest");

    click(scene, onView(scene, panel.button));
    check(!scene.overlay.isOpen());
    check(scene.overlay.getHost().getBounds() == closed);
};

auto tOverlayBesideButton =
    test("SettingsOverlay/pressesBesideTheButtonReachTheView") = []
{
    auto scene = SceneView {};
    scene.overlay.setOpen(true);
    auto host = scene.overlay.getHost().getBounds();

    click(scene, {host.right() - 4.f, host.y + 4.f});
    check(scene.presses == 1);
};

auto tOverlayPicks = test("SettingsOverlay/theListPicksAResolution") = []
{
    auto scene = SceneView {};
    auto& panel = scene.overlay.getHost().root;
    scene.overlay.setOpen(true);

    click(scene, onView(scene, panel.resolutions));
    check(panel.isChoosing());

    auto list = panel.resolutions.getPopupBounds();
    auto host = scene.overlay.getHost().getBounds();
    check(list.bottom() <= host.h, "the list fits the view it is drawn in");

    auto rows = static_cast<float>(renderResolutionChoices().size());
    auto lastRow = Point {host.x + list.center().x,
                          host.y + list.y + list.h * (rows - 0.5f) / rows};
    click(scene, lastRow);

    check(!panel.isChoosing());
    check(scene.resolution.getFixedScale() == 0.5f);
    check(scene.presses == 0);
};

auto tOverlayTells =
    test("SettingsOverlay/tellsTheViewOnceTheResolutionChanged") = []
{
    auto scene = SceneView {};
    auto told = 0;
    scene.overlay.onResolutionChange = [&] { ++told; };

    scene.resolution.cycle();
    check(told == 0, "not while a frame may be open");
    eacp::Threads::runEventLoopUntil([&] { return told > 0; },
                                     eacp::Time::MS {2000});
    check(told == 1);
};

auto tOverlayFollows = test("SettingsOverlay/followsTheResolutionAndToggles") = []
{
    auto scene = SceneView {};
    auto& panel = scene.overlay.getHost().root;
    auto traced = true;
    scene.overlay.addToggle(
        "Ray tracing", [&] { return traced; }, [&](bool on) { traced = on; });

    auto options = RenderOptions {};
    scene.resolution.choose(2);
    scene.resolution.apply(options, {1600.f, 1200.f});
    scene.overlay.refresh();
    check(panel.resolutions.getSelectedIndex() == 2);
    check(panel.drawnSize.getText() == "Drawing 1200x900 (75%)");

    scene.resolution.setFixedScale(0.6f);
    scene.overlay.refresh();
    check(panel.resolutions.getText() == "60%", "a scale the list lacks");

    scene.overlay.setOpen(true);
    auto host = scene.overlay.getHost().getBounds();
    click(scene, {host.x + 24.f, host.bottom() - 30.f});
    check(!traced);
};
