#include "CloudNoise.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto noiseSpread = 0.17f;

std::uint32_t latticeHash(int x, int y, int seed)
{
    auto value = static_cast<std::uint32_t>(x) * 0x8da6b343u
                 + static_cast<std::uint32_t>(y) * 0xd8163841u
                 + static_cast<std::uint32_t>(seed) * 0xcb1ab31fu;
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

float slopeToward(int cellX, int cellY, int period, int seed, float dx, float dy)
{
    auto wrapped = [period](int cell) { return (cell % period + period) % period; };
    auto turn =
        static_cast<float>(latticeHash(wrapped(cellX), wrapped(cellY), seed) >> 16)
        / 65536.f;
    auto angle = turn * eacp::Maths::twoPi;
    return std::cos(angle) * dx + std::sin(angle) * dy;
}

float tilingGradientNoise(float x, float y, int period, int seed)
{
    auto cellX = static_cast<int>(std::floor(x));
    auto cellY = static_cast<int>(std::floor(y));
    auto fx = x - static_cast<float>(cellX);
    auto fy = y - static_cast<float>(cellY);
    auto ease = [](float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); };
    auto corner = [&](int dx, int dy)
    {
        return slopeToward(cellX + dx,
                           cellY + dy,
                           period,
                           seed,
                           fx - static_cast<float>(dx),
                           fy - static_cast<float>(dy));
    };

    auto upper = std::lerp(corner(0, 0), corner(1, 0), ease(fx));
    auto lower = std::lerp(corner(0, 1), corner(1, 1), ease(fx));
    return std::lerp(upper, lower, ease(fy));
}

template <typename Shape>
float layered(const Vec2& uv, int basePeriod, int octaves, int seed, Shape shape)
{
    auto total = 0.f;
    auto amplitude = 1.f;
    auto period = basePeriod;

    for (int octave = 0; octave < octaves; ++octave)
    {
        auto scale = static_cast<float>(period);
        total += amplitude
                 * shape(tilingGradientNoise(
                     uv.x * scale, uv.y * scale, period, seed + octave));
        amplitude *= 0.5f;
        period *= 2;
    }

    return total;
}

void normaliseChannel(Vector<Vec2>& texels, float Vec2::* channel)
{
    auto sum = 0.0;
    auto squares = 0.0;

    for (const auto& texel: texels)
    {
        sum += texel.*channel;
        squares += static_cast<double>(texel.*channel) * (texel.*channel);
    }

    auto count = static_cast<double>(texels.size());
    auto mean = sum / count;
    auto deviation = std::sqrt(std::max(squares / count - mean * mean, 1e-12));

    for (auto& texel: texels)
    {
        auto centred = static_cast<float>((texel.*channel - mean) / deviation);
        texel.*channel = std::clamp(0.5f + centred * noiseSpread, 0.f, 1.f);
    }
}
} // namespace

const CloudNoise& CloudNoise::shared()
{
    static const auto noise = CloudNoise {};
    return noise;
}

CloudNoise::CloudNoise()
{
    texels.resize(size * size);

    auto plain = [](float value) { return value; };
    auto billowed = [](float value) { return -std::abs(value); };

    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            auto uv = Vec2 {(static_cast<float>(x) + 0.5f) / size,
                            (static_cast<float>(y) + 0.5f) / size};
            texels[y * size + x] = {layered(uv, 4, 5, 11, plain)
                                        + 0.35f * layered(uv, 5, 4, 41, billowed),
                                    layered(uv, 6, 5, 71, billowed)
                                        + 0.5f * layered(uv, 4, 5, 97, plain)};
        }

    normaliseChannel(texels, &Vec2::x);
    normaliseChannel(texels, &Vec2::y);
}

Vec2 CloudNoise::at(const Vec2& uv) const
{
    auto x = (uv.x - std::floor(uv.x)) * size - 0.5f;
    auto y = (uv.y - std::floor(uv.y)) * size - 0.5f;
    auto column = static_cast<int>(std::floor(x));
    auto row = static_cast<int>(std::floor(y));
    auto fx = x - static_cast<float>(column);
    auto fy = y - static_cast<float>(row);
    auto texel = [&](int dx, int dy) -> const Vec2&
    {
        return texels[((row + dy + size) % size) * size
                      + (column + dx + size) % size];
    };

    auto upper = texel(0, 0) * (1.f - fx) + texel(1, 0) * fx;
    auto lower = texel(0, 1) * (1.f - fx) + texel(1, 1) * fx;
    return upper * (1.f - fy) + lower * fy;
}

Vector<std::uint16_t> CloudNoise::halfTexels() const
{
    auto halves = Vector<std::uint16_t> {};
    halves.resize(texels.size() * 2);

    for (int i = 0; i < texels.size(); ++i)
    {
        halves[i * 2] = GPU::halfFromFloat(texels[i].x);
        halves[i * 2 + 1] = GPU::halfFromFloat(texels[i].y);
    }

    return halves;
}
} // namespace EACPModels::Blocks
