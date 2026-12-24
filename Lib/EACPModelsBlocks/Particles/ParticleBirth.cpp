#include "ParticleBirth.h"

#include "../Program/VectorPacking.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto leastUpright = 1e-3f;
constexpr auto seedBits = 0xffffffu;

Vec4 planeOf(const ParticleGround& ground)
{
    auto upright = std::max(ground.normal.y, leastUpright);
    auto alongX = -ground.normal.x / upright;
    auto alongZ = -ground.normal.z / upright;
    return {alongX,
            alongZ,
            ground.point.y - alongX * ground.point.x - alongZ * ground.point.z,
            1.f};
}
} // namespace

float ParticleGround::heightAt(const Vec3& place) const
{
    auto plane = planeOf(*this);
    return plane.x * place.x + plane.y * place.z + plane.z;
}

PackedParticleBirth packParticleBirth(const ParticleBirth& birth,
                                      double stepEnd,
                                      float longestLifetime)
{
    auto age = static_cast<float>(std::max(stepEnd - birth.seconds, 0.0));
    auto packed = PackedParticleBirth {};
    packed.place = withW(birth.position, age);
    packed.motion =
        withW(birth.velocity, std::clamp(birth.lifetime, 0.f, longestLifetime));
    packed.look = {birth.size,
                   birth.opacity,
                   static_cast<float>(birth.seed & seedBits),
                   birth.brightness};
    packed.plane = birth.ground ? planeOf(*birth.ground) : Vec4 {};
    return packed;
}
} // namespace EACPModels::Blocks
