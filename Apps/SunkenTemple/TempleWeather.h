#pragma once

#include "Lightning.h"
#include "Plants.h"

#include <EACPModelsBlocks/Effects/Flames.h>
#include <EACPModelsBlocks/Effects/LightningBolt.h>
#include <EACPModelsBlocks/Effects/Waterfall.h>
#include <EACPModelsBlocks/Particles/ParticlePresets.h>
#include <EACPModelsBlocks/Particles/RainHits.h>
#include <EACPModelsBlocks/Shelter/ShelterMap.h>
#include <EACPModelsBlocks/Water/RippleSimulation.h>

#include <eacp/Core/Utils/Random.h>

namespace SunkenTempleDemo
{
// All that falls, burns and flies in the courtyard: the rain and what it
// strikes, the lightning, the waterfall, the fires, and the mist, leaves and
// fireflies of the quiet hours. The loop's time drives it, so it stands still
// with the hour. It stays where it was made: the options point into it.
class TempleWeather
{
public:
    TempleWeather(const Model& model, const Pool& pool, DeviceQuality quality);
    TempleWeather(const TempleWeather&) = delete;
    TempleWeather& operator=(const TempleWeather&) = delete;

    // Hands the options what they draw.
    void attachTo(RenderOptions& options);

    // The same for a camera here: nothing falls or flies in front of a lens
    // under the water, though it all goes on above.
    void showFrom(const Vec3& eye, const Pool& pool, RenderOptions& options);

    // Turns the picture of the bolt, where one strikes, to a camera here.
    void strikeBefore(const Vec3& eye);

    // Where the waterfall meets the pool, as x and z.
    Vec2 getWaterfallLanding() const;

    // Starts from a time of the loop with the air already full.
    void jumpTo(const TempleMoment& moment, float loopTime);

    // Goes on by so many seconds of the loop, to this moment of it: drops
    // ring the water as they strike it.
    void advance(const TempleMoment& moment,
                 float loopTime,
                 float seconds,
                 Blocks::RippleSimulation& ripples);

    // The scene's lights for this frame: the sky's, or a strike's in its
    // place, and the fires'. Call it once the options hold the moment's look
    // and the sky's mist.
    void light(GpuModel& gpuModel,
               RenderOptions& options,
               KeyLight& keyLight,
               const Blocks::Atmosphere& atmosphere);

    // Before the renderer draws the options.
    void simulate(GPU::Frame& frame);

private:
    struct Air
    {
        Blocks::ParticleEmitter* poolMist = nullptr;
        Blocks::ParticleEmitter* spray = nullptr;
        Blocks::ParticleEmitter* droplets = nullptr;
        Blocks::ParticleEmitter* strays = nullptr;
        Blocks::ParticleEmitter* leavesOverWater = nullptr;
        Blocks::ParticleEmitter* leavesOverStone = nullptr;
        Blocks::ParticleEmitter* splashes = nullptr;
        Blocks::ParticleEmitter* rain = nullptr;
        Blocks::ParticleEmitter* farRain = nullptr;
        Blocks::ParticleEmitter* embers = nullptr;
        Blocks::ParticleEmitter* fireflies = nullptr;
    };

    void addParticles(const Pool& pool);
    void follow(const TempleMoment& moment, float loopTime);
    void ringWater(const TempleMoment& moment,
                   float seconds,
                   Blocks::RippleSimulation& ripples);
    void lightFires(GpuModel& gpuModel) const;

    DeviceQuality quality;
    Blocks::ShelterMap shelter;
    Blocks::Waterfall waterfall;
    Blocks::Flames flames;
    Blocks::LightningBolt bolt;
    Blocks::ParticleSystem particles;
    Air air;
    Blocks::RainHits rainHits;

    LightningMoment lightning;
    // How far the storm has closed the sky, from 0 to 1.
    float storm = 0.f;
    float effectSeconds = 0.f;
    float pendingSeconds = 0.f;
    float waterfallDropsDue = 0.f;
    int hitsSeen = 0;
    Random random {7u};
};
} // namespace SunkenTempleDemo
