#pragma once

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/GPU/GPU.h>

#include <optional>
#include <string>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

struct StillSettings
{
    float seconds() const;

    eacp::FilePath output;
    int frames = 60;
    int width = 1280;
    int height = 720;

    // Keeps the view's subviews, its on-screen controls, in the picture.
    bool withControls = false;
};

// "1280x720" as a width and height above zero, or nullopt.
std::optional<StillSettings> withSize(StillSettings settings,
                                      const std::string& size);

// Takes a view's subviews, its on-screen controls, off it before an
// off-screen render: renderToImage composites even hidden ones.
void removeSubviews(GPU::GPUView& view);

// Sizes a view for off-screen renders of width by height pixels, and takes its
// subviews off it.
void prepareOffscreen(GPU::GPUView& view, int width, int height);

// Renders settings.frames frames of a view off-screen, a sixtieth of a second
// apart so that clips play, exposure settles and the temporal history
// converges, writes the last as a PNG, prints how long the frames took (the
// read-back included) under appName and returns the exit code. The view's
// subviews are taken off it first, unless settings.withControls.
int renderStill(GPU::GPUView& view,
                const StillSettings& settings,
                const std::string& appName);
} // namespace EACPModels::Render
