#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <optional>

namespace ClockworkWorkshopDemo
{
// Prints the time a frame of the fly-through takes, read back.
int runBenchmark(const std::optional<eacp::FilePath>& file);
} // namespace ClockworkWorkshopDemo
