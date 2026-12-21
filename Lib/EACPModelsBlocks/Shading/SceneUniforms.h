#pragma once

#include "Haze.h"
#include "Shading.h"

// Uniform groups a game puts in its programs as members, visits from
// reflectMembers, and sets once per pass. Each visits its members under
// names of its own (blocks...), so any mix of groups and a game's own
// uniforms lands in one uniform block without a clash, and the whole block is
// still one upload per program bind - nothing per draw.
//
//   struct GroundProgram final : Blocks::ComposedProgram
//   {
//       Blocks::CameraUniforms camera;
//       Blocks::StylisedLightUniforms light;
//       GPU::Uniform<GPU::Float3> tint;
//
//       void reflectMembers(GPU::ShaderVisitor& visitor) override
//       {
//           camera.visit(visitor);
//           light.visit(visitor);
//           EACP_GPU_FIELDS(visitor, tint)
//       }
//   };
namespace EACPModels::Blocks
{
struct CameraUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksViewProjection", viewProjection);
        visitor("blocksEyePosition", eyePosition);
    }

    void set(const Mat4& viewProjectionToUse, const Vec3& eye)
    {
        viewProjection = viewProjectionToUse;
        eyePosition = eye;
    }

    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float3> eyePosition;
};

// Linear colours; directions point toward the light and need not be unit.
// The defaults are a plain white key over a grey sky and ground.
struct StylisedLight final
{
    Vec3 towardKey = normalize(Vec3 {0.6f, 1.f, 0.4f});
    Vec3 keyColour {1.f, 1.f, 1.f};
    Vec3 skyAmbient {0.3f, 0.3f, 0.3f};
    Vec3 groundAmbient {0.12f, 0.12f, 0.12f};
    Vec3 rimDirection = normalize(Vec3 {-0.4f, 0.3f, -0.8f});
    Vec3 rimColour {1.f, 1.f, 1.f};
    float specularStrength = 0.55f;
    float rimStrength = 0.55f;
};

struct StylisedLightUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksTowardKey", towardKey);
        visitor("blocksKeyColour", keyColour);
        visitor("blocksSkyAmbient", skyAmbient);
        visitor("blocksGroundAmbient", groundAmbient);
        visitor("blocksRimDirection", rimDirection);
        visitor("blocksRimColour", rimColour);
        visitor("blocksLightStrengths", strengths);
    }

    void set(const StylisedLight& light)
    {
        towardKey = light.towardKey;
        keyColour = light.keyColour;
        skyAmbient = light.skyAmbient;
        groundAmbient = light.groundAmbient;
        rimDirection = light.rimDirection;
        rimColour = light.rimColour;
        strengths = Vec2 {light.specularStrength, light.rimStrength};
    }

    Shading::StylisedLightValues values() const
    {
        return {towardKey,
                keyColour,
                skyAmbient,
                groundAmbient,
                rimDirection,
                rimColour,
                strengths.x(),
                strengths.y()};
    }

    GPU::Uniform<GPU::Float3> towardKey;
    GPU::Uniform<GPU::Float3> keyColour;
    GPU::Uniform<GPU::Float3> skyAmbient;
    GPU::Uniform<GPU::Float3> groundAmbient;
    GPU::Uniform<GPU::Float3> rimDirection;
    GPU::Uniform<GPU::Float3> rimColour;
    GPU::Uniform<GPU::Float2> strengths;
};

// The haze (Haze.h) as uniforms: no variants, and while unset or disabled no
// density, so applying it changes nothing.
struct HazeUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksHazeColour", colour);
        visitor("blocksHazeParameters", parameters);
        visitor("blocksHazeTowardSun", towardSun);
        visitor("blocksHazeSunColour", sunColour);
    }

    void set(const Haze& haze)
    {
        colour = haze.colour;
        parameters =
            Vec4 {haze.start, haze.density, haze.heightFalloff, haze.baseHeight};
        towardSun = normalize(haze.towardSun);
        sunColour = Vec4 {
            haze.sunColour.x, haze.sunColour.y, haze.sunColour.z, haze.sunExponent};
    }

    void set(const FogSettings& fog)
    {
        auto haze = fog.haze;

        if (!fog.enabled)
            haze.density = 0.f;

        set(haze);
    }

    GPU::Float amountAt(const GPU::Float3& eye, const GPU::Float3& world) const
    {
        return Shading::hazeAmount(eye,
                                   world,
                                   parameters.x(),
                                   parameters.y(),
                                   parameters.z(),
                                   parameters.w());
    }

    // Along a unit direction toward the sky.
    GPU::Float amountToward(const GPU::Float3& eye,
                            const GPU::Float3& direction) const
    {
        return amountAt(eye, eye + direction * hazeSkyDistance);
    }

    GPU::Float3 colourToward(const GPU::Float3& direction) const
    {
        auto sunward = eacp::GPU::max(eacp::GPU::dot(direction, towardSun), 1e-6f);
        auto exponent = eacp::GPU::max(sunColour.w(), 1e-3f);
        return colour + sunColour.xyz() * eacp::GPU::pow(sunward, exponent);
    }

    // `strength` scales the haze per surface: 0 for what stands beyond it,
    // such as a sky's own sun and clouds.
    GPU::Float3 applyTo(const GPU::Float3& shaded,
                        const GPU::Float3& eye,
                        const GPU::Float3& world,
                        const GPU::Float& strength) const
    {
        auto direction = eacp::GPU::normalize(world - eye);
        return eacp::GPU::mix(
            shaded, colourToward(direction), amountAt(eye, world) * strength);
    }

    GPU::Float3 applyTo(const GPU::Float3& shaded,
                        const GPU::Float3& eye,
                        const GPU::Float3& world) const
    {
        auto direction = eacp::GPU::normalize(world - eye);
        return eacp::GPU::mix(shaded, colourToward(direction), amountAt(eye, world));
    }

    GPU::Float3 applyToward(const GPU::Float3& sky,
                            const GPU::Float3& eye,
                            const GPU::Float3& direction) const
    {
        return eacp::GPU::mix(
            sky, colourToward(direction), amountToward(eye, direction));
    }

    // Undoes the haze between the eye and world on a colour that was seen
    // through it along the same ray and beyond, such as the scene behind
    // glass: what is left is that colour hazed from world on, so hazing the
    // glass then counts the stretch in front of it once.
    GPU::Float3 removeFrom(const GPU::Float3& hazed,
                           const GPU::Float3& eye,
                           const GPU::Float3& world) const
    {
        auto amount = amountAt(eye, world);
        auto direction = eacp::GPU::normalize(world - eye);
        auto kept = eacp::GPU::max(1.f - amount, 1e-3f);
        return eacp::GPU::max((hazed - colourToward(direction) * amount) / kept,
                              0.f);
    }

    GPU::Uniform<GPU::Float3> colour;
    GPU::Uniform<GPU::Float4> parameters;
    GPU::Uniform<GPU::Float3> towardSun;
    GPU::Uniform<GPU::Float4> sunColour;
};

struct SkyGradient final
{
    Vec3 horizonColour {0.5f, 0.78f, 1.f};
    Vec3 skyColour {0.25f, 0.68f, 1.f};
    Vec3 zenithColour {0.12f, 0.4f, 0.86f};
};

struct SkyGradientUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksHorizonColour", horizonColour);
        visitor("blocksSkyColour", skyColour);
        visitor("blocksZenithColour", zenithColour);
    }

    void set(const SkyGradient& gradient)
    {
        horizonColour = gradient.horizonColour;
        skyColour = gradient.skyColour;
        zenithColour = gradient.zenithColour;
    }

    GPU::Float3 colourToward(const GPU::Float3& direction) const
    {
        return Shading::gradientSky(
            direction, horizonColour, skyColour, zenithColour);
    }

    GPU::Uniform<GPU::Float3> horizonColour;
    GPU::Uniform<GPU::Float3> skyColour;
    GPU::Uniform<GPU::Float3> zenithColour;
};
} // namespace EACPModels::Blocks
