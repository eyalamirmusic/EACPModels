#pragma once

#include "FullscreenTriangle.h"

#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// Puts SkinLayers' skin into the scene pass, at the depth it was drawn at, so
// that what is drawn next hides it or is hidden by it as by any surface.
struct SkinCompositeShader final : eacp::GPU::ShaderProgram
{
    eacp::GPU::Uniform<eacp::GPU::Texture2D> lightImage;
    eacp::GPU::Uniform<eacp::GPU::Texture2D> colourImage;
    eacp::GPU::Uniform<eacp::GPU::Texture2D> shineImage;
    eacp::GPU::Uniform<eacp::GPU::TextureDepth2D> depthImage;

    EACP_SHADER(lightImage, colourImage, shineImage, depthImage)

    SkinCompositeShader()
    {
        compile();
        setVertices(fullscreenTriangle);
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, 0.f, 1.f));

        auto texel = toInt(fragmentCoordinate().xy());
        auto shine = load(shineImage, texel, 0);
        ifThen(shine.w() < 0.5f, [this] { discard(); });

        auto light = load(lightImage, texel, 0).xyz();
        auto colour = load(colourImage, texel, 0).xyz();
        setFragment(float4(light * colour + shine.xyz(), 1.f));
        setFragmentDepth(load(depthImage, texel, 0));
    }
};
} // namespace EACPModels::Render
