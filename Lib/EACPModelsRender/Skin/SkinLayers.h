#pragma once

#include "../Shaders/ShaderFeatures.h"
#include "../Shaders/SkinCompositeShader.h"

#include <EACPModelsBlocks/Program/PipelinePrograms.h>
#include <EACPModelsBlocks/Skin/SkinDiffusion.h>

#include <optional>

namespace EACPModels::Render
{
// A frame's skin, drawn apart from the scene so that light can spread under it
// without blurring its colour or its shine. With no other pass open:
//
//   if (layers.prepare(width, height))
//   {
//       { auto pass = layers.beginPass(frame); ... }   // PbrOutput::SkinLayers
//       layers.spreadLight(frame, projection, profile);
//   }
//
// then composite() first in the scene pass.
class SkinLayers final
{
public:
    static constexpr auto format = GPU::TextureFormat::RGBA16Float;

    // Gives a pipeline the layers' targets; it keeps its depth state.
    static void addTargetsTo(GPU::RenderPipelineDescriptor& pipeline);

    bool prepare(int width, int height);
    void release();

    GPU::RenderPass beginPass(GPU::Frame& frame) const;

    // Without it, or where it fails, the light stays as sharp as it was drawn.
    void spreadLight(GPU::Frame& frame,
                     const Mat4& projection,
                     const Blocks::SkinProfile& profile);

    // Into a single-sampled pass the layers' size with a depth buffer.
    bool prepareComposite(GPU::PixelFormat colourFormat);
    void composite(GPU::RenderPass& pass);

    // How the composite's program loaded, once it was first prepared.
    bool wasComposited() const { return compositeProgram.isReady(); }
    bool isPrecompiled() const;

private:
    bool isValid() const;

    std::optional<GPU::Texture> light;
    std::optional<GPU::Texture> colour;
    std::optional<GPU::Texture> shine;
    Blocks::SkinDiffusion diffusion;
    const GPU::Texture* spread = nullptr;
    Blocks::PipelinePrograms<SkinCompositeShader> compositeProgram;
};
} // namespace EACPModels::Render
