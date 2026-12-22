#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <optional>

namespace VaultDemo
{
// Prints the time importing the vault takes and the time a frame of the
// fly-through takes, read back.
int runBenchmark(const std::optional<eacp::FilePath>& file);
} // namespace VaultDemo
