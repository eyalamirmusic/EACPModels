#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// What an Atmosphere is made of and lit by. Y is up, directions need not be
// unit length, distances are kilometres, and light is linear: illuminance on a
// surface facing the source above the air, in the same unit the sky's radiance
// comes out in. With the defaults a clear noon sky is around 0.2 to 1 and
// white ground in the sun around 3.
struct AtmosphereSettings
{
    bool operator==(const AtmosphereSettings&) const = default;

    Vec3 towardSun {0.35f, 0.75f, 0.55f};
    Vec3 sunIlluminance {10.f, 10.f, 10.f};

    // The second source: it scatters through the same air, far below the sun.
    // Black for none. Brighter than a real moon, so that a night reads without
    // an exposure of minutes.
    Vec3 towardMoon {-0.35f, 0.6f, -0.55f};
    Vec3 moonIlluminance {0.085f, 0.118f, 0.18f};

    // Radiance the sky never falls below: airglow and starlight.
    Vec3 nightGlow {0.0016f, 0.0030f, 0.0072f};

    // Each scales the Earth's own amount. Ozone is what keeps a twilight sky
    // blue overhead and its horizon from turning green.
    float rayleighDensity = 1.f;
    float mieDensity = 1.f;
    float ozoneDensity = 1.5f;

    // -1 to 1; how strongly haze scatters forward, the glow around the sun.
    float mieAnisotropy = 0.78f;

    // 1 is pure air, 2 a clear day, 4 hazy, 8 thick haze.
    float turbidity = 2.f;

    Vec3 groundAlbedo {0.12f, 0.12f, 0.09f};
    float eyeAltitude = 0.2f;

    // 0 clear, 1 a closed storm sky; cumulus gathers in between.
    float overcast = 0.f;

    // Moves the clouds: advance it by wind times time.
    Vec2 cloudOffset {};
    // Above 1 the clouds are smaller.
    float cloudScale = 1.f;

    // What the background shows of the sources themselves, in radians and
    // linear radiance. Larger than life, as a lens's glare makes them.
    float sunAngularRadius = 0.0065f;
    float moonAngularRadius = 0.017f;
    float sunDiscRadiance = 400.f;
    float moonDiscRadiance = 0.22f;
    float starRadiance = 0.6f;
};
} // namespace EACPModels::Blocks
