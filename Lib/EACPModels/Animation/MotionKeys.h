#pragma once

#include "../Common.h"

#include <array>
#include <functional>

namespace EACPModels
{
// How motion passes through a key.
struct KeyPassage
{
    double time = 0.0;
    // 0 comes to rest at the key, 1 carries on through it.
    float flow = 0.f;
    // Above 0 it arrives at this many times the average speed from the key
    // before and stops dead, as a blow that lands.
    float strike = 0.f;
};

// The keys around a moment and how much of each: the weights add up to 1.
struct KeyMix
{
    std::array<int, 4> keys {};
    std::array<float, 4> weights {};
};

// Times in rising order. Before the first and after the last key all is held.
KeyMix mixKeysAt(Span<const KeyPassage> passages, double time);

// Values at moments, joined by a smooth curve: anything with + and * float.
template <typename Value>
class MotionTrack
{
public:
    MotionTrack() = default;

    explicit MotionTrack(const Value& start) { add(0.0, start); }

    MotionTrack& add(double time, const Value& value, float flow = 0.f)
    {
        return add(KeyPassage {.time = time, .flow = flow}, value);
    }

    MotionTrack& strike(double time, const Value& value, float speed = 1.8f)
    {
        return add(KeyPassage {.time = time, .strike = speed}, value);
    }

    MotionTrack& add(const KeyPassage& passage, const Value& value)
    {
        passages.add(passage);
        values.add(value);
        return *this;
    }

    Value at(double time) const
    {
        if (values.empty())
            return {};

        auto mix = mixKeysAt({passages.data(), passages.size()}, time);
        auto result = values[mix.keys[0]] * mix.weights[0];

        for (int i = 1; i < 4; ++i)
            result = result + values[mix.keys[i]] * mix.weights[i];

        return result;
    }

private:
    Vector<KeyPassage> passages;
    Vector<Value> values;
};

// Where something thrown is, `into` seconds after it left `from`, so that it
// passes `to` after `seconds`.
Vec3 ballisticArc(const Vec3& from,
                  const Vec3& to,
                  float seconds,
                  float into,
                  float gravity = 9.81f);

// A soft weight hung from something that moves.
struct FollowThrough
{
    // Swings a second, and how soon they die: 1 never swings past.
    float frequency = 1.6f;
    float damping = 0.35f;
};

// How far the weight is from what it hangs from. It is worked out from where
// that was over the last swings, so any time can be asked for on its own.
Vec3 trailBehind(const std::function<Vec3(double)>& leader,
                 double time,
                 const FollowThrough& settings = {});
} // namespace EACPModels
