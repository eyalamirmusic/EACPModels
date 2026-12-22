#include "CausticMaths.h"

#include "WaterOptics.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
// The sines of the sun's height between which its caustics fade in.
constexpr auto lowestSunHeight = 0.02f;
constexpr auto fullSunHeight = 0.12f;
constexpr auto fewestCells = 8;
constexpr auto mostCells = 2048;

int causticCellsAlongLongerSide(RippleQuality quality)
{
    if (quality == RippleQuality::Low)
        return 256;

    return quality == RippleQuality::Medium ? 512 : 768;
}

// The share of unpolarised light still water mirrors, for a light at this
// cosine to the vertical.
float mirroredShare(float cosine)
{
    auto index = waterRefractiveIndex;
    auto inside = std::sqrt(1.f - (1.f - cosine * cosine) / (index * index));
    auto across = (cosine - index * inside) / (cosine + index * inside);
    auto along = (index * cosine - inside) / (index * cosine + inside);
    return 0.5f * (across * across + along * along);
}
} // namespace

CausticSettings
    makeCausticSettings(const Vec2& origin, const Vec2& size, RippleQuality quality)
{
    auto settings = CausticSettings {};
    settings.origin = origin;
    settings.size = {std::max(size.x, 1e-3f), std::max(size.y, 1e-3f)};

    auto cell = std::max(settings.size.x, settings.size.y)
                / static_cast<float>(causticCellsAlongLongerSide(quality));
    settings.columns = static_cast<int>(std::lround(settings.size.x / cell));
    settings.rows = static_cast<int>(std::lround(settings.size.y / cell));
    return sanitizeCausticSettings(settings);
}

CausticSettings sanitizeCausticSettings(const CausticSettings& settings)
{
    auto result = settings;
    result.size = {std::max(settings.size.x, 1e-3f),
                   std::max(settings.size.y, 1e-3f)};
    result.columns = std::clamp(settings.columns, fewestCells, mostCells);
    result.rows = std::clamp(settings.rows, fewestCells, mostCells);
    result.depths.x = std::max(settings.depths.x, 1e-2f);
    result.depths.y = std::max(settings.depths.y, result.depths.x + 1e-2f);
    result.heights.x = std::max(settings.heights.x, 1e-2f);
    result.heights.y = std::max(settings.heights.y, result.heights.x + 1e-2f);
    result.strength = std::max(settings.strength, 0.f);
    result.reflectedStrength = std::max(settings.reflectedStrength, 0.f);
    result.reflectedReach = std::max(settings.reflectedReach, 1e-2f);

    auto travelled = dot(settings.sunTravel, settings.sunTravel);
    result.sunTravel =
        travelled > 1e-12f ? normalize(settings.sunTravel) : Vec3 {0.f, -1.f, 0.f};
    return result;
}

float causticPresence(const Vec3& sunTravel)
{
    if (dot(sunTravel, sunTravel) <= 1e-12f)
        return 0.f;

    auto height = -normalize(sunTravel).y;
    auto share = std::clamp(
        (height - lowestSunHeight) / (fullSunHeight - lowestSunHeight), 0.f, 1.f);
    return share * share * (3.f - 2.f * share);
}

bool reachesWater(const Vec3& sunTravel)
{
    return causticPresence(sunTravel) > 0.f;
}

Vec3 refractIntoWater(const Vec3& travel)
{
    auto x = travel.x / waterRefractiveIndex;
    auto z = travel.z / waterRefractiveIndex;
    return {x, -std::sqrt(std::max(1.f - x * x - z * z, 0.f)), z};
}

Vec2 driftPerHeight(const Vec3& direction)
{
    auto height = std::max(std::abs(direction.y), 1e-4f);
    return {direction.x / height, direction.z / height};
}

CausticField makeCausticField(const CausticSettings& settings,
                              const GPU::Buffer* buffer,
                              int firstRecord)
{
    if (buffer == nullptr)
        return {};

    const auto& travel = settings.sunTravel;
    auto bent = refractIntoWater(travel);
    auto below = driftPerHeight(bent);
    auto above = driftPerHeight(travel);
    auto columns = static_cast<float>(settings.columns);
    auto rows = static_cast<float>(settings.rows);

    auto field = CausticField {};
    field.buffer = buffer;
    field.placement = Vec4 {settings.origin.x,
                            settings.origin.y,
                            columns / settings.size.x,
                            rows / settings.size.y};
    field.grid = Vec4 {columns, rows, settings.level, 1.f};
    field.drift = Vec4 {below.x, below.y, above.x, above.y};
    field.layers = Vec4 {settings.depths.x,
                         settings.depths.y,
                         settings.heights.x,
                         settings.heights.y};
    field.medium = Vec4 {settings.extinction.x,
                         settings.extinction.y,
                         settings.extinction.z,
                         1.f / std::max(-bent.y, 1e-3f)};
    field.mirror = Vec4 {-travel.x,
                         travel.y,
                         -travel.z,
                         mirroredShare(-travel.y) * settings.reflectedStrength};
    field.look = Vec4 {settings.strength,
                       settings.reflectedReach,
                       static_cast<float>(firstRecord),
                       causticPresence(travel)};
    return field;
}
} // namespace EACPModels::Blocks
