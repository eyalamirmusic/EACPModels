#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"
#include "../Shading/ToneCurve.h"
#include "AtmosphereTextures.h"

namespace EACPModels::Blocks
{
// What a sky pass is for.
enum class AtmospherePurpose
{
    // Everything an eye sees: discs and stars too, dithered against banding.
    Background,
    // What image-based lighting integrates: air and clouds alone, since the
    // discs light the scene as directional lights.
    Lighting
};

// An atmosphere as a shader reads it: two textures and a handful of vectors.
// A game's own program holds one, visits it, and asks for the radiance toward
// any direction.
struct AtmosphereUniforms
{
    AtmosphereUniforms();

    void visit(GPU::ShaderVisitor& visitor);

    // The textures must outlive the draw and have been updated from the same
    // atmosphere.
    void set(const Atmosphere& atmosphere, const AtmosphereTextures& textures);

    // Linear radiance toward a unit direction, through clouds, without discs
    // and stars. pixelAngle is the radians between neighbouring samples; the
    // clouds' noise is filtered to it.
    GPU::Float3 radianceToward(const GPU::Float3& direction,
                               const GPU::Float& pixelAngle) const;

    // The sun's disc, the moon's and the stars, already dimmed by the clouds:
    // add it to radianceToward for a background.
    GPU::Float3 sourcesToward(ComposedProgram& program,
                              const GPU::Float3& direction,
                              const GPU::Float& pixelAngle) const;

    GPU::Uniform<GPU::Texture2D> scattering;
    GPU::Uniform<GPU::Texture2D> cloudNoise;

    // xyz: toward the source; w: its disc's angular radius.
    GPU::Uniform<GPU::Float4> sun;
    GPU::Uniform<GPU::Float4> moon;
    // xy: the source's horizontal heading.
    GPU::Uniform<GPU::Float4> headings;
    // xyz: the disc's radiance.
    GPU::Uniform<GPU::Float4> sunDisc;
    GPU::Uniform<GPU::Float4> moonDisc;
    // xyz: the radiance floor; w: the haze's anisotropy.
    GPU::Uniform<GPU::Float4> nightGlow;
    // xyz: radiance; w: the noise threshold, the overcast amount, the horizon's
    // share and the ground's.
    GPU::Uniform<GPU::Float4> thickCloud;
    GPU::Uniform<GPU::Float4> thinCloud;
    GPU::Uniform<GPU::Float4> sunLining;
    GPU::Uniform<GPU::Float4> moonLining;
    // xy: the offset, zw: along the layer toward the light.
    GPU::Uniform<GPU::Float4> cloudPlane;
    // x: the frequency, y: the stars' radiance.
    GPU::Uniform<GPU::Float4> scales;

private:
    GPU::Float3 clearToward(const GPU::Float3& direction) const;
    GPU::Float2 cloudUv(const GPU::Float3& direction) const;
    GPU::Float cloudTexels(const GPU::Float3& direction,
                           const GPU::Float& pixelAngle) const;
    GPU::Float cloudDensity(const GPU::Float2& uv, const GPU::Float& texels) const;
    GPU::Float cloudAlpha(const GPU::Float& density) const;
};

// The atmosphere behind a scene, or on a face of a cube: one triangle at the
// far plane, so prepare it with depth testing LessEqual and no depth writes,
// or with no depth for a cube. Its colour goes through the blocksToneCurve
// override; use ToneCurve::None for a linear target.
struct AtmosphereSkyProgram final : ComposedProgram
{
    AtmosphereSkyProgram();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        atmosphere.visit(visitor);
        EACP_GPU_FIELDS(
            visitor, cameraForward, cameraRight, cameraUp, lensScale, purpose)
    }

    // The camera's unit basis, its vertical field of view in radians and the
    // view's width over height.
    void setView(const Vec3& forward,
                 const Vec3& right,
                 const Vec3& up,
                 float verticalFieldOfView,
                 float aspect);

    // One face of a cube target, in eacp's order (EACPModels::cubeFaceBasis).
    void setCubeFace(int face);

    void setPurpose(AtmospherePurpose purposeToUse);

    // Multiplies the radiance before the tone curve; one until set.
    void setExposure(float exposureToUse);

    void define() override;

    AtmosphereUniforms atmosphere;
    GPU::Uniform<GPU::Float3> cameraForward;
    GPU::Uniform<GPU::Float3> cameraRight;
    GPU::Uniform<GPU::Float3> cameraUp;
    GPU::Uniform<GPU::Float2> lensScale;
    // x: 1 to show the sources, y: exposure.
    GPU::Uniform<GPU::Float4> purpose;

private:
    float showsSources = 1.f;
    float exposure = 1.f;
};
} // namespace EACPModels::Blocks
