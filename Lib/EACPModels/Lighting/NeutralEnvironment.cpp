#include "NeutralEnvironment.h"
#include "Directions.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
float smoothStep(float edge0, float edge1, float value)
{
    auto t = std::clamp((value - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float softBox(const Vec3& direction,
              const Vec3& centre,
              float innerCos,
              float outerCos)
{
    return smoothStep(outerCos, innerCos, dot(direction, normalize(centre)));
}

float studioRadiance(const Vec3& direction)
{
    auto up = direction.y;
    auto sky = 0.55f + 0.35f * std::max(up, 0.f);
    auto floor = 0.16f + 0.06f * std::max(-up, 0.f);
    auto horizonBlend = smoothStep(-0.08f, 0.08f, up);
    auto base = floor + (sky - floor) * horizonBlend;

    auto key = 6.f * softBox(direction, {0.6f, 0.65f, 0.75f}, 0.97f, 0.93f);
    auto fill = 1.5f * softBox(direction, {-0.7f, 0.4f, -0.6f}, 0.95f, 0.88f);
    return base + key + fill;
}

Vec3 nightRadiance(const Vec3& direction, const Vec3& towardsMoon)
{
    auto up = direction.y;
    auto horizon = Vec3 {0.035f, 0.045f, 0.085f};
    auto zenith = Vec3 {0.006f, 0.008f, 0.02f};
    auto ground = Vec3 {0.004f, 0.004f, 0.005f};
    auto skyBlend = smoothStep(0.f, 0.7f, std::max(up, 0.f));
    auto sky = horizon + (zenith - horizon) * skyBlend;
    auto base = ground + (sky - ground) * smoothStep(-0.06f, 0.04f, up);

    auto facing = std::max(dot(direction, towardsMoon), 0.f);
    auto halo = 0.12f * std::pow(facing, 24.f) + 2.f * std::pow(facing, 900.f);
    return base + Vec3 {0.75f, 0.82f, 1.f} * halo;
}

Vec3 blueHourRadiance(const Vec3& direction, const Vec3& towardsSunset)
{
    auto up = direction.y;
    auto horizon = Vec3 {0.15f, 0.21f, 0.36f};
    auto zenith = Vec3 {0.03f, 0.09f, 0.2f};
    auto ground = Vec3 {0.006f, 0.008f, 0.011f};
    auto sky = horizon + (zenith - horizon) * std::sqrt(std::max(up, 0.f));
    auto base = ground + (sky - ground) * smoothStep(-0.04f, 0.02f, up);

    auto facing = std::max(dot(direction, towardsSunset), 0.f);
    auto low = std::exp(-9.f * std::max(up, 0.f)) * smoothStep(-0.04f, 0.02f, up);
    return base + Vec3 {0.42f, 0.2f, 0.09f} * (std::pow(facing, 5.f) * low);
}

Vec3 overcastRadiance(const Vec3& direction, const Vec3& towardsSun)
{
    auto up = direction.y;
    auto horizon = Vec3 {0.42f, 0.45f, 0.47f};
    auto zenith = Vec3 {0.95f, 0.97f, 1.f};
    auto ground = Vec3 {0.035f, 0.045f, 0.03f};
    auto sky = horizon + (zenith - horizon) * std::sqrt(std::max(up, 0.f));
    auto base = ground + (sky - ground) * smoothStep(-0.05f, 0.03f, up);

    auto facing = std::max(dot(direction, towardsSun), 0.f);
    auto glow = 0.6f * std::pow(facing, 6.f) * smoothStep(-0.05f, 0.1f, up);
    return base + Vec3 {1.f, 0.98f, 0.94f} * glow;
}

template <typename Radiance>
HdrImage makeEquirect(int height, const Radiance& radiance)
{
    auto rows = std::max(height, 2);
    auto image = HdrImage::filled(rows * 2, rows, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto uv = Vec2 {(static_cast<float>(x) + 0.5f) / image.width,
                            (static_cast<float>(y) + 0.5f) / image.height};
            image.set(x, y, radiance(equirectDirection(uv)));
        }

    return image;
}
} // namespace

HdrImage makeNeutralEnvironment(int height)
{
    return makeEquirect(height,
                        [](const Vec3& direction)
                        {
                            auto value = studioRadiance(direction);
                            return Vec3 {value, value, value};
                        });
}

HdrImage makeNightEnvironment(const Vec3& towardsMoon, int height)
{
    auto moon = normalize(towardsMoon);
    return makeEquirect(height,
                        [&](const Vec3& direction)
                        { return nightRadiance(direction, moon); });
}

HdrImage makeBlueHourEnvironment(const Vec3& towardsSunset, int height)
{
    auto sunset = normalize(Vec3 {towardsSunset.x, 0.f, towardsSunset.z});
    return makeEquirect(height,
                        [&](const Vec3& direction)
                        { return blueHourRadiance(direction, sunset); });
}

HdrImage makeOvercastEnvironment(const Vec3& towardsSun, int height)
{
    auto sun = normalize(towardsSun);
    return makeEquirect(height,
                        [&](const Vec3& direction)
                        { return overcastRadiance(direction, sun); });
}

HdrImage makeWhiteFurnaceEnvironment()
{
    return HdrImage::filled(64, 32, {1.f, 1.f, 1.f});
}

Vector<NamedEnvironment> builtInEnvironments()
{
    auto environments = Vector<NamedEnvironment> {};
    environments.add(NamedEnvironment {"Studio", makeNeutralEnvironment()});
    environments.add(
        NamedEnvironment {"White furnace", makeWhiteFurnaceEnvironment()});
    return environments;
}
} // namespace EACPModels
