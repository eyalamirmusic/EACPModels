#pragma once

#include "../Deformation.h"
#include "../Environment/LocalReflections.h"
#include "../Environment/ShIrradiance.h"
#include "../GpuModel.h"
#include "../Shadows/ShadowLayout.h"
#include "../Transmission/SceneColourSampling.h"
#include "EyeShading.h"
#include "HairShading.h"
#include "InstanceTransform.h"
#include "LayeredShading.h"
#include "ShaderFeatures.h"
#include "SkinShading.h"

#include <EACPModelsBlocks/Occlusion/ScreenOcclusionSampling.h>
#include <EACPModelsBlocks/Shading/Parallax.h>
#include <EACPModelsBlocks/Shading/RainOnGlass.h>
#include <EACPModelsBlocks/Shading/SceneUniforms.h>
#include <EACPModelsBlocks/Shading/Shading.h>
#include <EACPModelsBlocks/Shading/Skin.h>
#include <EACPModelsBlocks/Shading/Wetness.h>
#include <EACPModelsBlocks/Shadows/CascadedShadowReceiver.h>
#include <EACPModelsBlocks/Shadows/LocalShadowReceivers.h>
#include <EACPModelsBlocks/Water/CausticSampling.h>
#include <EACPModelsBlocks/Water/Water.h>
#include <EACPModelsBlocks/Wind/Wind.h>
#include <eacp/GPU/GPU.h>

#include <numbers>

namespace EACPModels::Render
{
inline constexpr float roughnessFloor = 0.03f;

// How much of a detail map's tile a pixel covers where skin's detail starts to
// fade, and where it is gone.
inline constexpr float detailFadeStart = 1.f / 64.f;
inline constexpr float detailFadeEnd = 1.f / 8.f;

inline GPU::Float clampedRoughness(const GPU::Float& roughness)
{
    return clamp(roughness, roughnessFloor, 1.f);
}

inline GPU::Float blurAboveRoughnessFloor(const GPU::Float& roughness)
{
    return max(roughness - roughnessFloor, 0.f) / (1.f - roughnessFloor);
}

inline GPU::Float componentOf(const GPU::Float4& value, int index)
{
    switch (index)
    {
        case 0:
            return value.x();
        case 1:
            return value.y();
        case 2:
            return value.z();
        default:
            return value.w();
    }
}

// One light as PbrShader reads it. kind is 0 directional, 1 point, 2 spot,
// 3 rect; direction is the way the light travels; colour is linear and
// intensity in glTF units (lux, or candela for point, spot and rect); range
// 0 is unlimited; the spot cone is saturate(cos * spotScale + spotOffset)^2.
// A rect light's halfWidth and halfHeight are its half edges in world space
// (PunctualLight's).
struct LightRecord
{
    GPU::Float3 position;
    GPU::Float range;
    GPU::Float3 direction;
    GPU::Float kind;
    GPU::Float3 colour;
    GPU::Float intensity;
    GPU::Float3 halfWidth;
    GPU::Float spotScale;
    GPU::Float3 halfHeight;
    GPU::Float spotOffset;

    EACP_SHADER_STRUCT(LightRecord,
                       position,
                       range,
                       direction,
                       kind,
                       colour,
                       intensity,
                       halfWidth,
                       spotScale,
                       halfHeight,
                       spotOffset)
};

// glTF metallic-roughness shading, following the Khronos glTF-Sample-Renderer:
// Lambert diffuse, GGX distribution, Smith height-correlated visibility and
// Schlick Fresnel (f90 = 1), punctual lights from a buffer and an ambient term
// from nine SH coefficients plus an optional prefiltered specular cube and
// BRDF table (see PbrEnvironment). The output is linear HDR radiance unless
// the encodeForDisplay override asks for a clamped gamma encode.
//
// Texture slots: 0-4 the samplers and 5-9 the textures of base colour,
// metallic-roughness, normal, occlusion and emissive, 10 the specular cube,
// 11 the BRDF table, 12-14 the shadow maps and 15 the material maps: all 16,
// so the scene colour transmission reads is a buffer. The samplers come
// first so they stay in the slots D3D12
// gives a per-bind sampler (0 to 7); the cube and the table sample through
// their declared TextureSampling (linear, clamped, linear mips), which every
// backend serves from its fixed samplers, so they need no sampler slot.
struct PbrShader final : Blocks::ComposedProgram
{
    GPU::Uniform<GPU::SamplerBinding> baseColourSampler;
    GPU::Uniform<GPU::SamplerBinding> metallicRoughnessSampler;
    GPU::Uniform<GPU::SamplerBinding> normalSampler;
    GPU::Uniform<GPU::SamplerBinding> occlusionSampler;
    GPU::Uniform<GPU::SamplerBinding> emissiveSampler;
    GPU::Uniform<GPU::Texture2D> baseColourTexture;
    GPU::Uniform<GPU::Texture2D> metallicRoughnessTexture;
    GPU::Uniform<GPU::Texture2D> normalTexture;
    GPU::Uniform<GPU::Texture2D> occlusionTexture;
    GPU::Uniform<GPU::Texture2D> emissiveTexture;
    GPU::Uniform<GPU::TextureCube> specularEnvironment;
    GPU::Uniform<GPU::Texture2D> brdfLut;
    GPU::Uniform<GPU::StructInputBuffer<LightRecord>> lights;

    GPU::Uniform<GPU::Float4x4> modelMatrix;
    GPU::Uniform<GPU::Float4x4> normalMatrix;
    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float3> cameraPosition;

    // Skinning (the hasSkinning variant): jointMatrices holds the draw's
    // palette, each joint matrix as four float4 columns, and the vertex
    // blends its four influences. Morphing (hasMorphTargets): morphDeltas is
    // the primitive's GpuMorphDelta buffer and morphWeights carries up to
    // maxActiveMorphTargets (weight, target) pairs: columns 0-1 the weights,
    // columns 2-3 the target indices, unused slots at weight 0. Morphs apply
    // before skinning, and both before modelMatrix: the palette is relative
    // to the skinned mesh node (see ModelDeformation::skinPalettes).
    GPU::Uniform<GPU::InputBuffer> jointMatrices;
    GPU::Uniform<GPU::InputBuffer> morphDeltas;
    GPU::Uniform<GPU::Float4x4> morphWeights;

    // EACP_SHADER takes at most 27 members, so the per-draw scalars travel
    // packed into matrix columns (see PbrBinding.cpp for the CPU side):
    // materialParameters: [0] base colour factor, [1] (metallic, roughness,
    //   normal scale, occlusion strength), [2] emissive factor in xyz and the
    //   alpha cutoff in w (0 unless masked), [3].x the morph target count,
    //   [3].y and [3].z the specular antialiasing variance and threshold
    //   (SpecularAntialiasing; 0 leaves the roughness alone), [3].w the
    //   weight the output is stored with for a luma-weighted resolve, which
    //   the scene colour transmission reads was stored with too (0 for none;
    //   see compressForResolve).
    // uvRow0s / uvRow1s: columns 0-3 are the base colour, metallic-roughness,
    //   normal and occlusion UvTransform rows in xyz; uvRow0s[i].w is the
    //   texCoord set (0 or 1). emissiveUv: [0] row 0 with texCoord in w, [1] row 1.
    // irradianceShA / irradianceShB: IrradianceSH coefficients 0-3 and 4-7 in
    //   the columns' xyz, already scaled by the environment intensity;
    //   coefficient 8 is (A[0].w, A[1].w, A[2].w), A[3].w is the bound
    //   specular cube's highest mip level and B[0].w what its radiance is
    //   scaled by: the environment intensity, or 1 for a local cube.
    GPU::Uniform<GPU::Float4x4> materialParameters;
    GPU::Uniform<GPU::Float4x4> uvRow0s;
    GPU::Uniform<GPU::Float4x4> uvRow1s;
    GPU::Uniform<GPU::Float2x4> emissiveUv;
    GPU::Uniform<GPU::UInt> lightCount;

    // RenderOptions::lightCutoff.
    GPU::Uniform<GPU::Float> lightCutoff;
    GPU::Uniform<GPU::Float4x4> irradianceShA;
    GPU::Uniform<GPU::Float4x4> irradianceShB;

    // Shadows (the hasShadows variant), texture slots 12-14: the directional
    // cascades, the spot lights' layers and one point light's cube, all depth
    // planes read through a LessEqual comparison, plus the frame's
    // ShadowRecords buffer saying which light reads which map and how. The
    // lookups are the blocks' (sampleCascadedShadow, sampleSpotShadow,
    // samplePointShadow), handed what they read from the records.
    GPU::Uniform<GPU::TextureDepth2DArray> cascadeShadowMaps;
    GPU::Uniform<GPU::TextureDepth2DArray> spotShadowMaps;
    GPU::Uniform<GPU::TextureDepthCube> pointShadowMap;
    GPU::Uniform<GPU::InputBuffer> shadowData;

    // KHR_materials_* (the hasSpecularExtension, hasClearcoat,
    // hasTransmission and hasVolume variants; ior is always read), texture
    // slot 15, the last of the 16: materialMaps holds the material's
    // MaterialMap layers (see MaterialMaps.h). materialExtensions: [0] the
    // specular colour factor in xyz and the specular factor in w, [1] (ior,
    // clearcoat factor, clearcoat roughness, clearcoat normal scale), [2]
    // (transmission factor, thickness factor, attenuation distance or 0 for
    // none), [3] the attenuation colour in xyz. materialMapUvs0-3: MaterialMap
    // k is in matrix k / 2, columns 2 (k % 2) and the next: its UvTransform
    // rows in xyz, the texCoord set in the first's w, its layer (-1 for none)
    // in the second's.
    GPU::Uniform<GPU::Texture2DArray> materialMaps;
    GPU::Uniform<GPU::Float4x4> materialExtensions;
    GPU::Uniform<GPU::Float4x4> materialMapUvs0;
    GPU::Uniform<GPU::Float4x4> materialMapUvs1;
    GPU::Uniform<GPU::Float4x4> materialMapUvs2;
    GPU::Uniform<GPU::Float4x4> materialMapUvs3;

    // Transmission through the scene (the hasTransmission variant): the
    // frame's SceneColourPyramid, a storage buffer because no texture slot is
    // left, and sceneColourInfo (1 with a pyramid bound or 0 for the
    // environment instead, its level count, log2 of level 0's width, unused).
    GPU::Uniform<GPU::InputBuffer> sceneColour;
    GPU::Uniform<GPU::Float4> sceneColourInfo;

    // The layered materials (the hasSheen, hasAnisotropy, hasIridescence,
    // hasDispersion, hasDiffuseTransmission and hasFlakes variants), their
    // maps MaterialMap 8 to 13 of materialMaps. materialLayers: [0] the sheen
    // colour factor in xyz and its roughness in w, [1] (iridescence factor,
    // its ior, thickness minimum, thickness maximum), [2] the diffuse
    // transmission colour in xyz and its factor in w, [3] (anisotropy
    // strength, its rotation, dispersion, height scale in metres, which the
    // hasParallax variant reads). flakeParameters: [0] the
    // flakes' colour in xyz and coverage in w, [1] (roughness, density per
    // uv unit, unused, unused).
    GPU::Uniform<GPU::Float4x4> materialMapUvs4;
    GPU::Uniform<GPU::Float4x4> materialMapUvs5;
    GPU::Uniform<GPU::Float4x4> materialMapUvs6;
    GPU::Uniform<GPU::Float4x4> materialLayers;
    GPU::Uniform<GPU::Float2x4> flakeParameters;

    // The LTC tables rect lights are shaded with and the sheen albedo
    // (EACPModels::shadingTableRecords), a storage buffer for want of a
    // texture slot, filtered by hand. With water it is the caustics' buffer,
    // which leads with the same tables.
    GPU::Uniform<GPU::InputBuffer> shadingTables;

    // Ray-traced lighting (the hasTracedLighting variant): the records
    // Blocks::TracedLighting composed this frame, a storage buffer as no
    // texture slot is left, three per trace pixel (TraceResolve.h), read
    // under the fragment with a depth-aware bilinear filter. tracedGrid: the
    // trace grid's width and height, then one over the target's width and
    // height. tracedLights: the light each of the three visibility channels
    // holds, -1 for none, and in w 1 where the shadow maps hold casters the
    // tracer leaves out (TraceGeometry::shadowMapsHoldMore). tracedView: the
    // view direction in xyz, which the fragment's depth is measured along, and
    // in w 1 where the records hold traced global illumination, which replaces
    // the irradiance's. In the hasScreenOcclusion variant it holds
    // Blocks::ScreenOcclusion's records instead, one per pixel of the grid.
    GPU::Uniform<GPU::InputBuffer> traced;
    GPU::Uniform<GPU::Float4> tracedGrid;
    GPU::Uniform<GPU::Float4> tracedLights;
    GPU::Uniform<GPU::Float4> tracedView;

    // MaterialMap 14 (the detail normal map, its tiling in the rows) and 15
    // (height).
    GPU::Uniform<GPU::Float4x4> materialMapUvs7;

    // RenderOptions::fog over every surface, and taken back off the scene
    // seen through glass before the glass is fogged; no density while off.
    Blocks::HazeUniforms haze;

    // RenderOptions::rainOnGlass, bending the normal of transmissive draws
    // (the hasTransmission variant) by a runtime branch; off elsewhere.
    Blocks::RainOnGlassUniforms rain;

    // RenderOptions::water, by runtime branches: tilting the normal of the
    // materials that are the water's surface, and focusing the punctual
    // lights on what lies below it.
    Blocks::WaterUniforms water;

    // The light RenderOptions::waterSurface gathers under it and mirrors over
    // it. This, the wind and the wetness are compiled into the hasWeather
    // variant alone, by runtime branches there. causticLight: the index of
    // the sun it is made of in x. The map stands after the tables in shadingTables:
    // the seven storage buffers here (lights, joints, morphs, shadows, scene
    // colour, shading tables, traced lighting) are all that fit on Metal.
    Blocks::CausticUniforms caustics;
    GPU::Uniform<GPU::Float4> causticLight;

    // RenderOptions::wind, moving the vertices of the materials that sway.
    Blocks::WindUniforms wind;

    // RenderOptions::wetness on what is lit and not glass, by a runtime
    // branch. Its shelter's heights stand after the tables in shadingTables
    // too, ahead of the caustics.
    Blocks::WetnessUniforms wetness;

    // Light captured in the room (the hasLocalLighting variant, from
    // PbrEnvironment::local): specularEnvironment then holds the room's cube,
    // read as projectOntoRoom has it. localLightingOrigin: where it was
    // captured, and in w 1 to project onto the room's bounds.
    // localLightingMinimum and localLightingMaximum: those bounds, the
    // latter's w how fast the projection fades outside them.
    GPU::Uniform<GPU::Float4> localLightingOrigin;
    GPU::Uniform<GPU::Float4> localLightingMinimum;
    GPU::Uniform<GPU::Float4> localLightingMaximum;

    // Material::surface, for the surfaceModel variants, and the detail normal
    // map's strength: [0] the skin's scatter radius in metres in xyz and the
    // second highlight's roughness scale in w, [1] (the iris's radius in uv
    // units, the hair's shift in radians, 1 for hashed hair alpha, the detail
    // strength, 0 without a detail layer), [2] the world's units in a metre in
    // x, hairAlphaStep's value in y and the base colour texture's size in zw.
    // The size comes from here because MoltenVK rejects a shader that asks
    // dimensions() of a texture it samples through a SamplerBinding.
    GPU::Uniform<GPU::Float4x4> surfaceParameters;

    // EACP_SHADER's list stops at 27 members, so the reflection is written
    // out as lists, the shadow members after the rest, then the material
    // extensions and the scene colour, then the layered materials, then the
    // traced lighting, then the height map's matrix, then the fog, then the
    // rain, then the water, then the caustics, then the wind, then the wetness,
    // then the local lighting, then the surface settings, so every slot the
    // others had stays where it was.
    void reflectMembers(eacp::GPU::ShaderVisitor& visitor) override
    {
        reflectSurfaceMembers(visitor);
        EACP_GPU_FIELDS(
            visitor, cascadeShadowMaps, spotShadowMaps, pointShadowMap, shadowData)
        EACP_GPU_FIELDS(visitor,
                        materialMaps,
                        materialExtensions,
                        materialMapUvs0,
                        materialMapUvs1,
                        materialMapUvs2,
                        materialMapUvs3)
        EACP_GPU_FIELDS(visitor, sceneColour, sceneColourInfo)
        EACP_GPU_FIELDS(visitor,
                        materialMapUvs4,
                        materialMapUvs5,
                        materialMapUvs6,
                        materialLayers,
                        flakeParameters,
                        shadingTables)
        EACP_GPU_FIELDS(visitor, traced, tracedGrid, tracedLights, tracedView)
        EACP_GPU_FIELDS(visitor, materialMapUvs7, lightCutoff)
        haze.visit(visitor);
        rain.visit(visitor);
        water.visit(visitor);
        caustics.visit(visitor);
        EACP_GPU_FIELDS(visitor, causticLight)
        wind.visit(visitor);
        wetness.visit(visitor);
        EACP_GPU_FIELDS(
            visitor, localLightingOrigin, localLightingMinimum, localLightingMaximum)
        EACP_GPU_FIELDS(visitor, surfaceParameters)
    }

    void reflectSurfaceMembers(eacp::GPU::ShaderVisitor& visitor) {
        EACP_GPU_FIELDS(visitor,
                        baseColourSampler,
                        metallicRoughnessSampler,
                        normalSampler,
                        occlusionSampler,
                        emissiveSampler,
                        baseColourTexture,
                        metallicRoughnessTexture,
                        normalTexture,
                        occlusionTexture,
                        emissiveTexture,
                        specularEnvironment,
                        brdfLut,
                        lights,
                        jointMatrices,
                        morphDeltas,
                        morphWeights,
                        modelMatrix,
                        normalMatrix,
                        viewProjection,
                        cameraPosition,
                        materialParameters,
                        uvRow0s,
                        uvRow1s,
                        emissiveUv,
                        lightCount,
                        irradianceShA,
                        irradianceShB)}

    PbrShader()
        : PbrShader(PbrShadingRate::PerPixel)
    {
    }

    explicit PbrShader(PbrShadingRate rateToShadeAt,
                       PbrOutput outputToWrite = PbrOutput::Colour)
        : shadingRate(rateToShadeAt)
        , output(outputToWrite)
    {
        auto smoothClamped = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                                   GPU::TextureAddressMode::Clamp};
        specularEnvironment.sampling = smoothClamped;
        brdfLut.sampling = smoothClamped;

        auto shadowCompare = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                                   GPU::TextureAddressMode::Clamp,
                                                   GPU::TextureCompare::LessEqual};
        cascadeShadowMaps.sampling = shadowCompare;
        spotShadowMaps.sampling = shadowCompare;
        pointShadowMap.sampling = shadowCompare;

        materialMaps.sampling = GPU::TextureSampling {
            GPU::TextureFilter::Linear, GPU::TextureAddressMode::Repeat};
        compile();
        haze.set(Blocks::FogSettings {});
    }

    void define() override
    {
        using eacp::GPU::abs;
        using eacp::GPU::Bool;
        using eacp::GPU::clamp;
        using eacp::GPU::cos;
        using eacp::GPU::cross;
        using eacp::GPU::dfdx;
        using eacp::GPU::dfdy;
        using eacp::GPU::dot;
        using eacp::GPU::exp2;
        using eacp::GPU::Float;
        using eacp::GPU::float2;
        using eacp::GPU::Float3;
        using eacp::GPU::float3;
        using eacp::GPU::Float4;
        using eacp::GPU::float4;
        using eacp::GPU::floor;
        using eacp::GPU::fwidth;
        using eacp::GPU::length;
        using eacp::GPU::max;
        using eacp::GPU::min;
        using eacp::GPU::normalize;
        using eacp::GPU::pow;
        using eacp::GPU::reflect;
        using eacp::GPU::refract;
        using eacp::GPU::rsqrt;
        using eacp::GPU::sample;
        using eacp::GPU::sampleCompareLevel;
        using eacp::GPU::sampleGrad;
        using eacp::GPU::sampleLevel;
        using eacp::GPU::select;
        using eacp::GPU::sin;
        using eacp::GPU::smoothstep;
        using eacp::GPU::sqrt;
        using eacp::GPU::toInt;
        using eacp::GPU::toUInt;
        constexpr auto pi = std::numbers::pi_v<float>;

        auto hasBaseColourMap =
            overrideConstant<Bool>("hasBaseColourTexture", false);
        auto hasMetallicRoughnessMap =
            overrideConstant<Bool>("hasMetallicRoughnessTexture", false);
        auto hasNormalMap = overrideConstant<Bool>("hasNormalTexture", false);
        auto hasOcclusionMap = overrideConstant<Bool>("hasOcclusionTexture", false);
        auto hasEmissiveMap = overrideConstant<Bool>("hasEmissiveTexture", false);
        auto isUnlit = overrideConstant<Bool>("unlit", false);
        auto hasSpecularIbl =
            overrideConstant<Bool>("hasSpecularEnvironment", false);
        auto hasSkinning = overrideConstant<Bool>("hasSkinning", false);
        auto hasMorphTargets = overrideConstant<Bool>("hasMorphTargets", false);
        auto hasShadows = overrideConstant<Bool>("hasShadows", false);
        auto hasSpecularExtension =
            overrideConstant<Bool>("hasSpecularExtension", false);
        auto hasClearcoat = overrideConstant<Bool>("hasClearcoat", false);
        auto hasTransmission = overrideConstant<Bool>("hasTransmission", false);
        auto hasVolume = overrideConstant<Bool>("hasVolume", false);
        auto hasSheen = overrideConstant<Bool>("hasSheen", false);
        auto hasAnisotropy = overrideConstant<Bool>("hasAnisotropy", false);
        auto hasIridescence = overrideConstant<Bool>("hasIridescence", false);
        auto hasDispersion = overrideConstant<Bool>("hasDispersion", false);
        auto hasDiffuseTransmission =
            overrideConstant<Bool>("hasDiffuseTransmission", false);
        auto hasFlakes = overrideConstant<Bool>("hasFlakes", false);
        auto hasParallax = overrideConstant<Bool>("hasParallax", false);
        auto multiscatterSpecular =
            overrideConstant<Bool>("multiscatterSpecular", false);
        auto hasTracedLighting = overrideConstant<Bool>("hasTracedLighting", false);
        auto hasWeather = overrideConstant<Bool>("hasWeather", false);
        auto hasLocalLighting = overrideConstant<Bool>("hasLocalLighting", false);
        auto hasScreenOcclusion =
            overrideConstant<Bool>("hasScreenOcclusion", false);

        auto surfaceModel = overrideConstant<GPU::Int>(
            "surfaceModel", static_cast<int>(SurfaceModel::Standard));
        auto isSkin = surfaceModel == static_cast<int>(SurfaceModel::Skin);
        auto isEye = surfaceModel == static_cast<int>(SurfaceModel::Eye);
        auto isHair = surfaceModel == static_cast<int>(SurfaceModel::Hair);
        auto isReducedHair = overrideConstant<Bool>("reducedHair", false);

        auto restPosition = vertexInput(&GpuVertex::position);
        auto restNormal = vertexInput(&GpuVertex::normal);
        auto restTangent = vertexInput(&GpuVertex::tangent);
        auto uv0 = vertexInput(&GpuVertex::uv0);
        auto uv1 = vertexInput(&GpuVertex::uv1);
        auto colour = vertexInput(&GpuVertex::colour);
        auto joints = vertexInput(&GpuVertex::joints);
        auto jointWeights = vertexInput(&GpuVertex::weights);
        auto restCurvature = vertexInput(&GpuVertex::curvature);
        auto instance = pullSwitchableInstanceTransform(*this);

        auto morphTargetCount = toUInt(materialParameters[3].x());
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

        auto jointColumn = [&](const GPU::UInt& joint, unsigned column)
        { return jointMatrices.read4(joint * 4u + column); };
        auto skinColumn = [&](unsigned column)
        {
            return jointColumn(joints.x(), column) * jointWeights.x()
                   + jointColumn(joints.y(), column) * jointWeights.y()
                   + jointColumn(joints.z(), column) * jointWeights.z()
                   + jointColumn(joints.w(), column) * jointWeights.w();
        };
        auto skinX = skinColumn(0u);
        auto skinY = skinColumn(1u);
        auto skinZ = skinColumn(2u);
        auto skinW = skinColumn(3u);
        auto skinDirection = [&](const Float3& d)
        { return (skinX * d.x() + skinY * d.y() + skinZ * d.z()).xyz(); };
        auto skinPoint = [&](const Float3& p)
        { return (skinX * p.x() + skinY * p.y() + skinZ * p.z() + skinW).xyz(); };

        auto morphedPosition = morphed(restPosition, 0u);
        auto morphedNormal = morphed(restNormal, 1u);
        auto morphedTangent = morphed(restTangent.xyz(), 2u);

        auto position =
            select(hasSkinning, skinPoint(morphedPosition), morphedPosition);
        auto normal =
            select(hasSkinning, skinDirection(morphedNormal), morphedNormal);
        auto tangent = float4(
            select(hasSkinning, skinDirection(morphedTangent), morphedTangent),
            restTangent.w());

        auto calmPosition = modelMatrix * float4(instance.point(position), 1.f);
        auto windOrigin =
            (modelMatrix
             * float4(instance.point(float3(constant(0.f), 0.f, 0.f)), 1.f))
                .xyz();
        auto blownPosition =
            calmPosition
            + float4(wind.now(calmPosition.xyz(), windOrigin, uv1), 0.f);
        auto worldPosition = select(hasWeather, blownPosition, calmPosition);
        setPosition(viewProjection * worldPosition);

        auto localBitangent = cross(normal, tangent.xyz()) * tangent.w();

        auto surface = surfaceInterpolation();
        auto fragPosition = varying(worldPosition.xyz(), surface);
        auto fragOrigin =
            varying((modelMatrix
                     * float4(instance.point(float3(constant(0.f), 0.f, 0.f)), 1.f))
                        .xyz());
        auto fragNormal = varying(
            (normalMatrix * float4(instance.normal(normal), 0.f)).xyz(), surface);
        auto fragTangent = varying(
            (modelMatrix * float4(instance.direction(tangent.xyz()), 0.f)).xyz(),
            surface);
        auto fragBitangent = varying(
            (modelMatrix * float4(instance.direction(localBitangent), 0.f)).xyz(),
            surface);
        auto worldAxisLength = [&](float x, float y, float z)
        {
            auto axis = instance.direction(float3(constant(x), y, z));
            return length((modelMatrix * float4(axis, 0.f)).xyz());
        };
        auto fragModelScale = varying(float3(worldAxisLength(1.f, 0.f, 0.f),
                                             worldAxisLength(0.f, 1.f, 0.f),
                                             worldAxisLength(0.f, 0.f, 1.f)));

        // A joint palette may hold a scale of its own, which the skinned
        // normal is longer by.
        auto poseScale = length(normal) / max(length(morphedNormal), 1e-6f);
        auto restScale =
            (worldAxisLength(1.f, 0.f, 0.f) + worldAxisLength(0.f, 1.f, 0.f)
             + worldAxisLength(0.f, 0.f, 1.f))
            / 3.f;
        // An eye's tilt in its place is an angle's, and has no scale.
        auto fragCurvature =
            varying(select(isEye,
                           restCurvature,
                           restCurvature / max(poseScale * restScale, 1e-6f)));
        auto interpolatedUv0 = varying(uv0, surface);
        auto interpolatedUv1 = varying(uv1, surface);
        auto fragColour = varying(colour, surface);

        auto upAxis = float3(constant(0.f), 1.f, 0.f);
        auto faceSign = select(frontFacing(), constant(1.f), constant(-1.f));
        auto geometricNormal = select(dot(fragNormal, fragNormal) > 1e-12f,
                                      normalize(fragNormal),
                                      upAxis)
                               * faceSign;
        auto surfaceTangent = fragTangent * faceSign;
        auto surfaceBitangent = fragBitangent * faceSign;
        auto tangentFrameUsable =
            dot(surfaceTangent, surfaceTangent) > 1e-12f
            && dot(surfaceBitangent, surfaceBitangent) > 1e-12f;
        auto v = normalize(cameraPosition - fragPosition);

        auto mapUvMatrices =
            Array<const GPU::Uniform<GPU::Float4x4>*, materialMapUvMatrices> {
                &materialMapUvs0,
                &materialMapUvs1,
                &materialMapUvs2,
                &materialMapUvs3,
                &materialMapUvs4,
                &materialMapUvs5,
                &materialMapUvs6,
                &materialMapUvs7};
        auto mapColumn = [&](MaterialMap map, int column)
        {
            auto index = indexOf(map);
            return (*mapUvMatrices[index / 2])[(index % 2) * 2 + column];
        };
        auto mapLayer = [&](MaterialMap map) { return mapColumn(map, 1).w(); };
        auto hasMap = [&](MaterialMap map) { return mapLayer(map) > -0.5f; };
        auto transformUv = [&](const GPU::Float4& row0,
                               const GPU::Float4& row1,
                               const GPU::Float2& uv)
        {
            auto homogeneous = float3(uv, 1.f);
            return float2(dot(row0.xyz(), homogeneous),
                          dot(row1.xyz(), homogeneous));
        };

        auto heightRow0 = mapColumn(MaterialMap::height, 0);
        auto heightRow1 = mapColumn(MaterialMap::height, 1);
        auto heightOnUv1 = heightRow0.w() > 0.5f;
        auto heightChannelUv = select(heightOnUv1, interpolatedUv1, interpolatedUv0);
        auto heightUv = transformUv(heightRow0, heightRow1, heightChannelUv);
        auto heightUvX = dfdx(heightUv);
        auto heightUvY = dfdy(heightUv);
        auto heightLayer =
            toInt(floor(max(mapLayer(MaterialMap::height), 0.f) + 0.5f));
        auto heightScale = materialLayers[3].w();
        auto worldHeightScale =
            heightScale * dot(fragModelScale, float3(constant(1.f), 1.f, 1.f) / 3.f);
        auto parallaxGradients = Blocks::Shading::surfaceUvGradients(
            fragPosition, heightChannelUv, geometricNormal);

        auto parallaxOffset = var(float2(constant(0.f), 0.f));
        ifThen(hasParallax && tangentFrameUsable && hasMap(MaterialMap::height)
                   && heightScale > 0.f,
               [&]
               {
                   auto depthAt = [&](const GPU::Float2& offset)
                   {
                       auto uv = transformUv(
                           heightRow0, heightRow1, heightChannelUv + offset);
                       auto height = sampleGrad(
                           materialMaps, uv, heightLayer, heightUvX, heightUvY);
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
        auto fragUv0 =
            interpolatedUv0 + select(heightOnUv1, noOffset, parallaxOffset.get());
        auto fragUv1 =
            interpolatedUv1 + select(heightOnUv1, parallaxOffset.get(), noOffset);

        auto baseColourFactor = materialParameters[0];
        auto scalarFactors = materialParameters[1];
        auto metallicFactor = scalarFactors.x();
        auto roughnessFactor = scalarFactors.y();
        auto normalScale = scalarFactors.z();
        auto occlusionStrength = scalarFactors.w();
        auto emissiveFactor = materialParameters[2].xyz();
        auto alphaCutoff = materialParameters[2].w();

        const auto& shLow = irradianceShA;
        const auto& shHigh = irradianceShB;
        auto shLast = float4(shLow[0].w(), shLow[1].w(), shLow[2].w(), 0.f);
        auto irradianceSh = Array<Float4, shCoefficientCount> {shLow[0],
                                                               shLow[1],
                                                               shLow[2],
                                                               shLow[3],
                                                               shHigh[0],
                                                               shHigh[1],
                                                               shHigh[2],
                                                               shHigh[3],
                                                               shLast};
        auto specularMaxLevel = shLow[3].w();
        auto environmentIntensity = shHigh[0].w();

        auto uvFor = [&](const GPU::Float4& row0, const GPU::Float4& row1)
        {
            return transformUv(
                row0, row1, select(row0.w() > 0.5f, fragUv1, fragUv0));
        };

        auto white = float4(constant(1.f), 1.f, 1.f, 1.f);
        auto mapSample = [&](MaterialMap map)
        {
            auto uv = uvFor(mapColumn(map, 0), mapColumn(map, 1));
            auto layer = max(mapLayer(map), 0.f);
            return select(hasMap(map), sample(materialMaps, uv, layer), white);
        };

        // An eye is seen through its cornea: the iris where the view ray bent
        // there meets it, in the frame of the way the eye looks.
        const auto& irisDefaults = Blocks::defaultIrisShape;
        const auto& ringDefaults = Blocks::defaultLimbalRing;
        auto irisRadius = max(surfaceParameters[1].x(), 1e-4f);
        auto irisShape =
            Blocks::IrisShapeValues {irisRadius,
                                     constant(irisDefaults.chamberDepth),
                                     constant(irisDefaults.indexOfRefraction),
                                     constant(irisDefaults.edgeWidth)};
        auto eyeUv = select(uvRow0s[0].w() > 0.5f, interpolatedUv1, interpolatedUv0);
        auto eyeUvGradients = Blocks::Shading::surfaceUvGradients(
            fragPosition, eyeUv, geometricNormal);
        auto fromIrisCentre = eyeUv - 0.5f;
        auto eyeFrame = EyeShading::frameAt(geometricNormal,
                                            surfaceTangent,
                                            eyeUvGradients.v,
                                            fromIrisCentre,
                                            fragCurvature);
        auto irisOffset = var(noOffset);
        ifThen(isEye && tangentFrameUsable,
               [&]
               {
                   irisOffset = Blocks::irisRefraction(
                       irisShape, fromIrisCentre, eyeFrame.toLocal(v));
               });
        auto placeOnIris = fromIrisCentre + irisOffset.get();
        auto irisShare = EyeShading::irisShare(length(placeOnIris) / irisRadius);

        auto baseUv = uvFor(uvRow0s[0], uvRow1s[0]);
        auto seenBase =
            var(select(hasBaseColourMap,
                       sample(baseColourTexture, baseColourSampler, baseUv),
                       white));

        // The level of detail goes by the surface's own coordinates: the
        // offset's change where the iris ends would blur a ring there.
        ifThen(isEye && hasBaseColourMap,
               [&]
               {
                   auto seenUv =
                       transformUv(uvRow0s[0],
                                   uvRow1s[0],
                                   select(uvRow0s[0].w() > 0.5f, fragUv1, fragUv0)
                                       + irisOffset.get());
                   seenBase = sampleGrad(baseColourTexture,
                                         baseColourSampler,
                                         seenUv,
                                         dfdx(baseUv),
                                         dfdy(baseUv));
               });
        ifThen(isEye,
               [&]
               {
                   auto ring = Blocks::LimbalRingValues {
                       irisRadius,
                       irisRadius * (ringDefaults.width / ringDefaults.radius),
                       constant(ringDefaults.strength)};
                   auto kept = Blocks::limbalDarkening(ring, length(placeOnIris));
                   auto seen = seenBase.get();
                   seenBase = float4(seen.xyz() * kept, seen.w());
               });
        auto base = seenBase.get() * baseColourFactor * fragColour;

        auto alphaMasked = alphaCutoff > 0.f;
        auto baseTextureSize =
            float2(surfaceParameters[2].z(), surfaceParameters[2].w());
        auto strandDifference =
            HairShading::strandDifference(baseUv, baseTextureSize);
        auto hairIsCutAway =
            HairShading::isCutAway(base.w(),
                                   alphaCutoff,
                                   surfaceParameters[2].y(),
                                   fragmentCoordinate().xy(),
                                   length(fragPosition - cameraPosition),
                                   baseUv,
                                   baseTextureSize);
        auto isCutAway = select(isHair, hairIsCutAway, base.w() < alphaCutoff);
        ifThen(alphaMasked && isCutAway, [this] { discard(); });
        auto alpha = select(alphaMasked, constant(1.f), base.w());

        auto mrUv = uvFor(uvRow0s[1], uvRow1s[1]);
        auto mrSample =
            select(hasMetallicRoughnessMap,
                   sample(metallicRoughnessTexture, metallicRoughnessSampler, mrUv),
                   white);
        auto materialRoughness = clampedRoughness(roughnessFactor * mrSample.y());
        auto materialMetallic = clamp(metallicFactor * mrSample.z(), 0.f, 1.f);

        auto occlusionUv = uvFor(uvRow0s[3], uvRow1s[3]);
        auto occlusionSample =
            select(hasOcclusionMap,
                   sample(occlusionTexture, occlusionSampler, occlusionUv),
                   white);
        auto materialOcclusion =
            1.f + occlusionStrength * (occlusionSample.x() - 1.f);

        // The traced lighting under this fragment: the reflected radiance
        // and its weight, and the three lights' visibility and the
        // occlusion, each a bilinear blend of the four trace pixels around
        // it weighted toward those at its own depth.
        auto tracedReflection = var(float4(constant(0.f), 0.f, 0.f, 0.f));
        auto tracedVisibility = var(float4(constant(1.f), 1.f, 1.f, 1.f));

        // The bounced diffuse light (irradiance over pi) times its weight,
        // then the weight, 0 where none was traced. The little every drawn
        // tap keeps whatever its depth stands in for a fragment none of them
        // matches.
        auto tracedBounce = var(float4(constant(0.f), 0.f, 0.f, 0.f));

        ifThen(
            hasTracedLighting,
            [&]
            {
                auto gridSize = tracedGrid.xy();
                auto screenUv = fragmentCoordinate().xy() * tracedGrid.zw();
                auto texel = screenUv * gridSize - 0.5f;
                auto origin = floor(texel);
                auto blend = texel - origin;
                auto depth =
                    max(dot(fragPosition - cameraPosition, tracedView.xyz()), 1e-3f);

                auto reflectionSum = var(float4(constant(0.f), 0.f, 0.f, 0.f));
                auto visibilitySum = var(float4(constant(0.f), 0.f, 0.f, 0.f));
                auto weightSum = var(constant(0.f));
                auto plainReflection = var(float4(constant(0.f), 0.f, 0.f, 0.f));
                auto plainVisibility = var(float4(constant(0.f), 0.f, 0.f, 0.f));

                for (int corner = 0; corner < 4; ++corner)
                {
                    auto dx = static_cast<float>(corner % 2);
                    auto dy = static_cast<float>(corner / 2);
                    auto x = clamp(origin.x() + dx, 0.f, gridSize.x() - 1.f);
                    auto y = clamp(origin.y() + dy, 0.f, gridSize.y() - 1.f);
                    auto record = toUInt(y * gridSize.x() + x) * 3u;
                    auto reflected = traced.read4(record);
                    auto visible = traced.read4(record + 1u);
                    auto depthAndBounce = traced.read4(record + 2u);
                    auto tapDepth = depthAndBounce.x();
                    auto across = corner % 2 == 0 ? 1.f - blend.x() : blend.x();
                    auto down = corner / 2 == 0 ? 1.f - blend.y() : blend.y();
                    auto bilinear = across * down;
                    auto drawn = select(tapDepth >= 0.f, constant(1.f), 0.f);
                    auto sameSurface =
                        exp(-abs(tapDepth - depth) / (depth * 0.05f)) * drawn;
                    auto weight = bilinear * sameSurface;
                    auto bounceWeight = weight + bilinear * drawn * 1e-3f;
                    auto bounce = float3(
                        depthAndBounce.y(), depthAndBounce.z(), depthAndBounce.w());
                    tracedBounce = tracedBounce.get()
                                   + float4(bounce * bounceWeight, bounceWeight);
                    reflectionSum = reflectionSum.get() + reflected * weight;
                    visibilitySum = visibilitySum.get() + visible * weight;
                    weightSum = weightSum.get() + weight;
                    plainReflection = plainReflection.get() + reflected * bilinear;
                    plainVisibility = plainVisibility.get() + visible * bilinear;
                }

                auto kept = weightSum.get() > 1e-4f;
                auto scale = 1.f / max(weightSum.get(), 1e-4f);
                tracedReflection =
                    select(kept, reflectionSum.get() * scale, plainReflection.get());
                tracedVisibility =
                    select(kept, visibilitySum.get() * scale, plainVisibility.get());
            });

        auto tracedVisibilityOf = [&](const GPU::UInt& light)
        {
            auto index = GPU::toFloat(light);
            auto visible = tracedVisibility.get();
            return select(
                index == tracedLights.x(),
                visible.x(),
                select(index == tracedLights.y(),
                       visible.y(),
                       select(index == tracedLights.z(), visible.z(), 1.f)));
        };

        // What the surfaces around leave of the ambient and the direct light.
        auto screenLight = var(float2(constant(1.f), 1.f));
        ifThen(hasScreenOcclusion,
               [&]
               {
                   auto depth = max(
                       dot(fragPosition - cameraPosition, tracedView.xyz()), 1e-3f);
                   screenLight = Blocks::sampleScreenOcclusion(
                       traced,
                       tracedGrid.xy(),
                       fragmentCoordinate().xy() * tracedGrid.zw(),
                       depth);
               });

        auto occlusion =
            materialOcclusion * tracedVisibility.get().w() * screenLight.get().x();

        auto bounceWeight = tracedBounce.get().w();
        auto hasTracedBounce =
            hasTracedLighting && tracedView.w() > 0.5f && bounceWeight > 1e-6f;
        auto bouncedRadiance = tracedBounce.get().xyz() / max(bounceWeight, 1e-6f);

        auto emissiveTexCoords = uvFor(emissiveUv[0], emissiveUv[1]);
        auto emissiveSample =
            select(hasEmissiveMap,
                   sample(emissiveTexture, emissiveSampler, emissiveTexCoords),
                   white);
        auto emissive = emissiveFactor * emissiveSample.xyz();

        auto normalUv = uvFor(uvRow0s[2], uvRow1s[2]);
        auto encodedNormal = Blocks::Shading::decodeTangentNormal(
            sample(normalTexture, normalSampler, normalUv));
        auto tangentNormal =
            float3(encodedNormal.xy() * normalScale, encodedNormal.z());
        auto mappedNormal =
            normalize(normalize(surfaceTangent) * tangentNormal.x()
                      + normalize(surfaceBitangent) * tangentNormal.y()
                      + geometricNormal * tangentNormal.z());
        auto broadNormal = select(
            hasNormalMap && tangentFrameUsable, mappedNormal, geometricNormal);

        // Skin's pores and fine lines: the detail normal turned onto the
        // normal map's (reoriented normal mapping), so that both keep their
        // full slope, and gone before its tiles are too small to draw.
        auto hasSkinDetail =
            isSkin && tangentFrameUsable && hasMap(MaterialMap::detailNormal);
        auto detailUv = uvFor(mapColumn(MaterialMap::detailNormal, 0),
                              mapColumn(MaterialMap::detailNormal, 1));
        auto detailTilesPerPixel = length(fwidth(detailUv));
        auto detailStrength =
            surfaceParameters[1].w()
            * (1.f
               - smoothstep(detailFadeStart, detailFadeEnd, detailTilesPerPixel));
        auto encodedDetail = Blocks::Shading::decodeTangentNormal(
            mapSample(MaterialMap::detailNormal));
        auto detailNormal = normalize(
            float3(encodedDetail.xy() * detailStrength, encodedDetail.z()));
        auto straightUp = float3(constant(0.f), 0.f, 1.f);
        auto broadTangentNormal =
            select(hasNormalMap, normalize(tangentNormal), straightUp);
        auto turnAxis = broadTangentNormal + straightUp;
        auto turnedFrom = detailNormal * float3(constant(-1.f), -1.f, 1.f);
        auto detailedTangentNormal =
            turnAxis * (dot(turnAxis, turnedFrom) / max(turnAxis.z(), 1e-4f))
            - turnedFrom;
        auto detailedNormal =
            normalize(normalize(surfaceTangent) * detailedTangentNormal.x()
                      + normalize(surfaceBitangent) * detailedTangentNormal.y()
                      + geometricNormal * detailedTangentNormal.z());
        auto surfaceNormal = select(hasSkinDetail, detailedNormal, broadNormal);

        // The detail map has no height: its slopes stand for the pores' walls,
        // which see less of the light the shine is made of.
        auto skinCavity =
            select(hasSkinDetail,
                   Blocks::skinCavity(encodedDetail.z(), detailStrength),
                   constant(1.f));

        auto rainedNormal = var(surfaceNormal);
        ifThen(isEye && tangentFrameUsable,
               [&]
               {
                   auto ofIris =
                       EyeShading::irisNormal(eyeFrame, placeOnIris / irisRadius);
                   rainedNormal = normalize(mix(surfaceNormal, ofIris, irisShare));
               });
        ifThen(
            hasTransmission && rain.active(),
            [&]
            { rainedNormal = rain.bend(surfaceNormal, fragPosition, fragOrigin); });
        auto waterPixel = Blocks::WaterUniforms::footprint(fragPosition);
        ifThen(water.ripples(),
               [&]
               {
                   rainedNormal =
                       water.bend(rainedNormal.get(), fragPosition, waterPixel);
               });
        auto underWater = water.covers(fragPosition);

        // The rain on the surface itself, before anything is worked out from
        // its colour, roughness and normal.
        auto wetColour = var(base.xyz());
        auto wetRoughness = var(materialRoughness);
        auto wetMetallic = var(materialMetallic);
        auto wetFootprint =
            max(length(dfdx(fragPosition)), length(dfdy(fragPosition)));
        auto soak = [&]
        {
            auto uv = uvFor(heightRow0, heightRow1);
            auto mapped =
                sampleGrad(materialMaps, uv, heightLayer, heightUvX, heightUvY).x();
            auto height = select(hasMap(MaterialMap::height), mapped, 0.5f);
            auto dry = Blocks::Shading::WetSurface {wetColour.get(),
                                                    wetRoughness.get(),
                                                    wetMetallic.get(),
                                                    rainedNormal.get(),
                                                    constant(0.f)};
            auto wet = wetness.applyTo(dry,
                                       shadingTables,
                                       fragPosition,
                                       geometricNormal,
                                       height,
                                       wetFootprint);
            wetColour = wet.colour;
            wetRoughness = wet.roughness;
            wetMetallic = wet.metallic;
            rainedNormal = wet.normal;
        };
        ifThen(hasWeather, [&] { ifThen(wetness.isOn(), soak); });

        auto metallic =
            select(isSkin || isEye || isHair, constant(0.f), wetMetallic.get());
        auto n = rainedNormal.get();

        auto antialiasing = materialParameters[3];
        auto resolveWeight = antialiasing.w();
        auto antialiased = [&](const Float& surfaceRoughness, const Float3& normal)
        {
            return Blocks::Shading::antialiasedRoughness(
                surfaceRoughness, normal, antialiasing.y(), antialiasing.z());
        };
        auto roughness = antialiased(wetRoughness.get(), n);

        auto nDotV = clamp(dot(n, v), 1e-4f, 1.f);

        const auto& extensionFactors = materialExtensions;
        auto srgbChannelToLinear = [&](const Float& encoded)
        {
            return select(encoded <= 0.04045f,
                          encoded * (1.f / 12.92f),
                          pow(max((encoded + 0.055f) * (1.f / 1.055f), 0.f), 2.4f));
        };
        auto srgbToLinear = [&](const Float3& encoded)
        {
            return float3(srgbChannelToLinear(encoded.x()),
                          srgbChannelToLinear(encoded.y()),
                          srgbChannelToLinear(encoded.z()));
        };
        auto splat = [&](const Float& value) { return float3(value, value, value); };
        auto one = float3(constant(1.f), 1.f, 1.f);

        // Skin's two highlights, and the one roughness between them that its
        // single read of the environment stands in for both with. Skin reflects
        // what skin does whatever the material's ior; KHR_materials_specular's
        // weight and its map still scale it.
        const auto& skinDefaults = Blocks::defaultSkinSpecular;
        auto tightShare = skinDefaults.tightShare;
        auto skinSpecular =
            Blocks::SkinSpecularValues {constant(skinDefaults.tightRoughness),
                                        surfaceParameters[0].w(),
                                        constant(skinDefaults.tightShare),
                                        constant(skinDefaults.reflectance)};
        auto skinLobeRoughness = [&](const Float& scale)
        { return clamp(roughness * scale, Blocks::skinMinimumRoughness, 1.f); };
        auto skinTightRoughness = skinLobeRoughness(skinSpecular.tightRoughness);
        auto skinBroadRoughness = skinLobeRoughness(skinSpecular.broadRoughness);
        auto betweenSkinLobes = [&](const auto& tight, const auto& broad)
        { return tight * tightShare + broad * (1.f - tightShare); };
        auto reflectionRoughness =
            select(isSkin,
                   betweenSkinLobes(skinTightRoughness, skinBroadRoughness),
                   select(isHair,
                          max(roughness, HairShading::smoothestReflection),
                          roughness));

        auto ior = extensionFactors[1].x();
        auto iorRatio = (ior - 1.f) / (ior + 1.f);
        auto iorF0 = iorRatio * iorRatio;

        auto specularColour =
            extensionFactors[0].xyz()
            * srgbToLinear(mapSample(MaterialMap::specularColour).xyz());
        auto specularStrength =
            extensionFactors[0].w() * mapSample(MaterialMap::specular).w();
        auto specularTint = select(hasSpecularExtension, specularColour, one);
        auto materialSpecularWeight =
            select(hasSpecularExtension, specularStrength, constant(1.f));
        auto specularWeight = select(isEye,
                                     materialSpecularWeight * (1.f - irisShare)
                                         * EyeShading::whiteReflection,
                                     materialSpecularWeight);

        auto baseRgb = wetColour.get();
        auto diffuseColour = baseRgb * (1.f - metallic);
        auto dielectricF0 = select(isSkin,
                                   splat(constant(skinDefaults.reflectance)),
                                   min(splat(iorF0) * specularTint, 1.f))
                            * specularWeight;
        auto f0 = dielectricF0 * (1.f - metallic) + baseRgb * metallic;
        auto f90 = splat(select(hasSpecularExtension || isEye,
                                specularWeight * (1.f - metallic) + metallic,
                                constant(1.f)));
        auto alphaRoughness = roughness * roughness;
        auto alphaSquared = alphaRoughness * alphaRoughness;

        auto schlickWeight = [&](const Float& cosine)
        { return pow(max(1.f - cosine, 0.f), 5.f); };
        auto fresnelSchlick = [&](const Float3& normalF0,
                                  const Float3& grazingF90,
                                  const Float& cosine)
        { return normalF0 + (grazingF90 - normalF0) * schlickWeight(cosine); };
        auto ggxDistribution = [&](const Float& nDotH, const Float& alphaSq)
        {
            auto lobe = nDotH * nDotH * (alphaSq - 1.f) + 1.f;
            return alphaSq / (pi * lobe * lobe);
        };
        auto smithVisibility =
            [&](const Float& nDotL, const Float& viewCosine, const Float& alphaSq)
        {
            auto smithV =
                nDotL * sqrt(viewCosine * viewCosine * (1.f - alphaSq) + alphaSq);
            auto smithL =
                viewCosine * sqrt(nDotL * nDotL * (1.f - alphaSq) + alphaSq);
            return 0.5f / max(smithV + smithL, 1e-8f);
        };

        auto clearcoatFactor =
            extensionFactors[1].y() * mapSample(MaterialMap::clearcoat).x();
        auto coatMaterialRoughness =
            clampedRoughness(extensionFactors[1].z()
                             * mapSample(MaterialMap::clearcoatRoughness).y());
        auto encodedCoatNormal = Blocks::Shading::decodeTangentNormal(
            mapSample(MaterialMap::clearcoatNormal));
        auto coatTangentNormal = float3(
            encodedCoatNormal.xy() * extensionFactors[1].w(), encodedCoatNormal.z());
        auto mappedCoatNormal =
            normalize(normalize(surfaceTangent) * coatTangentNormal.x()
                      + normalize(surfaceBitangent) * coatTangentNormal.y()
                      + geometricNormal * coatTangentNormal.z());
        auto coatNormal =
            select(hasMap(MaterialMap::clearcoatNormal) && tangentFrameUsable,
                   mappedCoatNormal,
                   geometricNormal);
        auto clearcoatRoughness = antialiased(coatMaterialRoughness, coatNormal);
        auto clearcoatAlpha = clearcoatRoughness * clearcoatRoughness;
        auto clearcoatAlphaSquared = clearcoatAlpha * clearcoatAlpha;
        auto coatNDotV = clamp(dot(coatNormal, v), 1e-4f, 1.f);
        auto coatF0 = splat(iorF0);

        // Thin-walled transmission sees straight through; with a volume the
        // view ray refracts into it and travels the thickness inside, which
        // is in the mesh's units and so scaled by the node's and the
        // instance's scale.
        auto transmissionFactor =
            extensionFactors[2].x() * mapSample(MaterialMap::transmission).x();
        auto iorRoughnessScale = clamp(ior * 2.f - 2.f, 0.f, 1.f);
        auto transmissionRoughness = roughness * iorRoughnessScale;
        auto transmissionAlpha = max(alphaRoughness * iorRoughnessScale, 0.0009f);
        auto transmissionAlphaSquared = transmissionAlpha * transmissionAlpha;
        auto thickness =
            extensionFactors[2].y() * mapSample(MaterialMap::thickness).y();
        auto refracted = normalize(refract(-v, n, 1.f / ior));
        auto throughDirection = select(hasVolume, refracted, -v);
        auto volumeRay = select(
            hasVolume, refracted * thickness * fragModelScale, splat(constant(0.f)));
        auto pathLength = length(volumeRay);
        auto rainLensReach = length(cameraPosition - fragPosition) * 0.25f;
        auto rainLensRay = select(
            hasVolume, splat(constant(0.f)), (surfaceNormal - n) * rainLensReach);
        auto attenuationDistance = extensionFactors[2].z();
        auto attenuationColour = max(extensionFactors[3].xyz(), 1e-4f);
        auto attenuated = [&](const Float3& radiance)
        {
            auto depth = pathLength / max(attenuationDistance, 1e-6f);
            auto transmittance = pow(attenuationColour, splat(depth));
            return select(attenuationDistance > 0.f && hasVolume,
                          radiance * transmittance,
                          radiance);
        };

        // The BRDF table's scale and bias, from the LUT with a specular cube
        // and from an analytic fit of it without.
        auto brdfTable = [&](const Float& cosine, const Float& surfaceRoughness)
        {
            auto table =
                sampleLevel(brdfLut, float2(cosine, surfaceRoughness), 0.f).xy();

            auto fitLow = float4(constant(-1.f), -0.0275f, -0.572f, 0.022f);
            auto fitHigh = float4(constant(1.f), 0.0425f, 1.04f, -0.04f);
            auto fit = fitLow * surfaceRoughness + fitHigh;
            auto fitBias =
                min(fit.x() * fit.x(), exp2(-9.28f * cosine)) * fit.x() + fit.y();
            auto fitTable = float2(constant(-1.04f), 1.04f) * fitBias + fit.zw();

            return select(hasSpecularIbl, table, fitTable);
        };

        // Multiple scattering between the microfacets (the multiscatterSpecular
        // variant): the light single scattering loses, 1 - (scale + bias) of
        // the table, returned in the tint of f0 (Fdez-Aguera's compensation,
        // as Filament applies it).
        auto viewTable = brdfTable(nDotV, roughness);
        auto singleScatter = max(viewTable.x() + viewTable.y(), 1e-3f);
        auto energyCompensation = select(
            multiscatterSpecular, one + f0 * (1.f / singleScatter - 1.f), one);

        // A frame in the tangent plane, made up around the normal where the
        // mesh has no tangents.
        auto sideAxis = float3(constant(1.f), 0.f, 0.f);
        auto fallbackTangent =
            normalize(cross(select(abs(n.y()) < 0.999f, upAxis, sideAxis), n));
        auto frameTangent =
            select(tangentFrameUsable, normalize(surfaceTangent), fallbackTangent);
        auto frameBitangent = select(tangentFrameUsable,
                                     normalize(surfaceBitangent),
                                     cross(n, fallbackTangent));

        const auto& layers = materialLayers;

        // KHR_materials_anisotropy: the direction from the map's red and
        // green (the tangent without one), rotated, made perpendicular to
        // the shading normal; its alphas along and across it; and the normal
        // bent towards the stretch that the environment is read along.
        auto anisotropyMap = mapSample(MaterialMap::anisotropy);
        auto mappedDirection = anisotropyMap.xy() * 2.f - 1.f;
        auto direction2 = select(hasMap(MaterialMap::anisotropy),
                                 mappedDirection,
                                 float2(constant(1.f), 0.f));
        auto anisotropy = clamp(layers[3].x() * anisotropyMap.z(), 0.f, 1.f);
        auto cosRotation = cos(layers[3].y());
        auto sinRotation = sin(layers[3].y());
        auto rotated =
            float2(cosRotation * direction2.x() - sinRotation * direction2.y(),
                   sinRotation * direction2.x() + cosRotation * direction2.y());
        auto inPlane = frameTangent * rotated.x() + frameBitangent * rotated.y();
        auto alongRaw = inPlane - n * dot(n, inPlane);
        auto anisotropyAlong = select(
            dot(alongRaw, alongRaw) > 1e-10f, normalize(alongRaw), frameTangent);
        auto anisotropyAcross = cross(n, anisotropyAlong);
        auto alongAlpha =
            max(alphaRoughness + (1.f - alphaRoughness) * anisotropy * anisotropy,
                1e-3f);
        auto acrossAlpha = max(alphaRoughness, 1e-3f);
        auto stretchedTangent = cross(anisotropyAcross, v);
        auto stretchedNormal = cross(stretchedTangent, anisotropyAcross);
        auto bend = 1.f - anisotropy * (1.f - roughness);
        auto bendWeight = bend * bend * bend * bend;
        auto bentNormal =
            normalize(stretchedNormal + (n - stretchedNormal) * bendWeight);
        auto specularNormal = select(hasAnisotropy, bentNormal, n);
        auto tDotV = dot(anisotropyAlong, v);
        auto bDotV = dot(anisotropyAcross, v);

        // KHR_materials_iridescence: the thin film's reflectance at the view
        // angle, mixed over the Fresnel term by the factor.
        auto iridescence = layers[1].x() * mapSample(MaterialMap::iridescence).x();
        auto filmThinnest = layers[1].z();
        auto filmThickest = layers[1].w();
        auto filmThickness =
            select(hasMap(MaterialMap::iridescenceThickness),
                   filmThinnest
                       + (filmThickest - filmThinnest)
                             * mapSample(MaterialMap::iridescenceThickness).y(),
                   filmThickest);
        auto filmFresnel = LayeredShading::thinFilmFresnel(
            *this, layers[1].y(), nDotV, filmThickness, f0);
        auto withFilm = [&](const Float3& fresnel)
        {
            return select(hasIridescence,
                          fresnel + (filmFresnel - fresnel) * iridescence,
                          fresnel);
        };

        // KHR_materials_sheen: the layer's colour and roughness, and the
        // share of light it takes from the base beneath (albedo scaling).
        auto sheenColour = layers[0].xyz()
                           * srgbToLinear(mapSample(MaterialMap::sheenColour).xyz());
        auto sheenRoughness = clampedRoughness(
            layers[0].w() * mapSample(MaterialMap::sheenRoughness).w());
        auto sheenAlbedo =
            LayeredShading::shadingTableAt(
                shadingTables, ShadingTables::magnitudes, sheenRoughness, nDotV)
                .z();
        auto sheenStrength =
            max(sheenColour.x(), max(sheenColour.y(), sheenColour.z()));
        auto sheenScale = 1.f - sheenStrength * sheenAlbedo;

        // KHR_materials_diffuse_transmission: the share of the diffuse base
        // lit from behind instead, through the tinted far side.
        auto diffuseThrough =
            layers[2].w() * mapSample(MaterialMap::diffuseTransmission).w();
        auto diffuseThroughColour =
            layers[2].xyz()
            * srgbToLinear(mapSample(MaterialMap::diffuseTransmissionColour).xyz())
            * (1.f - metallic);
        auto backNormal = n * -1.f;

        // Of that share, skin lets through what its thickness leaves, red the
        // most, and sheds the rest from its lit side as if it had no end.
        auto skinThickness =
            thickness * dot(fragModelScale, float3(constant(1.f), 1.f, 1.f) / 3.f);
        auto shapePerRadius =
            Blocks::skinShapeDistance({.scatterRadius = {1.f, 1.f, 1.f}});
        auto unitsPerMetre = max(surfaceParameters[2].x(), 1e-6f);
        auto skinShapeDistance =
            surfaceParameters[0].xyz() * unitsPerMetre
            * float3(constant(shapePerRadius.x), shapePerRadius.y, shapePerRadius.z);

        // Skin's diffuse light wraps around it by its curvature, and sees a
        // normal per channel without the bumps that light spreads across. The
        // curvature is the vertices' (vertexCurvatures): from how the normal
        // and the position change over a pixel it would be another one on
        // each triangle, and show them all. Where SkinLayers spreads the light
        // later, all of this is left out, or it would be softened twice.
        auto writesSkinLayers = output == PbrOutput::SkinLayers;
        auto skinCurvature =
            var(writesSkinLayers
                    ? constant(0.f)
                    : clamp(fragCurvature * faceSign,
                            0.f,
                            SkinShading::tightestCurvaturePerMetre / unitsPerMetre));
        auto skinScaledCurvature = skinShapeDistance * skinCurvature.get();
        auto skinBlurredShare =
            writesSkinLayers
                ? splat(constant(0.f))
                : SkinShading::blurredShare(skinShapeDistance, unitsPerMetre);
        auto skinNormalFor = [&](const Float& blurred)
        { return normalize(mix(n, geometricNormal, blurred)); };
        auto skinNormals = Array<Float3, 3> {skinNormalFor(skinBlurredShare.x()),
                                             skinNormalFor(skinBlurredShare.y()),
                                             skinNormalFor(skinBlurredShare.z())};
        auto skinWrappedLight = [&](const Float3& l)
        {
            auto cosines = float3(dot(skinNormals[0], l),
                                  dot(skinNormals[1], l),
                                  dot(skinNormals[2], l));
            return SkinShading::wrappedLight(
                shadingTables, cosines, skinScaledCurvature);
        };

        // An eye's diffuse light per unit of light: soft in the white, and in
        // the iris gathered by the cornea on the side away from the light.
        auto eyeCosine = [&](const Float3& l)
        { return EyeShading::softenedCosine(dot(n, l), irisShare); };
        auto gatheredInIris = [&](const Float3& l)
        {
            return Blocks::irisCaustic(irisShape,
                                       placeOnIris,
                                       eyeFrame.toLocal(l),
                                       constant(Blocks::defaultIrisCausticStrength));
        };

        // Skin looks for its shadow as far off the surface as light spreads
        // in it, where its own far side does not hide the wrapped light yet
        // another surface still does.
        auto widestShapeDistance =
            max(skinShapeDistance.x(),
                max(skinShapeDistance.y(), skinShapeDistance.z()));
        auto wrapReach = writesSkinLayers ? 0.f : SkinShading::reachInShapeDistances;
        auto shadowedPosition = var(select(
            isSkin,
            fragPosition + geometricNormal * (widestShapeDistance * wrapReach),
            fragPosition));
        auto shadowedNormal = var(geometricNormal);
        auto diffuseThroughShare =
            select(isSkin,
                   Blocks::skinTransmission(skinThickness, skinShapeDistance)
                       * diffuseThrough,
                   splat(diffuseThrough));

        // Metallic flakes: one per cell of a grid flakeDensity cells to the
        // uv unit, present in coverage of them, each tilted at random by up
        // to the flake roughness and mirror-like. Where the cells shrink
        // under a pixel the glints give way to their average, a lobe as
        // rough as the tilt over the whole coverage.
        auto flakeColour = flakeParameters[0].xyz();
        auto flakeCoverage = flakeParameters[0].w();
        auto flakeTilt = max(flakeParameters[1].x(), 0.02f);
        auto flakeUv = fragUv0 * flakeParameters[1].y();
        auto flakeRandom = LayeredShading::cellHash(floor(flakeUv));
        auto flakeFootprint = length(fwidth(flakeUv));
        auto flakesAveraged = clamp(flakeFootprint - 0.5f, 0.f, 1.f);
        auto tilt = (flakeRandom.xy() * 2.f - 1.f) * flakeTilt;
        auto flakeNormal =
            normalize(n + frameTangent * tilt.x() + frameBitangent * tilt.y());
        auto flakePresent =
            select(flakeRandom.z() < flakeCoverage, constant(1.f), constant(0.f));
        auto flakeWeight =
            flakePresent + (flakeCoverage - flakePresent) * flakesAveraged;
        auto glintAlphaSquared = constant(0.0005f);
        auto flakeAlphaSquared = max(flakeTilt * flakeTilt, 0.0005f);
        auto flakeRoughness = sqrt(flakeTilt);
        auto flakeNDotV = clamp(dot(flakeNormal, v), 1e-4f, 1.f);

        auto shadowRecord = [&](const GPU::UInt& index)
        { return shadowData.read4(index); };
        auto recordAt = [&](unsigned index)
        { return shadowRecord(unsignedInteger(index)); };
        auto transformedBy = [&](const GPU::UInt& firstColumn, const Float3& p)
        {
            return shadowRecord(firstColumn) * p.x()
                   + shadowRecord(firstColumn + 1u) * p.y()
                   + shadowRecord(firstColumn + 2u) * p.z()
                   + shadowRecord(firstColumn + 3u);
        };
        auto componentAt = [&](const Float4& values, const Float& index)
        {
            return select(index < 0.5f,
                          values.x(),
                          select(index < 1.5f,
                                 values.y(),
                                 select(index < 2.5f, values.z(), values.w())));
        };
        auto shadowHeader = [&] { return recordAt(ShadowRecords::header); };

        auto cascadeShadowAt = [&](const Float3& position, const Float3& normal)
        {
            auto header = shadowHeader();
            auto forward = recordAt(ShadowRecords::cameraForward).xyz();
            auto clipInCascade = [&](const Float& cascade, const Float3& point)
            {
                return transformedBy(unsignedInteger(ShadowRecords::cascadeMatrices)
                                         + toUInt(cascade) * 4u,
                                     point);
            };
            auto lookup = Blocks::CascadedShadowLookup {
                .maps = cascadeShadowMaps,
                .clipInCascade = clipInCascade,
                .viewDepth = dot(position - cameraPosition, forward),
                .farDistances = recordAt(ShadowRecords::cascadeFarDistances),
                .blendStartDistances = recordAt(ShadowRecords::cascadeFarDistances),
                .texelWorldSizes = recordAt(ShadowRecords::cascadeTexelSizes),
                .numCascades = header.x(),
                .filterRadius = header.z(),
                .normalOffsetTexels = header.y(),
                .fadesIntoNextCascade = false,
            };
            return Blocks::sampleCascadedShadow(
                *this, lookup, pbrShadowFilter, position, normal);
        };

        // A spot light with a size (its spotSoftShadows record's z) reads a
        // soft shadow, one without the fixed filter.
        auto spotShadow =
            [&](const Float& layerIndex, const Float3& origin, const Float3& axis)
        {
            auto header = shadowHeader();
            auto layer = toUInt(layerIndex);
            auto clipOf = [&](const Float3& point)
            {
                return transformedBy(unsignedInteger(ShadowRecords::spotMatrices)
                                         + layer * 4u,
                                     point);
            };
            auto lookup = Blocks::SpotShadowLookup {
                .maps = spotShadowMaps,
                .layer = toInt(layer),
                .clipOf = clipOf,
                .lightPosition = origin,
                .lightAxis = axis,
                .texelWorldSizePerDistance = componentAt(
                    recordAt(ShadowRecords::spotTexelFactors), layerIndex),
                .filterRadius = header.w(),
                .normalOffsetTexels = header.y(),
            };
            auto softness = shadowRecord(
                unsignedInteger(ShadowRecords::spotSoftShadows) + layer);
            auto visibility = var(constant(1.f));

            ifThen(
                softness.z() > 0.f,
                [&]
                {
                    auto soft = Blocks::SpotSoftShadow {.lightSize = softness.z(),
                                                        .nearPlane = softness.x(),
                                                        .farPlane = softness.y()};
                    visibility = Blocks::sampleSoftSpotShadow(*this,
                                                              lookup,
                                                              soft,
                                                              shadowedPosition.get(),
                                                              shadowedNormal.get());
                },
                [&]
                {
                    visibility = Blocks::sampleSpotShadow(*this,
                                                          lookup,
                                                          pbrShadowFilter,
                                                          shadowedPosition.get(),
                                                          shadowedNormal.get());
                });

            return visibility.get();
        };

        auto pointShadow = [&](const Float3& origin)
        {
            auto parameters = recordAt(ShadowRecords::pointParameters);
            auto lookup = Blocks::PointShadowLookup {
                .map = pointShadowMap,
                .lightPosition = origin,
                .nearPlane = parameters.x(),
                .farPlane = parameters.y(),
                .texelWorldSizePerDistance = parameters.z(),
                .filterSpacingTexels = parameters.w(),
                .normalOffsetTexels = shadowHeader().y(),
            };
            return Blocks::samplePointShadow(
                *this, lookup, shadowedPosition.get(), shadowedNormal.get());
        };

        auto lightVisibility =
            [&](const GPU::UInt& index, const Float3& origin, const Float3& axis)
        {
            auto slot =
                shadowRecord(unsignedInteger(ShadowRecords::lightSlots) + index);
            auto kind = slot.x();
            auto visibility = var(constant(1.f));

            ifThen(kind > 0.5f && kind < 1.5f,
                   [&]
                   {
                       visibility = cascadeShadowAt(shadowedPosition.get(),
                                                    shadowedNormal.get());
                   });
            ifThen(kind > 1.5f && kind < 2.5f,
                   [&] { visibility = spotShadow(slot.y(), origin, axis); });
            ifThen(kind > 2.5f, [&] { visibility = pointShadow(origin); });

            return visibility.get();
        };

        auto direct = var(float3(constant(0.f), 0.f, 0.f));
        auto directDiffuse = var(float3(constant(0.f), 0.f, 0.f));
        auto directTransmission = var(float3(constant(0.f), 0.f, 0.f));
        auto directClearcoat = var(float3(constant(0.f), 0.f, 0.f));
        auto directSheen = var(float3(constant(0.f), 0.f, 0.f));
        auto directFlakes = var(float3(constant(0.f), 0.f, 0.f));
        auto lightIndex = var(0u);

        // Skin's diffuse light is gathered apart from everything else it sends
        // to the eye, and joins it in one place: skinDiffuseLight below.
        auto dark = float3(constant(0.f), 0.f, 0.f);
        auto skinDiffuse = var(dark);
        auto setSkinDiffuseApart = [&](const Float3& diffuseLight)
        {
            ifThen(isSkin, [&] { skinDiffuse += diffuseLight; });
            return select(isSkin, dark, diffuseLight);
        };

        // Hair goes by its strands, which the mesh's tangent follows.
        auto strand = HairShading::Strand {
            .along = select(dot(fragTangent, fragTangent) > 1e-12f,
                            normalize(fragTangent),
                            upAxis),
            .colour = baseRgb,
            .cuticleShift = surfaceParameters[1].y()
                            + strandDifference * HairShading::tiltVariation,
            .normal = n,
            .cardNormal = geometricNormal,
            .withoutTrt = isReducedHair,
            .none = dark};
        auto hairRoughness =
            HairShading::strandRoughness(wetRoughness.get())
            * (strandDifference * HairShading::roughnessVariation + 1.f);

        // A light's shadow on hair fades with the hair it crosses: read as if
        // from several depths nearer the light, those still in the dark add up
        // to what the hair, or anything beyond it, holds back.
        auto shadowReads = select(isHair,
                                  select(isReducedHair,
                                         constant(HairShading::reducedShadowReads),
                                         constant(HairShading::shadowReads)),
                                  constant(1.f));
        auto lightVisibilityThroughHair =
            [&](const Float3& l, const Float3& origin, const Float3& axis)
        {
            auto visible = var(constant(0.f));
            auto read = var(constant(0.f));

            loop(read.get() < shadowReads,
                 [&]
                 {
                     ifThen(isHair,
                            [&]
                            {
                                auto depth = HairShading::shadowDepth(read.get(),
                                                                      shadowReads);
                                shadowedPosition =
                                    fragPosition + l * (depth * unitsPerMetre);
                                shadowedNormal = l;
                            });
                     visible += lightVisibility(lightIndex.get(), origin, axis)
                                / shadowReads;
                     read += 1.f;
                 });

            return visible.get();
        };

        // What the water's surface makes of the sun's light at this point.
        auto causticSun = toUInt(causticLight.x());
        auto throughWater = var(float3(constant(1.f), 1.f, 1.f));
        auto gatherThroughWater = [&]
        {
            throughWater = caustics.slantTransmittance(fragPosition)
                           * caustics.lightBelow(shadingTables, fragPosition);
        };
        ifThen(hasWeather,
               [&] { ifThen(caustics.isUnder(fragPosition), gatherThroughWater); });

        // A rect light through its LTC fits: the diffuse base as a clamped
        // cosine's integral over the rectangle, each specular lobe as its
        // fitted cosine's, the light's radiance its candela over its area.
        // Unshadowed, isotropic (an anisotropic lobe is read as its
        // roughness), and lighting no transmission through the surface.
        auto shadeRectLight = [&](const auto& light)
        {
            const auto& centre = light.position;
            const auto& w = light.halfWidth;
            const auto& h = light.halfHeight;
            auto corners = Array<Float3, 4> {
                centre - w - h, centre - w + h, centre + w + h, centre + w - h};
            auto area = max(length(w) * length(h) * 4.f, 1e-6f);
            auto radiance = light.colour * (light.intensity / area)
                            * tracedVisibilityOf(lightIndex.get());

            auto integralFor = [&](const Float3& normal, const Float4& inverse)
            {
                return LayeredShading::ltcPolygonIntegral(
                    *this, normal, v, fragPosition, corners, inverse);
            };
            auto lobe = [&](const Float& lobeRoughness,
                            const Float& cosine,
                            const Float3& normal,
                            const Float3& normalF0,
                            const Float3& grazingF90)
            {
                auto fit =
                    LayeredShading::shadingTableAt(shadingTables,
                                                   ShadingTables::inverseMatrices,
                                                   lobeRoughness,
                                                   cosine);
                auto magnitude = LayeredShading::shadingTableAt(
                    shadingTables, ShadingTables::magnitudes, lobeRoughness, cosine);
                auto reflectance = normalF0 * magnitude.x()
                                   + (grazingF90 - normalF0) * magnitude.y();
                return reflectance * integralFor(normal, fit);
            };

            auto identity = float4(constant(1.f), 0.f, 0.f, 1.f);
            auto diffuseIntegral = integralFor(n, identity);
            auto diffuseLight = var(radiance * diffuseColour * diffuseIntegral);
            ifThen(isSkin,
                   [&]
                   {
                       auto irradianceVector = LayeredShading::polygonIrradiance(
                           *this, fragPosition, corners);
                       diffuseLight =
                           radiance * diffuseColour
                           * SkinShading::wrappedRectLight(shadingTables,
                                                           irradianceVector,
                                                           skinNormals,
                                                           skinScaledCurvature);
                   });
            ifThen(isEye,
                   [&]
                   {
                       auto irradianceVector = LayeredShading::polygonIrradiance(
                           *this, fragPosition, corners);
                       auto strength = length(irradianceVector);
                       auto l = irradianceVector / max(strength, 1e-6f);
                       auto softening =
                           (eyeCosine(l) - max(dot(n, l), 0.f)) * strength;
                       diffuseLight = radiance * diffuseColour
                                      * (softening + diffuseIntegral)
                                      * gatheredInIris(l);
                   });
            auto specularLobe =
                var(lobe(select(isSkin, skinTightRoughness, roughness),
                         nDotV,
                         n,
                         withFilm(f0),
                         f90));
            ifThen(isSkin,
                   [&]
                   {
                       auto broad = lobe(skinBroadRoughness, nDotV, n, f0, f90);
                       specularLobe =
                           betweenSkinLobes(specularLobe.get(), broad) * skinCavity;
                   });

            // All of the rectangle's light from its middle, in lobes as much
            // wider as it is.
            ifThen(isHair,
                   [&]
                   {
                       auto irradianceVector = LayeredShading::polygonIrradiance(
                           *this, fragPosition, corners);
                       auto strength = length(irradianceVector);
                       auto l = irradianceVector / max(strength, 1e-6f);
                       auto widened =
                           HairShading::widenedRoughness(hairRoughness, strength);
                       diffuseLight =
                           radiance * (strength * pi)
                           * strand.lightFrom(
                               l, v, widened, constant(1.f), materialOcclusion);
                       specularLobe = dark;
                   });
            auto specularLight = radiance * energyCompensation * specularLobe.get();
            direct += setSkinDiffuseApart(diffuseLight.get()) + specularLight;

            ifThen(hasTransmission, [&] { directDiffuse += diffuseLight.get(); });

            ifThen(hasClearcoat,
                   [&]
                   {
                       directClearcoat += radiance
                                          * lobe(clearcoatRoughness,
                                                 coatNDotV,
                                                 coatNormal,
                                                 coatF0,
                                                 one);
                   });

            ifThen(hasSheen,
                   [&]
                   {
                       directSheen +=
                           radiance * sheenColour * (sheenAlbedo * diffuseIntegral);
                   });

            ifThen(hasFlakes,
                   [&]
                   {
                       directFlakes +=
                           radiance * flakeWeight
                           * lobe(flakeRoughness, nDotV, n, flakeColour, one);
                   });
        };

        auto shadeArrivingLight = [&](const auto& light,
                                      const Float3& toLight,
                                      const Float3& l,
                                      const Float& attenuation)
        {
            auto h = normalize(l + v);
            auto nDotL = clamp(dot(n, l), 0.f, 1.f);
            auto nDotH = clamp(dot(n, h), 0.f, 1.f);
            auto vDotH = clamp(dot(v, h), 0.f, 1.f);

            auto fresnel = withFilm(fresnelSchlick(f0, f90, vDotH));
            auto specularLobe = var(smithVisibility(nDotL, nDotV, alphaSquared)
                                    * ggxDistribution(nDotH, alphaSquared));

            ifThen(hasAnisotropy,
                   [&]
                   {
                       auto tDotL = dot(anisotropyAlong, l);
                       auto bDotL = dot(anisotropyAcross, l);
                       auto tDotH = dot(anisotropyAlong, h);
                       auto bDotH = dot(anisotropyAcross, h);
                       specularLobe =
                           LayeredShading::anisotropicVisibility(nDotL,
                                                                 nDotV,
                                                                 tDotV,
                                                                 bDotV,
                                                                 tDotL,
                                                                 bDotL,
                                                                 alongAlpha,
                                                                 acrossAlpha)
                           * LayeredShading::anisotropicDistribution(
                               nDotH, tDotH, bDotH, alongAlpha, acrossAlpha);
                   });

            auto diffuse = (1.f - fresnel) * diffuseColour * (1.f / pi);
            auto skinReflection = Blocks::skinSpecular(skinSpecular,
                                                       {nDotL, nDotV, nDotH, vDotH},
                                                       roughness)
                                  * (specularWeight * skinCavity);
            auto surfaceReflection =
                select(isSkin, splat(skinReflection), fresnel * specularLobe.get())
                * energyCompensation;
            auto specular = select(isHair, dark, surfaceReflection);
            auto surfaceGathers = select(lightIndex.get() == causticSun,
                                         throughWater.get(),
                                         float3(constant(1.f), 1.f, 1.f));
            auto radiance =
                light.colour * (light.intensity * attenuation) * surfaceGathers;
            auto shadowing = var(constant(1.f));

            ifThen(hasShadows,
                   [&]
                   {
                       shadowing = lightVisibilityThroughHair(
                           l, light.position, light.direction);
                   });

            // What stands between a light and the far side of a leaf, the
            // leaf itself left out: known only where the tracer leaves it out.
            auto behindShadowing = var(constant(1.f));

            // A traced shadow replaces the map's, or joins it where the
            // tracer leaves out some of what casts (tracedLights.w is 1).
            ifThen(hasTracedLighting,
                   [&]
                   {
                       auto index = GPU::toFloat(lightIndex.get());
                       auto isTraced = index == tracedLights.x()
                                       || index == tracedLights.y()
                                       || index == tracedLights.z();
                       auto mapped = select(
                           tracedLights.w() > 0.5f, shadowing.get(), constant(1.f));
                       shadowing =
                           select(isTraced,
                                  min(tracedVisibilityOf(lightIndex.get()), mapped),
                                  shadowing.get());
                       behindShadowing = select(isTraced && tracedLights.w() > 0.5f,
                                                tracedVisibilityOf(lightIndex.get()),
                                                constant(1.f));
                   });

            ifThen(hasScreenOcclusion,
                   [&]
                   {
                       // Skin turning away from a light is in contact with
                       // itself alone, which the wrapped light allows for.
                       auto facing = smoothstep(0.f, 0.2f, dot(geometricNormal, l));
                       auto found = screenLight.get().y();
                       auto contact =
                           select(isHair,
                                  1.f + (found - 1.f) * HairShading::contactShare,
                                  found);
                       shadowing =
                           shadowing.get()
                           * select(isSkin, 1.f + (contact - 1.f) * facing, contact);
                   });

            auto focus = var(constant(1.f));
            ifThen(underWater && attenuation * nDotL * shadowing.get() > 0.f,
                   [&] { focus = water.caustic(fragPosition, l, waterPixel); });

            auto arriving = radiance * (nDotL * shadowing.get() * focus.get());
            auto diffuseLight = var(arriving * diffuse);
            ifThen(isSkin,
                   [&]
                   {
                       auto wrapped = skinWrappedLight(l)
                                      * SkinShading::softenedShadow(
                                          shadowing.get(), skinBlurredShare);
                       diffuseLight = radiance * wrapped * focus.get() * diffuse;
                   });
            ifThen(isEye,
                   [&]
                   {
                       auto reaching = smoothstep(0.f,
                                                  EyeShading::grazingLightEnd,
                                                  dot(geometricNormal, l));
                       diffuseLight = radiance * eyeCosine(l) * diffuse
                                      * (reaching * shadowing.get() * focus.get()
                                         * gatheredInIris(l));
                   });
            ifThen(isHair,
                   [&]
                   {
                       diffuseLight = radiance * focus.get()
                                      * strand.lightFrom(l,
                                                         v,
                                                         hairRoughness,
                                                         shadowing.get(),
                                                         materialOcclusion);
                   });

            // Light from behind reaches a diffusely transmitting surface
            // through its far side; one behind it is not shadowed by the map,
            // as the surface's own shadow would hide it.
            ifThen(hasDiffuseTransmission,
                   [&]
                   {
                       auto behindCosine = clamp(dot(backNormal, l), 0.f, 1.f);
                       auto lightInFront = dot(geometricNormal, l) > 0.f;
                       auto through = select(
                           lightInFront, shadowing.get(), behindShadowing.get());

                       // Halfway to the eye says nothing of light crossing
                       // the surface, and would darken an ear held straight
                       // against the sun: skin goes by how the light enters.
                       auto entering = select(
                           isSkin, fresnelSchlick(f0, f90, behindCosine), fresnel);
                       auto transmitted = radiance * (behindCosine * through)
                                          * (1.f - entering) * diffuseThroughColour
                                          * (1.f / pi);
                       diffuseLight = diffuseLight.get()
                                      + (transmitted - diffuseLight.get())
                                            * diffuseThroughShare;
                   });

            direct += setSkinDiffuseApart(diffuseLight.get()) + arriving * specular;

            ifThen(
                hasSheen,
                [&]
                {
                    directSheen +=
                        arriving * sheenColour
                        * (LayeredShading::charlieDistribution(nDotH, sheenRoughness)
                           * LayeredShading::sheenVisibility(nDotL, nDotV));
                });

            ifThen(hasFlakes,
                   [&]
                   {
                       auto flakeNDotH = clamp(dot(flakeNormal, h), 0.f, 1.f);
                       auto flakeNDotL = clamp(dot(flakeNormal, l), 0.f, 1.f);
                       auto glint =
                           smithVisibility(flakeNDotL, flakeNDotV, glintAlphaSquared)
                           * ggxDistribution(flakeNDotH, glintAlphaSquared)
                           * flakePresent * flakeNDotL / max(nDotL, 1e-4f);
                       auto averaged =
                           smithVisibility(nDotL, nDotV, flakeAlphaSquared)
                           * ggxDistribution(nDotH, flakeAlphaSquared)
                           * flakeCoverage;
                       directFlakes +=
                           arriving * fresnelSchlick(flakeColour, one, vDotH)
                           * (glint + (averaged - glint) * flakesAveraged);
                   });

            ifThen(hasClearcoat,
                   [&]
                   {
                       auto coatNDotL = clamp(dot(coatNormal, l), 0.f, 1.f);
                       auto coatNDotH = clamp(dot(coatNormal, h), 0.f, 1.f);
                       auto coatSpecular =
                           fresnelSchlick(coatF0, one, vDotH)
                           * (smithVisibility(
                                  coatNDotL, coatNDotV, clearcoatAlphaSquared)
                              * ggxDistribution(coatNDotH, clearcoatAlphaSquared));
                       directClearcoat +=
                           radiance * coatNDotL * coatSpecular * shadowing.get();
                   });

            // glTF-Sample-Viewer's punctual transmission: the light, seen from
            // where the refracted view ray leaves the volume, passes through
            // around its mirror image in the surface, a GGX lobe as wide as
            // the ior-scaled roughness. Its absolute cosines let a light in
            // front transmit too. A light in front is shadowed as the
            // surface is; one behind is not, as the surface's own shadow
            // map would hide it.
            ifThen(hasTransmission,
                   [&]
                   {
                       auto throughLight = normalize(toLight - volumeRay);
                       auto mirrored = normalize(throughLight
                                                 - n * (2.f * dot(n, throughLight)));
                       auto halfwaySum = mirrored + v;
                       auto halfwayLength = length(halfwaySum);
                       auto halfway = select(halfwayLength > 1e-5f,
                                             halfwaySum / max(halfwayLength, 1e-5f),
                                             n);
                       auto btdf = diffuseColour
                                   * (smithVisibility(abs(dot(n, mirrored)),
                                                      nDotV,
                                                      transmissionAlphaSquared)
                                      * ggxDistribution(abs(dot(n, halfway)),
                                                        transmissionAlphaSquared));
                       auto lightInFront = dot(geometricNormal, l) > 0.f;
                       auto throughShadowing =
                           select(lightInFront, shadowing.get(), constant(1.f));
                       directDiffuse += radiance * nDotL * diffuse * shadowing.get();
                       directTransmission +=
                           attenuated(radiance * btdf) * throughShadowing;
                   });
        };

        // Lobes a light behind the shading normal can still reach.
        auto isLitFromBehind = hasTransmission || hasDiffuseTransmission
                               || hasClearcoat || isSkin || isEye || isHair;

        auto shadePunctualLight = [&](const auto& light)
        {
            auto isDirectional = light.kind < 0.5f;
            auto toLight = select(
                isDirectional, -light.direction, light.position - fragPosition);
            auto distanceSquared = max(dot(toLight, toLight), 1e-8f);
            auto l = toLight * rsqrt(distanceSquared);

            auto rangeRatio = sqrt(distanceSquared) / max(light.range, 1e-4f);
            auto rangeRatioSquared = rangeRatio * rangeRatio;
            auto rangeWindow =
                clamp(1.f - rangeRatioSquared * rangeRatioSquared, 0.f, 1.f);
            auto windowed = select(light.range > 0.f, rangeWindow, constant(1.f));
            auto brightest =
                light.intensity
                * max(light.colour.x(), max(light.colour.y(), light.colour.z()));
            auto cutoffRatioSquared =
                distanceSquared * lightCutoff / max(brightest, 1e-6f);
            auto cutoffWindow =
                clamp(1.f - cutoffRatioSquared * cutoffRatioSquared, 0.f, 1.f);
            auto distanceAttenuation =
                select(isDirectional,
                       constant(1.f),
                       windowed * cutoffWindow / distanceSquared);
            auto cone =
                clamp(dot(light.direction, -l) * light.spotScale + light.spotOffset,
                      0.f,
                      1.f);
            auto attenuation = distanceAttenuation * cone * cone;

            ifThen(attenuation > 0.f && (isLitFromBehind || dot(n, l) > 0.f),
                   [&] { shadeArrivingLight(light, toLight, l, attenuation); });
        };

        auto shadeLight = [&]
        {
            auto light = lights[lightIndex.get()];
            ifThen(
                light.kind > 2.5f,
                [&] { shadeRectLight(light); },
                [&] { shadePunctualLight(light); });
            lightIndex += 1u;
        };

        loop(lightIndex.get() < lightCount, shadeLight);

        // The sun mirrored off the water, from below, where the sun reaches
        // the water it comes from.
        auto addMirroredSun = [&](const Float& arriving)
        {
            auto sun = lights[causticSun];
            auto visibility = var(constant(1.f));
            auto isShadowed = [&]
            {
                auto slot = shadowRecord(unsignedInteger(ShadowRecords::lightSlots)
                                         + causticSun);
                auto readShadow = [&]
                {
                    visibility = cascadeShadowAt(caustics.mirroredFrom(fragPosition),
                                                 float3(constant(0.f), 1.f, 0.f));
                };
                ifThen(slot.x() > 0.5f && slot.x() < 1.5f, readShadow);
            };
            ifThen(hasShadows, isShadowed);
            direct += setSkinDiffuseApart(
                sun.colour * (sun.intensity * arriving * visibility.get())
                * diffuseColour * (1.f / pi));
        };
        auto lightFromWater = [&]
        {
            auto facing = clamp(dot(n, caustics.towardMirroredSun()), 0.f, 1.f);
            auto arriving =
                facing * caustics.lightAbove(shadingTables, fragPosition);
            ifThen(arriving > 0.f, [&] { addMirroredSun(arriving); });
        };
        ifThen(hasWeather,
               [&] { ifThen(caustics.isOver(fragPosition), lightFromWater); });

        auto ambientRadiance = [&](const Float3& d)
        { return max(evaluateIrradianceSH(irradianceSh, d), 0.f); };

        auto hasSpecularCube = hasSpecularIbl || hasLocalLighting;
        auto prefilteredRadiance =
            [&](const Float3& from, const Float3& direction, const Float& level)
        {
            auto looked = select(hasLocalLighting,
                                 projectOntoRoom(from,
                                                 direction,
                                                 localLightingOrigin,
                                                 localLightingMinimum,
                                                 localLightingMaximum),
                                 direction);
            return sampleLevel(specularEnvironment, looked, level).xyz()
                   * environmentIntensity;
        };

        auto environmentSpecular = [&](const Float3& normal,
                                       const Float& cosine,
                                       const Float& surfaceRoughness,
                                       const Float3& normalF0,
                                       const Float3& grazingF90,
                                       bool withTraced = false)
        {
            auto reflected = reflect(-v, normal);

            // The base layer's reflection blends toward the traced one where
            // it was traced (weight 0 everywhere else).
            auto tracedOver = [&](const Float3& incoming)
            {
                if (!withTraced)
                    return incoming;

                auto tracedLight = tracedReflection.get();
                return mix(
                    incoming, tracedLight.xyz(), clamp(tracedLight.w(), 0.f, 1.f));
            };

            auto smoothness = 1.f - surfaceRoughness;
            auto fresnelRoughness =
                normalF0
                + (max(splat(smoothness) * grazingF90, normalF0) - normalF0)
                      * schlickWeight(cosine);
            auto table = brdfTable(cosine, surfaceRoughness);
            auto prefilterLevel = surfaceRoughness * specularMaxLevel;
            auto prefiltered = tracedOver(
                prefilteredRadiance(fragPosition, reflected, prefilterLevel));
            auto iblSpecular =
                prefiltered
                * (fresnelRoughness * table.x() + grazingF90 * table.y());

            auto shSpecular = tracedOver(ambientRadiance(reflected))
                              * (normalF0 * table.x() + grazingF90 * table.y());

            return select(hasSpecularCube, iblSpecular, shSpecular);
        };

        auto strandFacing = strand.facing(v);
        auto strandCosine = clamp(dot(strandFacing, v), 1e-4f, 1.f);
        auto ambientSpecular =
            environmentSpecular(select(isHair, strandFacing, specularNormal),
                                select(isHair, strandCosine, nDotV),
                                reflectionRoughness,
                                withFilm(f0),
                                f90,
                                true)
            * energyCompensation;
        auto specularOcclusion = select(
            isSkin,
            Blocks::skinSpecularOcclusion(nDotV, occlusion, reflectionRoughness)
                * skinCavity,
            occlusion);

        // The diffuse light around the surface, occluded: the traced bounce,
        // which found its own occluders, under the material's occlusion
        // alone, or the environment's under both. What comes from behind is
        // the environment's either way, as nothing traces that side.
        auto skinAmbientRadiance = float3(ambientRadiance(skinNormals[0]).x(),
                                          ambientRadiance(skinNormals[1]).y(),
                                          ambientRadiance(skinNormals[2]).z());
        auto ambientIrradiance = select(
            hasTracedBounce,
            bouncedRadiance * materialOcclusion,
            select(isSkin, skinAmbientRadiance, ambientRadiance(n)) * occlusion);
        auto ambientDiffuse =
            ambientIrradiance
            * select(isHair, strand.scatteredAmbient(v), diffuseColour);

        // The light behind hair, where it thins out towards its outline.
        auto hairEdge = (1.f - nDotV) * (1.f - nDotV);
        auto ambientThroughHair =
            select(isHair,
                   ambientRadiance(-v) * baseRgb
                       * (hairEdge * occlusion * HairShading::ambientThroughEdge),
                   dark);
        auto ambientFromBehind =
            ambientRadiance(backNormal) * diffuseThroughColour * occlusion;
        auto ambientDiffuseLight =
            select(hasDiffuseTransmission,
                   ambientDiffuse
                       + (ambientFromBehind - ambientDiffuse) * diffuseThroughShare,
                   ambientDiffuse);
        auto ambient = setSkinDiffuseApart(ambientDiffuseLight)
                       + ambientSpecular * specularOcclusion + ambientThroughHair;

        // All of skin's diffuse light, its colour and what came through from
        // behind included: what light spreading under the skin would soften.
        auto skinDiffuseLight = skinDiffuse.get();

        auto litBesideSkinDiffuse = direct.get() + ambient + emissive;
        auto lit = writesSkinLayers ? litBesideSkinDiffuse
                                    : select(isSkin,
                                             litBesideSkinDiffuse + skinDiffuseLight,
                                             litBesideSkinDiffuse);

        // As glTF-Sample-Viewer does, the light through the surface is the
        // opaque scene where the view ray leaves the volume, projected to the
        // screen, blurred by the roughness through the pyramid's levels: level
        // r log2(w) of a w-texel-wide level 0 gives a texel w^(r - 1) of the
        // screen wide, as its 1024-texel framebuffer at lod 10 r does where w
        // is 1024. r is the roughness above roughnessFloor, which every
        // material is clamped to, rescaled to 0..1, so smooth glass reads
        // level 0 alone, at the target's own resolution. Without
        // a scene copy (drawScene into a caller's pass) it is the
        // environment's light in the direction the ray leaves.
        auto throughLevel = transmissionRoughness * specularMaxLevel;
        auto throughAlong = [&](const Float3& direction, const Float3& ray)
        {
            auto environmentThrough = select(
                hasSpecularCube,
                prefilteredRadiance(fragPosition + ray, direction, throughLevel),
                ambientRadiance(direction));
            auto seen = var(environmentThrough);

            ifThen(
                hasTransmission && sceneColourInfo.x() > 0.5f,
                [&]
                {
                    auto screenUvOf = [&](const Float3& position)
                    {
                        auto clip = viewProjection * float4(position, 1.f);
                        auto ndc = clip.xy() / max(clip.w(), 1e-6f);
                        return float2(ndc.x() * 0.5f + 0.5f, 0.5f - ndc.y() * 0.5f);
                    };
                    auto exitUv = SceneColourSampling::keptOnScreen(
                        screenUvOf(fragPosition), screenUvOf(fragPosition + ray));
                    auto level = blurAboveRoughnessFloor(transmissionRoughness)
                                 * sceneColourInfo.z();
                    auto stored = SceneColourSampling::trilinear(
                        sceneColour, exitUv, level, sceneColourInfo.y());
                    seen = haze.removeFrom(
                        Blocks::Shading::expandAfterResolve(stored, resolveWeight),
                        cameraPosition,
                        fragPosition);
                });

            return seen.get();
        };
        auto lightThrough =
            var(throughAlong(throughDirection, volumeRay + rainLensRay));

        // KHR_materials_dispersion: red and blue refract through iors spread
        // either side of the material's (glTF-Sample-Renderer's spread of
        // (ior - 1) * 0.025 * dispersion), each read along its own ray. The
        // two reads share one loop body: written out twice, WARP on ARM64
        // crashes compiling the DXIL.
        ifThen(hasDispersion,
               [&]
               {
                   auto spread = (ior - 1.f) * 0.025f * layers[3].z();
                   auto side = var(constant(-1.f));
                   auto red = var(lightThrough.get());
                   auto blue = var(lightThrough.get());
                   auto readChannel = [&]
                   {
                       auto channelIor = ior + side.get() * spread;
                       auto bent = normalize(refract(-v, n, 1.f / channelIor));
                       auto through =
                           throughAlong(bent, bent * thickness * fragModelScale);
                       red = select(side.get() < 0.f, through, red.get());
                       blue = select(side.get() > 0.f, through, blue.get());
                       side = side.get() + 2.f;
                   };
                   loop(side.get() < 2.f, readChannel);
                   lightThrough =
                       float3(red.get().x(), lightThrough.get().y(), blue.get().z());
               });

        auto reflectedShare = f0 * viewTable.x() + f90 * viewTable.y();
        auto ambientTransmission =
            (1.f - reflectedShare) * attenuated(lightThrough.get()) * diffuseColour;
        auto exitTransmittance = 1.f - fresnelSchlick(f0, f90, nDotV);
        auto transmitted = directTransmission.get() * exitTransmittance
                           + ambientTransmission
                           - (directDiffuse.get() + ambientDiffuse);
        auto withTransmission =
            select(hasTransmission, lit + transmitted * transmissionFactor, lit);

        // The sheen over the base, the base scaled by what the sheen
        // reflects; the sheen's ambient as its albedo of the irradiance.
        auto sheenAmbient = sheenColour * sheenAlbedo * ambientIrradiance;
        auto sheened =
            select(hasSheen,
                   withTransmission * sheenScale + directSheen.get() + sheenAmbient,
                   withTransmission);

        // The flakes cover their share of what is beneath.
        auto flakeAmbient =
            environmentSpecular(n, nDotV, flakeRoughness, flakeColour, one)
            * (flakeWeight * occlusion);
        auto flaked =
            select(hasFlakes,
                   sheened * (1.f - flakeWeight) + directFlakes.get() + flakeAmbient,
                   sheened);

        auto coatFresnel = fresnelSchlick(coatF0, one, coatNDotV);
        auto coatAmbient =
            environmentSpecular(
                coatNormal, coatNDotV, clearcoatRoughness, coatF0, one)
            * occlusion;
        auto coated = flaked * (1.f - clearcoatFactor * coatFresnel)
                      + (directClearcoat.get() + coatAmbient) * clearcoatFactor;
        auto shaded = select(hasClearcoat, coated, flaked);

        auto linear = haze.applyTo(
            select(isUnlit, baseRgb, shaded), cameraPosition, fragPosition);

        if (writesSkinLayers)
        {
            // The layers over the skin and the haze dim its diffuse light as
            // they dim the rest, so they join its colour.
            auto underLayers =
                select(hasSheen, splat(sheenScale), one)
                * select(hasFlakes, splat(1.f - flakeWeight), one)
                * select(hasClearcoat, 1.f - clearcoatFactor * coatFresnel, one);
            auto throughHaze = 1.f - haze.amountAt(cameraPosition, fragPosition);
            auto radius = surfaceParameters[0].xyz();
            auto viewDepth = (viewProjection * float4(fragPosition, 1.f)).w();

            // A cavity shades the light that spreads into it as it does any
            // other, so part of its occlusion stays with the colour. All of it
            // in the light would be spread away, and nostrils and the line
            // between the lips would fill with the light around them. All of it
            // in the colour would make a lamp that shines into a deep corner
            // glow around it, as the light is divided by this.
            auto cavity = max(sqrt(max(occlusion, 0.f)), 0.3f);
            auto skinColour = max(diffuseColour * cavity, 1e-3f);

            setFragment(
                skinLightTarget,
                float4(skinDiffuseLight / skinColour, viewDepth / unitsPerMetre));
            setFragment(skinColourTarget,
                        float4(skinColour * underLayers * throughHaze,
                               max(radius.x(), max(radius.y(), radius.z()))));
            setFragment(skinShineTarget, float4(linear, 1.f));
            return;
        }

        auto encodeForDisplay = overrideConstant<Bool>("encodeForDisplay", false);
        auto displayed = Blocks::Shading::gammaEncode(clamp(linear, 0.f, 1.f), 2.2f);
        auto stored = Blocks::Shading::compressForResolve(linear, resolveWeight);
        auto shown = select(encodeForDisplay, displayed, stored);

        setFragment(float4(shown, alpha));
    }

    const PbrShadingRate shadingRate;
    const PbrOutput output;

private:
    // Per-sample shading is asked of every varying that changes over a
    // triangle (one would do; all keep them consistent), so each covered
    // sample sees its own position, normal and texture coordinates.
    GPU::Interpolation surfaceInterpolation() const
    {
        return GPU::Interpolation::perspective(
            shadingRate == PbrShadingRate::PerSample
                ? GPU::InterpolationSampling::Sample
                : GPU::InterpolationSampling::Center);
    }
};
} // namespace EACPModels::Render
