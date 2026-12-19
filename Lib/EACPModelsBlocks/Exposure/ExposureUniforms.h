#pragma once

#include "../Program/ComposedProgram.h"

// The exposure a present or tonemap program scales the HDR scene by, manual
// or AutoExposure's adapted one, from the program's define():
//
//   ExposureUniforms exposure;                        // a program member
//   exposure.visit(visitor);                          // in reflectMembers
//   auto exposed = hdr * exposureOf(*this, exposure); // define()
//   autoExposure.setUniforms(exposure, manual, hdrTarget); // each frame
//
// Header-only, as the shader tool builds the programs that hold one without
// linking this library.
namespace EACPModels::Blocks
{
struct ExposureUniforms final
{
    ExposureUniforms()
    {
        adapted.sampling = GPU::TextureSampling {GPU::TextureFilter::Nearest,
                                                 GPU::TextureAddressMode::Clamp};
    }

    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksExposureAdapted", adapted);
        visitor("blocksExposureParameters", parameters);
    }

    // The manual exposure alone: the texture is bound but not read.
    void setManual(float exposure, const GPU::Texture& anyTexture)
    {
        adapted = anyTexture;
        parameters = Vec4 {exposure, 0.f, 0.f, 0.f};
    }

    // AutoExposure's 1 x 1 adapted log2 luminance; the exposure is
    // manual * key / 2^adapted.
    void setAdapted(float manual, float key, const GPU::Texture& adaptedLuminance)
    {
        adapted = adaptedLuminance;
        parameters = Vec4 {manual, 1.f, key, 0.f};
    }

    GPU::Uniform<GPU::Texture2D> adapted;
    // x: the manual exposure, y: 1 to multiply in the adapted one, z: the key.
    GPU::Uniform<GPU::Float4> parameters;
};

inline GPU::Float exposureOf(ComposedProgram& program, ExposureUniforms& exposure)
{
    using namespace eacp::GPU;

    auto centre = float2(program.constant(0.5f), 0.5f);
    auto adaptedLog = sampleLevel(exposure.adapted, centre, 0.f).x();
    auto automatic = exposure.parameters.z() / exp2(adaptedLog);
    auto isAutomatic = exposure.parameters.y() > 0.5f;
    return exposure.parameters.x() * select(isAutomatic, automatic, 1.f);
}
} // namespace EACPModels::Blocks
