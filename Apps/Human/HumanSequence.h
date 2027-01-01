#pragma once

#include <EACPModels/EACPModels.h>

#include <optional>
#include <string_view>

namespace HumanDemo
{
using namespace EACPModels;

enum class Shot
{
    Body,
    Portrait,
    ThreeQuarter,
    Feet
};

struct GazeTarget
{
    enum class Kind
    {
        Around,
        Camera,
        Place
    };

    Kind kind = Kind::Around;
    // From the ground under the person, who faces +z, as the cue is given.
    Vec3 place {};
};

// What changes at a moment of the loop. Anything left out goes on as it was.
struct Cue
{
    float at = 0.f;
    std::string_view clip {};
    PlayOptions play {};
    std::optional<GazeTarget> gaze {};
    std::optional<HandShape> hands {};
    std::optional<Shot> shot {};
};

const Vector<Cue>& humanSequence();
float sequenceSeconds();

// Where the loop starts and, but for a few centimetres, ends. It starts anew from
// here under the cut from the last close-up.
Footing startingPlace();
} // namespace HumanDemo
