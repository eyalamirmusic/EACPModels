#include "LoadSequence.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <exception>

namespace EACPModels
{
namespace
{
// Between a step's label being set and the step holding up the main thread:
// room for a frame that shows it.
constexpr auto pauseBeforeStep = eacp::Time::MS {16};

const auto unknownError = std::string {"unknown error"};

// What action threw, or empty.
std::string errorFrom(const eacp::Callback& action)
{
    try
    {
        action();
        return {};
    }
    catch (const std::exception& thrown)
    {
        auto reason = std::string {thrown.what()};
        return reason.empty() ? unknownError : reason;
    }
    catch (...)
    {
        return unknownError;
    }
}
} // namespace

void LoadSequence::add(std::string label, eacp::Callback step, float weight)
{
    addStep({.label = std::move(label),
             .finish = std::move(step),
             .weight = weight,
             .hasWork = false});
}

void LoadSequence::addStep(Step step)
{
    weightTotal += step.weight;
    steps.add(std::move(step));
}

void LoadSequence::start()
{
    if (started)
        return;

    started = true;
    beginStep();
}

void LoadSequence::finishNow()
{
    if (finished || insideStep)
        return;

    allAtOnce = true;

    if (worker)
        worker->wait();

    if (!started)
        start();

    while (!finished)
        runStep();
}

void LoadSequence::fail(std::string reason)
{
    if (!error.empty())
        return;

    error = reason.empty() ? unknownError : std::move(reason);
    onError(
        eacp::Strings::format("Loading failed at \"{}\": {}", getLabel(), error));
}

void LoadSequence::beginStep()
{
    if (!error.empty() || current == steps.size())
        return end();

    onStep();

    if (allAtOnce || startWork())
        return;

    async.callAfter(pauseBeforeStep,
                    [this]
                    {
                        if (!allAtOnce)
                            runStep();
                    });
}

bool LoadSequence::startWork()
{
    if (!steps[current].hasWork || !eacp::Platform::hasThreads())
        return false;

    if (!worker)
        worker.emplace();

    auto workError = std::make_shared<std::string>();

    return worker->submit(
        {.work = [workError, work = steps[current].work]
         { *workError = errorFrom(work); },
         .onMainThread = [this, workError] { finishStep(*workError); }});
}

void LoadSequence::runStep()
{
    if (finished || insideStep)
        return;

    insideStep = true;
    auto workError = errorFrom(steps[current].work);
    insideStep = false;
    finishStep(workError);
}

void LoadSequence::finishStep(const std::string& workError)
{
    auto step = std::move(steps[current]);
    steps[current] = {.label = step.label, .weight = step.weight};

    insideStep = true;
    auto stepError = workError.empty() ? errorFrom(step.finish) : workError;
    insideStep = false;

    if (!stepError.empty())
        fail(std::move(stepError));

    weightDone += step.weight;
    ++current;
    beginStep();
}

void LoadSequence::end()
{
    finished = true;
    onFinished();
}

bool LoadSequence::isStarted() const
{
    return started;
}

bool LoadSequence::isFinished() const
{
    return finished;
}

const std::string& LoadSequence::getError() const
{
    return error;
}

float LoadSequence::getProgress() const
{
    if (finished)
        return 1.f;

    return weightTotal > 0.f ? std::min(weightDone / weightTotal, 1.f) : 0.f;
}

float LoadSequence::getProgressAfterStep() const
{
    if (finished || weightTotal <= 0.f || current >= steps.size())
        return 1.f;

    return std::min((weightDone + steps[current].weight) / weightTotal, 1.f);
}

std::string LoadSequence::getLabel() const
{
    if (steps.empty())
        return {};

    return steps[std::min(current, static_cast<int>(steps.size()) - 1)].label;
}
} // namespace EACPModels
