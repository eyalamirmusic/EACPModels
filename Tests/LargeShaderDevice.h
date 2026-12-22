#pragma once

#include <EACPModelsBlocks/Quality/DeviceLimits.h>
#include <EACPModelsBlocks/Water/RippleMaths.h>

#include <eacp/Core/Utils/Logging.h>
#include <eacp/Core/Utils/Strings.h>
#include <eacp/GPU/GPU.h>

// Whether a case drawing the full PBR shaders (or the tracer's largest
// kernels) runs here: there is a device and it is not WARP on ARM64, which
// crashes on them (EACPModels::Blocks::isWarpOnArm64), where the case logs
// that it skipped.
inline bool drawsLargeShaders()
{
    if (!eacp::GPU::Device::shared().isValid())
        return false;

    if (!EACPModels::Blocks::isWarpOnArm64())
        return true;

    eacp::LOG("Skipped: WARP on ARM64 crashes on shaders this large");
    return false;
}

struct PictureSize
{
    int width = 1280;
    int height = 720;
};

// lavapipe or WARP, where a suite of large pictures or fine caustics would
// outlast CI's time limit.
inline bool drawsOnTheCpu()
{
    auto name = eacp::GPU::Device::shared().name();
    return eacp::Strings::contains(name, "llvmpipe")
           || eacp::Strings::contains(name, "Basic Render Driver");
}

// How many frames or steps a case takes: `full`, or `reduced` on a CPU.
inline int fewerOnTheCpu(int full, int reduced)
{
    return drawsOnTheCpu() ? reduced : full;
}

inline PictureSize pictureSize()
{
    return drawsOnTheCpu() ? PictureSize {320, 180} : PictureSize {};
}

inline EACPModels::Blocks::RippleQuality testedCausticsQuality()
{
    using EACPModels::Blocks::RippleQuality;
    return drawsOnTheCpu() ? RippleQuality::Low : RippleQuality::Medium;
}
