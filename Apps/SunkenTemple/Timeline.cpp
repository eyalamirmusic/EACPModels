#include "Timeline.h"

#include <eacp/Core/Maths/Constants.h>

namespace SunkenTempleDemo
{
namespace
{
struct WeatherKey
{
    float seconds;
    float sunAzimuth;
    float sunElevation;
    float overcast;
    float turbidity;
    float mist;
    float wind;
    float rain;
    float wetness;
    float glow;
    float exposure;
};

// The sun rises beside the gateway (57 degrees round from it at 20 seconds,
// as the model's DawnSun stands), swings round to the shrine's side while the
// storm hides it, sets behind the guardian and goes back to the gateway
// under the horizon.
// clang-format off
constexpr auto weather = Array<WeatherKey, 14> {
    //            s    sun az  el     over  turb  mist  wind  rain  wet   glow  exposure
    WeatherKey {0.f,   50.f,   8.f,   0.40f, 3.9f, 0.18f,0.12f, 0.f,  0.f,  0.25f, 1.05f},
    WeatherKey {4.f,   52.f,   14.f,  0.40f, 4.0f, 0.45f,0.14f, 0.f,  0.f,  0.f,   1.20f},
    WeatherKey {12.f,  55.f,   27.f,  0.34f, 3.0f, 0.5f, 0.22f, 0.f,  0.f,  0.f,   1.15f},
    WeatherKey {20.f,  57.f,   33.f,  0.40f, 2.6f, 0.4f, 0.30f, 0.f,  0.f,  0.f,   1.20f},
    WeatherKey {25.f,  66.f,   33.f,  0.75f, 3.0f, 0.4f, 0.70f, 0.1f, 0.2f, 0.15f, 1.10f},
    WeatherKey {29.f,  95.f,   32.f,  1.00f, 4.0f, 0.5f, 1.00f, 1.0f, 0.9f, 0.75f, 1.18f},
    WeatherKey {33.5f, 145.f,  21.f,  1.00f, 4.0f, 0.5f, 0.90f, 0.9f, 1.0f, 0.75f, 1.00f},
    WeatherKey {36.f,  163.f,  9.f,   0.45f, 2.6f, 0.3f, 0.45f, 0.2f, 0.9f, 0.45f, 1.15f},
    WeatherKey {39.5f, 166.f,  3.5f,  0.36f, 2.0f, 0.2f, 0.25f, 0.f,  0.8f, 0.55f, 0.95f},
    WeatherKey {42.5f, 168.f,  -5.f,  0.30f, 2.0f, 0.4f, 0.15f, 0.f,  0.7f, 0.80f, 1.10f},
    WeatherKey {45.5f, 168.f,  -19.f, 0.12f, 2.0f, 0.4f, 0.10f, 0.f,  0.6f, 1.00f, 1.35f},
    WeatherKey {49.f,  130.f,  -26.f, 0.10f, 2.0f, 0.4f, 0.10f, 0.f,  0.5f, 1.00f, 1.35f},
    WeatherKey {53.f,  50.f,   -18.f, 0.15f, 2.2f, 0.45f,0.10f, 0.f,  0.3f, 1.00f, 1.35f},
    WeatherKey {57.f,  48.f,   -6.f,  0.30f, 2.0f, 0.28f,0.10f, 0.f,  0.1f, 0.80f, 1.20f}};
// clang-format on

struct LifeKey
{
    float seconds;
    float puddles;
    float waterfall;
    float fire;
    float fireflies;
    float leaves;
    float poolMist;
};

// The fires burn down with the dawn, are lit again as the storm darkens the
// courtyard, fight the rain and stand tall again at dusk.
// clang-format off
constexpr auto life = Array<LifeKey, 14> {
    //         s      puddles fall   fire  flies leaves mist
    LifeKey {0.f,   0.f,   0.62f, 0.45f, 0.f,  0.7f, 0.45f},
    LifeKey {4.f,   0.f,   0.6f,  0.f,   0.f,  1.f,  0.6f},
    LifeKey {14.f,  0.f,   0.55f, 0.f,   0.f,  0.6f, 0.35f},
    LifeKey {21.f,  0.f,   0.55f, 0.f,   0.f,  0.3f, 0.f},
    LifeKey {24.5f, 0.02f, 0.6f,  1.f,   0.f,  0.6f, 0.f},
    LifeKey {26.2f, 0.12f, 0.65f, 0.9f,  0.f,  0.6f, 0.f},
    LifeKey {28.2f, 0.42f, 0.75f, 0.7f,  0.f,  0.3f, 0.f},
    LifeKey {31.f,  0.6f,  0.95f, 0.6f,  0.f,  0.f,  0.f},
    LifeKey {37.f,  0.66f, 1.f,   0.7f,  0.f,  0.f,  0.15f},
    LifeKey {40.5f, 0.64f, 0.95f, 0.9f,  0.1f, 0.f,  0.25f},
    LifeKey {44.f,  0.62f, 0.85f, 1.f,   1.f,  0.f,  0.25f},
    LifeKey {51.f,  0.5f,  0.72f, 1.f,   1.f,  0.f,  0.3f},
    LifeKey {55.5f, 0.12f, 0.66f, 0.95f, 0.5f, 0.1f, 0.4f},
    LifeKey {58.5f, 0.f,   0.64f, 0.7f,  0.f,  0.4f, 0.45f}};
// clang-format on

struct MoonKey
{
    float seconds;
    float azimuth;
    float elevation;
};

// It stands over the gateway's left side, so that the stones in the pool and
// the guardian's face catch its light from the moment the night falls. By day
// it is drowned by the sun.
constexpr auto moonPath = Array<MoonKey, 5> {MoonKey {14.f, 326.f, 36.f},
                                             MoonKey {41.f, 326.f, 38.f},
                                             MoonKey {45.f, 322.f, 38.f},
                                             MoonKey {50.f, 308.f, 38.f},
                                             MoonKey {55.f, 318.f, 32.f}};
} // namespace

Vec3 towardAzimuth(float azimuthDegrees, float elevationDegrees)
{
    constexpr auto radiansPerDegree = eacp::Maths::pi / 180.f;
    auto azimuth = azimuthDegrees * radiansPerDegree;
    auto elevation = elevationDegrees * radiansPerDegree;
    return {std::sin(azimuth) * std::cos(elevation),
            std::sin(elevation),
            std::cos(azimuth) * std::cos(elevation)};
}

static Vec3 towardMoonAt(float seconds)
{
    auto span = findLoopSpan(moonPath, seconds);
    return towardAzimuth(easeThrough(moonPath, span, &MoonKey::azimuth),
                         easeThrough(moonPath, span, &MoonKey::elevation));
}

TempleMoment momentAt(float seconds)
{
    auto span = findLoopSpan(weather, seconds);
    auto at = [&](float WeatherKey::* member)
    { return easeThrough(weather, span, member); };

    auto moment = TempleMoment {};
    moment.towardSun =
        towardAzimuth(at(&WeatherKey::sunAzimuth), at(&WeatherKey::sunElevation));
    moment.towardMoon = towardMoonAt(seconds);
    moment.overcast = at(&WeatherKey::overcast);
    moment.turbidity = at(&WeatherKey::turbidity);
    moment.mist = at(&WeatherKey::mist);
    moment.wind = at(&WeatherKey::wind);
    moment.rain = at(&WeatherKey::rain);
    moment.wetness = at(&WeatherKey::wetness);
    moment.glow = at(&WeatherKey::glow);
    moment.exposure = at(&WeatherKey::exposure);

    auto lifeSpan = findLoopSpan(life, seconds);
    auto lifeAt = [&](float LifeKey::* member)
    { return easeThrough(life, lifeSpan, member); };
    moment.puddles = lifeAt(&LifeKey::puddles);
    moment.waterfall = lifeAt(&LifeKey::waterfall);
    moment.fire = lifeAt(&LifeKey::fire);
    moment.fireflies = lifeAt(&LifeKey::fireflies);
    moment.leaves = lifeAt(&LifeKey::leaves);
    moment.poolMist = lifeAt(&LifeKey::poolMist);
    return moment;
}
} // namespace SunkenTempleDemo
