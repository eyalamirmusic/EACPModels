#pragma once

#include <EACPModelsBlocks/Shading/RainOnGlass.h>

#include "../Deformation.h"
#include "../GpuModel.h"
#include "HairShading.h"
#include "PbrShader.h"

#include <EACPModelsBlocks/GBuffer/GBufferEncoding.h>
#include <EACPModelsBlocks/Shading/Parallax.h>
#include <EACPModelsBlocks/Shading/Wetness.h>
#include <EACPModelsBlocks/Wind/Wind.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// The renderer's thin G-buffer prepass (Blocks::GBufferTargets): the same
// morphing, skinning and instancing as PbrShader, and for an alpha-masked
// material the same cutoff, writing the world normal (the geometric one, no
// normal map), the perceptual roughness and the motion since last frame
// (Blocks::makeGBufferTexels). The motion comes from last frame's model
// matrix, view-projection and joint palette, so a moving camera, a moving
// node and a moving skeleton all show; morph targets move with this frame's
// weights both times, so their own motion does not.
//
// parameters: [0] base colour factor, [1] the base colour UvTransform row 0
// in xyz with the texCoord set in w, [2] row 1 in xyz with hairAlphaStep's value
// in w, which the isHair variant cuts out by, [3] (alpha cutoff or 0
// when not masked, morph target count, roughness factor, height scale in
// metres). roughnessUv: the metallic-roughness UvTransform, row 0 with the
// texCoord set in w, then row 1. In the hasParallax variant the base colour
// and roughness read through the same parallax offset as PbrShader's, from
// heightMaps (the material's MaterialMap array) at heightUv: the height map's
// UvTransform row 0 with the texCoord set in w, then row 1 with its layer (-1
// for none) in w. baseColourSize is that texture's in texels, a uniform for the
// reason PbrShader::surfaceParameters gives.
struct GBufferShader final : Blocks::ComposedProgram
{
    GPU::Uniform<GPU::SamplerBinding> baseColourSampler;
    GPU::Uniform<GPU::SamplerBinding> metallicRoughnessSampler;
    GPU::Uniform<GPU::Texture2D> baseColourTexture;
    GPU::Uniform<GPU::Texture2D> metallicRoughnessTexture;
    GPU::Uniform<GPU::InputBuffer> jointMatrices;
    GPU::Uniform<GPU::InputBuffer> previousJointMatrices;
    GPU::Uniform<GPU::InputBuffer> morphDeltas;
    GPU::Uniform<GPU::Float4x4> morphWeights;
    GPU::Uniform<GPU::Float4x4> modelMatrix;
    GPU::Uniform<GPU::Float4x4> previousModelMatrix;
    GPU::Uniform<GPU::Float4x4> normalMatrix;

    // The jittered projection the scene is drawn through, then the frame's
    // and last frame's without the jitter, which the motion is measured in.
    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float4x4> currentViewProjection;
    GPU::Uniform<GPU::Float4x4> previousViewProjection;

    GPU::Uniform<GPU::Float4x4> parameters;
    GPU::Uniform<GPU::Float2x4> roughnessUv;
    GPU::Uniform<GPU::Float2> baseColourSize;

    GPU::Uniform<GPU::Texture2DArray> heightMaps;
    GPU::Uniform<GPU::Float2x4> heightUv;
    GPU::Uniform<GPU::Float3> cameraPosition;

    // RenderOptions::rainOnGlass on transmissive draws, bending the normal
    // written as PbrShader bends the one it shades with; off elsewhere.
    Blocks::RainOnGlassUniforms rain;

    // RenderOptions::water's ripples on its surfaces, in the same way.
    Blocks::WaterUniforms water;

    // RenderOptions::wind, this frame's and last frame's, so that the motion
    // follows it.
    Blocks::WindUniforms wind;

    // RenderOptions::wetness as PbrShader shades it, so that puddles are
    // smooth and level for the reflections traced from here. The buffer is
    // the one PbrShader reads as its shadingTables.
    Blocks::WetnessUniforms wetness;
    GPU::Uniform<GPU::InputBuffer> shelterHeights;

    void reflectMembers(eacp::GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor,
                        baseColourSampler,
                        metallicRoughnessSampler,
                        baseColourTexture,
                        metallicRoughnessTexture,
                        jointMatrices,
                        previousJointMatrices,
                        morphDeltas,
                        morphWeights,
                        modelMatrix,
                        previousModelMatrix)
        EACP_GPU_FIELDS(visitor,
                        normalMatrix,
                        viewProjection,
                        currentViewProjection,
                        previousViewProjection,
                        parameters,
                        roughnessUv,
                        baseColourSize,
                        heightMaps,
                        heightUv,
                        cameraPosition)
        rain.visit(visitor);
        water.visit(visitor);
        wind.visit(visitor);
        wetness.visit(visitor);
        EACP_GPU_FIELDS(visitor, shelterHeights)
    }

    GBufferShader()
    {
        heightMaps.sampling = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                                    GPU::TextureAddressMode::Repeat};
        compile();
    }

    void define() override
    {
        using eacp::GPU::Bool;
        using eacp::GPU::clamp;
        using eacp::GPU::dfdx;
        using eacp::GPU::dfdy;
        using eacp::GPU::dot;
        using eacp::GPU::float2;
        using eacp::GPU::Float3;
        using eacp::GPU::float3;
        using eacp::GPU::float4;
        using eacp::GPU::floor;
        using eacp::GPU::InputBuffer;
        using eacp::GPU::length;
        using eacp::GPU::max;
        using eacp::GPU::normalize;
        using eacp::GPU::sample;
        using eacp::GPU::sampleGrad;
        using eacp::GPU::select;
        using eacp::GPU::toInt;
        using eacp::GPU::toUInt;

        auto hasBaseColourMap =
            overrideConstant<Bool>("hasBaseColourTexture", false);
        auto hasRoughnessMap =
            overrideConstant<Bool>("hasMetallicRoughnessTexture", false);
        auto hasSkinning = overrideConstant<Bool>("hasSkinning", false);
        auto hasMorphTargets = overrideConstant<Bool>("hasMorphTargets", false);
        auto isMasked = overrideConstant<Bool>("alphaMasked", false);
        auto hasParallax = overrideConstant<Bool>("hasParallax", false);
        auto isHair = overrideConstant<Bool>("isHair", false);

        auto restPosition = vertexInput(&GpuVertex::position);
        auto restNormal = vertexInput(&GpuVertex::normal);
        auto restTangent = vertexInput(&GpuVertex::tangent);
        auto uv0 = vertexInput(&GpuVertex::uv0);
        auto uv1 = vertexInput(&GpuVertex::uv1);
        auto colour = vertexInput(&GpuVertex::colour);
        auto joints = vertexInput(&GpuVertex::joints);
        auto jointWeights = vertexInput(&GpuVertex::weights);
        auto instance = pullSwitchableInstanceTransform(*this);

        auto morphTargetCount = toUInt(parameters[3].y());
        auto morphDelta = [&](int slot, unsigned attribute)
        {
            auto target = toUInt(componentOf(morphWeights[2 + slot / 4], slot % 4));
            auto record = (vertexId() * morphTargetCount + target) * 3u + attribute;
            return morphDeltas.read4(record).xyz()
                   * componentOf(morphWeights[slot / 4], slot % 4);
        };
        auto morphed = [&](const Float3& rest, unsigned attribute)
        {
            auto sum = morphDelta(0, attribute);

            for (int slot = 1; slot < maxActiveMorphTargets; ++slot)
                sum = sum + morphDelta(slot, attribute);

            return select(hasMorphTargets, rest + sum, rest);
        };

        auto morphedPosition = morphed(restPosition, 0u);
        auto morphedNormal = morphed(restNormal, 1u);

        auto skinWith = [&](const InputBuffer& palette)
        {
            auto jointColumn = [&](const GPU::UInt& joint, unsigned column)
            { return palette.read4(joint * 4u + column); };
            auto skinColumn = [&](unsigned column)
            {
                return jointColumn(joints.x(), column) * jointWeights.x()
                       + jointColumn(joints.y(), column) * jointWeights.y()
                       + jointColumn(joints.z(), column) * jointWeights.z()
                       + jointColumn(joints.w(), column) * jointWeights.w();
            };
            return Array<GPU::Float4, 4> {
                skinColumn(0u), skinColumn(1u), skinColumn(2u), skinColumn(3u)};
        };

        auto skin = skinWith(jointMatrices);
        auto previousSkin = skinWith(previousJointMatrices);
        auto skinPoint = [&](const Array<GPU::Float4, 4>& columns, const Float3& p)
        {
            return (columns[0] * p.x() + columns[1] * p.y() + columns[2] * p.z()
                    + columns[3])
                .xyz();
        };

        auto position =
            select(hasSkinning, skinPoint(skin, morphedPosition), morphedPosition);
        auto previousPosition = select(
            hasSkinning, skinPoint(previousSkin, morphedPosition), morphedPosition);
        auto skinnedNormal =
            (skin[0] * morphedNormal.x() + skin[1] * morphedNormal.y()
             + skin[2] * morphedNormal.z())
                .xyz();
        auto normal = select(hasSkinning, skinnedNormal, morphedNormal);

        auto calmWorld = modelMatrix * float4(instance.point(position), 1.f);
        auto previousCalmWorld =
            previousModelMatrix * float4(instance.point(previousPosition), 1.f);
        auto windOrigin = instance.point(float3(constant(0.f), 0.f, 0.f));
        auto world = calmWorld
                     + float4(wind.now(calmWorld.xyz(),
                                       (modelMatrix * float4(windOrigin, 1.f)).xyz(),
                                       uv1),
                              0.f);
        auto previousWorld =
            previousCalmWorld
            + float4(
                wind.before(previousCalmWorld.xyz(),
                            (previousModelMatrix * float4(windOrigin, 1.f)).xyz(),
                            uv1),
                0.f);
        setPosition(viewProjection * world);

        auto currentClip = varying(currentViewProjection * world);
        auto previousClip = varying(previousViewProjection * previousWorld);
        auto fragNormal =
            varying((normalMatrix * float4(instance.normal(normal), 0.f)).xyz());
        auto fragUv0 = varying(uv0);
        auto fragUv1 = varying(uv1);
        auto fragColour = varying(colour);
        auto fragPosition = varying(world.xyz());
        auto fragOrigin =
            varying((modelMatrix
                     * float4(instance.point(float3(constant(0.f), 0.f, 0.f)), 1.f))
                        .xyz());
        auto worldAxisLength = [&](float x, float y, float z)
        {
            auto axis = instance.direction(float3(constant(x), y, z));
            return length((modelMatrix * float4(axis, 0.f)).xyz());
        };
        auto fragModelScale = varying(float3(worldAxisLength(1.f, 0.f, 0.f),
                                             worldAxisLength(0.f, 1.f, 0.f),
                                             worldAxisLength(0.f, 0.f, 1.f)));
        auto fragTangentLength = varying(dot(restTangent.xyz(), restTangent.xyz()));

        auto faceSign = select(frontFacing(), constant(1.f), constant(-1.f));
        auto upAxis = float3(constant(0.f), 1.f, 0.f);

        auto transformUv = [&](const GPU::Float4& row0,
                               const GPU::Float4& row1,
                               const GPU::Float2& uv)
        {
            auto homogeneous = float3(uv, 1.f);
            return float2(dot(row0.xyz(), homogeneous),
                          dot(row1.xyz(), homogeneous));
        };

        auto heightRow0 = heightUv[0];
        auto heightRow1 = heightUv[1];
        auto heightOnUv1 = heightRow0.w() > 0.5f;
        auto heightChannelUv = select(heightOnUv1, fragUv1, fragUv0);
        auto heightMapUv = transformUv(heightRow0, heightRow1, heightChannelUv);
        auto heightUvX = dfdx(heightMapUv);
        auto heightUvY = dfdy(heightMapUv);
        auto heightLayer = toInt(floor(max(heightRow1.w(), 0.f) + 0.5f));
        auto heightScale = parameters[3].w();
        auto worldHeightScale =
            heightScale * dot(fragModelScale, float3(constant(1.f), 1.f, 1.f) / 3.f);
        auto geometricNormal = select(dot(fragNormal, fragNormal) > 1e-12f,
                                      normalize(fragNormal),
                                      upAxis)
                               * faceSign;
        auto v = normalize(cameraPosition - fragPosition);
        auto parallaxGradients = Blocks::Shading::surfaceUvGradients(
            fragPosition, heightChannelUv, geometricNormal);

        auto parallaxOffset = var(float2(constant(0.f), 0.f));
        ifThen(hasParallax && fragTangentLength > 1e-12f && heightRow1.w() > -0.5f
                   && heightScale > 0.f,
               [&]
               {
                   auto depthAt = [&](const GPU::Float2& offset)
                   {
                       auto uv = transformUv(
                           heightRow0, heightRow1, heightChannelUv + offset);
                       auto height = sampleGrad(
                           heightMaps, uv, heightLayer, heightUvX, heightUvY);
                       return 1.f - height.x();
                   };
                   auto raySpan = Blocks::Shading::parallaxRaySpan(
                       parallaxGradients, v, geometricNormal, worldHeightScale);
                   auto layers =
                       Blocks::Shading::parallaxLayerCount(dot(v, geometricNormal));
                   parallaxOffset = Blocks::Shading::parallaxOcclusionOffset(
                       *this, depthAt, raySpan, layers);
               });

        auto noOffset = float2(constant(0.f), 0.f);
        auto shiftedUv0 =
            fragUv0 + select(heightOnUv1, noOffset, parallaxOffset.get());
        auto shiftedUv1 =
            fragUv1 + select(heightOnUv1, parallaxOffset.get(), noOffset);

        auto uvFor = [&](const GPU::Float4& row0, const GPU::Float4& row1)
        {
            return transformUv(
                row0, row1, select(row0.w() > 0.5f, shiftedUv1, shiftedUv0));
        };

        auto baseUv = uvFor(parameters[1], parameters[2]);
        auto baseTexel = sample(baseColourTexture, baseColourSampler, baseUv).w();
        auto mapAlpha = select(hasBaseColourMap, baseTexel, constant(1.f));
        auto alpha = mapAlpha * parameters[0].w() * fragColour.w();
        auto cutoff = parameters[3].x();

        auto hairIsCutAway =
            HairShading::isCutAway(alpha,
                                   cutoff,
                                   parameters[2].w(),
                                   fragmentCoordinate().xy(),
                                   length(fragPosition - cameraPosition),
                                   baseUv,
                                   baseColourSize);
        auto isCutAway = select(isHair, hairIsCutAway, alpha < cutoff);

        ifThen(isMasked && isCutAway, [this] { discard(); });

        auto mrUv = uvFor(roughnessUv[0], roughnessUv[1]);
        auto mrTexel =
            sample(metallicRoughnessTexture, metallicRoughnessSampler, mrUv).y();
        auto mapRoughness = select(hasRoughnessMap, mrTexel, constant(1.f));
        auto roughness = clamp(parameters[3].z() * mapRoughness, 0.03f, 1.f);

        auto facingNormal =
            select(dot(fragNormal, fragNormal) > 1e-12f, fragNormal, upAxis)
            * faceSign;
        auto writtenNormal = var(facingNormal);
        ifThen(rain.active(),
               [&]
               {
                   writtenNormal =
                       rain.bend(normalize(facingNormal), fragPosition, fragOrigin);
               });
        auto waterPixel = Blocks::WaterUniforms::footprint(fragPosition);
        ifThen(water.ripples(),
               [&]
               {
                   writtenNormal = water.bend(
                       normalize(writtenNormal.get()), fragPosition, waterPixel);
               });

        auto writtenRoughness = var(roughness);
        auto ringing = var(constant(0.f));
        auto footprint = max(length(dfdx(fragPosition)), length(dfdy(fragPosition)));
        auto soak = [&]
        {
            auto uv = uvFor(heightRow0, heightRow1);
            auto mapped =
                sampleGrad(heightMaps, uv, heightLayer, heightUvX, heightUvY).x();
            auto height = select(heightRow1.w() > -0.5f, mapped, 0.5f);
            auto dry = Blocks::Shading::WetSurface {float3(constant(0.f), 0.f, 0.f),
                                                    roughness,
                                                    constant(0.f),
                                                    normalize(writtenNormal.get()),
                                                    constant(0.f)};
            auto wet = wetness.applyTo(dry,
                                       shelterHeights,
                                       fragPosition,
                                       geometricNormal,
                                       height,
                                       footprint);
            writtenRoughness = wet.roughness;
            writtenNormal = wet.normal;
            ringing = wet.puddle * wetness.weather.z();
        };
        ifThen(wetness.isOn(), soak);

        auto texels = Blocks::makeGBufferTexels(
            writtenNormal.get(), writtenRoughness.get(), currentClip, previousClip);
        texels.motion = Blocks::withResponsiveness(texels.motion, ringing.get());
        auto isDithered = isHair && parameters[2].w() > 0.5f;
        texels.motion = select(isDithered,
                               float4(texels.motion.xyz(), Blocks::ditheredCoverage),
                               texels.motion);
        Blocks::writeGBufferTexels(*this, texels);
    }
};
} // namespace EACPModels::Render
