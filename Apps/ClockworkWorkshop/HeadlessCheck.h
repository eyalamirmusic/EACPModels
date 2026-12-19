#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <optional>

namespace ClockworkWorkshopDemo
{
// Loads the workshop (or file) and renders it headlessly, returning 0 when:
// it loaded, it has an animated camera, lights, a skin and a morph target;
// four frames spread over the camera's path are neither black nor blown out
// and differ from one another; the scene moves under a still camera; shadows
// only darken; and the loop's last moment matches its first. Writes the
// frames as PNGs into saveDirectory when one is given.
int runCheck(const std::optional<eacp::FilePath>& file,
             const std::optional<eacp::FilePath>& saveDirectory);

// Prints the time a frame of the fly-through takes, read back.
int runBenchmark(const std::optional<eacp::FilePath>& file);
} // namespace ClockworkWorkshopDemo
