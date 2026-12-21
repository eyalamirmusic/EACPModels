#pragma once

#include "IblShaders.h"

#include <EACPModelsBlocks/Shading/SceneUniforms.h>
#include <EACPModelsBlocks/Shading/Shading.h>

namespace EACPModels::Render
{
// The environment behind everything: a full-screen triangle at the far plane
// whose fragments look the camera's way into the cube. The ray is unprojected
// at mid depth through the inverse of projection * view-without-translation,
// so it works for forward and reversed Z alike.
struct SkyShader final : eacp::GPU::ShaderProgram
{
    eacp::GPU::Uniform<eacp::GPU::TextureCube> environment;
    eacp::GPU::Uniform<eacp::GPU::SamplerBinding> environmentSampler;
    eacp::GPU::Uniform<eacp::GPU::Float4x4> inverseViewProjection;
    eacp::GPU::Uniform<eacp::GPU::Float> mipLevel;
    eacp::GPU::Uniform<eacp::GPU::Float> intensity;
    eacp::GPU::Uniform<eacp::GPU::Float> farDepth;
    eacp::GPU::Uniform<eacp::GPU::Float> resolveWeight;
    EACPModels::Blocks::HazeUniforms haze;
    eacp::GPU::Uniform<eacp::GPU::Float3> eyePosition;

    void reflectMembers(eacp::GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor,
                        environment,
                        environmentSampler,
                        inverseViewProjection,
                        mipLevel,
                        intensity,
                        farDepth,
                        resolveWeight)
        haze.visit(visitor);
        EACP_GPU_FIELDS(visitor, eyePosition)
    }

    SkyShader() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, farDepth, 1.f));

        auto ray = varying(inverseViewProjection * float4(position, 0.5f, 1.f));
        auto direction = ray.xyz() / ray.w();
        auto radiance =
            sampleLevel(environment, environmentSampler, direction, mipLevel);
        auto hazed = haze.applyToward(
            radiance.xyz() * intensity, eyePosition, normalize(direction));

        auto stored =
            EACPModels::Blocks::Shading::compressForResolve(hazed, resolveWeight);
        setFragment(float4(stored, 1.f));
    }
};
} // namespace EACPModels::Render
