#include "AtmosphereScattering.h"
#include "AtmosphereMaths.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
using eacp::Maths::pi;

namespace
{
constexpr auto planetRadius = 6360.f;
constexpr auto airThickness = 100.f;
constexpr auto topRadius = planetRadius + airThickness;
constexpr auto rayleighScaleHeight = 8.f;
constexpr auto mieScaleHeight = 1.2f;
constexpr auto ozoneCentre = 25.f;
constexpr auto ozoneHalfWidth = 15.f;
constexpr auto horizonSoftness = 0.0075f;

struct Densities
{
    float rayleigh = 0.f;
    float mie = 0.f;
    float ozone = 0.f;
};

Densities densitiesAt(float height)
{
    auto h = std::max(height, 0.f);
    return {std::exp(-h / rayleighScaleHeight),
            std::exp(-h / mieScaleHeight),
            std::max(0.f, 1.f - std::abs(h - ozoneCentre) / ozoneHalfWidth)};
}

Vec3 expOfMinus(const Vec3& value)
{
    return {std::exp(-value.x), std::exp(-value.y), std::exp(-value.z)};
}

float distanceToTop(float radius, float mu)
{
    auto inside = radius * radius * (mu * mu - 1.f) + topRadius * topRadius;
    return std::max(0.f, -radius * mu + std::sqrt(std::max(inside, 0.f)));
}

// Negative when the ray misses the planet.
float distanceToGround(float radius, float height, float mu)
{
    if (mu >= 0.f)
        return -1.f;

    auto above = height * (2.f * planetRadius + height);
    auto inside = radius * radius * mu * mu - above;
    return inside < 0.f ? -1.f : -radius * mu - std::sqrt(inside);
}

float heightAlong(float radius, float height, float mu, float distance)
{
    auto above = height * (2.f * planetRadius + height)
                 + distance * (2.f * radius * mu + distance);
    auto r = std::sqrt(std::max(planetRadius * planetRadius + above, 0.f));
    return above / (r + planetRadius);
}

// Kilometres of sea-level air, haze and peak ozone between a height and space,
// over Bruneton's axes. Nothing here depends on how dense the air is, so one
// table serves every medium.
class ColumnTable
{
public:
    static const ColumnTable& shared()
    {
        static const auto table = ColumnTable {};
        return table;
    }

    Vec3 at(float height, float mu) const
    {
        auto h = std::clamp(height, 0.f, airThickness);
        auto radius = planetRadius + h;
        auto rho = std::sqrt(h * (2.f * planetRadius + h));
        auto shortest = airThickness - h;
        auto longest = rho + horizonDistance;
        auto along = (distanceToTop(radius, mu) - shortest) / (longest - shortest);

        auto x = std::clamp(along, 0.f, 1.f) * (numAngles - 1);
        auto y = rho / horizonDistance * (numHeights - 1);
        auto column = std::min(static_cast<int>(x), numAngles - 2);
        auto row = std::min(static_cast<int>(y), numHeights - 2);
        auto fx = x - static_cast<float>(column);
        auto fy = std::min(y - static_cast<float>(row), 1.f);

        const auto* upper = &depths[row * numAngles + column];
        const auto* lower = upper + numAngles;
        return (upper[0] * (1.f - fx) + upper[1] * fx) * (1.f - fy)
               + (lower[0] * (1.f - fx) + lower[1] * fx) * fy;
    }

private:
    static constexpr int numAngles = 96;
    static constexpr int numHeights = 48;
    static constexpr auto horizonDistance = 1132.254f;

    ColumnTable()
    {
        depths.resize(numAngles * numHeights);

        for (int row = 0; row < numHeights; ++row)
            for (int column = 0; column < numAngles; ++column)
                depths[row * numAngles + column] = integrate(column, row);
    }

    static Vec3 integrate(int column, int row)
    {
        auto rho = horizonDistance * static_cast<float>(row) / (numHeights - 1);
        auto radius = std::sqrt(rho * rho + planetRadius * planetRadius);
        auto height = std::min(radius - planetRadius, airThickness);
        auto shortest = airThickness - height;
        auto longest = rho + horizonDistance;
        auto distance =
            shortest
            + (longest - shortest) * static_cast<float>(column) / (numAngles - 1);
        auto mu = 1.f;

        if (distance > 1e-3f)
            mu =
                (horizonDistance * horizonDistance - rho * rho - distance * distance)
                / (2.f * radius * distance);

        constexpr auto steps = 64;
        auto total = Vec3 {};

        for (int step = 0; step < steps; ++step)
        {
            auto from = static_cast<float>(step) / steps;
            auto to = static_cast<float>(step + 1) / steps;
            auto middle = (from + to) * 0.5f;
            auto at = densitiesAt(heightAlong(
                radius, height, std::clamp(mu, -1.f, 1.f), distance * middle));
            total += Vec3 {at.rayleigh, at.mie, at.ozone} * (distance * (to - from));
        }

        return total;
    }

    Vector<Vec3> depths;
};

float sourceVisibility(float height, float mu)
{
    auto ratio = planetRadius / (planetRadius + std::max(height, 0.f));
    auto horizon = -std::sqrt(std::max(1.f - ratio * ratio, 0.f));
    return AtmosphereMaths::smoothBetween(
        -horizonSoftness, horizonSoftness, mu - horizon);
}

Vec3 scatteringAt(const AtmosphereMedium& medium, const Densities& densities)
{
    auto mie = medium.mieScattering * densities.mie;
    return medium.rayleighScattering * densities.rayleigh + Vec3 {mie, mie, mie};
}

Vec3 extinctionAt(const AtmosphereMedium& medium, const Densities& densities)
{
    auto mie = medium.mieExtinction * densities.mie;
    return medium.rayleighScattering * densities.rayleigh + Vec3 {mie, mie, mie}
           + medium.ozoneAbsorption * densities.ozone;
}

// One piece of a view ray: what it scatters is the light there times weight.
struct MarchStep
{
    float distance = 0.f;
    float radius = 0.f;
    float height = 0.f;
    Vec3 weight;
    Densities densities;
};

template <int numSteps>
struct MarchedRay
{
    MarchedRay(const AtmosphereMedium& medium, float height, float mu)
    {
        auto radius = planetRadius + height;
        auto ground = distanceToGround(radius, height, mu);
        hitsGround = ground >= 0.f;
        length = hitsGround ? ground : distanceToTop(radius, mu);

        auto previous = 0.f;

        for (int i = 0; i < numSteps; ++i)
        {
            auto end = static_cast<float>(i + 1) / numSteps;
            auto next = length * end * end;
            auto extent = next - previous;

            auto& step = steps[i];
            step.distance = previous + extent * 0.5f;
            step.height =
                std::max(heightAlong(radius, height, mu, step.distance), 0.f);
            step.radius = planetRadius + step.height;
            step.densities = densitiesAt(step.height);

            auto extinction = extinctionAt(medium, step.densities);
            auto through = expOfMinus(extinction * extent);
            auto absorbed = Vec3 {1.f, 1.f, 1.f} - through;
            auto floor = Vec3 {1e-9f, 1e-9f, 1e-9f};
            step.weight = transmittance * absorbed / max(extinction, floor);
            transmittance = transmittance * through;
            previous = next;
        }
    }

    Array<MarchStep, numSteps> steps;
    Vec3 transmittance {1.f, 1.f, 1.f};
    float length = 0.f;
    bool hitsGround = false;
};

constexpr auto highestTableHeight = 60.f;
constexpr auto lowestSineRoot = -0.6f;

float multipleElevation(float index, int count)
{
    auto root = lowestSineRoot
                + (1.f - lowestSineRoot) * index / static_cast<float>(count - 1);
    return root * std::abs(root);
}
} // namespace

AtmosphereMedium AtmosphereMedium::from(const AtmosphereSettings& settings)
{
    auto haze =
        std::max(settings.mieDensity, 0.f) * std::max(settings.turbidity - 1.f, 0.f);

    auto medium = AtmosphereMedium {};
    medium.rayleighScattering = Vec3 {5.802e-3f, 13.558e-3f, 33.1e-3f}
                                * std::max(settings.rayleighDensity, 0.f);
    medium.ozoneAbsorption = Vec3 {0.650e-3f, 1.881e-3f, 0.085e-3f}
                             * std::max(settings.ozoneDensity, 0.f);
    medium.mieScattering = 3.996e-3f * haze;
    medium.mieExtinction = 4.440e-3f * haze;
    medium.groundAlbedo = settings.groundAlbedo;
    return medium;
}

Vec3 atmosphereTransmittance(const AtmosphereMedium& medium,
                             float height,
                             float sinElevation)
{
    auto visibility = sourceVisibility(height, sinElevation);

    if (visibility <= 0.f)
        return {};

    auto columns = ColumnTable::shared().at(height, sinElevation);
    auto mie = medium.mieExtinction * columns.y;
    auto depth = medium.rayleighScattering * columns.x + Vec3 {mie, mie, mie}
                 + medium.ozoneAbsorption * columns.z;
    return expOfMinus(depth) * visibility;
}

void MultipleScatteringTable::build(const AtmosphereMedium& medium)
{
    constexpr auto numRings = 6;
    constexpr auto numSpokes = 2;
    constexpr auto numSteps = 8;
    constexpr auto isotropic = 0.25f / pi;
    constexpr auto share = 1.f / static_cast<float>(numRings * numSpokes);

    for (int row = 0; row < numHeights; ++row)
    {
        auto across = static_cast<float>(row) / (numHeights - 1);
        auto height = highestTableHeight * across * across;
        auto radius = planetRadius + height;
        auto secondOrder = Array<Vec3, numElevations> {};
        auto feedback = Vec3 {};

        for (int ring = 0; ring < numRings; ++ring)
        {
            auto mu = (static_cast<float>(ring) + 0.5f) * 2.f / numRings - 1.f;
            auto flat = std::sqrt(1.f - mu * mu);
            auto ray = MarchedRay<numSteps> {medium, height, mu};

            for (const auto& step: ray.steps)
                feedback += scatteringAt(medium, step.densities) * step.weight
                            * (share * numSpokes);

            for (int column = 0; column < numElevations; ++column)
            {
                auto sine =
                    multipleElevation(static_cast<float>(column), numElevations);
                auto cosine = std::sqrt(std::max(1.f - sine * sine, 0.f));

                for (int spoke = 0; spoke < numSpokes; ++spoke)
                {
                    auto azimuth =
                        (static_cast<float>(spoke) + 0.5f) * pi / numSpokes;
                    auto towardSource =
                        mu * sine + flat * cosine * std::cos(azimuth);
                    auto sineAt = [&](float distance, float r)
                    { return (radius * sine + distance * towardSource) / r; };

                    for (const auto& step: ray.steps)
                    {
                        auto light = atmosphereTransmittance(
                            medium, step.height, sineAt(step.distance, step.radius));
                        secondOrder[column] += scatteringAt(medium, step.densities)
                                               * step.weight * light
                                               * (isotropic * share);
                    }

                    if (ray.hitsGround)
                    {
                        auto sineThere = sineAt(ray.length, planetRadius);
                        auto light = atmosphereTransmittance(medium, 0.f, sineThere);
                        secondOrder[column] +=
                            medium.groundAlbedo * ray.transmittance * light
                            * (std::max(sineThere, 0.f) / pi * share);
                    }
                }
            }
        }

        auto one = Vec3 {1.f, 1.f, 1.f};
        auto remaining = max(one - feedback, Vec3 {0.05f, 0.05f, 0.05f});

        for (int column = 0; column < numElevations; ++column)
            values[row * numElevations + column] = secondOrder[column] / remaining;
    }
}

Vec3 MultipleScatteringTable::at(float height, float sinElevation) const
{
    auto y = std::sqrt(std::clamp(height / highestTableHeight, 0.f, 1.f))
             * (numHeights - 1);
    auto root = std::copysign(std::sqrt(std::abs(sinElevation)), sinElevation);
    auto x = std::clamp((root - lowestSineRoot) / (1.f - lowestSineRoot), 0.f, 1.f)
             * (numElevations - 1);

    auto column = std::min(static_cast<int>(x), numElevations - 2);
    auto row = std::min(static_cast<int>(y), numHeights - 2);
    auto fx = x - static_cast<float>(column);
    auto fy = y - static_cast<float>(row);

    const auto* upper = &values[row * numElevations + column];
    const auto* lower = upper + numElevations;
    return (upper[0] * (1.f - fx) + upper[1] * fx) * (1.f - fy)
           + (lower[0] * (1.f - fx) + lower[1] * fx) * fy;
}

void ScatteringTable::clear()
{
    texels.resize(columns * rows);
    std::fill(texels.begin(), texels.end(), Sample {});
    dark = true;
}

void ScatteringTable::setBetween(const ScatteringTable& from,
                                 const ScatteringTable& to,
                                 float amount)
{
    clear();
    dark = from.dark && to.dark;

    auto add = [&](const ScatteringTable& table, float share)
    {
        for (int i = 0; !table.dark && i < texels.size(); ++i)
        {
            texels[i].scattered += table.texels[i].scattered * share;
            texels[i].mie += table.texels[i].mie * share;
        }
    };

    add(from, 1.f - amount);
    add(to, amount);
}

void ScatteringTable::build(const AtmosphereMedium& medium,
                            const MultipleScatteringTable& multiple,
                            const Vec3& illuminance,
                            float sinSourceElevation,
                            float eyeHeight)
{
    constexpr auto numSteps = 24;
    constexpr auto fewSteps = 8;
    constexpr auto steepEnoughForFewSteps = -0.1f;
    constexpr auto rayleighPhase = 3.f / (16.f * pi);

    if (sinSourceElevation < darkestSourceSine
        || std::max({illuminance.x, illuminance.y, illuminance.z}) <= 0.f)
    {
        clear();
        return;
    }

    texels.resize(columns * rows);
    dark = false;

    auto height = std::max(eyeHeight, 0.001f);
    auto radius = planetRadius + height;
    auto sine = sinSourceElevation;
    auto cosine = std::sqrt(std::max(1.f - sine * sine, 0.f));

    auto fillRow = [&](int row, float mu, const auto& ray)
    {
        auto flat = std::sqrt(std::max(1.f - mu * mu, 0.f));

        for (int column = 0; column < marchedColumns; ++column)
        {
            auto cosAzimuth =
                1.f - 2.f * static_cast<float>(column) / (marchedColumns - 1);
            auto towardSource = mu * sine + flat * cosine * cosAzimuth;
            auto phase = rayleighPhase * (1.f + towardSource * towardSource);
            auto sample = Sample {};

            for (const auto& step: ray.steps)
            {
                auto sineThere =
                    (radius * sine + step.distance * towardSource) / step.radius;
                auto light = atmosphereTransmittance(medium, step.height, sineThere);
                auto again = multiple.at(step.height, sineThere);
                sample.scattered +=
                    step.weight
                    * (medium.rayleighScattering * light
                           * (step.densities.rayleigh * phase)
                       + scatteringAt(medium, step.densities) * again);
                sample.mie += step.weight * light
                              * (medium.mieScattering * step.densities.mie);
            }

            if (ray.hitsGround)
            {
                auto sineThere =
                    (radius * sine + ray.length * towardSource) / planetRadius;
                auto fromSource = atmosphereTransmittance(medium, 0.f, sineThere)
                                  * std::max(sineThere, 0.f);
                auto fromSky = multiple.at(0.f, sineThere) * (2.f * pi);
                sample.scattered += medium.groundAlbedo * ray.transmittance
                                    * (fromSource + fromSky) * (1.f / pi);
            }

            sample.scattered = sample.scattered * illuminance;
            sample.mie = sample.mie * illuminance;
            texels[row * 2 * columns + column * 2] = sample;
        }
    };

    for (int row = 0; row < marchedRows; ++row)
    {
        auto root = static_cast<float>(row) / (marchedRows - 1) * 2.f - 1.f;
        auto mu = root * std::abs(root);

        if (mu < steepEnoughForFewSteps)
            fillRow(row, mu, MarchedRay<fewSteps> {medium, height, mu});
        else
            fillRow(row, mu, MarchedRay<numSteps> {medium, height, mu});
    }

    fillBetweenMarched();
}

void ScatteringTable::fillBetweenMarched()
{
    auto between =
        [](const Sample& a, const Sample& b, const Sample& c, const Sample& d)
    {
        auto cubic = [](const Vec3& before,
                        const Vec3& from,
                        const Vec3& to,
                        const Vec3& after)
        {
            return max(((from + to) * 9.f - before - after) * (1.f / 16.f), Vec3 {});
        };

        return Sample {cubic(a.scattered, b.scattered, c.scattered, d.scattered),
                       cubic(a.mie, b.mie, c.mie, d.mie)};
    };

    for (int row = 0; row < rows; row += 2)
    {
        auto* line = &texels[row * columns];

        for (int column = 1; column < columns; column += 2)
            line[column] = between(line[std::max(column - 3, 0)],
                                   line[column - 1],
                                   line[column + 1],
                                   line[std::min(column + 3, columns - 1)]);
    }

    for (int row = 1; row < rows; row += 2)
        for (int column = 0; column < columns; ++column)
            texels[row * columns + column] =
                between(texel(column, std::max(row - 3, 0)),
                        texel(column, row - 1),
                        texel(column, row + 1),
                        texel(column, std::min(row + 3, rows - 1)));
}

const ScatteringTable::Sample& ScatteringTable::texel(int column, int row) const
{
    return texels[row * columns + column];
}

bool ScatteringTable::isDark() const
{
    return dark;
}

ScatteringTable::Sample ScatteringTable::at(float cosAzimuth,
                                            float sinElevation) const
{
    if (dark)
        return {};

    auto root = std::copysign(std::sqrt(std::abs(sinElevation)), sinElevation);
    auto x = std::clamp(0.5f - 0.5f * cosAzimuth, 0.f, 1.f) * (columns - 1);
    auto y = std::clamp(0.5f + 0.5f * root, 0.f, 1.f) * (rows - 1);
    auto column = std::min(static_cast<int>(x), columns - 2);
    auto row = std::min(static_cast<int>(y), rows - 2);
    auto fx = x - static_cast<float>(column);
    auto fy = y - static_cast<float>(row);

    const auto* upper = &texels[row * columns + column];
    const auto* lower = upper + columns;
    auto blend = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d)
    {
        return (a * (1.f - fx) + b * fx) * (1.f - fy)
               + (c * (1.f - fx) + d * fx) * fy;
    };

    return {blend(upper[0].scattered,
                  upper[1].scattered,
                  lower[0].scattered,
                  lower[1].scattered),
            blend(upper[0].mie, upper[1].mie, lower[0].mie, lower[1].mie)};
}
} // namespace EACPModels::Blocks
