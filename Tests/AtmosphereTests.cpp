#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Logging.h>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;

namespace AtmosphereTests
{
namespace
{
constexpr auto degree = eacp::Maths::pi / 180.f;

Vec3 atElevation(float degrees)
{
    return {std::cos(degrees * degree), std::sin(degrees * degree), 0.f};
}

AtmosphereSettings sunAt(float degrees)
{
    auto settings = AtmosphereSettings {};
    settings.towardSun = atElevation(degrees);
    settings.towardMoon = atElevation(degrees) * -1.f;
    return settings;
}

Vec3 swept(int index)
{
    auto y = 1.f - 2.f * (static_cast<float>(index) + 0.5f) / 200.f;
    auto azimuth = static_cast<float>(index) * 2.39996f;
    auto flat = std::sqrt(1.f - y * y);
    return {std::cos(azimuth) * flat, y, std::sin(azimuth) * flat};
}

bool isSane(const Vec3& value)
{
    auto sane = [](float each) { return std::isfinite(each) && each >= 0.f; };
    return sane(value.x) && sane(value.y) && sane(value.z);
}

float sumOf(const Vec3& value)
{
    return value.x + value.y + value.z;
}

float largestOf(const Vec3& value)
{
    return std::max({value.x, value.y, value.z});
}

template <typename Action>
double millisecondsOf(int repeats, Action action)
{
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();

    for (int i = 0; i < repeats; ++i)
        action(i);

    auto taken = std::chrono::duration<double, std::milli>(Clock::now() - start);
    return taken.count() / repeats;
}
} // namespace
} // namespace AtmosphereTests

using namespace AtmosphereTests;

auto tSunset = test("Atmosphere/sunsetSunlightIsRedderAndDimmerThanNoon") = []
{
    auto noon = Atmosphere {sunAt(70.f)}.getSunLight();
    auto sunset = Atmosphere {sunAt(2.f)}.getSunLight();

    check(sunset.intensity < noon.intensity * 0.7f);
    check(sunset.colour.z / sunset.colour.x < noon.colour.z / noon.colour.x * 0.4f);
    check(sunset.colour.y < sunset.colour.x, "orange, not green");
};

auto tZenith = test("Atmosphere/theZenithIsBlueAtNoonAndTheHorizonPaler") = []
{
    auto sky = Atmosphere {sunAt(60.f)};
    auto zenith = sky.getRadiance({0.f, 1.f, 0.f});
    auto horizon = sky.getRadiance({0.f, 0.03f, 1.f});

    check(zenith.z > zenith.y && zenith.y > zenith.x);
    check(zenith.z > zenith.x * 2.f);
    check(sumOf(horizon) > sumOf(zenith));
    check(horizon.z / horizon.x < zenith.z / zenith.x);
};

auto tSunrise = test("Atmosphere/theSunriseGlowsOrangeUnderABlueZenith") = []
{
    auto sky = Atmosphere {sunAt(1.5f)};
    auto glow = sky.getRadiance({1.f, 0.05f, 0.f});
    auto zenith = sky.getRadiance({0.f, 1.f, 0.f});

    check(glow.x > glow.y && glow.y > glow.z,
          eacp::Strings::format("{} {} {}", glow.x, glow.y, glow.z));
    check(zenith.z > zenith.x);
    check(sumOf(glow) > sumOf(zenith) * 4.f);
};

auto tFinite = test("Atmosphere/everythingIsFiniteAndNonNegative") = []
{
    for (auto overcast: {0.f, 0.5f, 1.f})
        for (auto turbidity: {1.f, 8.f})
            for (float degrees = -90.f; degrees <= 90.f; degrees += 7.5f)
            {
                auto settings = sunAt(degrees);
                settings.overcast = overcast;
                settings.turbidity = turbidity;
                auto sky = Atmosphere {settings};
                auto sane = isSane(sky.getSunLight().getIlluminance())
                            && isSane(sky.getMoonLight().getIlluminance())
                            && isSane(sky.getKeyLight().getIlluminance());

                for (int i = 0; i < 200; ++i)
                {
                    auto radiance = sky.getRadiance(swept(i));
                    sane = sane && isSane(radiance) && sumOf(radiance) > 0.f;
                }

                auto irradiance = sky.getIrradiance();

                for (int i = 0; i < 200; ++i)
                {
                    auto light = irradiance.evaluate(swept(i));
                    sane = sane && std::isfinite(sumOf(light));
                }

                sane = sane && isSane(irradiance.evaluate({0.f, 1.f, 0.f}));
                check(sane, eacp::Strings::format("the sun at {}", degrees));
            }

    auto broken = sunAt(0.f);
    broken.towardSun = {};
    broken.towardMoon = {0.f, NAN, 0.f};
    check(isSane(Atmosphere {broken}.getRadiance({})));
};

auto tContinuous = test("Atmosphere/nothingJumpsAsTheSunCrossesTheHorizon") = []
{
    constexpr auto stepDegrees = 0.05f;
    auto directions = Vector<Vec3> {{0.f, 1.f, 0.f},
                                    normalize(Vec3 {1.f, 0.1f, 0.f}),
                                    normalize(Vec3 {-1.f, 0.1f, 0.2f}),
                                    normalize(Vec3 {0.2f, -0.3f, 1.f})};

    auto sky = Atmosphere {};
    auto previous = Vector<Vec3> {};
    auto largestStep = 0.f;
    auto peak = Atmosphere {sunAt(60.f)}.getKeyLight().intensity;

    for (float degrees = -8.f; degrees <= 4.f; degrees += stepDegrees)
    {
        sky.set(sunAt(degrees));
        auto values = Vector<Vec3> {};
        values.add(sky.getKeyLight().getIlluminance());

        for (const auto& direction: directions)
            values.add(sky.getRadiance(direction));

        values.add(sky.getIrradiance().evaluate({0.f, 1.f, 0.f}));

        for (int i = 0; i < previous.size(); ++i)
        {
            auto before = previous[i];
            auto after = values[i];
            auto change = largestOf(max(after - before, before - after));
            largestStep = std::max(largestStep, change);
        }

        previous = values;
    }

    check(largestStep < peak * 0.03f,
          eacp::Strings::format("{} of {}", largestStep, peak));
};

auto tKeyLight = test("Atmosphere/theKeyLightChangesHandsInTheDark") = []
{
    auto sky = Atmosphere {};
    auto before = AtmosphereLight {};

    for (float degrees = 4.f; degrees >= -6.f; degrees -= 0.02f)
    {
        sky.set(sunAt(degrees));
        auto key = sky.getKeyLight();

        if (degrees < 3.9f && length(key.toward - before.toward) > 1.f)
        {
            auto moonHigh = sunAt(-60.f);
            check(key.intensity
                  < Atmosphere {moonHigh}.getKeyLight().intensity * 0.35f);
        }

        before = key;
    }

    check(length(before.toward - sky.getTowardMoon()) < 1e-4f, "the moon at last");
    check(before.intensity > 0.f);
};

auto tNight = test("Atmosphere/nightIsDimAndBlueAndNeverBlack") = []
{
    auto night = Atmosphere {sunAt(-60.f)};
    auto day = Atmosphere {sunAt(60.f)};
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto dark = night.getIrradiance().evaluate(up);
    auto bright = day.getIrradiance().evaluate(up);

    check(sumOf(dark) < sumOf(bright) * 0.1f);
    check(sumOf(dark) > sumOf(bright) * 0.001f);
    check(dark.z > dark.x * 1.5f);

    auto moonless = sunAt(-60.f);
    moonless.moonIlluminance = {};
    check(sumOf(Atmosphere {moonless}.getRadiance(up)) > 0.005f);
};

auto tStorm = test("Atmosphere/aStormDarkensAndGreysTheSkyAndHidesTheSun") = []
{
    auto clearSettings = sunAt(45.f);
    auto stormSettings = clearSettings;
    stormSettings.overcast = 1.f;
    auto clear = Atmosphere {clearSettings};
    auto storm = Atmosphere {stormSettings};
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto overhead = storm.getRadiance(up);

    check(storm.getSunLight().intensity < clear.getSunLight().intensity * 0.05f);
    check(sumOf(storm.getIrradiance().evaluate(up))
          < sumOf(clear.getIrradiance().evaluate(up)) * 0.6f);
    check(overhead.z / overhead.x < 1.7f, "grey, a little blue");
};

auto tTurbidity = test("Atmosphere/turbidityWhitensTheHorizonAndDimsTheSun") = []
{
    auto clean = sunAt(30.f);
    clean.turbidity = 1.2f;
    auto hazy = clean;
    hazy.turbidity = 8.f;
    auto low = normalize(Vec3 {0.f, 0.08f, 1.f});
    auto cleanLow = Atmosphere {clean}.getRadiance(low);
    auto hazyLow = Atmosphere {hazy}.getRadiance(low);

    check(hazyLow.z / hazyLow.x < cleanLow.z / cleanLow.x);
    check(Atmosphere {hazy}.getSunLight().intensity
          < Atmosphere {clean}.getSunLight().intensity);
};

auto tSphericalHarmonics =
    test("Atmosphere/irradianceMatchesProjectingTheWholeSky") = []
{
    auto sky = Atmosphere {sunAt(25.f)};
    auto image = HdrImage::filled(256, 128, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto uv = Vec2 {(static_cast<float>(x) + 0.5f) / 256.f,
                            (static_cast<float>(y) + 0.5f) / 128.f};
            image.set(x, y, sky.getRadiance(equirectDirection(uv)));
        }

    auto reference = IrradianceSH::fromRadiance(projectEquirect(image));
    auto coarse = sky.getIrradiance();

    for (const auto& normal: {Vec3 {0.f, 1.f, 0.f},
                              Vec3 {1.f, 0.f, 0.f},
                              Vec3 {-1.f, 0.f, 0.f},
                              Vec3 {0.f, 0.f, 1.f}})
    {
        auto expected = reference.evaluate(normal);
        auto actual = coarse.evaluate(normal);
        check(length(expected - actual) < length(expected) * 0.05f,
              eacp::Strings::format(
                  "{} against {}", length(actual), length(expected)));
    }
};

auto tInParts = test("Atmosphere/builtInPartsItIsTheSkyBuiltWhole") = []
{
    // The tables of the sky before must leave nothing behind.
    auto parts = Atmosphere {sunAt(40.f)};

    for (auto elevation: {12.f, 11.9f, -4.f, -30.f})
    {
        auto settings = sunAt(elevation);
        settings.turbidity = elevation < 0.f ? 4.f : 2.5f;
        settings.overcast = elevation < 0.f ? 0.7f : 0.2f;
        auto whole = Atmosphere {settings};
        parts.begin(settings);
        auto frames = 1;

        while (!parts.advance())
            ++frames;

        check(frames > 1, "the work is shared among frames");
        check(parts.advance(), "a finished sky stays finished");
        check(parts.getSettings() == whole.getSettings());
        check(parts.getSunTransmittance() == whole.getSunTransmittance());
        check(parts.getMoonTransmittance() == whole.getMoonTransmittance());
        check(parts.getKeyLight().intensity == whole.getKeyLight().intensity);

        for (int i = 0; i < 200; ++i)
            check(parts.getRadiance(swept(i)) == whole.getRadiance(swept(i)));

        for (int i = 0; i < 9; ++i)
            check(parts.projectRadiance().coefficients[i]
                  == whole.projectRadiance().coefficients[i]);
    }
};

auto tBetween = test("Atmosphere/betweenTwoSkiesTheLightChangesEvenly") = []
{
    auto settings = sunAt(3.f);
    settings.overcast = 0.3f;
    auto from = Atmosphere {settings};
    settings = sunAt(2.4f);
    settings.overcast = 0.34f;
    settings.turbidity = 2.2f;
    auto to = Atmosphere {settings};
    auto brightnessOf = [](const Atmosphere& sky)
    { return sumOf(sky.projectRadiance().coefficients[0]); };

    auto between = Atmosphere {};
    between.setBetween(from, to, 0.f);
    check(std::abs(brightnessOf(between) / brightnessOf(from) - 1.f) < 1e-5f);
    between.setBetween(from, to, 1.f);
    check(brightnessOf(between) == brightnessOf(to));
    check(between.getSettings() == to.getSettings());

    auto whole = brightnessOf(to) - brightnessOf(from);
    auto wholeKey = to.getKeyLight().intensity - from.getKeyLight().intensity;
    auto before = from;
    check(std::abs(whole) > 0.f && std::abs(wholeKey) > 0.f);

    for (int step = 1; step <= 4; ++step)
    {
        between.setBetween(from, to, 0.25f * static_cast<float>(step));
        auto change = brightnessOf(between) - brightnessOf(before);
        auto key = between.getKeyLight().intensity - before.getKeyLight().intensity;
        check(std::abs(change / whole - 0.25f) < 0.05f,
              eacp::Strings::format("step {}: {:.3f}", step, change / whole));
        check(std::abs(key / wholeKey - 0.25f) < 0.05f,
              eacp::Strings::format("step {}: key {:.3f}", step, key / wholeKey));
        before = between;
    }
};

auto tCost = test("Atmosphere/costIsReported", Tags::nightly()) = []
{
    auto sky = Atmosphere {};
    auto settings = sunAt(20.f);
    auto total = 0.f;

    auto moveSunWith = [&](const Vec3& towardMoon)
    {
        settings.towardMoon = towardMoon;
        auto move = [&](int i)
        {
            settings.towardSun = atElevation(static_cast<float>(i));
            sky.set(settings);
        };
        return millisecondsOf(40, move);
    };
    auto moveSun = moveSunWith({0.f, -1.f, 0.f});
    auto moveBoth = moveSunWith({0.f, 1.f, 0.f});
    auto changeAir = millisecondsOf(40,
                                    [&](int i)
                                    {
                                        settings.turbidity =
                                            2.f + 0.01f * static_cast<float>(i);
                                        sky.set(settings);
                                    });
    auto project = millisecondsOf(
        40, [&](int) { total += sumOf(sky.projectRadiance().coefficients[0]); });

    settings.overcast = 1.f;
    sky.set(settings);
    auto projectStorm = millisecondsOf(
        40, [&](int) { total += sumOf(sky.projectRadiance().coefficients[0]); });

    eacp::LOG("Atmosphere: move the sun ",
              moveSun,
              " ms, with a moon up ",
              moveBoth,
              " ms, change the air too ",
              changeAir,
              " ms, project to SH ",
              project,
              " ms, under a storm ",
              projectStorm,
              " ms");
    check(total > 0.f);
};
