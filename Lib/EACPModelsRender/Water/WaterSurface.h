#pragma once

#include <EACPModelsBlocks/Water/RippleMaths.h>
#include <EACPModelsBlocks/Water/WindWaves.h>

namespace EACPModels::Render
{
// A level rectangle of water the renderer draws over the opaque scene
// (RenderOptions::waterSurface): it refracts and absorbs what lies under it,
// mirrors what stands over it, and is seen from below too, with the scene
// fogged by the water, while the camera is under it. Walls and floor are the
// model's.
// Off by default, and free while off.
//
// Reflections are ray traced with RenderOptions::rtReflections and the
// environment's otherwise. Time is RenderOptions::timeSeconds.
struct WaterSurface
{
    bool enabled = false;

    // The rectangle's corner of least world x and z, its extent, and the
    // height of the still water.
    Vec2 origin {-4.f, -6.f};
    Vec2 size {8.f, 12.f};
    float level = 0.f;

    // About how deep the water is, for what the view cannot tell: how far
    // light reflected back down from under the surface travels.
    float depth = 2.f;

    // What the water takes out of the light and what it scatters back, per
    // world unit and per channel: the first turns depths blue-green, the
    // second makes them glow with that colour instead of going black.
    Vec3 absorption {0.30f, 0.07f, 0.075f};
    Vec3 scattering {0.004f, 0.016f, 0.015f};

    // The still water's perceptual roughness; waves too fine to draw add to
    // it.
    float roughness = 0.025f;

    // Scales how far the water bends what is seen through it, 1 as water
    // does and 0 not at all.
    float refraction = 1.f;

    // The ripples to draw (RippleSimulation::getField, fetched every frame):
    // they move the surface and turn its normal, by rippleSteepness times
    // their own slope. Their rectangle is usually this one's.
    Blocks::RippleField ripples;
    float rippleSteepness = 1.f;

    // Small waves in the surface's normal alone.
    Blocks::WindWaves wind;

    // Foam where the water is shallower than foamDepth: 0 for none, 1 for a
    // thick line.
    float foam = 0.6f;
    float foamDepth = 0.08f;

    // The web of light the surface gathers the first directional light into:
    // caustics is how strongly it departs from even light, 1 as water does
    // and 0 for none of it. mirroredCaustics scales what the water mirrors
    // onto what stands over it: 1 as water does, which mirrors but a few
    // hundredths of a high sun, so more by default. It fades by 1/e over
    // mirroredCausticsReach units.
    float caustics = 1.f;
    float mirroredCaustics = 2.5f;
    float mirroredCausticsReach = 6.f;
    Blocks::RippleQuality causticsQuality = Blocks::RippleQuality::Medium;

    // With the camera at the surface the picture is split where the water
    // stands on a plane this far in front of the eye, as on the port of an
    // underwater camera: farther is a slower, more rippled crossing. Keep
    // anything solid farther off than this.
    float lensDistance = 0.2f;

    // Under water: how softly what is far is seen, and how many specks drift
    // in it, 0 for none.
    float softness = 1.f;
    float motes = 0.f;

    // Seconds since the camera came up, while water runs off its lens for
    // wetSeconds; negative for a dry one.
    float secondsSinceSurfacing = -1.f;
    float wetSeconds = 1.6f;
};
} // namespace EACPModels::Render
