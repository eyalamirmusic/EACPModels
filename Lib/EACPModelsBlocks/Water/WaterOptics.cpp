#include "WaterOptics.h"

#include "../Shading/Shading.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace Shading
{
Float dielectricFresnel(const Float& cosine, const Float& eta)
{
    auto c = clamp(cosine, 0.f, 1.f);
    auto transmittedSquared = eta * eta - 1.f + c * c;
    auto g = sqrt(max(transmittedSquared, 0.f));
    auto across = (g - c) / max(g + c, 1e-4f);
    auto along = (c * (g + c) - 1.f) / (c * (g - c) + 1.f);
    auto reflected = 0.5f * across * across * (1.f + along * along);
    return select(transmittedSquared <= 0.f, 1.f, clamp(reflected, 0.f, 1.f));
}

Float3 clearReflectionNormal(const Float3& normal,
                             const Float3& towardEye,
                             const Float3& side,
                             float clearance)
{
    auto mirrored = reflect(-towardEye, normal);
    auto missing = max(clearance - dot(mirrored, side), 0.f);
    auto lifted = normalize(mirrored + side * missing);
    return normalize(lifted + towardEye + normal * 1e-4f);
}

Float waterGlint(const Float3& normal,
                 const Float3& towardEye,
                 const Float3& towardLight,
                 const Float& perceptualRoughness)
{
    auto halfway = normalize(towardEye + towardLight);
    auto nDotH = clamp(dot(normal, halfway), 0.f, 1.f);
    auto nDotL = clamp(dot(normal, towardLight), 0.f, 1.f);
    auto nDotV = clamp(dot(normal, towardEye), 1e-3f, 1.f);
    auto alpha = max(perceptualRoughness * perceptualRoughness, 1e-3f);
    auto alpha2 = alpha * alpha;
    auto spread = nDotH * nDotH * (alpha2 - 1.f) + 1.f;
    auto distribution = alpha2 / max(3.14159265f * spread * spread, 1e-7f);
    auto k = alpha * 0.5f;
    auto visibility = 0.25f / ((nDotL * (1.f - k) + k) * (nDotV * (1.f - k) + k));
    return distribution * visibility * nDotL;
}

Float foamMask(const Float2& position,
               const Float& shallowness,
               const Float& timeSeconds)
{
    auto noiseAt = [&](float scale, float drift)
    {
        return quickValueNoise(
            float3(position.x() * scale, timeSeconds * drift, position.y() * scale));
    };
    auto patches = noiseAt(7.f, 0.25f) * 0.5f + noiseAt(19.f, 0.4f) * 0.3f
                   + noiseAt(53.f, 0.7f) * 0.2f;
    auto threshold = 1.f - shallowness * 0.75f;
    return smoothstep(threshold, threshold + 0.25f, patches)
           * smoothstep(0.f, 0.3f, shallowness);
}
} // namespace Shading

Float3 WaterMedium::transmittance(const Float& path) const
{
    return exp(-extinction() * max(path, 0.f));
}

Float3 WaterMedium::inscatter(const Float3& daylight,
                              const Float3& ray,
                              const Float& startDepth,
                              const Float& path) const
{
    auto lost = extinction();
    auto steepness = max(1.f - ray.y(), 1e-2f);
    auto gathered = (1.f - exp(-lost * steepness * max(path, 0.f))) / steepness;
    auto share = scattering / max(lost, 1e-5f);
    return daylight * share * gathered * transmittance(startDepth);
}
} // namespace EACPModels::Blocks
