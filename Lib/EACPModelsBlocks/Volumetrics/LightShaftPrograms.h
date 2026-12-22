#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"
#include "../Shadows/CascadedShadowReceiver.h"
#include "../Trace/TraceSurfaces.h"
#include "../Water/CausticSampling.h"

// The two passes LightShafts draws, each a triangle covering its target.
// Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// The Henyey-Greenstein phase function: how much of the light travelling
// along one direction a particle scatters at an angle whose cosine is
// cosTheta from it, anisotropy g from -1 (back) to 1 (forward).
float henyeyGreenstein(float cosTheta, float g);
GPU::Float henyeyGreenstein(const GPU::Float& cosTheta, const GPU::Float& g);

// The light scattered toward the camera along each pixel's view ray, up to the
// G-buffer's depth or a farthest distance: a march of a fixed count of steps,
// jittered per pixel and frame (which temporal antialiasing then smooths),
// through a uniform medium lit by a directional light seen through its
// cascades and up to maxLightShaftSpots spot lights through their layers of
// one SpotShadowMaps. Drawn at a reduced size into an RGBA16Float target; the
// radiance is in xyz.
constexpr int maxLightShaftSpots = 6;

struct LightShaftSpotUniforms
{
    void visit(GPU::ShaderVisitor& visitor, int index);

    GPU::Uniform<GPU::Float4x4> viewProjection;
    // xyz: the spot's position; w: its layer of spotMaps.
    GPU::Uniform<GPU::Float4> placement;
    // xyz: the way it points; w: a texel's world size per unit of distance.
    GPU::Uniform<GPU::Float4> axis;
    // xyz: its radiance; w: 1 when the spot is used.
    GPU::Uniform<GPU::Float4> radiance;
    // x, y: the cone's scale and offset (spotConeFactors), z: its range (0
    // unlimited), w: 1 to read its map.
    GPU::Uniform<GPU::Float4> cone;
};

struct LightShaftMarchProgram final : ComposedProgram
{
    LightShaftMarchProgram();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        camera.visit(visitor);
        sun.visit(visitor);
        EACP_GPU_FIELDS(visitor,
                        motionImage,
                        sunLight,
                        sunRadiance,
                        spotMaps,
                        march,
                        underWater,
                        target)

        for (int index = 0; index < maxLightShaftSpots; ++index)
            spots[index].visit(visitor, index);

        caustics.visit(visitor);
    }

    void define() override;

    TraceCameraUniforms camera;
    GPU::Uniform<GPU::Texture2D> motionImage;

    CascadedShadowReceiverUniforms sun;
    // xyz: the way the sun's light travels; w: 1 to read its cascades.
    GPU::Uniform<GPU::Float4> sunLight;
    // xyz: its radiance (colour times intensity); w: 1 when there is a sun.
    GPU::Uniform<GPU::Float4> sunRadiance;

    GPU::Uniform<GPU::TextureDepth2DArray> spotMaps;
    Array<LightShaftSpotUniforms, maxLightShaftSpots> spots;

    // x: the medium's scattering per world unit, y: the phase anisotropy,
    // z: the steps, w: the farthest view depth marched.
    GPU::Uniform<GPU::Float4> march;
    // x: scales the scattering under water, y: the phase anisotropy there,
    // z: the share of its light left out between the beams.
    GPU::Uniform<GPU::Float4> underWater;
    // xy: a texel of this target in uv, z: the frame (for the jitter), w:
    // unused.
    GPU::Uniform<GPU::Float4> target;

    // What water makes of the sun's light under its surface.
    CausticReceiver caustics;
};

// The scene with the scattered light added, read with a linear filter from
// its smaller target: drawn into an RGBA16Float target the scene's size.
struct LightShaftCompositeProgram final : ComposedProgram
{
    LightShaftCompositeProgram();

    EACP_SHADER(sceneImage, scatteringImage, texelSize, strength)

    void define() override;

    GPU::Uniform<GPU::Texture2D> sceneImage;
    GPU::Uniform<GPU::Texture2D> scatteringImage;
    // xy: a texel of the scene in uv.
    GPU::Uniform<GPU::Float4> texelSize;
    // x: how much of the scattered light is added, yz: a texel of its target
    // in uv, w: 1 to smooth it over its neighbours.
    GPU::Uniform<GPU::Float4> strength;
};
} // namespace EACPModels::Blocks
