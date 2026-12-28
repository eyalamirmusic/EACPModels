#include "LoadingScreen.h"

#include "CoverableOverlay.h"
#include "LoadingReport.h"

#include <eacp/Core/App/App.h>

#include <algorithm>

namespace EACPModels::Controls
{
namespace
{
namespace GPU = eacp::GPU;

constexpr auto ticksPerSecond = 60;
constexpr auto longestTick = 0.05f;
constexpr auto fadeLength = 0.4f;

// The bar's share for the steps; the first frame's bakes and pipelines take
// the rest.
constexpr auto stepsShare = 0.9f;
constexpr auto firstFrameLabel = "Preparing the first frame";
constexpr auto failureLabel = "The scene could not be loaded";

// Frames in a row that began with no pipeline pending: a frame asks for the
// pipelines it lacks, so the one before the last of them had all of its own.
constexpr auto completeFramesNeeded = 2;

bool pipelinesArePending()
{
    return GPU::AsyncPipelines::stats(GPU::Device::shared()).pending() > 0;
}
} // namespace

LoadingScreen::LoadingScreen(GPU::GPUView& viewToCover, std::string titleToShow)
    : view(viewToCover)
    , title(std::move(titleToShow))
{
    steps.onStep = [this] { showStep(); };
    steps.onFinished = [this] { loaded(); };
    async.call([this] { startInWindow(); });
}

LoadingScreen::~LoadingScreen() = default;

void LoadingScreen::add(std::string label, eacp::Callback step, float weight)
{
    steps.add(std::move(label), std::move(step), weight);
}

void LoadingScreen::fail(std::string reason)
{
    steps.fail(std::move(reason));
}

bool LoadingScreen::finishNow()
{
    steps.finishNow();
    return isLoaded();
}

void LoadingScreen::applyBenchSettings(const Render::BenchSettings& settings)
{
    quitsOnFailure = settings.isTimed();

    if (quitsOnFailure)
        finishNow();
}

bool LoadingScreen::isLoaded() const
{
    return stage != Stage::Loading && stage != Stage::Failed;
}

bool LoadingScreen::isShown() const
{
#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    return host != nullptr;
#else
    return false;
#endif
}

const std::string& LoadingScreen::getError() const
{
    return steps.getError();
}

bool LoadingScreen::canUpdate()
{
    loadWithoutWindow();
    return isLoaded();
}

bool LoadingScreen::canRender(GPU::Frame& frame)
{
    loadWithoutWindow();

    if (isLoaded())
    {
        countCompleteFrame();
        return true;
    }

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.clearColor = loadingBackground;
    auto pass = frame.beginPass(descriptor);
    return false;
}

void LoadingScreen::loadWithoutWindow()
{
    if (!isLoaded() && view.getWindow() == nullptr)
        finishNow();
}

void LoadingScreen::startInWindow()
{
    if (view.getWindow() == nullptr)
        return;

    if (stage == Stage::Failed && quitsOnFailure)
        return eacp::Apps::quit(1);

    if (isLoaded() && !pageShowsLoading())
    {
        stage = Stage::Gone;
        return;
    }

    setOverlaysCovered(view, true);

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (!pageShowsLoading())
    {
        host = makeOwned<LoadingHost>(title);
        host->setBounds(view.getLocalBounds());
        view.addSubview(*host);
        host->resized();
    }
#endif

    sinceTick.restart();
    ticks.emplace([this] { tick(); }, ticksPerSecond);

    if (stage == Stage::Failed)
        showFailure();
    else
        steps.start();
}

void LoadingScreen::showStep()
{
    auto reached = steps.getProgress() * stepsShare;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (host != nullptr)
        host->root.showStep(
            steps.getLabel(), reached, steps.getProgressAfterStep() * stepsShare);
#endif

    if (ticks)
        reportLoading(reached, steps.getLabel(), false);
}

void LoadingScreen::showFailure()
{
#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (host != nullptr)
        host->root.showStep(failureLabel, 0.f, 0.f);
#endif

    if (ticks)
        reportLoading(0.f, failureLabel, false);
}

void LoadingScreen::loaded()
{
    if (!getError().empty())
    {
        stage = Stage::Failed;
        return showFailure();
    }

    stage = Stage::FirstFrame;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (host != nullptr)
        host->root.showStep(firstFrameLabel, stepsShare, 1.f);
#endif

    if (ticks)
        reportLoading(stepsShare, firstFrameLabel, false);

    onLoaded();
}

void LoadingScreen::countCompleteFrame()
{
    if (stage == Stage::FirstFrame)
        completeFrames = pipelinesArePending() ? 0 : completeFrames + 1;
}

void LoadingScreen::tick()
{
    auto seconds = std::min(
        static_cast<float>(sinceTick.elapsedMilliseconds() / 1000.0), longestTick);
    sinceTick.restart();

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (host != nullptr)
    {
        if (host->getBounds() != view.getLocalBounds())
        {
            host->setBounds(view.getLocalBounds());
            host->resized();
        }

        if (stage != Stage::Failed)
            host->root.advance(seconds);
    }
#endif

    if (stage == Stage::FirstFrame)
    {
        auto complete = completeFrames >= completeFramesNeeded
                        && !pipelinesArePending() && isSceneComplete();

        if (complete || !GPU::Device::shared().isValid())
            reveal();
        else
            view.repaint();
    }
    else if (stage == Stage::Fading)
    {
        fadeSeconds += seconds;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
        if (host != nullptr)
            host->root.setFade(1.f - fadeSeconds / fadeLength);
#endif

        if (fadeSeconds >= fadeLength)
            remove();
    }
}

void LoadingScreen::reveal()
{
    reportLoading(1.f, "", true);

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    if (host != nullptr)
    {
        host->root.showComplete();
        stage = Stage::Fading;
        return;
    }
#endif

    remove();
}

void LoadingScreen::remove()
{
    stage = Stage::Gone;

    // Not from inside the timer's own call.
    async.call(
        [this]
        {
            ticks.reset();
#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
            // The platform may give a pressed view the focus on its own.
            if (host != nullptr && host->hasFocus())
                view.focus();

            host = nullptr;
#endif
            setOverlaysCovered(view, false);
        });
}
} // namespace EACPModels::Controls
