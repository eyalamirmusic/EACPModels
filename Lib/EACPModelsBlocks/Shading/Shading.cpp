#include "Shading.h"

namespace EACPModels::Blocks::Shading
{
using namespace eacp::GPU;

namespace
{
Float3 splat(const Float& value)
{
    return float3(value, value, value);
}

Float3 saturated(const Float3& value)
{
    return min(max(value, 0.f), 1.f);
}

Float srgbEncodeComponent(const Float& linear)
{
    auto clamped = min(max(linear, 0.f), 1.f);
    auto curve = pow(clamped, 1.f / 2.4f) * 1.055f - 0.055f;
    return select(clamped <= 0.0031308f, clamped * 12.92f, curve);
}

// 43758.5, as Cows In Love tuned it while eacp printed literals to six digits.
Float sineHashOf(const Float& x, const Float& y, const Float& z)
{
    return fract(sin(x * 127.1f + y * 311.7f + z * 74.7f) * 43758.5f);
}

// Dave Hoskins' hash13: no sine.
Float multiplyHashOf(const Float& x, const Float& y, const Float& z)
{
    auto p = fract(float3(x, y, z) * 0.1031f);
    p = p + dot(p, float3(p.y(), p.z(), p.x()) + 33.33f);
    return fract((p.x() + p.y()) * p.z());
}

template <typename Hash>
Float valueNoiseHashedBy(const Float3& position, Hash hashOfCorner)
{
    auto cell = floor(position);
    auto local = fract(position);
    auto eased = local * local * (3.f - local * 2.f);

    auto x = cell.x();
    auto y = cell.y();
    auto z = cell.z();

    auto corner = [&](float dx, float dy, float dz)
    { return hashOfCorner(x + dx, y + dy, z + dz); };

    auto bottomFront = mix(corner(0.f, 0.f, 0.f), corner(1.f, 0.f, 0.f), eased.x());
    auto bottomBack = mix(corner(0.f, 0.f, 1.f), corner(1.f, 0.f, 1.f), eased.x());
    auto topFront = mix(corner(0.f, 1.f, 0.f), corner(1.f, 1.f, 0.f), eased.x());
    auto topBack = mix(corner(0.f, 1.f, 1.f), corner(1.f, 1.f, 1.f), eased.x());

    auto bottom = mix(bottomFront, bottomBack, eased.z());
    auto top = mix(topFront, topBack, eased.z());

    return mix(bottom, top, eased.y());
}
} // namespace

Float lambert(const Float3& normal, const Float3& towardLight)
{
    return max(dot(normal, towardLight), 0.f);
}

Float wrappedDiffuse(const Float3& normal,
                     const Float3& towardLight,
                     const Float& wrap)
{
    return max((dot(normal, towardLight) + wrap) / (wrap + 1.f), 0.f);
}

Float glossySpecular(const Float3& normal,
                     const Float3& towardLight,
                     const Float3& towardEye,
                     const Float& gloss)
{
    auto halfway = normalize(towardLight + towardEye);
    auto shininess = gloss * 90.f + 12.f;
    return pow(max(dot(normal, halfway), 0.f), shininess) * gloss;
}

Float rimLight(const Float3& normal,
               const Float3& towardEye,
               const Float3& rimDirection)
{
    auto facingEye = max(dot(normal, towardEye), 0.f);
    auto towardRim = max(dot(normal, rimDirection), 0.f);
    return pow(1.f - facingEye, 3.f) * (0.25f + 0.75f * towardRim);
}

Float3 hemisphereAmbient(const Float3& normal,
                         const Float3& skyColour,
                         const Float3& groundColour)
{
    return mix(groundColour, skyColour, normal.y() * 0.5f + 0.5f);
}

Float3 gradientSky(const Float3& direction,
                   const Float3& horizonColour,
                   const Float3& skyColour,
                   const Float3& zenithColour)
{
    auto height = max(direction.y(), 0.f);
    auto low = mix(horizonColour, skyColour, smoothstep(0.f, 0.2f, height));
    return mix(low, zenithColour, smoothstep(0.15f, 1.f, height));
}

Float sunGlow(const Float3& direction, const Float3& towardSun)
{
    auto sunward = max(dot(direction, towardSun), 0.f);
    return pow(sunward, 10.f) * 0.08f + pow(sunward, 80.f) * 0.25f;
}

Float distanceFog(const Float3& eye,
                  const Float3& world,
                  const Float& start,
                  const Float& density)
{
    auto distance = length(world - eye);
    return 1.f - exp(-max(distance - start, 0.f) * density);
}

Float heightFalloff(const Float3& world, const Float& falloff)
{
    return exp(-max(world.y(), 0.f) * falloff);
}

Float hazeAmount(const Float3& eye,
                 const Float3& world,
                 const Float& start,
                 const Float& density,
                 const Float& falloff,
                 const Float& baseHeight)
{
    auto offset = world - eye;
    auto distance = length(offset);
    auto inside = max(distance - start, 0.f);
    auto entryShare = min(start / max(distance, 1e-6f), 1.f);
    auto entryRelative = eye.y() + offset.y() * entryShare - baseHeight;
    auto pointRelative = world.y() - baseHeight;
    auto span = max(abs(pointRelative - entryRelative), 1e-6f);
    auto below = clamp(-min(entryRelative, pointRelative) / span, 0.f, 1.f);
    auto entryHeight = max(entryRelative, 0.f);
    auto pointHeight = max(pointRelative, 0.f);
    auto rise = falloff * (pointHeight - entryHeight);
    auto flat = abs(rise) < 1e-4f;
    auto midpointShare = exp(-falloff * 0.5f * (entryHeight + pointHeight));
    auto integratedShare =
        (exp(-falloff * entryHeight) - exp(-falloff * pointHeight))
        / select(flat, 1.f, rise);
    auto above = select(flat, midpointShare, integratedShare);
    auto share = below + (1.f - below) * above;
    return 1.f - exp(-density * inside * share);
}

Float3 softShoulder(const Float3& linear, const Float& shoulder)
{
    auto knee = splat(shoulder);
    auto headroom = splat(1.f - shoulder);
    auto over = max(linear - knee, 0.f);
    auto soft = knee + headroom * (1.f - exp(-over / headroom));
    return min(linear, soft);
}

Float3 softShoulder(const Float3& linear, float shoulder)
{
    auto headroom = 1.f - shoulder;
    auto over = max(linear - shoulder, 0.f);
    auto soft = (1.f - exp(-over / headroom)) * headroom + shoulder;
    return min(linear, soft);
}

Float3 gammaEncode(const Float3& linear, const Float& gamma)
{
    return pow(max(linear, 0.f), splat(1.f / gamma));
}

Float3 gammaEncode(const Float3& linear, float gamma)
{
    return pow(max(linear, 0.f), 1.f / gamma);
}

Float3 decodeTangentNormal(const Float4& texel)
{
    auto xy = texel.xy() * 2.f - 1.f;
    auto rebuiltZ = sqrt(max(1.f - dot(xy, xy), 0.f));
    auto storedZ = texel.z() * 2.f - 1.f;
    return float3(xy, select(texel.z() > 0.f, storedZ, rebuiltZ));
}

Float3 srgbEncode(const Float3& linear)
{
    return float3(srgbEncodeComponent(linear.x()),
                  srgbEncodeComponent(linear.y()),
                  srgbEncodeComponent(linear.z()));
}

Float3 khronosPbrNeutral(const Float3& linear)
{
    constexpr auto startCompression = 0.8f - 0.04f;
    constexpr auto desaturation = 0.15f;
    constexpr auto d = 1.f - startCompression;

    auto x = min(linear.x(), min(linear.y(), linear.z()));
    auto offset = select(x < 0.08f, x - x * x * 6.25f, 0.04f);
    auto shifted = linear - splat(offset);

    auto peak = max(shifted.x(), max(shifted.y(), shifted.z()));
    auto safePeak = max(peak, 1e-6f);
    auto newPeak = 1.f - (d * d) / (safePeak + (d - startCompression));
    auto compressed = shifted * (newPeak / safePeak);
    auto g = 1.f - 1.f / ((safePeak - newPeak) * desaturation + 1.f);
    auto desaturated = mix(compressed, splat(newPeak), g);

    return saturated(select(peak < startCompression, shifted, desaturated));
}

Float3 acesFitted(const Float3& linear)
{
    auto r = linear.x();
    auto g = linear.y();
    auto b = linear.z();

    auto input = float3(r * 0.59719f + g * 0.35458f + b * 0.04823f,
                        r * 0.07600f + g * 0.90834f + b * 0.01566f,
                        r * 0.02840f + g * 0.13383f + b * 0.83777f);

    auto a = input * (input + 0.0245786f) - 0.000090537f;
    auto c = input * (input * 0.983729f + 0.4329510f) + 0.238081f;
    auto fitted = a / c;

    auto fr = fitted.x();
    auto fg = fitted.y();
    auto fb = fitted.z();

    return saturated(float3(fr * 1.60475f - fg * 0.53108f - fb * 0.07367f,
                            fg * 1.10813f - fr * 0.10208f - fb * 0.00605f,
                            fb * 1.07602f - fr * 0.00327f - fg * 0.07276f));
}

Float antialiasedRoughness(const Float& perceptualRoughness,
                           const Float3& normal,
                           const Float& variance,
                           const Float& threshold)
{
    auto changeX = dfdx(normal);
    auto changeY = dfdy(normal);
    auto spread = variance * (dot(changeX, changeX) + dot(changeY, changeY));
    auto kernel = min(max(spread * 2.f, 0.f), max(threshold, 0.f));
    auto alpha = perceptualRoughness * perceptualRoughness;
    auto alphaSquared = min(alpha * alpha + kernel, 1.f);
    auto widened = max(sqrt(sqrt(alphaSquared)), perceptualRoughness);
    return select(variance > 0.f && threshold > 0.f, widened, perceptualRoughness);
}

namespace
{
Float resolveLumaOf(const Float3& radiance)
{
    auto luma =
        radiance.x() * 0.2126f + radiance.y() * 0.7152f + radiance.z() * 0.0722f;
    return max(luma, 0.f);
}
} // namespace

Float3 compressForResolve(const Float3& radiance, const Float& weight)
{
    return radiance / (1.f + weight * resolveLumaOf(radiance));
}

Float3 expandAfterResolve(const Float3& stored, const Float& weight)
{
    return stored / max(1.f - weight * resolveLumaOf(stored), 1e-3f);
}

Float valueNoise(const Float3& position)
{
    return valueNoiseHashedBy(position, sineHashOf);
}

Float quickValueNoise(const Float3& position)
{
    return valueNoiseHashedBy(position, multiplyHashOf);
}

Float3 shadeStylised(const StylisedLightValues& light,
                     const Float3& eye,
                     const StylisedSurface& surface)
{
    auto toLight = normalize(light.towardKey);
    auto toEye = normalize(eye - surface.world);
    auto normal = surface.normal;

    auto diffuse =
        wrappedDiffuse(normal, toLight, surface.wrap) * surface.keyVisibility;
    auto specular = glossySpecular(normal, toLight, toEye, surface.gloss)
                    * surface.keyVisibility * light.specularStrength;
    auto rim = rimLight(normal, toEye, normalize(light.rimDirection))
               * (1.f - surface.wrap * 0.6f) * light.rimStrength;

    auto incoming =
        light.keyColour * diffuse
        + hemisphereAmbient(normal, light.skyAmbient, light.groundAmbient);

    return surface.albedo * incoming + light.keyColour * specular
           + light.rimColour * rim;
}
} // namespace EACPModels::Blocks::Shading
