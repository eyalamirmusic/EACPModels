#pragma once

#include "../Common.h"

#include <cstdint>

namespace EACPModels::Blocks
{
// One moment of something laying a mark as it moves.
struct SurfaceMarkPoint
{
    // The middle of the mark, a few millimetres above the surface, and from
    // there to its left edge.
    Vec3 position;
    Vec3 halfWidth;
    // How dark it is here: 0 leaves the surface as it is.
    float strength = 1.f;
    // When it was laid, never earlier than the point before. In a loop it may
    // run past the loop's end.
    float seconds = 0.f;
};

struct SurfaceMarkVertex
{
    Vec3 position;
    // -1 at the left edge to 1 at the right.
    float across = 0.f;
    // Metres from where its strip starts.
    float along = 0.f;
    float width = 0.f;
    float strength = 0.f;
    float seconds = 0.f;
};

struct SurfaceMarkMesh
{
    // A ribbon through the points; fewer than two make none.
    void addStrip(Span<const SurfaceMarkPoint> points);

    Vector<SurfaceMarkVertex> vertices;
    Vector<std::uint32_t> indices;
};

struct SurfaceMarkSettings
{
    // How much of the light the darkest mark takes away.
    float darkness = 0.7f;
    // A mark stays as it was laid for holdSeconds and is gone after
    // lifeSeconds.
    float holdSeconds = 10.f;
    float lifeSeconds = 40.f;
    // Above 0, everything is laid again every so many seconds, and a mark's
    // age is counted from the last time; lifeSeconds should not be longer.
    float loopSeconds = 0.f;
    // The share of the half width its edges soften over.
    float feather = 0.35f;
    // How unevenly it lies: 0 for a clean stripe, 1 for a broken one.
    float grain = 0.5f;
    // The share of the way to the eye it is drawn nearer by, which keeps it
    // off the surface where depth is coarse and moves it nowhere on screen.
    float pull = 0.004f;
};

// The share left of a mark laid at birthSeconds, as the program draws it.
float surfaceMarkFade(const SurfaceMarkSettings& settings,
                      float birthSeconds,
                      float nowSeconds);
} // namespace EACPModels::Blocks
