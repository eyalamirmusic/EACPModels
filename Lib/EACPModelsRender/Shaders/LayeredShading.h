#pragma once

#include <EACPModels/Lighting/ShadingTables.h>
#include <EACPModelsBlocks/Program/ComposedProgram.h>
#include <eacp/GPU/GPU.h>

#include <cmath>
#include <numbers>

// PbrShader's layered-material and area-light terms, as functions of shader
// values, following the Khronos glTF-Sample-Renderer where it has them.
// Header-only, for the shader tool. EACPModels' Lighting has the CPU
// references (AreaLights.h, SheenBrdf.h).
namespace EACPModels::Render::LayeredShading
{
using namespace eacp::GPU;

inline constexpr auto pi = std::numbers::pi_v<float>;

// KHR_materials_sheen's Charlie distribution, roughness perceptual.
inline Float charlieDistribution(const Float& nDotH, const Float& roughness)
{
    auto alpha = max(roughness * roughness, 1e-4f);
    auto inverse = 1.f / alpha;
    auto sinSquared = max(1.f - nDotH * nDotH, 0.f);
    return (inverse + 2.f) * pow(sinSquared, inverse * 0.5f) * (0.5f / pi);
}

// Ashikhmin's visibility, as sheenVisibility on the CPU.
inline Float sheenVisibility(const Float& nDotL, const Float& nDotV)
{
    return 0.25f / max(nDotL + nDotV - nDotL * nDotV, 1e-4f);
}

// KHR_materials_anisotropy's GGX, at and ab the alphas along the
// anisotropy's tangent and bitangent.
inline Float anisotropicDistribution(const Float& nDotH,
                                     const Float& tDotH,
                                     const Float& bDotH,
                                     const Float& at,
                                     const Float& ab)
{
    auto a2 = at * ab;
    auto f = float3(ab * tDotH, at * bDotH, a2 * nDotH);
    auto w2 = a2 / max(dot(f, f), 1e-12f);
    return a2 * w2 * w2 * (1.f / pi);
}

inline Float anisotropicVisibility(const Float& nDotL,
                                   const Float& nDotV,
                                   const Float& tDotV,
                                   const Float& bDotV,
                                   const Float& tDotL,
                                   const Float& bDotL,
                                   const Float& at,
                                   const Float& ab)
{
    auto ggxV = nDotL * length(float3(at * tDotV, ab * bDotV, nDotV));
    auto ggxL = nDotV * length(float3(at * tDotL, ab * bDotL, nDotL));
    return clamp(0.5f / max(ggxV + ggxL, 1e-8f), 0.f, 1.f);
}

namespace Detail
{
// Belcour and Barla's spectral sensitivity fit, as glTF-Sample-Renderer
// writes it, its Gaussians' amplitudes folded with sqrt(2 pi var) and the
// 1 / 1.0685e-7 normalisation on the CPU.
inline float sensitivityAmplitude(float value, float variance)
{
    return value * std::sqrt(2.f * pi * variance) / 1.0685e-7f;
}

inline Float3 sensitivity(Blocks::ComposedProgram& program,
                          const Float& opticalPath,
                          const Float3& shift)
{
    auto phase = opticalPath * (2.f * pi * 1e-9f);
    auto phaseSquared = phase * phase;
    auto amplitude =
        float3(program.constant(sensitivityAmplitude(5.4856e-13f, 4.3278e9f)),
               sensitivityAmplitude(4.4201e-13f, 9.3046e9f),
               sensitivityAmplitude(5.2481e-13f, 6.6121e9f));
    auto position = float3(program.constant(1.6810e6f), 1.7953e6f, 2.2084e6f);
    auto variance = float3(program.constant(4.3278e9f), 9.3046e9f, 6.6121e9f);
    auto xyz = amplitude * cos(position * phase + shift)
               * exp(variance * (phaseSquared * -1.f));
    auto extraX = sensitivityAmplitude(9.7470e-14f, 4.5282e9f)
                  * cos(phase * 2.2399e6f + shift.x())
                  * exp(phaseSquared * -4.5282e9f);
    auto x = xyz.x() + extraX;
    auto y = xyz.y();
    auto z = xyz.z();
    return float3(3.2404542f * x - 1.5371385f * y - 0.4985314f * z,
                  -0.9692660f * x + 1.8760108f * y + 0.0415560f * z,
                  0.0556434f * x - 0.2040259f * y + 1.0572252f * z);
}

inline Float iorToF0(const Float& transmitted, const Float& incident)
{
    auto ratio = (transmitted - incident) / (transmitted + incident);
    return ratio * ratio;
}

inline Float3 splat(const Float& value)
{
    return float3(value, value, value);
}

inline Float3 iorToF0(const Float3& transmitted, const Float& incident)
{
    auto ratio = (transmitted - splat(incident)) / (transmitted + splat(incident));
    return ratio * ratio;
}

inline Float schlick(const Float& f0, const Float& cosine)
{
    return f0 + (1.f - f0) * pow(max(1.f - cosine, 0.f), 5.f);
}

inline Float3 schlick(const Float3& f0, const Float& cosine)
{
    return f0 + (1.f - f0) * pow(max(1.f - cosine, 0.f), 5.f);
}
} // namespace Detail

// KHR_materials_iridescence: the reflectance of a thin film `thickness`
// nanometres thick and of index filmIor, in air, over a base reflecting
// baseF0, seen at cosTheta (Belcour and Barla, "A Practical Extension to
// Microfacet Theory for the Modeling of Varying Iridescence", 2017).
inline Float3 thinFilmFresnel(Blocks::ComposedProgram& program,
                              const Float& filmIor,
                              const Float& cosTheta,
                              const Float& thickness,
                              const Float3& baseF0)
{
    using namespace Detail;

    auto fade = clamp(thickness * (1.f / 0.03f), 0.f, 1.f);
    auto fadeIn = fade * fade * (3.f - fade * 2.f);
    auto ior = 1.f + (filmIor - 1.f) * fadeIn;

    auto sinSquared = (1.f - cosTheta * cosTheta) / (ior * ior);
    auto cosSquared = 1.f - sinSquared;
    auto totalReflection = cosSquared < 0.f;
    auto cosInFilm = sqrt(max(cosSquared, 0.f));

    auto r12 = schlick(iorToF0(ior, program.constant(1.f)), cosTheta);
    auto t121 = 1.f - r12;
    auto phi12 = select(ior < 1.f, program.constant(pi), program.constant(0.f));
    auto phi21 = pi - phi12;

    auto clampedF0 = sqrt(clamp(baseF0, 0.f, 0.9999f));
    auto baseIor = (1.f + clampedF0) / (1.f - clampedF0);
    auto r23 = schlick(iorToF0(baseIor, ior), cosInFilm);
    auto below = 1.f - step(splat(ior), baseIor);
    auto phi23 = below * pi;

    auto opticalPath = ior * thickness * cosInFilm * 2.f;
    auto phi = phi23 + splat(phi21);

    auto r123 = clamp(r23 * r12, 1e-5f, 0.9999f);
    auto rootR123 = sqrt(r123);
    auto rs = r23 * (t121 * t121) / (1.f - r123);

    auto reflectance = rs + splat(r12);
    auto cm = rs - splat(t121);
    cm = cm * rootR123;
    reflectance = reflectance + cm * sensitivity(program, opticalPath, phi) * 2.f;
    cm = cm * rootR123;
    reflectance =
        reflectance + cm * sensitivity(program, opticalPath * 2.f, phi * 2.f) * 2.f;

    auto one = float3(program.constant(1.f), 1.f, 1.f);
    return select(totalReflection, one, max(reflectance, 0.f));
}

// One of shadingTableRecords' squares, at record `base`, bilinearly filtered
// at (roughness, n . v) as ltcFitAt filters it.
template <typename Buffer>
Float4 shadingTableAt(const Buffer& tables,
                      int base,
                      const Float& roughness,
                      const Float& nDotV)
{
    constexpr auto size = static_cast<float>(ltcTableSize);
    auto u = clamp(roughness, 0.f, 1.f) * (size - 1.f);
    auto v = sqrt(clamp(1.f - nDotV, 0.f, 1.f)) * (size - 1.f);
    auto column = min(floor(u), size - 2.f);
    auto row = min(floor(v), size - 2.f);
    auto x = u - column;
    auto y = v - row;

    auto index = toUInt(row * size + column + static_cast<float>(base));
    auto a = tables.read4(index);
    auto b = tables.read4(index + 1u);
    auto c = tables.read4(index + static_cast<unsigned>(ltcTableSize));
    auto d = tables.read4(index + static_cast<unsigned>(ltcTableSize + 1));
    auto top = a + (b - a) * x;
    auto bottom = c + (d - c) * x;
    return top + (bottom - top) * y;
}

namespace Detail
{
inline Float3 edgeVectorFormFactor(const Float3& from, const Float3& to)
{
    auto x = dot(from, to);
    auto y = abs(x);
    auto a = 0.8543985f + (0.4965155f + 0.0145206f * y) * y;
    auto b = 3.4175940f + (4.1616724f + y) * y;
    auto v = a / b;
    auto thetaOverSin =
        select(x > 0.f, v, rsqrt(max(1.f - x * x, 1e-7f)) * 0.5f - v);
    return cross(from, to) * thetaOverSin;
}
} // namespace Detail

// ltcPolygonIntegral (AreaLights.h) in the shader.
inline Float ltcPolygonIntegral(Blocks::ComposedProgram& program,
                                const Float3& normal,
                                const Float3& view,
                                const Float3& position,
                                const Array<Float3, 4>& corners,
                                const Float4& inverse)
{
    auto lightNormal = cross(corners[1] - corners[0], corners[3] - corners[0]);
    auto facing = dot(lightNormal, position - corners[0]) >= 0.f;

    auto projected = view - normal * dot(view, normal);
    auto across = cross(normal, float3(program.constant(0.f), 0.f, 1.f));
    auto fallback = select(dot(across, across) > 1e-6f,
                           across,
                           float3(program.constant(1.f), 0.f, 0.f));
    auto tangent =
        normalize(select(dot(projected, projected) > 1e-8f, projected, fallback));
    auto bitangent = cross(tangent, normal);

    auto local = Array<Float3, 4> {};

    for (int i = 0; i < 4; ++i)
    {
        auto d = corners[i] - position;
        auto x = dot(tangent, d);
        auto z = dot(normal, d);
        local[i] = normalize(float3(inverse.x() * x + inverse.z() * z,
                                    dot(bitangent, d),
                                    inverse.y() * x + inverse.w() * z));
    }

    auto sum = Detail::edgeVectorFormFactor(local[0], local[1])
               + Detail::edgeVectorFormFactor(local[1], local[2])
               + Detail::edgeVectorFormFactor(local[2], local[3])
               + Detail::edgeVectorFormFactor(local[3], local[0]);
    auto l = length(sum);
    auto integral = max((l * l + sum.z()) / (l + 1.f), 0.f);
    return select(facing, integral, program.constant(0.f));
}

// The polygon's vector irradiance over pi, the sum ltcPolygonIntegral takes its
// integral from for the clamped cosine: its length the light's strength, its
// direction towards the light, and nothing behind the light.
inline Float3 polygonIrradiance(Blocks::ComposedProgram& program,
                                const Float3& position,
                                const Array<Float3, 4>& corners)
{
    auto lightNormal = cross(corners[1] - corners[0], corners[3] - corners[0]);
    auto facing = dot(lightNormal, position - corners[0]) >= 0.f;

    auto towards = Array<Float3, 4> {};

    for (int i = 0; i < 4; ++i)
        towards[i] = normalize(corners[i] - position);

    auto sum = Detail::edgeVectorFormFactor(towards[1], towards[0])
               + Detail::edgeVectorFormFactor(towards[2], towards[1])
               + Detail::edgeVectorFormFactor(towards[3], towards[2])
               + Detail::edgeVectorFormFactor(towards[0], towards[3]);
    return select(facing, sum, float3(program.constant(0.f), 0.f, 0.f));
}

// Three values in [0, 1) for a flake cell.
inline Float3 cellHash(const Float2& cell)
{
    auto hashOf = [&](float a, float b, float c)
    { return fract(sin(cell.x() * a + cell.y() * b) * c); };
    return float3(hashOf(12.9898f, 78.233f, 43758.5453f),
                  hashOf(39.3468f, 11.1351f, 24634.6345f),
                  hashOf(73.1561f, 52.2351f, 56445.2345f));
}
} // namespace EACPModels::Render::LayeredShading
