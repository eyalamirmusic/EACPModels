#pragma once

#include <EACPModelsBlocks/Shading/Eye.h>
#include <eacp/GPU/GPU.h>

// How PbrShader looks through an eye's cornea, the clearcoat, at the iris and
// the white under it. Header-only, for the shader tool.
namespace EACPModels::Render::EyeShading
{
using namespace eacp::GPU;

// Where the iris gives way to the white, in iris radii.
inline constexpr auto irisFadeStart = 0.94f;
inline constexpr auto irisFadeEnd = 1.06f;

// How far the iris's dish leans towards its centre at its edge.
inline constexpr auto irisHollow = 0.25f;

// What the white reflects by itself, of a surface in air: both it and the iris
// lie in fluid, and the iris reflects nothing.
inline constexpr auto whiteReflection = 0.2f;

// How far light spreads past the terminator in the white, red the most.
inline constexpr auto whiteWrapRed = 0.3f;
inline constexpr auto whiteWrapGreen = 0.18f;
inline constexpr auto whiteWrapBlue = 0.14f;

// Over which cosine of the eyeball to the light it fades out, so that the
// ball's own shadow finds nothing left to cut off.
inline constexpr auto grazingLightEnd = 0.2f;

// The eye's tangent frame: z the way it looks, x along +u, y along +v.
struct Frame
{
    Float3 x;
    Float3 y;
    Float3 z;

    Float3 toLocal(const Float3& direction) const
    {
        return float3(dot(direction, x), dot(direction, y), dot(direction, z));
    }

    Float3 toWorld(const Float2& across) const
    {
        return x * across.x() + y * across.y();
    }
};

// From the surface's frame at a point whose normal leans away from the iris's
// centre by `tiltSine` (eyeTilts), turned back by as much. vGradient is how the
// texture coordinate's v grows in the world: meshes differ in which way along
// it their bitangents point.
inline Frame frameAt(const Float3& normal,
                     const Float3& tangent,
                     const Float3& vGradient,
                     const Float2& fromCentre,
                     const Float& tiltSine)
{
    auto along = normalize(tangent - normal * dot(normal, tangent));
    auto side = cross(normal, along);
    auto across = select(dot(side, vGradient) < 0.f, -side, side);

    auto reach = max(length(fromCentre), 1e-6f);
    auto outwards = (along * fromCentre.x() + across * fromCentre.y()) / reach;
    auto sine = clamp(tiltSine, 0.f, 1.f);
    auto axis = normalize(normal * sqrt(1.f - sine * sine) - outwards * sine);

    auto halfway = normal + axis;
    auto share = 1.f / max(1.f + dot(normal, axis), 1e-3f);
    auto turned = [&](const Float3& direction)
    { return direction - halfway * (dot(direction, axis) * share); };

    return {turned(along), turned(across), axis};
}

inline Float irisShare(const Float& distanceInRadii)
{
    return 1.f - smoothstep(irisFadeStart, irisFadeEnd, distanceInRadii);
}

// Flat but for a slight dish. `place` is from the iris's centre, in its radii.
inline Float3 irisNormal(const Frame& frame, const Float2& place)
{
    auto held = place / max(length(place), 1.f);
    return normalize(frame.z - frame.toWorld(held) * irisHollow);
}

// The clamped cosine, spread past the terminator by the white's wrap.
inline Float3 softenedCosine(const Float& cosine, const Float& ofIris)
{
    auto spread = [&](float whiteWrap)
    {
        auto wrap = (1.f - ofIris) * whiteWrap;
        return max(cosine + wrap, 0.f) / (1.f + wrap);
    };
    return float3(
        spread(whiteWrapRed), spread(whiteWrapGreen), spread(whiteWrapBlue));
}
} // namespace EACPModels::Render::EyeShading
