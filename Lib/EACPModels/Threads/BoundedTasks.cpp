#include "BoundedTasks.h"

#include <eacp/Core/Platform/Platform.h>

#include <utility>

namespace EACPModels
{
BoundedTasks::BoundedTasks(int limitToUse)
    : limit(limitToUse)
{
}

void BoundedTasks::submit(eacp::Callback work)
{
    if (!eacp::Platform::hasThreads())
    {
        work();
        return;
    }

    struct SlotRelease
    {
        ~SlotRelease() { owner.freeSlot(); }

        BoundedTasks& owner;
    };

    auto run = [this, work = std::move(work)]
    {
        auto release = SlotRelease {*this};
        work();
    };

    takeSlot();

    if (!tasks.submit(run))
        run();
}

void BoundedTasks::wait()
{
    tasks.wait();
}

void BoundedTasks::takeSlot()
{
    auto lock = eacp::Threads::ScopedLock {mutex};
    slotFreed.wait(lock, [this] { return unfinished < limit; });
    ++unfinished;
}

void BoundedTasks::freeSlot()
{
    auto lock = eacp::Threads::ScopedLock {mutex};
    --unfinished;
    slotFreed.notifyOne();
}
} // namespace EACPModels
