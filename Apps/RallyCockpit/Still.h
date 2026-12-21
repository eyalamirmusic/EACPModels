#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <optional>
#include <string>

namespace RallyCockpitDemo
{
struct StillSettings
{
    eacp::FilePath output;
    std::optional<eacp::FilePath> scene;
    int frames = 60;
    int width = 1280;
    int height = 720;
};

// "1280x720" as a width and height above zero, or nullopt.
std::optional<StillSettings> withSize(StillSettings settings,
                                      const std::string& size);

// Renders settings.frames frames of the app's own view off-screen, a
// sixtieth of a second apart so the clip plays and the temporal history
// converges, writes the last as a PNG and returns the exit code.
int renderStill(const StillSettings& settings);
} // namespace RallyCockpitDemo
