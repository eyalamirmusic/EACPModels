#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace EACPModels
{
// A value from -1 to 1 that wanders along a line without a jump or a loop. It is
// worked out from the seed and the position alone, the same on every machine;
// another channel of the same seed wanders on its own.
class SmoothNoise
{
public:
    explicit SmoothNoise(std::uint64_t seed = 0, std::uint64_t channel = 0)
        : key(mixed(seed ^ mixed(channel)))
    {
    }

    // Always on its way from one value to the next, which are 1 apart.
    float at(double position) const
    {
        auto cell = std::floor(position);
        auto index = static_cast<std::int64_t>(cell);
        return between(index, index + 1, static_cast<float>(position - cell));
    }

    // Stays at a value and then moves to the next, over `moving` of the way, up to
    // shortestStay. The moves start 1 apart on average, at irregular intervals.
    float stayingAt(double position, float moving) const
    {
        return during(moveAt(position, moving));
    }

    // The move to a value, and how much of it is done.
    struct Move
    {
        std::int64_t to = 0;
        float share = 0.f;
    };

    // The last move of stayingAt. Given to during() of several channels, it moves
    // them together.
    Move moveAt(double position, float moving) const
    {
        auto index = static_cast<std::int64_t>(std::floor(position)) + 1;
        while (startOfMove(index) > position)
            --index;

        auto moved = static_cast<float>(position - startOfMove(index))
                     / std::clamp(moving, 1e-3f, shortestStay);
        return {index, std::min(moved, 1.f)};
    }

    float during(const Move& move) const
    {
        return between(move.to - 1, move.to, move.share);
    }

    // One of the values, any of them as likely as another.
    float valueAt(std::int64_t index) const { return valueOf(index); }

    static constexpr auto shortestStay = 0.4f;

private:
    static constexpr std::uint64_t mixed(std::uint64_t value)
    {
        value += 0x9e3779b97f4a7c15ull;
        value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
        value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
        return value ^ (value >> 31);
    }

    float valueOf(std::int64_t index, std::uint64_t salt = 0) const
    {
        auto bits = mixed(key ^ mixed(static_cast<std::uint64_t>(index)) ^ salt);
        return static_cast<float>(bits >> 40) / 8388607.5f - 1.f;
    }

    double startOfMove(std::int64_t index) const
    {
        constexpr auto jitter = 0.5f * (1.f - shortestStay);
        return static_cast<double>(index) + jitter * valueOf(index, 1);
    }

    float between(std::int64_t from, std::int64_t to, float share) const
    {
        auto eased =
            share * share * share * (10.f - 15.f * share + 6.f * share * share);
        return std::lerp(valueOf(from), valueOf(to), eased);
    }

    std::uint64_t key = 0;
};
} // namespace EACPModels
