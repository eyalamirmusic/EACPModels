#include "WindWaves.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto windWaveGravity = 9.81f;
constexpr auto octaveRatio = 1.47f;
// Below 1 / octaveRatio each octave curves the surface less than the one before
// it, so the shortest waves cannot fold what is seen through them into rags.
constexpr auto octaveFade = 0.66f;
constexpr auto angularSpread = 1.25f;
constexpr auto crestPush = 0.35f;

// The root-mean-square of e^(sin x - 1) cos x.
constexpr auto crestSlopeRms = 0.36f;

struct Octave
{
    float turn;
    float number;
    float weight;
    float phase;
};

// The turns are spread by the golden ratio, so neighbouring octaves cross.
Octave octaveAt(int index)
{
    auto i = static_cast<float>(index);
    auto spread = std::fmod(0.5f + i * 0.61803399f, 1.f) * 2.f - 1.f;
    return {spread * angularSpread,
            std::pow(octaveRatio, i),
            std::pow(octaveFade, i),
            i * 2.399f};
}

float totalVariance()
{
    auto total = 0.f;

    for (int i = 0; i < windWaveOctaves; ++i)
        total += octaveAt(i).weight * octaveAt(i).weight;

    return total * crestSlopeRms * crestSlopeRms;
}
} // namespace

void WindWaveUniforms::set(const WindWaves& wind, float timeSeconds)
{
    auto length = std::sqrt(wind.direction.x * wind.direction.x
                            + wind.direction.y * wind.direction.y);
    auto unit = length > 1e-6f
                    ? Vec2 {wind.direction.x / length, wind.direction.y / length}
                    : Vec2 {1.f, 0.f};

    waves = Vec4 {std::max(wind.strength, 0.f),
                  6.2831853f / std::max(wind.longestWave, 1e-3f),
                  timeSeconds,
                  0.f};
    heading = Vec4 {unit.x, unit.y, 0.f, 0.f};
}

WindWaveSample WindWaveUniforms::sampleAt(const Float2& position,
                                          const Float2& across,
                                          const Float2& down) const
{
    auto scale = waves.x() / std::sqrt(totalVariance());
    auto at = position;
    auto slope = across * 0.f;
    auto lost = scale * 0.f;

    for (int i = 0; i < windWaveOctaves; ++i)
    {
        auto octave = octaveAt(i);
        auto turnCos = std::cos(octave.turn);
        auto turnSin = std::sin(octave.turn);
        auto way = float2(heading.x() * turnCos - heading.y() * turnSin,
                          heading.x() * turnSin + heading.y() * turnCos);
        auto number = waves.y() * octave.number;
        auto running = sqrt(number * windWaveGravity) * waves.z();
        auto phase = dot(way, at) * number - running + octave.phase;

        auto perPixel = (abs(dot(way, across)) + abs(dot(way, down))) * number;
        auto drawn = 1.f - smoothstep(0.8f, 2.8f, perPixel);

        auto rise = exp(sin(phase) - 1.f) * cos(phase);
        auto amount = scale * octave.weight;
        slope = slope + way * (rise * amount * drawn);
        lost = lost + amount * amount * (1.f - drawn * drawn);
        at = at + way * (rise * crestPush / number);
    }

    return {slope, lost * (crestSlopeRms * crestSlopeRms)};
}

Float roughnessWithSlopes(const Float& perceptualRoughness,
                          const Float& slopeVariance)
{
    auto alpha = perceptualRoughness * perceptualRoughness;
    return clamp(sqrt(sqrt(alpha * alpha + 2.f * slopeVariance)), 0.f, 1.f);
}
} // namespace EACPModels::Blocks
