#include "AtmosphereSkyProgram.h"
#include "AtmosphereMaths.h"
#include "CloudNoise.h"

#include "../Program/ShaderHelpers.h"
#include "../Volumetrics/LightShaftPrograms.h"

#include <EACPModels/Lighting/Directions.h>

#include <cmath>
#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;
using namespace AtmosphereMaths;

namespace
{
Vec4 joined(const Vec3& vector, float w)
{
    return {vector.x, vector.y, vector.z, w};
}

Float2 headingOf(const Float3& direction)
{
    auto flat = float2(direction.x(), direction.z());
    return flat * rsqrt(max(dot(flat, flat), 1e-10f));
}

Float hazePhaseOf(const Float& cosTheta, const Float& anisotropy)
{
    return henyeyGreenstein(cosTheta, anisotropy) * 1.5f
           * (1.f + cosTheta * cosTheta) / (2.f + anisotropy * anisotropy);
}

Float3 fixed(ComposedProgram& program, float x, float y, float z)
{
    return float3(program.constant(x), y, z);
}

// Hoskins's hash without sines: the same stars on every GPU.
Float3 starHash(ComposedProgram& program, const Float3& cell)
{
    auto p = fract(cell * fixed(program, 0.1031f, 0.1030f, 0.0973f));
    auto q = p + dot(p, float3(p.y(), p.x(), p.z()) + 33.33f);
    return fract((float3(q.x(), q.x(), q.y()) + float3(q.y(), q.x(), q.x()))
                 * float3(q.z(), q.y(), q.x()));
}

Float3 starLayer(ComposedProgram& program,
                 const Float3& direction,
                 const Float& pixelAngle,
                 float cells,
                 float chance)
{
    auto position = direction * cells;
    auto cell = floor(position);
    auto place = starHash(program, cell);
    auto kind = starHash(program, cell + 71.f);
    auto apart = length(position - cell - (place * 0.5f + 0.25f));
    auto radius = clamp(pixelAngle * cells * 1.3f, 0.05f, 0.22f);
    auto core = clamp(1.f - apart / radius, 0.f, 1.f);
    auto brightness = kind.y() * kind.y();
    brightness = 0.08f + brightness * brightness * brightness;
    auto cool = fixed(program, 0.72f, 0.84f, 1.f);
    auto warm = fixed(program, 1.f, 0.86f, 0.70f);
    auto lit = step(1.f - chance, kind.x()) * core * core * brightness;
    return mix(cool, warm, kind.z() * kind.z()) * lit;
}

Float ditherNoise(const Float2& pixel)
{
    return fract(52.9829189f
                 * fract(pixel.x() * 0.06711056f + pixel.y() * 0.00583715f))
           - 0.5f;
}
} // namespace

AtmosphereUniforms::AtmosphereUniforms()
{
    scattering.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    cloudNoise.sampling = {TextureFilter::Linear, TextureAddressMode::Repeat};
}

void AtmosphereUniforms::visit(ShaderVisitor& visitor)
{
    visitor("blocksAtmosphereScattering", scattering);
    visitor("blocksAtmosphereCloudNoise", cloudNoise);
    visitor("blocksAtmosphereSun", sun);
    visitor("blocksAtmosphereMoon", moon);
    visitor("blocksAtmosphereHeadings", headings);
    visitor("blocksAtmosphereSunDisc", sunDisc);
    visitor("blocksAtmosphereMoonDisc", moonDisc);
    visitor("blocksAtmosphereNightGlow", nightGlow);
    visitor("blocksAtmosphereThickCloud", thickCloud);
    visitor("blocksAtmosphereThinCloud", thinCloud);
    visitor("blocksAtmosphereSunLining", sunLining);
    visitor("blocksAtmosphereMoonLining", moonLining);
    visitor("blocksAtmosphereCloudPlane", cloudPlane);
    visitor("blocksAtmosphereScales", scales);
}

void AtmosphereUniforms::set(const Atmosphere& atmosphere,
                             const AtmosphereTextures& textures)
{
    const auto& settings = atmosphere.getSettings();
    const auto& clouds = atmosphere.getClouds();
    const auto& towardSun = atmosphere.getTowardSun();
    const auto& towardMoon = atmosphere.getTowardMoon();
    auto sunHeading = horizontalHeading(towardSun);
    auto moonHeading = horizontalHeading(towardMoon);
    auto night = atmosphere.getNightAmount();

    auto hue = [](const Vec3& light)
    { return light / std::max({light.x, light.y, light.z, 1e-6f}); };
    auto isLit = [](const Vec3& light)
    { return light.x + light.y + light.z > 0.f ? 1.f : 0.f; };

    scattering = textures.getScattering();
    cloudNoise = textures.getCloudNoise();
    sun = joined(towardSun, settings.sunAngularRadius);
    moon = joined(towardMoon, settings.moonAngularRadius);
    headings = Vec4 {sunHeading.x, sunHeading.y, moonHeading.x, moonHeading.y};
    sunDisc =
        joined(hue(settings.sunIlluminance) * atmosphere.getSunTransmittance()
                   * (settings.sunDiscRadiance * isLit(settings.sunIlluminance)),
               0.f);
    moonDisc = joined(atmosphere.getMoonTransmittance()
                          * (settings.moonDiscRadiance * (0.2f + 0.8f * night)
                             * isLit(settings.moonIlluminance)),
                      0.f);
    nightGlow = joined(settings.nightGlow, settings.mieAnisotropy);
    thickCloud = joined(clouds.thickRadiance, clouds.threshold);
    thinCloud = joined(clouds.thinRadiance, settings.overcast);
    sunLining = joined(clouds.sunLining, clouds.horizonShare);
    moonLining = joined(clouds.moonLining, clouds.groundShare);
    cloudPlane = Vec4 {settings.cloudOffset.x,
                       settings.cloudOffset.y,
                       clouds.towardLight.x,
                       clouds.towardLight.y};
    scales = Vec4 {cloudFrequency * settings.cloudScale,
                   settings.starRadiance * night,
                   0.f,
                   0.f};
}

Float3 AtmosphereUniforms::clearToward(const Float3& direction) const
{
    auto heading = headingOf(direction);
    auto y = direction.y();
    auto root = sign(y) * sqrt(abs(y));

    constexpr auto columns = static_cast<float>(ScatteringTable::columns);
    constexpr auto rows = static_cast<float>(ScatteringTable::rows);
    constexpr auto width = columns * numScatteringPanels;
    auto v = (clamp(0.5f + 0.5f * root, 0.f, 1.f) * (rows - 1.f) + 0.5f) / rows;

    auto panel = [&](ScatteringPanel which, const Float& cosAzimuth)
    {
        auto left = static_cast<float>(which) * columns + 0.5f;
        auto along = clamp(0.5f - 0.5f * cosAzimuth, 0.f, 1.f) * (columns - 1.f);
        return sampleLevel(scattering, float2((along + left) / width, v), 0.f).xyz();
    };

    auto fromSun = dot(heading, headings.xy());
    auto fromMoon = dot(heading, headings.zw());
    auto anisotropy = nightGlow.w();
    auto sunHaze = hazePhaseOf(dot(direction, sun.xyz()), anisotropy);
    auto moonHaze = hazePhaseOf(dot(direction, moon.xyz()), anisotropy);

    auto level = 1.f - abs(y);
    auto glow = (0.75f + 1.25f * level * level * level)
                * (0.25f + 0.75f * smoothstep(-0.12f, 0.02f, y));

    return panel(ScatteringPanel::SunScattered, fromSun)
           + panel(ScatteringPanel::SunMie, fromSun) * sunHaze
           + panel(ScatteringPanel::MoonScattered, fromMoon)
           + panel(ScatteringPanel::MoonMie, fromMoon) * moonHaze
           + nightGlow.xyz() * glow;
}

Float2 AtmosphereUniforms::cloudUv(const Float3& direction) const
{
    auto scale = scales.x() / (max(direction.y(), 0.f) + cloudBend);
    auto uv = float2(direction.x(), direction.z()) * scale + cloudPlane.xy();
    auto warp = sampleLevel(cloudNoise, uv * cloudWarpFrequency, 0.f).xy() - 0.5f;
    return uv + warp * cloudWarp;
}

Float AtmosphereUniforms::cloudTexels(const Float3& direction,
                                      const Float& pixelAngle) const
{
    auto bent = max(direction.y(), 0.f) + cloudBend;
    return pixelAngle * scales.x() * static_cast<float>(CloudNoise::size)
           / (bent * bent);
}

Float AtmosphereUniforms::cloudDensity(const Float2& uv, const Float& texels) const
{
    auto noise = [&](float frequency)
    {
        auto level = log2(max(texels * frequency, 1.f));
        return sampleLevel(cloudNoise, uv * frequency, level);
    };

    return mix(noise(1.f).x(), noise(cloudDetailFrequency).y(), cloudDetailShare);
}

Float AtmosphereUniforms::cloudAlpha(const Float& density) const
{
    auto threshold = thickCloud.w();
    return smoothstep(threshold, threshold + cloudEdge, density);
}

Float3 AtmosphereUniforms::radianceToward(const Float3& direction,
                                          const Float& pixelAngle) const
{
    auto clear = clearToward(direction);
    auto overcast = thinCloud.w();
    auto uv = cloudUv(direction);
    auto texels = cloudTexels(direction, pixelAngle);
    auto density = cloudDensity(uv, texels);
    auto towardLight = cloudDensity(uv + cloudPlane.zw() * cloudReliefStep, texels);

    auto alpha = cloudAlpha(density);
    auto thickness = clamp((density - thickCloud.w()) * 0.8f, 0.f, 1.f);
    auto lining = alpha * (1.f - thickness) * (1.f - thickness);
    auto anisotropy = overcast * 0.f + cloudLiningAnisotropy;
    auto sunPhase = henyeyGreenstein(dot(direction, sun.xyz()), anisotropy);
    auto moonPhase = henyeyGreenstein(dot(direction, moon.xyz()), anisotropy);
    auto shade = clamp(0.5f + (density - towardLight) * cloudReliefGain, 0.f, 1.f);
    auto body =
        mix(thinCloud.xyz(), thickCloud.xyz(), thickness) * (0.55f + 0.9f * shade)
        + sunLining.xyz() * (lining * sunPhase)
        + moonLining.xyz() * (lining * moonPhase);

    auto luminance = Blocks::luminanceOf(clear);
    auto drained =
        mix(float3(luminance, luminance, luminance), clear, horizonColourKept);
    auto horizonAir = mix(clear, drained, overcast) * sunLining.w();
    auto overhead = smoothstep(0.f, cloudHorizonFade, direction.y());
    auto cloud = mix(horizonAir, body, overhead);
    auto sky = mix(clear, cloud, alpha);
    auto ground = clear * moonLining.w();
    auto clouded = mix(ground, sky, smoothstep(-0.03f, 0.01f, direction.y()));
    return select(overcast > 0.f, clouded, clear);
}

Float3 AtmosphereUniforms::sourcesToward(ComposedProgram& program,
                                         const Float3& direction,
                                         const Float& pixelAngle) const
{
    auto edge = max(pixelAngle, 1e-5f);
    auto discOf = [&](const Float3& toward, const Float& radius)
    {
        auto apart = length(direction - toward);
        return float2(clamp((radius - apart) / edge + 0.5f, 0.f, 1.f),
                      apart / radius);
    };

    auto sunCover = discOf(sun.xyz(), sun.w());
    auto sunAcross = clamp(sunCover.y(), 0.f, 1.f);
    auto limb = 0.4f + 0.6f * sqrt(max(1.f - sunAcross * sunAcross, 0.f));
    auto light = program.var(sunDisc.xyz() * (sunCover.x() * limb));

    auto moonCover = discOf(moon.xyz(), moon.w());
    auto heading = headings.zw();
    auto moonRight = float3(-heading.y(), 0.f, heading.x());
    auto moonUp = cross(moonRight, moon.xyz());
    auto onMoon = direction - moon.xyz();
    auto face = float2(dot(onMoon, moonRight), dot(onMoon, moonUp)) / moon.w();
    auto maria = sampleLevel(cloudNoise, face * 0.13f + 0.37f, 0.f).x();
    auto craters = sampleLevel(cloudNoise, face * 0.42f + 0.71f, 0.f).y();
    auto albedo =
        0.50f + 0.42f * smoothstep(0.32f, 0.60f, maria) + 0.35f * (craters - 0.5f);
    auto moonAcross = clamp(moonCover.y(), 0.f, 1.f);
    auto moonLimb = 0.72f + 0.28f * sqrt(max(1.f - moonAcross * moonAcross, 0.f));
    light += moonDisc.xyz() * (moonCover.x() * albedo * moonLimb);

    auto addStars = [&]
    {
        auto few = starLayer(program, direction, pixelAngle, 58.f, 0.34f);
        auto many = starLayer(program, direction, pixelAngle, 131.f, 0.42f) * 0.45f;

        auto acrossBand = dot(direction, fixed(program, 0.48f, 0.36f, 0.80f));
        auto alongBand = atan2(dot(direction, fixed(program, 0.60f, -0.80f, 0.f)),
                               dot(direction, fixed(program, 0.64f, 0.48f, -0.60f)));
        // Whole tiles around the band, so the noise closes on itself.
        auto bandUv =
            float2(alongBand, acrossBand) * (0.5f / std::numbers::pi_v<float>);
        auto dust = sampleLevel(cloudNoise, bandUv * 2.f + 0.13f, 0.f);
        auto wisps = sampleLevel(cloudNoise, bandUv * 5.f + 0.57f, 0.f);
        auto band = exp(-acrossBand * acrossBand * 11.f);
        auto milky =
            band * smoothstep(0.30f, 0.85f, dust.x() * 0.55f + wisps.y() * 0.45f);
        auto milkyColour = fixed(program, 0.017f, 0.019f, 0.030f);

        auto dimmedLow = smoothstep(0.f, 0.35f, direction.y());
        light += (few + many + milkyColour * milky)
                 * (scales.y() * dimmedLow * (1.f - moonCover.x()));
    };

    program.ifThen(scales.y() > 0.f, addStars);

    auto uv = cloudUv(direction);
    auto covered = cloudAlpha(cloudDensity(uv, cloudTexels(direction, pixelAngle)));
    auto through = 1.f - covered;
    auto aboveGround = smoothstep(-0.012f, 0.002f, direction.y());
    return light.get() * (through * through * aboveGround);
}

AtmosphereSkyProgram::AtmosphereSkyProgram()
{
    compile();
    setVertices(fullscreenCorners);
    setPurpose(AtmospherePurpose::Background);
}

void AtmosphereSkyProgram::setView(const Vec3& forward,
                                   const Vec3& right,
                                   const Vec3& up,
                                   float verticalFieldOfView,
                                   float aspect)
{
    auto halfHeight = std::tan(verticalFieldOfView * 0.5f);

    cameraForward = forward;
    cameraRight = right;
    cameraUp = up;
    lensScale = Vec2 {halfHeight * aspect, halfHeight};
}

void AtmosphereSkyProgram::setCubeFace(int face)
{
    auto basis = cubeFaceBasis(face);
    setView(basis.forward,
            basis.right,
            -basis.down,
            std::numbers::pi_v<float> / 2.f,
            1.f);
}

void AtmosphereSkyProgram::setPurpose(AtmospherePurpose purposeToUse)
{
    showsSources = purposeToUse == AtmospherePurpose::Background ? 1.f : 0.f;
    purpose = Vec4 {showsSources, exposure, 0.f, 0.f};
}

void AtmosphereSkyProgram::setExposure(float exposureToUse)
{
    exposure = exposureToUse;
    purpose = Vec4 {showsSources, exposure, 0.f, 0.f};
}

void AtmosphereSkyProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 1.f, 1.f));

    auto screen = varying(corner);
    auto across = cameraRight * (screen.x() * lensScale.x());
    auto along = cameraUp * (screen.y() * lensScale.y());
    auto direction = normalize(cameraForward + across + along);
    auto pixelAngle = length(fwidth(direction)) * 0.6f;

    auto radiance = var(atmosphere.radianceToward(direction, pixelAngle));
    ifThen(purpose.x() > 0.5f,
           [&]
           { radiance += atmosphere.sourcesToward(*this, direction, pixelAngle); });

    auto exposed = radiance.get() * purpose.y();

    // Half a step of an 8-bit sRGB target, as linear light of that brightness.
    auto stepSize = pow(max(exposed, 1e-6f), 0.58f) * 0.0085f;
    auto dithered =
        exposed + stepSize * (ditherNoise(fragmentCoordinate().xy()) * purpose.x());

    auto toned = applyToneCurve(declareToneCurve(*this), max(dithered, 0.f));
    setFragment(float4(toned, 1.f));
}
} // namespace EACPModels::Blocks
