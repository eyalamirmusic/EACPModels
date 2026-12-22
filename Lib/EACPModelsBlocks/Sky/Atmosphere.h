#pragma once

#include "AtmosphereScattering.h"

#include <EACPModels/Lighting/SphericalHarmonics.h>

namespace EACPModels::Blocks
{
struct AtmosphereLight
{
    // Largest component one; black light keeps a white colour.
    static AtmosphereLight from(const Vec3& toward, const Vec3& illuminance);

    Vec3 getIlluminance() const;

    Vec3 toward {0.f, 1.f, 0.f};
    Vec3 colour {1.f, 1.f, 1.f};
    float intensity = 0.f;
};

// The clouds as both evaluations read them.
struct CloudState
{
    // Noise below this is clear sky.
    float threshold = 1.f;
    // The share of the sky they cover, averaged over the noise.
    float coverage = 0.f;
    // How much of the clear sky's radiance is left at the horizon, where
    // clouds melt into the air, and below it.
    float horizonShare = 1.f;
    float groundShare = 1.f;
    Vec3 thickRadiance;
    Vec3 thinRadiance;
    Vec3 sunLining;
    Vec3 moonLining;
    // Along the cloud layer toward the stronger source.
    Vec2 towardLight;
};

// A physical sky with a sun, a moon and a storm to close over them, evaluated
// on the CPU: set() rebuilds its tables, then radiance, the lights at the
// ground and the sky's diffuse light come from them cheaply. The GPU draws
// from the very same tables (AtmosphereTextures, AtmosphereSkyProgram), so
// what lights a scene is what is seen behind it.
class Atmosphere
{
public:
    Atmosphere();
    explicit Atmosphere(const AtmosphereSettings& settingsToUse);

    void set(const AtmosphereSettings& settingsToUse);

    // set a part at a time, for a main thread with no other to build on:
    // begin, then advance once a frame until it returns true. It is neither
    // sky in between, so another shows meanwhile.
    void begin(const AtmosphereSettings& settingsToUse);
    bool advance();

    // On the way from one whole sky to another, 0 to 1, its light changing
    // evenly: what to show while a third takes frames to build. Neither may be
    // this one.
    void setBetween(const Atmosphere& from, const Atmosphere& to, float amount);

    const AtmosphereSettings& getSettings() const;

    // Linear radiance arriving from a direction, without the discs and stars.
    Vec3 getRadiance(const Vec3& direction) const;

    // What reaches the ground through the air and, on average, the clouds.
    AtmosphereLight getSunLight() const;
    AtmosphereLight getMoonLight() const;

    // One directional light for a scene that casts one set of shadows: the
    // stronger source, less what the weaker one is worth, so it passes
    // through dark as the two change places and its direction never jumps
    // while it shines.
    AtmosphereLight getKeyLight() const;

    // The whole sphere, the lit ground below the horizon included, in the
    // convention of EACPModels::projectEquirect. Clouds count by their
    // average, so moving them does not make it flicker.
    RadianceSH projectRadiance() const;
    IrradianceSH getIrradiance() const;

    const ScatteringTable& getSunScattering() const;
    const ScatteringTable& getMoonScattering() const;
    const CloudState& getClouds() const;

    // The sources' unit directions.
    const Vec3& getTowardSun() const;
    const Vec3& getTowardMoon() const;

    // Seen from the ground, before clouds.
    const Vec3& getSunTransmittance() const;
    const Vec3& getMoonTransmittance() const;

    // 0 while the sun is up, 1 at astronomical night.
    float getNightAmount() const;

private:
    enum class CloudDetail
    {
        Shaped,
        Averaged
    };

    enum class Part
    {
        Air,
        Sun,
        Moon,
        Clouds,
        Whole
    };

    void buildAir();

    Vec3 radianceToward(const Vec3& direction, CloudDetail detail) const;
    Vec3 clearRadiance(const Vec3& direction) const;
    Vec3 cloudedRadiance(const Vec3& direction,
                         const Vec3& clear,
                         float density,
                         float relief) const;
    void updateClouds();

    AtmosphereSettings settings;
    AtmosphereMedium medium;
    MultipleScatteringTable multiple;
    ScatteringTable sunScattering;
    ScatteringTable moonScattering;
    CloudState clouds;

    Vec3 towardSun;
    Vec3 towardMoon;
    Vec2 sunAzimuth;
    Vec2 moonAzimuth;
    Vec3 sunTransmittance;
    Vec3 moonTransmittance;
    bool hasMedium = false;
    Part next = Part::Whole;
};

// The unit horizontal heading of a direction, (1, 0) where it has none.
Vec2 horizontalHeading(const Vec3& direction);

// The haze's phase function: Henyey-Greenstein with Cornette's factor.
float hazePhase(float cosTheta, float anisotropy);
} // namespace EACPModels::Blocks
