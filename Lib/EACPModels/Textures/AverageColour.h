#pragma once

#include "../Model/Texture.h"

namespace EACPModels
{
enum class ColourEncoding
{
    Srgb,
    Linear
};

// A picture's mean colour in linear light: over every texel, and weighted by
// alpha, for a material that shows only what its alpha keeps.
struct AverageColour
{
    Vec3 all {1.f, 1.f, 1.f};
    Vec3 visible {1.f, 1.f, 1.f};
    float alpha = 1.f;
};

// A compressed picture is averaged over a small level of its chain. White for
// an image without pixels; visible is all where every texel is transparent.
AverageColour averageColourOf(const ImageData& image, ColourEncoding encoding);
} // namespace EACPModels
