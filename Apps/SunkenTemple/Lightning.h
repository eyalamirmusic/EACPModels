#pragma once

#include "Timeline.h"

namespace SunkenTempleDemo
{
// What the storm's lightning is doing at one moment of the loop.
struct LightningMoment
{
    // 0 dark to 1 at a stroke's peak.
    float flash = 0.f;

    // The eye keeps its exposure through a strike and a little after.
    bool isStriking = false;

    // Toward the flash as the scene is lit.
    Vec3 towardLight {0.f, 1.f, 0.f};
    // Where the bolt strikes the ground, as x and z, and how high the picture
    // of it reaches.
    Vec2 place {0.f, -160.f};
    float height = 130.f;
    float radiance = 24.f;
    // The bolt's shape.
    float seed = 1.f;
};

// The storm's strikes. Each flickers twice and they stand seconds apart, so
// that no second of the loop holds more than two flashes: the limit for
// photosensitive viewers is three.
LightningMoment lightningAt(float seconds);
} // namespace SunkenTempleDemo
