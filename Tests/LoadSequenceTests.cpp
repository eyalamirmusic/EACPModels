#include <EACPModels/Loading/LoadSequence.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>

using namespace nano;
using namespace EACPModels;

namespace
{
// A sequence that logs what runs, each work step's result included.
struct LoggedSequence
{
    LoggedSequence()
    {
        sequence.onStep = [this]
        {
            log += "[" + sequence.getLabel() + "]";
            progress.add(sequence.getProgress());
        };
        sequence.onError = [this](const std::string& message)
        { errors.add(message); };
        sequence.onFinished = [this] { ++timesFinished; };
    }

    void addThreeSteps()
    {
        sequence.add("a", [this] { log += "a"; });
        sequence.addWork(
            "b",
            [] { return std::string {"b"}; },
            [this](const std::string& made) { log += made; },
            2.f);
        sequence.add("c", [this] { log += "c"; });
    }

    bool runToEnd()
    {
        sequence.start();
        return eacp::Threads::runEventLoopUntil(
            [this] { return sequence.isFinished(); }, eacp::Time::MS {4000});
    }

    std::string log;
    Vector<float> progress;
    Vector<std::string> errors;
    int timesFinished = 0;
    LoadSequence sequence;
};
} // namespace

auto tLoadOrder = test("LoadSequence/runsItsStepsInOrder") = []
{
    auto loading = LoggedSequence {};
    loading.addThreeSteps();
    check(!loading.sequence.isStarted());

    check(loading.runToEnd());
    check(loading.log == "[a]a[b]b[c]c");
    check(loading.timesFinished == 1);
    check(loading.sequence.getError().empty());
};

auto tLoadProgress = test("LoadSequence/progressFollowsTheWeights") = []
{
    auto loading = LoggedSequence {};
    loading.addThreeSteps();
    check(loading.sequence.getProgress() == 0.f);
    check(loading.sequence.getProgressAfterStep() == 0.25f);

    check(loading.runToEnd());
    check(loading.progress == Vector<float> {0.f, 0.25f, 0.75f});
    check(loading.sequence.getProgress() == 1.f);
};

auto tLoadLater = test("LoadSequence/leavesTheLoopATurnBeforeAStep") = []
{
    auto loading = LoggedSequence {};
    loading.addThreeSteps();
    loading.sequence.start();
    check(loading.log == "[a]");
};

auto tLoadThreads = test("LoadSequence/worksOnAWorkerAndUsesOnTheMainThread") = []
{
    auto workedOnMain = false;
    auto usedOnMain = false;
    auto loading = LoggedSequence {};
    loading.sequence.addWork(
        "work",
        [] { return eacp::Threads::isMainThread(); },
        [&](bool onMain)
        {
            workedOnMain = onMain;
            usedOnMain = eacp::Threads::isMainThread();
        });

    check(loading.runToEnd());
    check(workedOnMain != eacp::Platform::hasThreads());
    check(usedOnMain);
};

auto tLoadNow = test("LoadSequence/finishNowRunsEverythingAtOnce") = []
{
    auto loading = LoggedSequence {};
    loading.addThreeSteps();
    loading.sequence.finishNow();
    check(loading.log == "[a]a[b]b[c]c");
    check(loading.timesFinished == 1);

    loading.sequence.finishNow();
    loading.sequence.start();
    check(loading.timesFinished == 1);
};

auto tLoadNowMidway = test("LoadSequence/finishNowTakesOverARunningOne") = []
{
    auto loading = LoggedSequence {};
    loading.sequence.addWork(
        "slow",
        []
        {
            eacp::Time::sleepMS(20);
            return 1;
        },
        [&](int) { loading.log += "slow"; });
    loading.sequence.add("last", [&] { loading.log += "last"; });

    loading.sequence.start();
    loading.sequence.finishNow();
    check(loading.log == "[slow]slow[last]last");

    eacp::Threads::runEventLoopFor(eacp::Time::MS {40});
    check(loading.log == "[slow]slow[last]last");
    check(loading.timesFinished == 1);
};

auto tLoadFail = test("LoadSequence/failingDropsTheRest") = []
{
    auto loading = LoggedSequence {};
    loading.sequence.add("a", [&] { loading.sequence.fail("no scene"); });
    loading.sequence.add("b", [&] { loading.log += "b"; });

    check(loading.runToEnd());
    check(loading.log == "[a]");
    check(loading.sequence.getError() == "no scene");
    check(loading.sequence.getProgress() == 1.f);
    check(loading.timesFinished == 1);
};

auto tLoadThrow = test("LoadSequence/aThrowingWorkerFails") = []
{
    auto loading = LoggedSequence {};
    loading.sequence.addWork(
        "a",
        []() -> int { throw std::runtime_error {"broken file"}; },
        [&](int) { loading.log += "used"; });
    loading.sequence.add("b", [&] { loading.log += "b"; });

    check(loading.runToEnd());
    check(loading.log == "[a]");
    check(loading.sequence.getError() == "broken file");
    check(loading.errors
          == Vector<std::string> {"Loading failed at \"a\": broken file"});
    check(loading.sequence.isFinished() && loading.timesFinished == 1);
};

auto tLoadThrowOnMain = test("LoadSequence/aThrowingMainThreadStepFails") = []
{
    for (auto atOnce: {false, true})
    {
        auto loading = LoggedSequence {};
        loading.sequence.add("a", [&] { loading.log += "a"; });
        loading.sequence.add("b", [] { throw std::runtime_error {"no room"}; });
        loading.sequence.add("c", [&] { loading.log += "c"; });

        if (atOnce)
            loading.sequence.finishNow();
        else
            check(loading.runToEnd());

        check(loading.log == "[a]a[b]");
        check(loading.errors
              == Vector<std::string> {"Loading failed at \"b\": no room"});
        check(loading.sequence.isFinished() && loading.timesFinished == 1);
    }
};

auto tLoadThrowNothing = test("LoadSequence/anErrorWithNoTextStillFails") = []
{
    auto loading = LoggedSequence {};
    loading.sequence.add("a", [] { throw std::runtime_error {""}; });
    loading.sequence.finishNow();
    check(loading.sequence.getError() == "unknown error");
    check(loading.errors.size() == 1);
};

auto tLoadEmpty = test("LoadSequence/withNoStepsFinishesAtOnce") = []
{
    auto loading = LoggedSequence {};
    loading.sequence.start();
    check(loading.timesFinished == 1);
};

auto tLoadCancel = test("LoadSequence/destroyingItDropsWhatHasNotRun") = []
{
    auto alive = std::make_shared<std::atomic<bool>>(true);
    auto workSawOwner = std::atomic<bool> {true};
    auto usedAfter = false;

    {
        auto loading = LoggedSequence {};
        loading.sequence.addWork(
            "slow",
            [alive, &workSawOwner]
            {
                eacp::Time::sleepMS(20);
                workSawOwner = alive->load();
                return 1;
            },
            [&](int) { usedAfter = true; });
        loading.sequence.add("later", [&] { usedAfter = true; });
        loading.sequence.start();
        eacp::Time::sleepMS(5);
    }

    alive->store(false);
    eacp::Threads::runEventLoopFor(eacp::Time::MS {60});
    check(workSawOwner);
    check(!usedAfter);
};
