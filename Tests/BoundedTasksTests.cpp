#include <EACPModels/Threads/BoundedTasks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/TaskSemaphore.h>
#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <stdexcept>

using namespace nano;
using namespace EACPModels;

auto tBoundedLimit = test("BoundedTasks/neverMoreThanTheLimit") = []
{
    constexpr auto limit = 3;
    constexpr auto count = 60;
    auto running = std::atomic<int> {0};
    auto finished = std::atomic<int> {0};
    auto tooMany = std::atomic<bool> {false};
    auto tasks = BoundedTasks {limit};

    for (int index = 0; index < count; ++index)
        tasks.submit(
            [&]
            {
                if (++running > limit)
                    tooMany = true;

                eacp::Time::sleepMS(1);
                --running;
                ++finished;
            });

    tasks.wait();
    check(!tooMany);
    check(finished == count);
};

auto tBoundedSlides = test("BoundedTasks/oneFinishingMakesRoom") = []
{
    if (!eacp::Platform::hasThreads()
        || eacp::Threads::ThreadPool::shared().threadCount() < 2)
        return;

    auto release = eacp::Threads::TaskSemaphore {};
    auto heldBack = std::atomic<bool> {true};
    auto finished = std::atomic<int> {0};
    auto tasks = BoundedTasks {2};

    tasks.submit(
        [&]
        {
            heldBack = release.waitFor(eacp::Time::MS {10000});
            ++finished;
        });

    for (int index = 0; index < 8; ++index)
        tasks.submit([&] { ++finished; });

    check(finished >= 7, "the rest went through past the held task");
    release.signal();
    tasks.wait();
    check(heldBack, "released, not timed out");
    check(finished == 9);
};

auto tBoundedThrow = test("BoundedTasks/aThrowGivesItsSlotBack") = []
{
    if (!eacp::Platform::hasThreads())
        return;

    auto finished = std::atomic<int> {0};
    auto tasks = BoundedTasks {2};

    for (int index = 0; index < 6; ++index)
        tasks.submit([] { throw std::runtime_error {"expected by the test"}; });

    tasks.submit([&] { ++finished; });
    tasks.wait();
    check(finished == 1);
};
