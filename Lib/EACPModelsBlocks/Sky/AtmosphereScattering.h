#pragma once

#include "AtmosphereSettings.h"

// The light the air scatters toward an eye near the ground, integrated on the
// CPU into tables small enough to rebuild every frame. What makes them small
// is what they leave out: the haze's sharp forward peak is a factor applied
// per direction, and the axes are the squares and cosines the light is smooth
// in, so no lookup needs a trigonometric function.
namespace EACPModels::Blocks
{
struct AtmosphereMedium
{
    static AtmosphereMedium from(const AtmosphereSettings& settings);

    bool operator==(const AtmosphereMedium&) const = default;

    // Per kilometre at sea level, ozone at its layer's peak.
    Vec3 rayleighScattering;
    Vec3 ozoneAbsorption;
    float mieScattering = 0.f;
    float mieExtinction = 0.f;

    Vec3 groundAlbedo;
};

// The share of light left after the air between a height in kilometres and
// space, toward a direction whose sine of elevation is given; the planet's
// shadow softened by the size of the sun.
Vec3 atmosphereTransmittance(const AtmosphereMedium& medium,
                             float height,
                             float sinElevation);

// Light scattered twice and more, per unit illuminance, as Hillaire's closed
// form sums it (A Scalable and Production Ready Sky and Atmosphere Rendering
// Technique, 2020). Independent of where the source is, so it is rebuilt only
// when the medium changes.
class MultipleScatteringTable
{
public:
    void build(const AtmosphereMedium& medium);

    Vec3 at(float height, float sinElevation) const;

private:
    static constexpr int numHeights = 6;
    static constexpr int numElevations = 20;

    Array<Vec3, numHeights * numElevations> values {};
};

// One source's scattered radiance over the sphere of directions. A column is
// the azimuth from the source, (1 - cos) / 2 from 0 to 1; a row the sine of
// elevation y, (1 + sign(y) sqrt(|y|)) / 2, so rows crowd at the horizon.
class ScatteringTable
{
public:
    static constexpr int columns = 17;
    static constexpr int rows = 129;

    void build(const AtmosphereMedium& medium,
               const MultipleScatteringTable& multiple,
               const Vec3& illuminance,
               float sinSourceElevation,
               float eyeHeight);
    void clear();
    void setBetween(const ScatteringTable& from,
                    const ScatteringTable& to,
                    float amount);

    struct Sample
    {
        Vec3 scattered;
        // Still to be multiplied by the haze's phase function.
        Vec3 mie;
    };

    Sample at(float cosAzimuth, float sinElevation) const;
    const Sample& texel(int column, int row) const;
    bool isDark() const;

private:
    static constexpr int marchedColumns = (columns + 1) / 2;
    static constexpr int marchedRows = (rows + 1) / 2;

    void fillBetweenMarched();

    Vector<Sample> texels;
    bool dark = true;
};

// Below this no point of the air an eye on the ground can see is lit.
inline constexpr auto darkestSourceSine = -0.36f;
} // namespace EACPModels::Blocks
