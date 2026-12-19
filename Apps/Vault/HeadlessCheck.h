#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <optional>

namespace VaultDemo
{
// Loads the vault (or file) and renders it headlessly, returning 0 when: it
// loaded, with an animated camera, its two rect lights, spot lights and every
// layered material, its textures block-compressed; frames spread over the
// camera's path, each drawn as the app draws it (temporal antialiasing
// settled over a few frames, auto-exposure adapted), are neither black nor
// blown out and differ from one another; and every program the frames drew
// with, and the trace kernels, loaded precompiled where this build compiles
// their shader set ahead of time. Writes the frames as PNGs into
// saveDirectory when one is given.
int runCheck(const std::optional<eacp::FilePath>& file,
             const std::optional<eacp::FilePath>& saveDirectory);

// Prints the time importing the vault takes and the time a frame of the
// fly-through takes, read back.
int runBenchmark(const std::optional<eacp::FilePath>& file);
} // namespace VaultDemo
