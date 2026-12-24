#pragma once

#include "../Shelter/ShelterSampling.h"
#include "ParticleClock.h"
#include "ParticleRandom.h"

// Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// A particle is two float4 records: its place with its age in w, and its
// velocity with its lifetime in w. Serial s is particle s % capacity. One born
// as the caller supplied it has PackedParticleBirth's look and plane after them.
inline constexpr auto recordsPerParticle = 2;
inline constexpr auto recordsPerSuppliedParticle = 4;

inline int recordsPerParticleOf(const ParticleSettings& settings)
{
    return settings.suppliedBirths ? recordsPerSuppliedParticle : recordsPerParticle;
}

// One step of ParticleClock::stepSeconds over the particles alive, dispatched
// over ParticleKernel::prepareStep's count.
struct ParticleKernel final : GPU::ComputeProgram
{
    ParticleKernel() { compile(); }

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override;

    void setSettings(const ParticleSettings& settings, int capacity);

    // Returns how many threads the step needs.
    int prepareStep(const ParticleClock::Step& step, int capacity);

    GPU::Uniform<GPU::OutputBuffer> records;

    GPU::Uniform<GPU::UInt> firstSerial;
    GPU::Uniform<GPU::UInt> firstBorn;
    GPU::Uniform<GPU::UInt> numBorn;
    GPU::Uniform<GPU::UInt> capacity;
    GPU::Uniform<GPU::UInt> seed;
    GPU::Uniform<GPU::Float> seconds;

    // xyz and, in w, the outward speed.
    GPU::Uniform<GPU::Float4> velocity;
    // xyz and, in w, the longest lifetime.
    GPU::Uniform<GPU::Float4> spread;
    // xyz and, in w, the lifetime's spread.
    GPU::Uniform<GPU::Float4> gravity;
    // xyz and, in w, the drag.
    GPU::Uniform<GPU::Float4> wind;
    // x: speed, y: eddies per unit of length, z: their change per second.
    GPU::Uniform<GPU::Float4> turbulence;
    // x: the floor's height, y: 1 where there is one, z: the bounce.
    GPU::Uniform<GPU::Float4> ground;

    // 1 to bear them from supplied, whose first record is firstSupplied's.
    GPU::Uniform<GPU::UInt> hasSupplied;
    GPU::Uniform<GPU::UInt> recordStride;
    GPU::Uniform<GPU::UInt> firstSupplied;
    GPU::Uniform<GPU::InputBuffer> supplied;

    // What a crown lands on instead, where that is higher.
    ShelterUniforms shelter;
    GPU::Uniform<GPU::InputBuffer> shelterHeights;

private:
    GPU::Float draw(const GPU::UInt& serial, ParticleDraw which);
    GPU::Float3 airAt(const GPU::Float3& place);
    void bear(const GPU::UInt& serial,
              GPU::Var<GPU::Float4>& place,
              GPU::Var<GPU::Float4>& motion);
    void bearSupplied(const GPU::UInt& serial,
                      const GPU::UInt& slot,
                      GPU::Var<GPU::Float4>& place,
                      GPU::Var<GPU::Float4>& motion);
    void move(GPU::Var<GPU::Float4>& place,
              GPU::Var<GPU::Float4>& motion,
              const GPU::Float4& plane);

    // xyz: the centre; w: the share of the births in this area and those
    // before it.
    Array<GPU::Uniform<GPU::Float4>, maxParticleAreas> areaCentres;
    // xyz: the half extent; w: 1 when round.
    Array<GPU::Uniform<GPU::Float4>, maxParticleAreas> areaExtents;
};
} // namespace EACPModels::Blocks
