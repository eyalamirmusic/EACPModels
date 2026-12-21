#pragma once

#include "TemporalJitter.h"
#include "TemporalResolveProgram.h"
#include "TemporalSharpenProgram.h"

#include <optional>

// Temporal antialiasing for a game's own renderer. Each frame, before the
// scene is drawn:
//
//   auto jitter = taa.beginFrame(width, height, settings);
//   auto projection = getJitteredProjection(camera, jitter, width, height);
//
// the G-buffer (GBufferTargets, with motion through the projection without
// the jitter) and the scene drawn through that projection, then, with no
// pass open:
//
//   if (taa.resolve(frame, hdrScene, *gBuffer.getMotion(), settings))
//       present(*taa.getResult());
//
// The result is the next frame's history, or with a sharpness, that history
// sharpened (the history itself never is, so sharpening does not build up
// over frames); either stays valid until the next resolve. A cut, a teleport
// or a new scene calls resetHistory().
namespace EACPModels::Blocks
{
class TemporalAntialiasing final
{
public:
    TemporalAntialiasing();
    ~TemporalAntialiasing();
    TemporalAntialiasing(TemporalAntialiasing&&) noexcept;
    TemporalAntialiasing& operator=(TemporalAntialiasing&&) noexcept;

    // Starts a frame of width x height pixels and gives its jitter in pixels
    // (getTemporalJitter); zero, with the history and targets dropped, while
    // the settings are disabled. A new size starts the history again.
    Vec2 beginFrame(int width, int height, const TemporalSettings& settings);

    // The jitter beginFrame gave.
    Vec2 getJitter() const;

    // Frames begun since the history last started.
    int getFrameIndex() const;

    // Blends scene (an RGBA16Float target of the frame's size) with the
    // history reprojected through motion (a G-buffer motion target of the
    // same size) into the next history. False, with no result, while
    // disabled, when a texture is missing or not the frame's size, or a target
    // or the program could not be made.
    bool resolve(GPU::Frame& frame,
                 const GPU::Texture& scene,
                 const GPU::Texture& motion,
                 const TemporalSettings& settings);

    // The last resolve's result, sharpened when its settings asked; null
    // without one.
    const GPU::Texture* getResult() const;

    // The last resolve's history, never sharpened; null without one.
    const GPU::Texture* getHistory() const;

    // Whether the last resolve's result was sharpened.
    bool didSharpen() const;

    // Whether the last resolve read a history; false on the first frame after
    // a start, a reset or a resize, which shows the current frame alone.
    bool didReadHistory() const;

    // The next resolve ignores what came before, and the next frame restarts
    // the jitter sequence, so the frames after a cut repeat those after the
    // first.
    void resetHistory();

private:
    bool prepare(int width, int height);
    bool sharpen(GPU::Frame& frame, const GPU::Texture& resolved, float sharpness);

    Vector<GPU::Texture> histories;
    std::optional<GPU::Texture> sharpened;
    OwningPointer<TemporalResolveProgram> program;
    OwningPointer<TemporalSharpenProgram> sharpenProgram;
    int width = 0;
    int height = 0;
    int frameIndex = 0;
    int latest = -1;
    bool historyValid = false;
    bool restarting = true;
    bool readHistory = false;
    bool sharpenedLatest = false;
    Vec2 jitter;
};
} // namespace EACPModels::Blocks
