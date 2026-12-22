#pragma once

#include "../Program/ComposedProgram.h"

#include <algorithm>
#include <cmath>

// Wind through plants: a slow lean downwind that gusts travel across, and the
// quick flutter of each leaf. A vertex says how far it may move (its sway, 0
// where it is rooted, 1 the whole of Wind::reach) and where in the cycle it
// does (its phase, the same over one leaf). Every pass that draws a plant has
// to move it by the same shift, or its shadow and its motion come apart from
// it: the same function serves the shaders and the CPU.
namespace EACPModels::Blocks
{
struct Wind
{
    bool enabled = false;

    // Where it blows to, along x and z.
    Vec2 heading {1.f, 0.f};

    // 0 still to 1 a gale; above it, wilder than nature.
    float strength = 0.5f;

    // How much of it comes in gusts, 0 for a steady wind to 1.
    float gusts = 0.6f;

    // How far, in world units, a sway of 1 moves in a gale.
    float reach = 0.3f;
};

// The wind at one frame: how far a sway of 1 moves, and when.
struct WindMoment
{
    float push = 0.f;
    float seconds = 0.f;
};

inline WindMoment windMomentAt(const Wind& wind, float timeSeconds)
{
    if (!wind.enabled)
        return {};

    return {std::max(wind.strength, 0.f) * wind.reach, timeSeconds};
}

inline Vec2 windHeading(const Wind& wind)
{
    auto length = std::hypot(wind.heading.x, wind.heading.y);
    return length > 0.f ? Vec2 {wind.heading.x / length, wind.heading.y / length}
                        : Vec2 {1.f, 0.f};
}

template <typename Scalar>
struct WindShift
{
    Scalar x, y, z;
};

// How far the wind moves a vertex that rests at (x, z) on a plant standing at
// (originX, originZ), in world units. Scalar is float or GPU::Float.
template <typename Scalar>
struct WindShiftInputs
{
    Scalar x, z;
    Scalar originX, originZ;
    Scalar sway, phase;
    Scalar headingX, headingZ, gusts;
    Scalar push, seconds;
};

template <typename Scalar>
WindShift<Scalar> windShift(const WindShiftInputs<Scalar>& in)
{
    using std::floor;
    using std::sin;

    constexpr auto turn = 6.2831853f;
    const auto& t = in.seconds;

    auto along = in.x * in.headingX + in.z * in.headingZ;
    auto across = in.z * in.headingX - in.x * in.headingZ;

    // Gusts some eleven metres apart, running downwind at three a second.
    auto travel = along * 0.55f - t * 1.9f;
    auto front = sin(travel + sin(across * 0.23f + t * 0.31f) * 1.3f);
    auto eddy = sin(travel * 2.7f + across * 0.4f + 1.7f);
    auto gusting = (front * 0.33f + eddy * 0.17f + 0.5f) * 1.6f;
    auto blowing = gusting * in.gusts + (in.gusts * -1.f + 1.f);

    // Plants sway each in their own time, the leaves of one nearly together,
    // so that they stay on their stems.
    auto place = in.originX * 0.731f + in.originZ * 1.137f;
    auto stand = (place - floor(place)) * turn + in.phase * 0.8f;
    auto lean = blowing * 0.55f + sin(t * 1.15f + stand) * (blowing * 0.16f + 0.1f);
    auto roll = sin(t * 0.83f + stand * 1.7f) * 0.2f;

    auto rate = in.phase * 3.f + 5.5f;
    auto beat = t * rate + in.phase * 37.f + stand;
    auto flutter = sin(beat) * blowing * 0.14f;
    auto twist = sin(beat * 1.31f + 2.f) * blowing * 0.1f;

    auto downwind = lean + flutter * 0.4f;
    auto sideways = roll + twist;
    auto rise = flutter - lean * lean * 0.3f;
    auto reach = in.sway * in.push;

    return {(in.headingX * downwind - in.headingZ * sideways) * reach,
            rise * reach,
            (in.headingZ * downwind + in.headingX * sideways) * reach};
}

// The uniforms' values: the heading in x and y and the share that gusts in z,
// then this frame's push and time and the last one's. All zero moments move
// nothing.
struct WindValues
{
    Vec4 air {1.f, 0.f, 0.f, 0.f};
    Vec4 moments;
};

inline WindValues
    windValues(const Wind& wind, const WindMoment& now, const WindMoment& before)
{
    auto heading = windHeading(wind);
    return {{heading.x, heading.y, wind.gusts, 0.f},
            {now.push, now.seconds, before.push, before.seconds}};
}

// No vertex moves further than this from where it rests, in world units: what
// culling leaves around a plant.
inline float longestWindShift(const WindValues& values)
{
    constexpr auto longestPerPush = 1.6f;
    return longestPerPush * std::max(values.moments.x, 0.f);
}

struct WindUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksWindAir", air);
        visitor("blocksWindMoments", moments);
    }

    void set(const WindValues& values)
    {
        air = values.air;
        moments = values.moments;
    }

    GPU::Float3 now(const GPU::Float3& world,
                    const GPU::Float3& origin,
                    const GPU::Float2& swayAndPhase) const
    {
        return shiftAt(world, origin, swayAndPhase, moments.x(), moments.y());
    }

    // Where it stood in the frame before this one.
    GPU::Float3 before(const GPU::Float3& world,
                       const GPU::Float3& origin,
                       const GPU::Float2& swayAndPhase) const
    {
        return shiftAt(world, origin, swayAndPhase, moments.z(), moments.w());
    }

    GPU::Uniform<GPU::Float4> air;
    GPU::Uniform<GPU::Float4> moments;

private:
    GPU::Float3 shiftAt(const GPU::Float3& world,
                        const GPU::Float3& origin,
                        const GPU::Float2& swayAndPhase,
                        const GPU::Float& push,
                        const GPU::Float& seconds) const
    {
        auto shift = windShift<GPU::Float>({world.x(),
                                            world.z(),
                                            origin.x(),
                                            origin.z(),
                                            swayAndPhase.x(),
                                            swayAndPhase.y(),
                                            air.x(),
                                            air.y(),
                                            air.z(),
                                            push,
                                            seconds});
        return GPU::float3(shift.x, shift.y, shift.z);
    }
};
} // namespace EACPModels::Blocks
