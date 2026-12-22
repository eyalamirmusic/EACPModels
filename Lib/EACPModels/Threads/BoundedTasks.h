#pragma once

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/ThreadPool.h>

namespace EACPModels
{
// Runs tasks on eacp's shared thread pool, never more than limit unfinished at
// once: submit() blocks until one finishes when that many are. Work the pool
// cannot take runs on the calling thread. Not for use from a pool thread.
class BoundedTasks
{
public:
    explicit BoundedTasks(int limitToUse);

    void submit(eacp::Callback work);
    void wait();

private:
    void takeSlot();
    void freeSlot();

    int limit;
    int unfinished = 0;
    eacp::Threads::Mutex mutex;
    eacp::Threads::ConditionVariable slotFreed;
    eacp::Threads::TaskGroup tasks;
};
} // namespace EACPModels
