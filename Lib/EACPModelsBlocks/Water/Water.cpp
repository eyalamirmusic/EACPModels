#include "Water.h"

namespace EACPModels::Blocks
{
namespace
{
constexpr auto turn = 2.f * std::numbers::pi_v<float>;
constexpr auto gravity = 9.81f;

// A pool's walls stand on the edge of its rectangle.
constexpr auto areaMargin = 0.01f;

// Light nearer the horizon than this fades out of the caustics.
constexpr auto lowestLight = 0.12f;

float wrappedPhase(float radians)
{
    return radians - turn * std::floor(radians / turn);
}

float& lane(Mat4& packed, int firstColumn, int index)
{
    return packed.at(firstColumn + index / 4, index % 4);
}

float lane(const Mat4& packed, int firstColumn, int index)
{
    return packed.at(firstColumn + index / 4, index % 4);
}

void packWaves(WaterValues& values, const WaterSettings& water, float seconds)
{
    auto waveNumber = turn / std::max(water.waveLength, 1e-4f);
    auto pace = std::sqrt(gravity * waveNumber) * water.waveSpeed * seconds;

    for (int i = 0; i < WaterField::waveCount; ++i)
    {
        auto shortening =
            std::pow(WaterField::wavelengthRatio, -0.5f * static_cast<float>(i));
        lane(values.waves, 0, i) =
            wrappedPhase(pace * shortening + 2.4f * static_cast<float>(i));
    }

    values.waves.setColumn(2,
                           {waveNumber,
                            water.enabled ? water.waveHeight : 0.f,
                            wrappedPhase(0.31f * water.waveSpeed * seconds),
                            wrappedPhase(0.27f * water.waveSpeed * seconds - 2.f)});
}

void packRings(WaterValues& values, const WaterSettings& water, float seconds)
{
    auto given = std::min(static_cast<int>(water.rings.size()), maxWaterRings);

    for (int i = 0; i < maxWaterRings; ++i)
    {
        auto ring =
            i < given ? water.rings[i] : WaterRing {.centre = {}, .height = 0.f};
        auto period = std::max(ring.period, 1e-3f);

        lane(values.ringPlaces, 0, i) = ring.centre.x;
        lane(values.ringPlaces, 2, i) = ring.centre.y;
        lane(values.ringPhases, 0, i) = water.enabled ? ring.height : 0.f;
        lane(values.ringPhases, 2, i) =
            wrappedPhase(turn * (seconds / period - ring.delay));
        lane(values.ringShapes, 0, i) = turn / std::max(ring.speed * period, 1e-4f);
        lane(values.ringShapes, 2, i) = 1.f / std::max(ring.reach, 1e-4f);
    }
}

WaterField::Inputs<float, float> fieldOf(const WaterValues& water)
{
    auto field = WaterField::Inputs<float, float> {};
    field.waveNumber = water.waves.at(2, 0);
    field.waveHeight = water.waves.at(2, 1);
    field.warpPhaseX = water.waves.at(2, 2);
    field.warpPhaseZ = water.waves.at(2, 3);

    for (int i = 0; i < WaterField::waveCount; ++i)
        field.wavePhases[i] = lane(water.waves, 0, i);

    for (int i = 0; i < WaterField::ringCount; ++i)
    {
        field.ringX[i] = lane(water.ringPlaces, 0, i);
        field.ringZ[i] = lane(water.ringPlaces, 2, i);
        field.ringHeights[i] = lane(water.ringPhases, 0, i);
        field.ringPhases[i] = lane(water.ringPhases, 2, i);
        field.ringWaveNumbers[i] = lane(water.ringShapes, 0, i);
        field.ringFades[i] = lane(water.ringShapes, 2, i);
    }

    return field;
}

template <typename Scalar>
struct Pooled
{
    Scalar level;
    Scalar strength;
    Scalar throwPerDepth;
    Scalar inverseFade;
    Scalar inverseIor;
};

template <typename Scalar, typename Wide>
Scalar causticBelow(const Pooled<Scalar>& pool,
                    const WaterField::Inputs<Scalar, Wide>& field,
                    const Scalar& x,
                    const Scalar& y,
                    const Scalar& z,
                    const Scalar& toLightX,
                    const Scalar& toLightY,
                    const Scalar& toLightZ,
                    const WaterField::Footprint<Scalar>& pixel)
{
    using std::exp;
    using std::sqrt;

    Scalar depth = WaterField::atLeast(pool.level - y, 0.f);
    Scalar bentX = toLightX * pool.inverseIor;
    Scalar bentZ = toLightZ * pool.inverseIor;
    Scalar rise =
        sqrt(WaterField::atLeast(1.f - bentX * bentX - bentZ * bentZ, 1e-3f));
    Scalar along = depth / rise;

    Scalar focused =
        WaterField::focusedLight<Scalar, Wide>(field,
                                               x + bentX * along,
                                               z + bentZ * along,
                                               depth * pool.throwPerDepth,
                                               pixel);
    Scalar shown =
        pool.strength * exp(-depth * pool.inverseFade)
        * WaterField::clampToUnit(Scalar {toLightY * (1.f / lowestLight)});
    return 1.f + (focused - 1.f) * shown;
}
} // namespace

WaterValues waterValues(const WaterSettings& water, float timeSeconds)
{
    auto values = WaterValues {};
    packWaves(values, water, timeSeconds);
    packRings(values, water, timeSeconds);

    values.inverseIor = 1.f / std::max(water.ior, 1.f);
    values.waves.setColumn(
        3,
        {water.level,
         water.enabled ? std::clamp(water.causticStrength, 0.f, 1.f) : 0.f,
         water.causticFocus * (1.f - values.inverseIor),
         1.f / std::max(water.causticFadeDepth, 1e-3f)});
    values.area = {water.areaMinimum.x - areaMargin,
                   water.areaMinimum.y - areaMargin,
                   water.areaMaximum.x + areaMargin,
                   water.areaMaximum.y + areaMargin};
    return values;
}

WaterSample waterSurfaceAt(const WaterValues& water, const Vec2& point)
{
    return WaterField::surface<float, float>(
        fieldOf(water), point.x, point.y, WaterField::Footprint<float> {});
}

Vec3 waterNormalAt(const WaterValues& water, const Vec2& point)
{
    auto sample = waterSurfaceAt(water, point);
    return normalize(Vec3 {-sample.slopeX, 1.f, -sample.slopeZ});
}

float causticAt(const WaterValues& water, const Vec3& world, const Vec3& toLight)
{
    auto pool = Pooled<float> {water.waves.at(3, 0),
                               water.waves.at(3, 1),
                               water.waves.at(3, 2),
                               water.waves.at(3, 3),
                               water.inverseIor};
    auto inside = world.x > water.area.x && world.z > water.area.y
                  && world.x < water.area.z && world.z < water.area.w;

    if (!inside || world.y >= pool.level || pool.strength <= 0.f)
        return 1.f;

    return causticBelow<float, float>(pool,
                                      fieldOf(water),
                                      world.x,
                                      world.y,
                                      world.z,
                                      toLight.x,
                                      toLight.y,
                                      toLight.z,
                                      {});
}

void WaterUniforms::set(const WaterValues& water, bool isSurface)
{
    waves = water.waves;
    ringPlaces = water.ringPlaces;
    ringPhases = water.ringPhases;
    ringShapes = water.ringShapes;
    area = water.area;

    auto casts = water.waves.at(3, 1) > 0.f && !isSurface;
    draw = Vec4 {isSurface ? 1.f : 0.f, casts ? 1.f : 0.f, water.inverseIor, 0.f};
}

GPU::Bool WaterUniforms::covers(const GPU::Float3& world) const
{
    return draw.y() > 0.5f && world.y() < waves[3].x() && world.x() > area.x()
           && world.z() > area.y() && world.x() < area.z() && world.z() < area.w();
}

WaterUniforms::Pixel WaterUniforms::footprint(const GPU::Float3& world)
{
    auto across = GPU::dfdx(world);
    auto down = GPU::dfdy(world);
    return {across.x(), across.z(), down.x(), down.z()};
}

WaterField::Inputs<GPU::Float, GPU::Float4> WaterUniforms::field() const
{
    return {.waveNumber = waves[2].x(),
            .waveHeight = waves[2].y(),
            .warpPhaseX = waves[2].z(),
            .warpPhaseZ = waves[2].w(),
            .wavePhases = {waves[0], waves[1]},
            .ringX = {ringPlaces[0], ringPlaces[1]},
            .ringZ = {ringPlaces[2], ringPlaces[3]},
            .ringHeights = {ringPhases[0], ringPhases[1]},
            .ringPhases = {ringPhases[2], ringPhases[3]},
            .ringWaveNumbers = {ringShapes[0], ringShapes[1]},
            .ringFades = {ringShapes[2], ringShapes[3]}};
}

GPU::Float3 WaterUniforms::bend(const GPU::Float3& normal,
                                const GPU::Float3& world,
                                const Pixel& pixel) const
{
    auto sample = WaterField::surface<GPU::Float, GPU::Float4>(
        field(), world.x(), world.z(), pixel);
    auto slope = GPU::float3(sample.slopeX, 0.f, sample.slopeZ);
    return GPU::normalize(normal - slope * normal.y());
}

GPU::Float WaterUniforms::caustic(const GPU::Float3& world,
                                  const GPU::Float3& toLight,
                                  const Pixel& pixel) const
{
    auto pool = Pooled<GPU::Float> {
        waves[3].x(), waves[3].y(), waves[3].z(), waves[3].w(), draw.z()};
    return causticBelow<GPU::Float, GPU::Float4>(pool,
                                                 field(),
                                                 world.x(),
                                                 world.y(),
                                                 world.z(),
                                                 toLight.x(),
                                                 toLight.y(),
                                                 toLight.z(),
                                                 pixel);
}
} // namespace EACPModels::Blocks
