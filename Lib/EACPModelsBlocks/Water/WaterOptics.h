#pragma once

#include "../Program/ComposedProgram.h"

// What light does at a water surface and under it, for a game's own water
// program: how much is reflected, what the medium takes out of a path and
// what it scatters in, the sun's glint, and foam where the water is thin.
// Lengths are world units; colours linear radiance.
namespace EACPModels::Blocks
{
inline constexpr float waterRefractiveIndex = 1.333f;

namespace Shading
{
// The share of unpolarised light a smooth boundary reflects, from the exact
// Fresnel equations. eta is the far side's refractive index over the near
// side's: waterRefractiveIndex from the air, its inverse from under water,
// where it reaches 1 past the critical angle (total internal reflection).
GPU::Float dielectricFresnel(const GPU::Float& cosine, const GPU::Float& eta);

// The normal turned just enough that `towardEye` mirrored in it leaves the
// surface by at least `clearance`, so a wave seen edge on does not reflect
// what lies under the water. `side` is the way the surface faces the eye.
GPU::Float3 clearReflectionNormal(const GPU::Float3& normal,
                                  const GPU::Float3& towardEye,
                                  const GPU::Float3& side,
                                  float clearance = 0.02f);

// A distant light's highlight (GGX, with the visibility term), without its
// Fresnel share: multiply by dielectricFresnel at the half vector.
GPU::Float waterGlint(const GPU::Float3& normal,
                      const GPU::Float3& towardEye,
                      const GPU::Float3& towardLight,
                      const GPU::Float& perceptualRoughness);

// 0 to 1 over ragged patches of foam: `shallowness` 1 at the shoreline and 0
// where the water is deep enough for none, at world (x, z) `position`.
GPU::Float foamMask(const GPU::Float2& position,
                    const GPU::Float& shallowness,
                    const GPU::Float& timeSeconds);
} // namespace Shading

// The water's medium: absorption in xyz and scattering, both per world unit
// and per colour channel.
struct WaterMedium final
{
    GPU::Float3 extinction() const { return absorption + scattering; }

    // What is left of light after `path` units of water.
    GPU::Float3 transmittance(const GPU::Float& path) const;

    // The daylight scattered toward the eye along a path that starts
    // `startDepth` under the surface and runs `path` units along the unit
    // direction `ray`. `daylight` is what a white surface facing up would
    // show at the water's level. The light is dimmed on its way down too, so
    // looking down saturates sooner than looking up.
    GPU::Float3 inscatter(const GPU::Float3& daylight,
                          const GPU::Float3& ray,
                          const GPU::Float& startDepth,
                          const GPU::Float& path) const;

    GPU::Float3 absorption;
    GPU::Float3 scattering;
};
} // namespace EACPModels::Blocks
