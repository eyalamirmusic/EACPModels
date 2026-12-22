#pragma once

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/FilePath.h>
#include <eacp/GPU/GPU.h>

#include <optional>
#include <string>

namespace EACPModels::Render
{
struct SequenceSettings
{
    bool isWanted() const { return !directory.empty(); }

    // From from up to, but not including, to: a closed loop's last frame
    // leads into its first.
    int frameCount() const;

    eacp::FilePath directory;
    float framesPerSecond = 60.f;
    float from = 0.f;

    // Where the animation ends; an app fills in its own length when unset.
    std::optional<float> to;

    // Frames drawn at from before the first one written, so that exposure,
    // the temporal history and the ray tracing denoisers have settled.
    int settleFrames = 240;
    int width = 1280;
    int height = 720;
};

// --sequence, --fps, --from, --to and --settle.
void addSequenceOptions(eacp::Args::Parser& cli, SequenceSettings& settings);

// "frame_000001.png" for the first.
std::string sequenceFrameName(int number);

// Renders a view off-screen as one continuous run, each frame exactly
// 1 / framesPerSecond after the last however long it took, into numbered
// PNGs, each appearing whole. The view must already stand at settings.from;
// its on-screen controls are taken off it. Prints its progress under appName
// and returns the exit code.
int renderSequence(eacp::GPU::GPUView& view,
                   const SequenceSettings& settings,
                   const std::string& appName);
} // namespace EACPModels::Render
