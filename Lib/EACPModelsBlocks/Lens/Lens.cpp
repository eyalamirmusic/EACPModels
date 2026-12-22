#include "Lens.h"

#include "../Program/ShaderHelpers.h"
#include "LensMaths.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto grainFramesPerSecond = 24.f;

Float2 inHalfDiagonals(LensUniforms& lens, const Float2& fromCentre)
{
    return fromCentre * lens.frame.zw();
}

Float2 bentUv(LensUniforms& lens, const Float2& uv)
{
    auto fromCentre = uv - 0.5f;
    auto across = inHalfDiagonals(lens, fromCentre);
    auto scale = LensMaths::barrelScale<Float>(dot(across, across), lens.optics.w());
    return select(lens.optics.w() > 0.f, fromCentre * scale + 0.5f, uv);
}
} // namespace

PackedLens
    packLens(const LensSettings& settings, int width, int height, float seconds)
{
    auto wide = static_cast<float>(std::max(width, 1));
    auto high = static_cast<float>(std::max(height, 1));
    auto halfDiagonal = 0.5f * std::sqrt(wide * wide + high * high);

    auto packed = PackedLens {};
    packed.frame = {
        1.f / wide, 1.f / high, wide / halfDiagonal, high / halfDiagonal};

    if (!settings.enabled)
        return packed;

    auto roundness = std::clamp(settings.vignetteRoundness, 0.f, 1.f);
    auto roundX = wide * wide / (wide * wide + high * high);
    auto acrossX = 0.5f + (roundX - 0.5f) * roundness;
    auto tangent = std::max(settings.vignette, 0.f);
    packed.optics = {tangent * tangent * acrossX,
                     tangent * tangent * (1.f - acrossX),
                     std::max(settings.chromaticAberration, 0.f) * high
                         / halfDiagonal,
                     std::max(settings.distortion, 0.f)};
    packed.film = {std::max(settings.grain, 0.f),
                   1.f / std::max(settings.grainSize, 1.f),
                   std::floor(std::max(seconds, 0.f) * grainFramesPerSecond),
                   0.f};
    return packed;
}

void LensUniforms::visit(ShaderVisitor& visitor)
{
    visitor("blocksLensFrame", frame);
    visitor("blocksLensOptics", optics);
    visitor("blocksLensFilm", film);
}

void LensUniforms::set(const PackedLens& lens)
{
    frame = lens.frame;
    optics = lens.optics;
    film = lens.film;
}

Float4 bendThroughLens(LensUniforms& lens, const Float4& fragmentCoordinate)
{
    auto texel = lens.frame.xy();
    auto pixel = fragmentCoordinate.xy();
    auto bent =
        select(lens.optics.w() > 0.f, bentUv(lens, pixel * texel) / texel, pixel);
    return float4(bent, fragmentCoordinate.z(), fragmentCoordinate.w());
}

Float3 loadThroughLens(ComposedProgram& program,
                       LensUniforms& lens,
                       Uniform<Texture2D>& scene,
                       const Float4& fragmentCoordinate)
{
    auto pixel = fragmentCoordinate.xy();
    auto seen = program.var(load(scene, toInt(pixel), 0).xyz());

    program.ifThen(
        lens.optics.z() + lens.optics.w() > 0.f,
        [&]
        {
            auto uv = bentUv(lens, pixel * lens.frame.xy());
            auto fromCentre = uv - 0.5f;
            auto across = inHalfDiagonals(lens, fromCentre);
            auto parting =
                fromCentre * (sqrt(dot(across, across)) * lens.optics.z());

            auto tapped = [&](int tap)
            {
                auto weights = LensMaths::aberrationWeights(tap);
                auto at = uv + parting * LensMaths::aberrationTapAt(tap);
                return sampleLevel(scene, at, 0.f).xyz()
                       * float3(program.constant(weights.x), weights.y, weights.z);
            };

            auto sum = tapped(0);

            for (int tap = 1; tap < LensMaths::aberrationTaps; ++tap)
                sum = sum + tapped(tap);

            seen = sum;
        });

    return seen.get();
}

Float3 applyVignette(LensUniforms& lens,
                     const Float3& colour,
                     const Float4& fragmentCoordinate)
{
    auto across = fragmentCoordinate.xy() * lens.frame.xy() * 2.f - 1.f;
    auto tangentSquared = dot(across * across, lens.optics.xy());
    return colour * LensMaths::naturalFalloff<Float>(tangentSquared);
}

Float3 applyGrain(ComposedProgram& program,
                  LensUniforms& lens,
                  const Float3& colour,
                  const Float4& fragmentCoordinate)
{
    auto shown = program.var(colour);

    program.ifThen(
        lens.film.x() > 0.f,
        [&]
        {
            auto cell = fragmentCoordinate.xy() * lens.film.y() + 0.5f;
            auto corner = floor(cell);
            auto between = cell - corner;
            auto x = ParticleMotion::cycleBits(corner.x());
            auto y = ParticleMotion::cycleBits(corner.y());
            auto frame = ParticleMotion::cycleBits(lens.film.z());

            auto grainIn = [&](unsigned right, unsigned down)
            {
                return LensMaths::grainInCell<Float, UInt>(
                    x + right, y + down, frame);
            };
            auto noise = mix(mix(grainIn(0u, 0u), grainIn(1u, 0u), between.x()),
                             mix(grainIn(0u, 1u), grainIn(1u, 1u), between.x()),
                             between.y());

            auto luminance = clamp(luminanceOf(colour), 0.f, 1.f);
            auto amount = lens.film.x() * LensMaths::grainWeight<Float>(luminance);
            auto stepOf = [&](const Float& channel)
            {
                return LensMaths::grainStep<Float>(clamp(channel, 0.f, 1.f), amount);
            };
            auto step =
                float3(stepOf(colour.x()), stepOf(colour.y()), stepOf(colour.z()));
            shown = colour + step * noise;
        });

    return shown.get();
}

float vignetteAt(const PackedLens& lens, const Vec2& uv)
{
    auto x = uv.x * 2.f - 1.f;
    auto y = uv.y * 2.f - 1.f;
    return LensMaths::naturalFalloff<float>(x * x * lens.optics.x
                                            + y * y * lens.optics.y);
}

Vec2 aberrationAt(const PackedLens& lens, const Vec2& uv)
{
    auto x = uv.x - 0.5f;
    auto y = uv.y - 0.5f;
    auto distance = std::hypot(x * lens.frame.z, y * lens.frame.w);
    auto parting = distance * lens.optics.z;
    return {x * parting, y * parting};
}

Vec3 grainedColour(const PackedLens& lens, const Vec3& colour, int x, int y)
{
    auto cellX = (static_cast<float>(x) + 0.5f) * lens.film.y + 0.5f;
    auto cellY = (static_cast<float>(y) + 0.5f) * lens.film.y + 0.5f;
    auto column = std::floor(cellX);
    auto row = std::floor(cellY);

    auto grainIn = [&](std::uint32_t right, std::uint32_t down)
    {
        return LensMaths::grainInCell<float, std::uint32_t>(
            ParticleMotion::cycleBits(column) + right,
            ParticleMotion::cycleBits(row) + down,
            ParticleMotion::cycleBits(lens.film.z));
    };
    auto noise = std::lerp(std::lerp(grainIn(0, 0), grainIn(1, 0), cellX - column),
                           std::lerp(grainIn(0, 1), grainIn(1, 1), cellX - column),
                           cellY - row);

    auto luminance = colour.x * 0.2126f + colour.y * 0.7152f + colour.z * 0.0722f;
    auto amount =
        lens.film.x * LensMaths::grainWeight<float>(std::clamp(luminance, 0.f, 1.f));
    auto grained = [&](float channel)
    {
        auto held = std::clamp(channel, 0.f, 1.f);
        return channel + LensMaths::grainStep<float>(held, amount) * noise;
    };
    return {grained(colour.x), grained(colour.y), grained(colour.z)};
}
} // namespace EACPModels::Blocks
