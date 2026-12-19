#pragma once

#include <functional>

namespace EACPModels
{
// Calls work(index) for every index in [0, count) on eacp's shared thread pool
// where the platform has threads, and in order on this thread otherwise.
// Returns once every call has returned. Calls must not touch shared state
// another call writes.
void forEachConcurrently(int count, const std::function<void(int)>& work);
} // namespace EACPModels
