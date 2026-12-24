#pragma once

#include <EACPModelsRender/Bench/FrameBench.h>

#include <eacp/Core/Utils/FilePath.h>

#include <string>

namespace SunkenTempleDemo
{
struct HeadlessSettings
{
    // "1280x720" as a width and height above zero; false when it is not.
    bool setSize(const std::string& size);

    eacp::FilePath still;
    // The time of the loop the last frame shows.
    float seconds = 9.f;
    // The time of the loop whose light and weather it shows; the same when
    // negative.
    float hour = -1.f;
    int frames = 120;
    // How many of the last frames to write, numbered beside the still.
    int sequence = 0;
    int width = 1280;
    int height = 720;
    // Seen from the flight, or from the orbit camera's first view.
    bool fromOrbit = false;
    // Drags the pointer across the lower part of the picture on the way.
    bool stir = false;
    // The ray tracing and the render scale, which the window takes too.
    EACPModels::Render::BenchSettings drawing;
    // The web's and phones' settings, wherever it runs.
    bool reduced = false;
};

// Renders settings.frames frames of the app's own view off-screen, a
// sixtieth of a second apart and ending at settings.seconds, so the ripples,
// the exposure and the temporal history have settled, writes the last as a
// PNG and returns the exit code.
int renderStill(const HeadlessSettings& settings);

// Prints what a frame takes at a few times of the loop: the GPU's time, by
// pass, and the wall clock's with the read-back.
int runBenchmark(const HeadlessSettings& settings);

// Prints how close the flight comes to the model, and returns 1 when that is
// closer than the lens allows or when it passes through something.
int checkFlight();
} // namespace SunkenTempleDemo
