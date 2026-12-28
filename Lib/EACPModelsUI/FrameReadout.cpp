#include "FrameReadout.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <utility>

namespace EACPModels::Controls
{
namespace
{
constexpr auto framesTimed = 240;
constexpr auto refreshMilliseconds = 500.0;
} // namespace

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
namespace
{
constexpr auto readoutMargin = 12.f;
constexpr auto readoutPadding = 10.f;
constexpr auto readoutLineHeight = 18.f;
constexpr auto readoutWidth = 270.f;
constexpr auto readoutFontSize = 12.f;
constexpr auto readoutCorner = 8.f;
constexpr auto readoutColour = Graphics::Color {0.08f, 0.09f, 0.12f, 0.8f};
constexpr auto readoutTextColour = Graphics::Color {0.94f, 0.95f, 0.97f, 1.f};
} // namespace

void FrameReadoutPanel::setLines(Vector<std::string> newLines)
{
    lines = std::move(newLines);
    repaint();
}

const Vector<std::string>& FrameReadoutPanel::getLines() const
{
    return lines;
}

Graphics::Point FrameReadoutPanel::getWantedSize() const
{
    return {readoutWidth,
            readoutPadding * 2.f
                + readoutLineHeight * static_cast<float>(lines.size())};
}

void FrameReadoutPanel::paint(eacp::UI::Graphics& g)
{
    g.setColour(readoutColour);
    g.fillRoundedRect(getLocalBounds(), readoutCorner);
    g.setColour(readoutTextColour);
    g.setFontSize(readoutFontSize);

    auto row = Graphics::Rect {readoutPadding,
                               readoutPadding,
                               getLocalBounds().w - readoutPadding * 2.f,
                               readoutLineHeight};

    for (const auto& line: lines)
    {
        g.drawText(line, row);
        row.y += readoutLineHeight;
    }
}

FrameReadoutHost::FrameReadoutHost()
    : HostFor(eacp::UI::HostOptions {.background = Graphics::Color::transparent()})
    , CoverableOverlay(static_cast<Graphics::View&>(*this))
{
    setTransparent(true);
    setRespectsSafeArea(false);
    setAcceptsFileDrops(false);
}

Graphics::View* FrameReadoutHost::hitTest(const Graphics::Point&)
{
    return nullptr;
}
#endif

FrameReadout::Timing::Timing(FrameReadout& readoutToUse, Stage stageToTime)
    : readout(readoutToUse)
    , stage(stageToTime)
    , active(readoutToUse.isTiming())
{
    if (active)
        readout.begin(stage);
}

FrameReadout::Timing::~Timing()
{
    if (active)
        readout.end(stage);
}

FrameReadout::FrameReadout(Graphics::View& viewToCover,
                           Blocks::ResolutionSetting& resolutionToShow,
                           SettingsOverlay& settings)
    : view(viewToCover)
    , resolution(resolutionToShow)
    , overlay(settings)
    , monitor(framesTimed)
    , adaptive(resolutionToShow)
{
    settings.addToggle(
        "Frame times", [this] { return isShown(); }, [this](bool on) { show(on); });

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    host.setShown(false);
    view.addSubview(host);
#endif
}

void FrameReadout::applyBenchSettings(const Render::BenchSettings& settings)
{
    show(settings.frameTimes && !settings.isTimed());
}

void FrameReadout::adaptQuality(Render::DeviceQuality quality,
                                const Render::BenchSettings& settings,
                                Render::RayTracingSwitch rayTracing)
{
    adaptive.start(quality, settings, std::move(rayTracing));
    canAdapt = true;
    overlay.addToggle(
        "Adaptive quality",
        [this] { return adaptive.isEnabled(); },
        [this](bool on) { adaptive.setEnabled(on); });
}

bool FrameReadout::isTiming() const
{
    return shown || (adaptive.isEnabled() && view.getWindow() != nullptr);
}

void FrameReadout::adaptToLatestFrame()
{
    auto frame = monitor.takeLatestFrame();

    if (!frame || !canAdapt || view.getWindow() == nullptr)
        return;

    if (adaptive.addFrame(*frame))
        overlay.refresh();
}

void FrameReadout::show(bool shouldBeShown)
{
    if (shown == shouldBeShown)
        return;

    shown = shouldBeShown;
    framesSincePrint = 0;
    monitor.restart();
    refreshPanel();

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    host.setShown(shown);
#endif
}

bool FrameReadout::isShown() const
{
    return shown;
}

FrameReadout::Timing FrameReadout::timeUpdate()
{
    adaptToLatestFrame();
    refreshWhenDue();
    return {*this, Stage::Update};
}

FrameReadout::Timing FrameReadout::timeRender()
{
    return {*this, Stage::Render};
}

const Render::FrameMonitor& FrameReadout::getMonitor() const
{
    return monitor;
}

Vector<std::string> FrameReadout::describe() const
{
    const auto& output = resolution.getOutputSize();
    auto lines = monitor.describe();

    if (canAdapt)
        lines.add("Adaptive  " + adaptive.describe());

    lines.add("Drawing " + resolution.describeDrawnSize());
    lines.add(eacp::Strings::format("Output {}x{}", output.width, output.height));
    return lines;
}

void FrameReadout::begin(Stage stage)
{
    if (stage == Stage::Update)
        monitor.beginUpdate();
    else
        monitor.beginRender();
}

void FrameReadout::end(Stage stage)
{
    if (stage == Stage::Update)
        return monitor.endUpdate();

    monitor.endRender();
    ++framesSincePrint;
    restartOnNewSize();
}

void FrameReadout::restartOnNewSize()
{
    auto input = resolution.getInputSize();
    const auto& output = resolution.getOutputSize();

    if (input == timedInput && output == timedOutput)
        return;

    timedInput = input;
    timedOutput = output;
    framesSincePrint = 0;
    monitor.restart();
}

// Called before a frame's update, with no frame open.
void FrameReadout::refreshWhenDue()
{
    if (!shown)
        return;

    printWhenAllNew();

    if (sinceRefresh.elapsedMilliseconds() >= refreshMilliseconds)
        refreshPanel();
}

void FrameReadout::refreshPanel()
{
    sinceRefresh.restart();

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (!shown)
        return;

    host.root.setLines(describe());

    auto area = view.getLocalBounds();
    auto insets = view.getSafeAreaInsets();
    auto wanted = host.root.getWantedSize();
    auto width = std::clamp(
        area.w - insets.left - insets.right - readoutMargin * 2.f, 0.f, wanted.x);
    auto bounds = Graphics::Rect {area.w - insets.right - readoutMargin - width,
                                  insets.top + readoutMargin,
                                  width,
                                  wanted.y};

    if (bounds == host.getBounds())
        return;

    host.setBounds(bounds);
    host.resized();
#endif
}

void FrameReadout::printWhenAllNew()
{
    if (framesSincePrint < framesTimed || !monitor.isSettled())
        return;

    framesSincePrint = 0;
    auto line = std::string {"Frame times:"};

    for (const auto& part: describe())
        line += " " + part + ";";

    eacp::Console::print(line);

    if (auto passes = monitor.describeGpuPasses(); !passes.empty())
        eacp::Console::print("GPU passes, ms a frame: " + passes);
}
} // namespace EACPModels::Controls
