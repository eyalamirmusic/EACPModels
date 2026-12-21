#pragma once

#include "HdrImage.h"

#include <string>

namespace EACPModels
{
// A colourless studio: a soft overhead gradient, a darker floor and two soft
// boxes (a key from the front right, a weaker fill from the back left), so
// materials read true and metals have something to reflect when a file brings
// no environment. Equirectangular, twice as wide as tall.
HdrImage makeNeutralEnvironment(int height = 128);

// A moonlit night, for scenes lit mostly by their own lights: a deep blue sky
// fading to near black overhead and below the horizon, and a soft glow round
// the moon, which lies along towardsMoon (glTF's frame, Y up). Dim: radiance
// well under 0.1 away from the glow.
HdrImage makeNightEnvironment(const Vec3& towardsMoon, int height = 128);

// An overcast day: a bright grey cloud deck, a little brighter overhead than
// at the horizon and brighter still where the sun, along towardsSun (glTF's
// frame, Y up), shows through, over a dark green-grey forest ground. Radiance
// about 1 overhead.
HdrImage makeOvercastEnvironment(const Vec3& towardsSun, int height = 128);

// A uniform white environment of radiance 1: under it a white Lambertian
// surface reflects exactly 1, the furnace test for energy conservation.
HdrImage makeWhiteFurnaceEnvironment();

struct NamedEnvironment
{
    std::string name;
    HdrImage image;
};

// The environments that need no file: "Studio" (makeNeutralEnvironment) and
// "White furnace".
Vector<NamedEnvironment> builtInEnvironments();
} // namespace EACPModels
