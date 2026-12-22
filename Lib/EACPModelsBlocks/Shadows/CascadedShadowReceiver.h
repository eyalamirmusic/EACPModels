#pragma once

#include "CascadedShadowMap.h"
#include "ShadowReceiver.h"

#include <algorithm>
#include <functional>

// Sampling a CascadedShadowMap from a game's own fragment shader, exactly as a
// single map's receiver (ShadowReceiver.h) with the other uniform group:
//
//   CascadedShadowReceiverUniforms shadow;            // a program member
//   shadow.visit(visitor);                            // in reflectMembers
//   auto filter = declareShadowFilter(*this);         // in define()
//   auto lit = sampleShadow(*this, shadow, filter, world, normal);
//   shadow.set(cascadedShadowMap);                    // each frame
//
// The filter is the same blocksShadowFilter override, so a program has the
// same variants whichever map it reads.
namespace EACPModels::Blocks
{
// Header-only, as the shader tool builds the programs that hold one without
// linking this library.
struct CascadedShadowReceiverUniforms final
{
    // Far enough that no view depth passes it: the split of a cascade the map
    // does not have.
    static constexpr float unusedCascadeDistance = 3.0e38f;

    CascadedShadowReceiverUniforms()
    {
        maps.sampling = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                              GPU::TextureAddressMode::Clamp,
                                              GPU::TextureCompare::LessEqual};
    }

    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksCascadeViewProjection0", viewProjections[0]);
        visitor("blocksCascadeViewProjection1", viewProjections[1]);
        visitor("blocksCascadeViewProjection2", viewProjections[2]);
        visitor("blocksCascadeViewProjection3", viewProjections[3]);
        visitor("blocksCascadeShadowMaps", maps);
        visitor("blocksCascadeFarDistances", farDistances);
        visitor("blocksCascadeBlendStarts", blendStartDistances);
        visitor("blocksCascadeTexelSizes", texelWorldSizes);
        visitor("blocksCascadeViewDepthAxis", viewDepthAxis);
        visitor("blocksCascadeParameters", parameters);
    }

    // Points the maps member at the cascades' target, which has to outlive
    // the frame's draws, and takes this frame's fit (fitAround first).
    void set(CascadedShadowMap& shadowMap)
    {
        static_assert(maxCascades == 4, "one uniform per cascade, four of them");

        const auto& settings = shadowMap.getSettings();
        const auto& target = shadowMap.getTarget();
        auto texel = 1.f / static_cast<float>(target.width());
        auto numCascades = std::min(shadowMap.getNumCascades(), maxCascades);

        auto ends = Vec4 {unusedCascadeDistance,
                          unusedCascadeDistance,
                          unusedCascadeDistance,
                          unusedCascadeDistance};
        auto blendStarts = ends;
        auto texels = Vec4 {};

        for (int index = 0; index < maxCascades; ++index)
        {
            if (index < numCascades)
            {
                const auto& cascade = shadowMap.getCascade(index);
                viewProjections[index] = cascade.viewProjection;
                ends[index] = cascade.farDistance;
                blendStarts[index] = cascade.blendStartDistance;
                texels[index] = cascade.texelWorldSize;
            }
            else
            {
                viewProjections[index] = Mat4 {};
            }
        }

        maps = target;
        farDistances = ends;
        blendStartDistances = blendStarts;
        texelWorldSizes = texels;
        viewDepthAxis = shadowMap.getViewDepthAxis();
        parameters = Vec4 {texel,
                           texel * settings.filterRadiusTexels,
                           settings.normalOffsetTexels,
                           static_cast<float>(numCascades)};
    }

    // No cascades: everything is lit. standIn is any depth 2D array, bound
    // but not read (makeShadowTarget with one layer).
    void setUnshadowed(const GPU::Texture& standIn)
    {
        for (auto& viewProjection: viewProjections)
            viewProjection = Mat4 {};

        auto unused = unusedCascadeDistance;
        maps = standIn;
        farDistances = Vec4 {unused, unused, unused, unused};
        blendStartDistances = Vec4 {unused, unused, unused, unused};
        texelWorldSizes = Vec4 {};
        viewDepthAxis = Vec4 {};
        parameters = Vec4 {};
    }

    Array<GPU::Uniform<GPU::Float4x4>, maxCascades> viewProjections;
    GPU::Uniform<GPU::TextureDepth2DArray> maps;
    // Per cascade (x to w): where its slice ends and where receivers start
    // fading into the next, as view distances, and its texel in world units.
    GPU::Uniform<GPU::Float4> farDistances;
    GPU::Uniform<GPU::Float4> blendStartDistances;
    GPU::Uniform<GPU::Float4> texelWorldSizes;
    GPU::Uniform<GPU::Float4> viewDepthAxis;
    // x: a texel in uv, y: the filter's radius in uv, z: the normal offset in
    // texels of the receiving cascade, w: how many cascades there are.
    GPU::Uniform<GPU::Float4> parameters;
};

// 1 where the key light reaches `world`, 0 in full shadow. The cascade is the
// first whose slice reaches the receiver's view depth; over the last
// blendBand of a slice the next cascade is read too and faded in, and past
// the last cascade (or with the filter Off) everything is lit. Each lookup is
// offset along `normal` by its own cascade's texels and filtered as a single
// map's (averageShadowComparisons).
GPU::Float sampleShadow(ComposedProgram& program,
                        const CascadedShadowReceiverUniforms& shadow,
                        const GPU::Int& filter,
                        const GPU::Float3& world,
                        const GPU::Float3& normal);

// The same for a point in the air, which has no normal: one comparison, no
// normal offset and no fade into the next cascade.
GPU::Float sampleShadowInAir(ComposedProgram& program,
                             const CascadedShadowReceiverUniforms& shadow,
                             const GPU::Float3& world);

// The cascade a receiver at `world` reads, 0 to the number of cascades (one
// past the last: beyond them all), for a shader that shows or tints by it.
GPU::Float cascadeIndexAt(const CascadedShadowReceiverUniforms& shadow,
                          const GPU::Float3& world);

// What a cascaded lookup reads, for a program that keeps the cascades
// somewhere other than CascadedShadowReceiverUniforms (a storage buffer of
// several lights' records, say). The four-wide values hold one cascade each,
// as the uniforms' do.
struct CascadedShadowLookup final
{
    const GPU::Uniform<GPU::TextureDepth2DArray>& maps;
    // A point in a cascade's clip space; the cascade is 0 to numCascades - 1.
    std::function<GPU::Float4(const GPU::Float& cascade, const GPU::Float3& world)>
        clipInCascade;
    // The receiver's distance along the view, which picks its cascade.
    GPU::Float viewDepth;
    GPU::Float4 farDistances;
    GPU::Float4 blendStartDistances;
    GPU::Float4 texelWorldSizes;
    GPU::Float numCascades;
    // In uv, as CascadedShadowReceiverUniforms::parameters' y.
    GPU::Float filterRadius;
    GPU::Float normalOffsetTexels;
    // Without it no next cascade is read, and blendStartDistances is unused.
    bool fadesIntoNextCascade = true;
};

// sampleShadow's lookup over a CascadedShadowLookup, with the filter the
// blocksShadowFilter override or one fixed in the program.
GPU::Float sampleCascadedShadow(ComposedProgram& program,
                                const CascadedShadowLookup& lookup,
                                const ShadowFilterChoice& filter,
                                const GPU::Float3& world,
                                const GPU::Float3& normal);
} // namespace EACPModels::Blocks
