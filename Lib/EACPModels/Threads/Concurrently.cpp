#include "Concurrently.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/ThreadPool.h>

#include <optional>

namespace EACPModels
{
void forEachConcurrently(int count, const std::function<void(int)>& work)
{
    auto jobs = std::optional<eacp::Threads::TaskGroup> {};
    if (count > 1 && eacp::Platform::hasThreads())
        jobs.emplace();

    for (int index = 0; index < count; ++index)
    {
        auto call = [&work, index] { work(index); };
        if (!jobs || !jobs->submit(call))
            call();
    }

    if (jobs)
        jobs->wait();
}
} // namespace EACPModels
