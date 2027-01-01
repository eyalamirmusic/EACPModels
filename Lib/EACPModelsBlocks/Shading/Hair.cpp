#include "Hair.h"

#include "../Trace/TraceSampling.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
// Schlick's F0 for hair's index of refraction, 1.55.
constexpr auto hairReflectance = 0.0465f;
constexpr auto smallestHairCosine = 1e-4f;
constexpr auto narrowestHairHalfCosine = 0.01f;
constexpr auto darkestHairColour = 1e-20f;
constexpr auto darkestHairLuminance = 1e-4f;
constexpr auto inverseRootTwoPi = 0.39894228f;
constexpr auto rootTwo = 1.41421356f;

constexpr auto smallestHashedPixel = 1e-6f;
constexpr auto largestHashedPixel = 1e6f;
constexpr auto furthestHashCell = 1e9f;
constexpr auto smallestAlphaThreshold = 1e-6f;
constexpr auto goldenFraction = 0.61803399f;
constexpr auto thresholdFrames = 1024u;
constexpr auto layersPerLogDistance = 100.f;

// Each term once for float and GPU::Float: the unqualified calls find the
// standard functions for one and the shader's for the other.
template <typename Scalar>
Scalar clampedHairTerm(const Scalar& value, float low, float high)
{
    using std::max;
    using std::min;
    return min(max(value, low), high);
}

template <typename Scalar>
Scalar hairCosine(const Scalar& sine)
{
    using std::max;
    using std::sqrt;
    return sqrt(max(1.f - sine * sine, 0.f));
}

template <typename Scalar>
HairAngleTerms<Scalar> hairAnglesOf(const Scalar& tangentDotLight,
                                    const Scalar& tangentDotView,
                                    const Scalar& viewDotLight)
{
    using std::max;

    auto sinLight = clampedHairTerm(tangentDotLight, -1.f, 1.f);
    auto sinView = clampedHairTerm(tangentDotView, -1.f, 1.f);
    auto across = max(hairCosine<Scalar>(sinLight) * hairCosine<Scalar>(sinView),
                      smallestHairCosine);
    auto cosAround = (viewDotLight - sinLight * sinView) / across;
    return {sinLight, sinView, clampedHairTerm<Scalar>(cosAround, -1.f, 1.f)};
}

template <typename Scalar>
Scalar hairFresnel(const Scalar& cosine)
{
    auto away = 1.f - clampedHairTerm(cosine, 0.f, 1.f);
    auto awaySquared = away * away;
    return hairReflectance
           + (1.f - hairReflectance) * awaySquared * awaySquared * away;
}

// The spread along the strand, around where the sines of both angles add up to
// the lobe's shift.
template <typename Scalar>
Scalar hairLongitudinal(const Scalar& offset, const Scalar& width)
{
    using std::exp;

    auto widths = offset / width;
    return exp(widths * widths * -0.5f) * inverseRootTwoPi / width;
}

// A path's light: strength times the hair's colour to the power of depth.
template <typename Scalar>
struct HairPath final
{
    Scalar strength;
    Scalar depth;
};

template <typename Scalar>
struct HairStrand final
{
    HairStrand(const HairAngleTerms<Scalar>& angles,
               const Scalar& roughnessToUse,
               const Scalar& tiltToUse)
        : around(angles.cosAround)
        , cosView(hairCosine(angles.sinView))
        , sinView(angles.sinView)
        , tilt(tiltToUse)
        , sines(angles.sinLight + angles.sinView)
        , variance(varianceOf(roughnessToUse))
        , halfAround(halfCosine(around))
        , halfBetween(halfCosine(angles.sinLight * angles.sinView
                                 + hairCosine(angles.sinLight) * cosView * around))
        , cosDifference(halfDifference(hairCosine(angles.sinLight) * cosView
                                       + angles.sinLight * angles.sinView))
    {
    }

    static Scalar varianceOf(const Scalar& roughness)
    {
        auto kept = clampedHairTerm(roughness, hairMinimumRoughness, 1.f);
        return kept * kept;
    }

    static Scalar halfCosine(const Scalar& cosine)
    {
        using std::sqrt;
        return sqrt(clampedHairTerm<Scalar>(cosine * 0.5f + 0.5f, 0.f, 1.f));
    }

    static Scalar halfDifference(const Scalar& cosine)
    {
        using std::max;
        return max(halfCosine(cosine), smallestHairCosine);
    }

    // d'Eon's shift and width for R, which depend on the angle around.
    Scalar reflected() const
    {
        using std::cos;
        using std::max;
        using std::sin;

        auto sine = sin(tilt);
        auto shift =
            sine * -2.f * (cos(tilt) * halfAround * cosView - sine * sinView);
        auto width = variance * rootTwo * max(halfAround, narrowestHairHalfCosine);
        return hairLongitudinal<Scalar>(sines - shift, width) * halfAround * 0.25f
               * hairFresnel<Scalar>(halfBetween);
    }

    HairPath<Scalar> transmitted() const
    {
        using std::exp;
        using std::sqrt;

        auto inverseIndex =
            cosDifference / (cosDifference * cosDifference * 0.36f + 1.19f);
        auto offset = clampedHairTerm<Scalar>(
            (inverseIndex * (0.6f - around * 0.8f) + 1.f) * halfAround, 0.f, 1.f);
        auto offsetSquared = offset * offset;
        auto entering =
            1.f - hairFresnel<Scalar>(cosDifference * sqrt(1.f - offsetSquared));
        auto spread = exp(around * -3.65f - 3.98f);
        auto depth = sqrt(1.f - offsetSquared * inverseIndex * inverseIndex) * 0.5f
                     / cosDifference;
        return {hairLongitudinal<Scalar>(sines - tilt, variance * 0.5f) * entering
                    * entering * spread,
                depth};
    }

    HairPath<Scalar> internal() const
    {
        using std::exp;

        auto fresnel = hairFresnel<Scalar>(cosDifference * 0.5f);
        auto entering = 1.f - fresnel;
        auto spread = exp(around * 17.f - 16.78f);
        return {hairLongitudinal<Scalar>(sines - tilt * 4.f, variance * 2.f)
                    * entering * entering * fresnel * spread,
                0.8f / cosDifference};
    }

    Scalar around;
    Scalar cosView;
    Scalar sinView;
    Scalar tilt;
    Scalar sines;
    Scalar variance;
    Scalar halfAround;
    Scalar halfBetween;
    Scalar cosDifference;
};

HairStrand<float> hairStrand(const HairSurface& surface, const HairAngles& angles)
{
    return {angles, surface.roughness, surface.cuticleShift};
}

HairStrand<GPU::Float> hairStrand(const HairSurfaceValues& surface,
                                  const HairAngleValues& angles)
{
    return {angles, surface.roughness, surface.cuticleShift};
}

template <typename Scalar>
Scalar tintedHairPath(const HairPath<Scalar>& path, const Scalar& channel)
{
    using std::pow;
    auto colour = clampedHairTerm(channel, darkestHairColour, 1.f);
    return path.strength * pow(colour, path.depth);
}

Vec3 tintedHair(const HairPath<float>& path, const Vec3& colour)
{
    return {tintedHairPath(path, colour.x),
            tintedHairPath(path, colour.y),
            tintedHairPath(path, colour.z)};
}

GPU::Float3 tintedHair(const HairPath<GPU::Float>& path, const GPU::Float3& colour)
{
    return GPU::float3(tintedHairPath<GPU::Float>(path, colour.x()),
                       tintedHairPath<GPU::Float>(path, colour.y()),
                       tintedHairPath<GPU::Float>(path, colour.z()));
}

template <typename Scalar>
struct HairScatter final
{
    HairScatter(const HairAngleTerms<Scalar>& angles,
                const Scalar& luminanceToUse,
                const Scalar& shadow)
        : wrapped((hairCosine(angles.sinLight) * angles.cosAround + 1.f)
                  * (0.25f / eacp::Maths::pi))
        , luminance(clampedHairTerm(luminanceToUse, darkestHairLuminance, 1.f))
        , depth(1.f - clampedHairTerm(shadow, 0.f, 1.f))
    {
    }

    Scalar tinted(const Scalar& channel) const
    {
        using std::pow;
        using std::sqrt;
        auto colour = clampedHairTerm(channel, darkestHairColour, 1.f);
        return sqrt(colour) * wrapped * pow(colour / luminance, depth);
    }

    Scalar wrapped;
    Scalar luminance;
    Scalar depth;
};

template <typename Scalar>
Scalar hairLuminance(const Scalar& red, const Scalar& green, const Scalar& blue)
{
    return red * 0.2126f + green * 0.7152f + blue * 0.0722f;
}

// Which two of the noise's sizes, each twice the last, a pixel falls between.
template <typename Scalar>
struct HashedGrain final
{
    Scalar level;
    Scalar between;
    Scalar cellsPerUnit;
};

template <typename Scalar>
HashedGrain<Scalar> hashedGrain(const Scalar& pixelSize)
{
    using std::exp2;
    using std::floor;
    using std::log2;

    Scalar exact =
        -log2(clampedHairTerm(pixelSize, smallestHashedPixel, largestHashedPixel));
    Scalar level = floor(exact);
    return {level, exact - level, exp2(level)};
}

std::uint32_t hashedCell(float value)
{
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value));
}

GPU::UInt hashedCell(const GPU::Float& value)
{
    return GPU::toUInt(GPU::toInt(value));
}

template <typename Scalar>
Scalar hashedNoise(const Scalar& x,
                   const Scalar& y,
                   const Scalar& z,
                   const Scalar& cellsPerUnit,
                   const Scalar& level)
{
    using std::floor;

    auto cellOf = [&](const Scalar& position)
    {
        return hashedCell(clampedHairTerm<Scalar>(
            floor(position * cellsPerUnit), -furthestHashCell, furthestHashCell));
    };

    auto seed = traceHash(hashedCell(level));
    seed = traceHash(seed + cellOf(x));
    seed = traceHash(seed + cellOf(y));
    return traceUnitFloat(traceHash(seed + cellOf(z)));
}

float chosenThreshold(bool first, float whenFirst, float otherwise)
{
    return first ? whenFirst : otherwise;
}

GPU::Float chosenThreshold(const GPU::Bool& first,
                           const GPU::Float& whenFirst,
                           const GPU::Float& otherwise)
{
    return GPU::select(first, whenFirst, otherwise);
}

// Blending two uniform numbers favours the middle; their blend's own cumulative
// distribution makes it uniform again.
template <typename Scalar>
Scalar evenedBlend(const Scalar& first, const Scalar& second, const Scalar& between)
{
    using std::abs;

    Scalar blend = first * (1.f - between) + second * between;
    Scalar narrow = clampedHairTerm<Scalar>(0.5f - abs(between - 0.5f), 1e-5f, 0.5f);
    auto wide = 1.f - narrow;
    auto corner = narrow * wide * 2.f;
    auto above = 1.f - blend;

    Scalar low = blend * blend / corner;
    Scalar middle = (blend - narrow * 0.5f) / wide;
    Scalar high = 1.f - above * above / corner;
    return chosenThreshold(
        blend < narrow, low, chosenThreshold(blend < wide, middle, high));
}

template <typename Scalar>
Scalar hairAlphaThresholdOf(const Scalar& x,
                            const Scalar& y,
                            const Scalar& z,
                            const Scalar& pixelSize,
                            const Scalar& frame)
{
    using std::floor;
    using std::max;

    auto grain = hashedGrain(pixelSize);
    auto coarse = hashedNoise<Scalar>(x, y, z, grain.cellsPerUnit, grain.level);
    auto fine =
        hashedNoise<Scalar>(x, y, z, grain.cellsPerUnit * 2.f, grain.level + 1.f);

    Scalar moved =
        evenedBlend<Scalar>(coarse, fine, grain.between) + frame * goldenFraction;
    return max(moved - floor(moved), smallestAlphaThreshold);
}

// By the distance's logarithm, a pixel of a slanted card moves the threshold by
// as little far away as near by: a twentieth or so, where cards 2 mm apart on a
// head a metre away are a fifth apart.
template <typename Scalar>
Scalar hairResolvedAlphaThresholdOf(const Scalar& x,
                                    const Scalar& y,
                                    const Scalar& distance,
                                    const Scalar& frame)
{
    using std::floor;
    using std::log;
    using std::max;

    auto fraction = [](const Scalar& value) { return value - floor(value); };
    Scalar ramp = fraction(x * 0.06711056f + y * 0.00583715f) * 52.9829189f;
    Scalar layer = log(max(distance, smallestHashedPixel)) * layersPerLogDistance;
    Scalar moved =
        fraction(ramp) + fraction(layer) + fraction(frame * goldenFraction);
    return max(fraction(moved), smallestAlphaThreshold);
}
} // namespace

HairAngles hairAngles(const Vec3& tangent, const Vec3& view, const Vec3& light)
{
    using eacp::Maths::dot;
    return hairAnglesOf(dot(tangent, light), dot(tangent, view), dot(view, light));
}

HairAngleValues hairAngles(const GPU::Float3& tangent,
                           const GPU::Float3& view,
                           const GPU::Float3& light)
{
    using GPU::dot;
    return hairAnglesOf<GPU::Float>(
        dot(tangent, light), dot(tangent, view), dot(view, light));
}

HairLobes hairLobes(const HairSurface& surface, const HairAngles& angles)
{
    auto strand = hairStrand(surface, angles);
    return {strand.reflected(),
            tintedHair(strand.transmitted(), surface.colour),
            tintedHair(strand.internal(), surface.colour)};
}

HairLobeValues hairLobes(const HairSurfaceValues& surface,
                         const HairAngleValues& angles)
{
    auto strand = hairStrand(surface, angles);
    return {strand.reflected(),
            tintedHair(strand.transmitted(), surface.colour),
            tintedHair(strand.internal(), surface.colour)};
}

Vec3 hairSpecular(const HairSurface& surface,
                  const HairAngles& angles,
                  HairLobeSet lobes)
{
    auto strand = hairStrand(surface, angles);
    auto reflected = strand.reflected();
    auto result = Vec3 {reflected, reflected, reflected}
                  + tintedHair(strand.transmitted(), surface.colour);

    if (lobes == HairLobeSet::WithoutTrt)
        return result;

    return result + tintedHair(strand.internal(), surface.colour);
}

GPU::Float3 hairSpecular(const HairSurfaceValues& surface,
                         const HairAngleValues& angles,
                         HairLobeSet lobes)
{
    auto strand = hairStrand(surface, angles);
    auto reflected = strand.reflected();
    GPU::Float3 result = GPU::float3(reflected, reflected, reflected)
                         + tintedHair(strand.transmitted(), surface.colour);

    if (lobes == HairLobeSet::WithoutTrt)
        return result;

    return result + tintedHair(strand.internal(), surface.colour);
}

Vec3 hairScattering(const Vec3& colour, const HairAngles& angles, float shadow)
{
    auto luminance = hairLuminance(colour.x, colour.y, colour.z);
    auto scatter = HairScatter<float> {angles, luminance, shadow};
    return {scatter.tinted(colour.x),
            scatter.tinted(colour.y),
            scatter.tinted(colour.z)};
}

GPU::Float3 hairScattering(const GPU::Float3& colour,
                           const HairAngleValues& angles,
                           const GPU::Float& shadow)
{
    auto luminance = hairLuminance<GPU::Float>(colour.x(), colour.y(), colour.z());
    auto scatter = HairScatter<GPU::Float> {angles, luminance, shadow};
    return GPU::float3(scatter.tinted(colour.x()),
                       scatter.tinted(colour.y()),
                       scatter.tinted(colour.z()));
}

float hairAlphaThreshold(const Vec3& objectPosition,
                         float pixelSize,
                         std::uint32_t frame)
{
    return hairAlphaThresholdOf(objectPosition.x,
                                objectPosition.y,
                                objectPosition.z,
                                pixelSize,
                                static_cast<float>(frame % thresholdFrames));
}

GPU::Float hairAlphaThreshold(const GPU::Float3& objectPosition,
                              const GPU::Float& pixelSize,
                              const GPU::UInt& frame)
{
    return hairAlphaThresholdOf<GPU::Float>(objectPosition.x(),
                                            objectPosition.y(),
                                            objectPosition.z(),
                                            pixelSize,
                                            GPU::toFloat(frame % thresholdFrames));
}

float hairResolvedAlphaThreshold(const Vec2& pixel,
                                 float distance,
                                 std::uint32_t frame)
{
    return hairResolvedAlphaThresholdOf(
        pixel.x, pixel.y, distance, static_cast<float>(frame % thresholdFrames));
}

GPU::Float hairResolvedAlphaThreshold(const GPU::Float2& pixel,
                                      const GPU::Float& distance,
                                      const GPU::UInt& frame)
{
    return hairResolvedAlphaThresholdOf<GPU::Float>(
        pixel.x(), pixel.y(), distance, GPU::toFloat(frame % thresholdFrames));
}

GPU::Float hairPixelSize(const GPU::Float3& objectPosition)
{
    using namespace eacp::GPU;
    return max(length(dfdx(objectPosition)), length(dfdy(objectPosition)));
}
} // namespace EACPModels::Blocks
