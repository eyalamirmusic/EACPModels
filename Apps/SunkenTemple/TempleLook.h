#pragma once

#include "Timeline.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

namespace SunkenTempleDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// The temple this build carries: the light one on the web and on phones.
std::string templeAsset();

// The pool as the model's WaterSurface node describes it, or the one
// Assets/src/SunkenTemple.py builds.
struct Pool
{
    Vec2 origin {-4.5f, -9.f};
    Vec2 size {9.f, 14.f};
    float level = 0.f;
    float depth = 1.8f;

    bool contains(const Vec3& point) const;
};

Pool findPool(const Model& model);

// The guardian's lower lip, and how wide the water leaves it.
struct WaterfallMouth
{
    Vec3 lip {0.f, 2.455f, -8.56f};
    float width = 0.6f;
};

WaterfallMouth findWaterfallMouth(const Model& model);

// Where the fires burn in the two braziers.
Array<Vec3, 2> findBraziers(const Model& model);

// Has traced reflections take metalness and roughness from each material's
// factors, which are 1 here, not its textures: stone then mirrors as a dim
// sheen of sky, and the glyphs and the fires stand out on dark, clear water
// that lit stone would turn milky. Call it before the model is first drawn.
void darkenReflectedStone(GpuModel& gpuModel);

// Traced rays land on the whole of a leaf's card and see the bare sky through
// its gaps, though more crowns stand behind it: opens the cards themselves
// instead. Call it before the model is first drawn.
void openCrownsToReflections(GpuModel& gpuModel, const Model& model);

// Lights the glyphs and the glowing plants for the hour, in the scene and in
// its traced reflections: embers by day, lamps by night.
class GlyphGlow
{
public:
    GlyphGlow() = default;

    GlyphGlow(const GpuModel& gpuModel, const Model& model);

    void apply(GpuModel& gpuModel, const TempleMoment& moment) const;

private:
    struct Glow
    {
        int material = -1;
        Vec3 full;
        bool isPlant = false;
    };

    Vector<Glow> glows;
};

// Traced reflections are drawn without the haze: lets the far crowns glow with
// as much of it as hangs before them, or puddles would mirror black trees.
class ReflectedHaze
{
public:
    ReflectedHaze() = default;
    ReflectedHaze(const GpuModel& gpuModel, const Model& model);

    // Once the options hold the hour's haze.
    void apply(GpuModel& gpuModel, const RenderOptions& options) const;

private:
    // Into the trace geometry's materials.
    Vector<int> crowns;
};

// Everything that stays the same through the loop, for the device's tier.
RenderOptions makeTempleOptions(DeviceQuality quality, const Pool& pool);

// What follows the hour: the water's waves, the mist and its shafts of
// light, the wet stone, the exposure. What falls, burns and flies is
// TempleWeather's.
void applyMoment(RenderOptions& options, const TempleMoment& moment);

// The mist takes its colour from the sky at the horizon and from its light.
void applySkyToMist(RenderOptions& options, const Blocks::Atmosphere& atmosphere);

Blocks::AtmosphereSettings skyFor(const TempleMoment& moment,
                                  const Vec2& cloudOffset);

// How far the clouds drift in this much time.
Vec2 cloudDrift(const TempleMoment& moment, float seconds);

Blocks::RippleSettings makePoolRipples(DeviceQuality quality, const Pool& pool);
} // namespace SunkenTempleDemo
