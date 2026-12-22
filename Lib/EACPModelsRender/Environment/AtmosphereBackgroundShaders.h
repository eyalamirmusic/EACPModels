#pragma once

#include "../Shaders/FullscreenTriangle.h"

#include <EACPModelsBlocks/GBuffer/GBufferEncoding.h>
#include <EACPModelsBlocks/Shading/SceneUniforms.h>
#include <EACPModelsBlocks/Shading/Shading.h>
#include <EACPModelsBlocks/Sky/AtmosphereSkyProgram.h>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

// SkyShader for a live atmosphere: the sky itself at every pixel, sharp discs
// and stars included, rather than a cube of it. It is Blocks'
// AtmosphereSkyProgram seen through the renderer's own projection (so the
// jitter moves it with the scene), hazed and stored as the scene is.
struct AtmosphereBackgroundShader final : Blocks::ComposedProgram
{
    Blocks::AtmosphereUniforms atmosphere;
    GPU::Uniform<GPU::Float4x4> inverseViewProjection;
    // x: intensity, y: the far depth, z: the resolve weight.
    GPU::Uniform<GPU::Float4> parameters;
    Blocks::HazeUniforms haze;
    GPU::Uniform<GPU::Float3> eyePosition;

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        atmosphere.visit(visitor);
        EACP_GPU_FIELDS(visitor, inverseViewProjection, parameters)
        haze.visit(visitor);
        EACP_GPU_FIELDS(visitor, eyePosition)
    }

    AtmosphereBackgroundShader() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, parameters.y(), 1.f));

        auto ray = varying(inverseViewProjection * float4(position, 0.5f, 1.f));
        auto direction = normalize(ray.xyz() / ray.w());
        auto pixelAngle = length(fwidth(direction)) * 0.6f;
        auto radiance = atmosphere.radianceToward(direction, pixelAngle)
                        + atmosphere.sourcesToward(*this, direction, pixelAngle);
        auto hazed =
            haze.applyToward(radiance * parameters.x(), eyePosition, direction);
        auto stored =
            Blocks::Shading::compressForResolve(max(hazed, 0.f), parameters.z());
        setFragment(float4(stored, 1.f));
    }
};

// How the camera's turning moved the sky, into the G-buffer where nothing was
// drawn. Its normal and coverage stay cleared, so all that reads surfaces
// still finds none there.
struct SkyMotionShader final : Blocks::ComposedProgram
{
    GPU::Uniform<GPU::Float4x4> inverseViewProjection;
    GPU::Uniform<GPU::Float4x4> currentViewProjection;
    GPU::Uniform<GPU::Float4x4> previousViewProjection;

    EACP_SHADER(inverseViewProjection, currentViewProjection, previousViewProjection)

    SkyMotionShader() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, 1.f, 1.f));

        auto ray = varying(inverseViewProjection * float4(position, 0.5f, 1.f));
        auto infinitelyFar = float4(ray.xyz() / ray.w(), 0.f);
        auto motion = Blocks::motionInUv(currentViewProjection * infinitelyFar,
                                         previousViewProjection * infinitelyFar);

        setFragment(Blocks::gBufferSurfaceTarget,
                    float4(constant(0.f), 0.f, 0.f, 1.f));
        setFragment(Blocks::gBufferMotionTarget,
                    float4(motion, Blocks::gBufferClearedDepth, 0.f));
    }
};
} // namespace EACPModels::Render
