#pragma once

#include "RaceScene.h"

#include <cstdint>

namespace RacewayDemo
{
// What the cars throw off: tyre smoke, sparks, dust, bits of the verge and of
// rubber, and the flames of a few exhausts. All of it is born as a pure
// function of the race's time, in ticks that divide the lap evenly, so a
// moment always looks the same and the lap's seam does not show.
// RacewayView calls these three in order every frame.
class RaceEffects
{
public:
    RaceEffects() = default;
    RaceEffects(const Race& race, RaceQuality quality);

    // The race was moved to this time rather than played up to it.
    void jumpTo(const Race& race, double seconds);

    // The race was played on to this time, over what passed since the last call.
    void advance(const Race& race, double seconds, float passed);

    // Records GPU work, with no pass open and before the scene is drawn.
    void simulate(GPU::Frame& frame);

    Blocks::ParticleSystem& getParticles() { return particles; }

private:
    struct Stream
    {
        Blocks::ParticleEmitter* emitter = nullptr;
        // Those of one tick.
        Vector<Blocks::ParticleBirth> births;
    };

    // One car over one tick.
    struct Stretch;

    void throwOffUntil(const Race& race, double clock);
    void throwOffTick(const Race& race, std::int64_t tick);
    void smoke(const Stretch& stretch, int wheel);
    void raiseDust(const Stretch& stretch, const Race& race, int wheel);
    void flingMarbles(const Stretch& stretch, int wheel);
    void spark(const Stretch& stretch);
    void popExhausts(const Stretch& stretch);

    Blocks::ParticleSystem particles;
    Stream dustStream;
    Stream smokeStream;
    Stream vergeStream;
    Stream marbleStream;
    Stream flameStream;
    Stream sparkStream;
    float density = 1.f;

    int ticksInLap = 1;
    double tickSeconds = 1.0;
    // The emitters' clock, and the race's time when it stood at 0.
    double clock = 0.0;
    double origin = 0.0;
    std::int64_t nextTick = 0;
    // The race where nextTick starts.
    RaceMoment tickStart;
    float pendingSeconds = 0.f;
};
} // namespace RacewayDemo
