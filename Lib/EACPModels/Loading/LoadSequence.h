#pragma once

#include "../Common.h"

#include <eacp/Core/Threads/AsyncScope.h>
#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/Console.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace EACPModels
{
// An app's loading as named steps, run in order from the event loop with room
// for a frame between them, or all at once by finishNow():
//
//     sequence.addWork("Reading the scene",
//                      [] { return importBundledGltf("Scene.glb"); },
//                      [this](ImportResult result) { show(std::move(result)); });
//     sequence.add("Lighting the scene", [this] { light(); });
//     sequence.onFinished = [this] { ... };
//     sequence.start();
//
// Main thread only. A step that throws, or calls fail(), drops the ones after
// it. Destroying the sequence drops the steps not yet run and waits for work
// already on a worker, so steps may use the object that owns it.
class LoadSequence
{
public:
    LoadSequence() = default;

    LoadSequence(const LoadSequence&) = delete;
    LoadSequence& operator=(const LoadSequence&) = delete;

    // step runs on the main thread. weight is its share of the progress. Steps
    // are added before the start.
    void add(std::string label, eacp::Callback step, float weight = 1.f);

    // work runs on a worker thread where there are threads, so it uses nothing
    // the main thread may be using, and use(its result) on the main thread
    // after it.
    template <typename Work, typename Use>
    void addWork(std::string label, Work work, Use use, float weight = 1.f)
    {
        using Result = std::invoke_result_t<Work&>;
        auto result = std::make_shared<std::optional<Result>>();

        addStep({std::move(label),
                 [result, work = std::move(work)]() mutable
                 { result->emplace(work()); },
                 [result, use = std::move(use)]() mutable
                 {
                     auto made = std::move(**result);
                     result->reset();
                     use(std::move(made));
                 },
                 weight});
    }

    void start();

    // Runs every step left before it returns. Does nothing inside a step.
    void finishNow();

    // For a step to call: what is left is dropped.
    void fail(std::string reason);

    bool isStarted() const;
    bool isFinished() const;

    // Why it failed, or empty.
    const std::string& getError() const;

    // From 0 to 1: that of the steps run, and what it is after the current one.
    float getProgress() const;
    float getProgressAfterStep() const;

    // The current step's.
    std::string getLabel() const;

    // Called as each step begins.
    std::function<void()> onStep = [] {};

    // Called once where a step fails, with its label and why.
    std::function<void(const std::string&)> onError = eacp::Console::printError;

    // Called once, after the last step or the one that failed.
    std::function<void()> onFinished = [] {};

private:
    // work may run on a worker, finish runs on the main thread after it.
    struct Step
    {
        std::string label;
        eacp::Callback work = [] {};
        eacp::Callback finish = [] {};
        float weight = 1.f;
        bool hasWork = true;
    };

    void addStep(Step step);
    void beginStep();
    bool startWork();
    void runStep();
    void finishStep(const std::string& workError);
    void end();

    Vector<Step> steps;
    std::string error;
    int current = 0;
    float weightDone = 0.f;
    float weightTotal = 0.f;
    bool started = false;
    bool finished = false;
    bool insideStep = false;
    bool allAtOnce = false;

    eacp::Threads::AsyncScope async;
    std::optional<eacp::Threads::TaskGroup> worker;
};
} // namespace EACPModels
