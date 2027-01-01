#pragma once

#include "Extras.h"

#include "../Common.h"

#include <string>

namespace EACPModels
{
enum class Interpolation
{
    Step,
    Linear,
    CubicSpline
};

enum class AnimationPath
{
    Translation,
    Rotation,
    Scale,
    Weights
};

struct AnimationSampler
{
    Interpolation interpolation = Interpolation::Linear;
    Vector<float> times;
    int components = 0;
    // Cubic keys store incoming tangent, value and outgoing tangent in order.
    Vector<float> values;
};

struct AnimationChannel
{
    int samplerIndex = -1;
    int nodeIndex = -1;
    AnimationPath path = AnimationPath::Translation;
};

struct Animation
{
    std::string name;
    Vector<AnimationChannel> channels;
    Vector<AnimationSampler> samplers;
    Extras extras;
};
} // namespace EACPModels
