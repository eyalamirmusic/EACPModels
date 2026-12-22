#pragma once

#include "../Deformation.h"
#include "../GpuModel.h"
#include "PbrShader.h"

#include <EACPModelsBlocks/Wind/Wind.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// Draws a primitive into a shadow map's depth plane from one light's view: the
// same morphing and skinning as PbrShader, and for an alpha-masked material
// the same cutoff, so cut-out leaves cast cut-out shadows. The colour plane it
// writes is never read.
//
// parameters: [0] base colour factor, [1] the base colour UvTransform row 0
// in xyz with the texCoord set in w, [2] row 1 in xyz, [3].x the alpha cutoff
// (0 when not masked), [3].y the morph target count.
struct ShadowCasterShader final : Blocks::ComposedProgram
{
    GPU::Uniform<GPU::SamplerBinding> baseColourSampler;
    GPU::Uniform<GPU::Texture2D> baseColourTexture;
    GPU::Uniform<GPU::InputBuffer> jointMatrices;
    GPU::Uniform<GPU::InputBuffer> morphDeltas;
    GPU::Uniform<GPU::Float4x4> morphWeights;
    GPU::Uniform<GPU::Float4x4> modelMatrix;
    GPU::Uniform<GPU::Float4x4> lightViewProjection;
    GPU::Uniform<GPU::Float4x4> parameters;

    // RenderOptions::wind, as PbrShader moves the same mesh.
    Blocks::WindUniforms wind;

    void reflectMembers(eacp::GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor,
                        baseColourSampler,
                        baseColourTexture,
                        jointMatrices,
                        morphDeltas,
                        morphWeights,
                        modelMatrix,
                        lightViewProjection,
                        parameters)
        wind.visit(visitor);
    }

    ShadowCasterShader() { compile(); }

    void define() override
    {
        using eacp::GPU::Bool;
        using eacp::GPU::dot;
        using eacp::GPU::float2;
        using eacp::GPU::Float3;
        using eacp::GPU::float3;
        using eacp::GPU::float4;
        using eacp::GPU::sample;
        using eacp::GPU::select;
        using eacp::GPU::toUInt;

        auto hasBaseColourMap =
            overrideConstant<Bool>("hasBaseColourTexture", false);
        auto hasSkinning = overrideConstant<Bool>("hasSkinning", false);
        auto hasMorphTargets = overrideConstant<Bool>("hasMorphTargets", false);
        auto isMasked = overrideConstant<Bool>("alphaMasked", false);

        auto restPosition = vertexInput(&GpuVertex::position);
        auto uv0 = vertexInput(&GpuVertex::uv0);
        auto uv1 = vertexInput(&GpuVertex::uv1);
        auto colour = vertexInput(&GpuVertex::colour);
        auto joints = vertexInput(&GpuVertex::joints);
        auto jointWeights = vertexInput(&GpuVertex::weights);
        auto instance = pullSwitchableInstanceTransform(*this, false);

        auto morphTargetCount = toUInt(parameters[3].y());
        auto morphDelta = [&](int slot)
        {
            auto target = toUInt(componentOf(morphWeights[2 + slot / 4], slot % 4));
            auto record = (vertexId() * morphTargetCount + target) * 3u;
            return morphDeltas.read4(record).xyz()
                   * componentOf(morphWeights[slot / 4], slot % 4);
        };

        auto morphSum = morphDelta(0);

        for (int slot = 1; slot < maxActiveMorphTargets; ++slot)
            morphSum = morphSum + morphDelta(slot);

        auto morphed =
            select(hasMorphTargets, restPosition + morphSum, restPosition);

        auto jointColumn = [&](const GPU::UInt& joint, unsigned column)
        { return jointMatrices.read4(joint * 4u + column); };
        auto skinColumn = [&](unsigned column)
        {
            return jointColumn(joints.x(), column) * jointWeights.x()
                   + jointColumn(joints.y(), column) * jointWeights.y()
                   + jointColumn(joints.z(), column) * jointWeights.z()
                   + jointColumn(joints.w(), column) * jointWeights.w();
        };
        auto skinned = (skinColumn(0u) * morphed.x() + skinColumn(1u) * morphed.y()
                        + skinColumn(2u) * morphed.z() + skinColumn(3u))
                           .xyz();
        auto position = select(hasSkinning, skinned, morphed);

        auto world = modelMatrix * float4(instance.point(position), 1.f);
        auto origin =
            (modelMatrix
             * float4(instance.point(float3(constant(0.f), 0.f, 0.f)), 1.f))
                .xyz();
        setPosition(lightViewProjection
                    * (world + float4(wind.now(world.xyz(), origin, uv1), 0.f)));

        auto row0 = parameters[1];
        auto row1 = parameters[2];
        auto uv = select(row0.w() > 0.5f, varying(uv1), varying(uv0));
        auto homogeneous = float3(uv, 1.f);
        auto baseUv =
            float2(dot(row0.xyz(), homogeneous), dot(row1.xyz(), homogeneous));

        auto texel = sample(baseColourTexture, baseColourSampler, baseUv).w();
        auto mapAlpha = select(hasBaseColourMap, texel, constant(1.f));
        auto alpha = mapAlpha * parameters[0].w() * varying(colour).w();
        auto cutoff = parameters[3].x();

        ifThen(isMasked && alpha < cutoff, [this] { discard(); });

        setFragment(float4(constant(0.f), 0.f, 0.f, 1.f));
    }
};
} // namespace EACPModels::Render
