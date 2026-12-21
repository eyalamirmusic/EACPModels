#pragma once

#include "EnvironmentLighting.h"

#include <EACPModelsBlocks/Shading/Haze.h>

namespace EACPModels::Render
{
struct SkyShader;

struct SkyOptions
{
    GPU::PixelFormat colorFormat = GPU::PixelFormat::RGBA16Float;
    int sampleCount = 1;

    // Whether the pass has a depth buffer. The sky is drawn at the far plane,
    // testing (never writing) depth, so it fills only what geometry left.
    bool depth = true;
    bool reversedZ = false;

    float intensity = 1.f;

    // 0 shows the environment sharp; up to 1 blurs it through the prefiltered
    // cube's roughness levels.
    float blur = 0.f;

    // Above 0, the radiance is stored for a luma-weighted resolve, as the
    // scene drawn into the same target is (compressForResolve).
    float resolveWeight = 0.f;

    // The haze over the sky, seen from eye; off unless fog.enabled.
    Blocks::FogSettings fog;
    Vec3 eye;
};

// Draws EnvironmentLighting's environment behind a scene, in linear radiance.
class SkyRenderer
{
public:
    SkyRenderer();
    ~SkyRenderer();
    SkyRenderer(SkyRenderer&&) noexcept;
    SkyRenderer& operator=(SkyRenderer&&) noexcept;

    void draw(GPU::RenderPass& pass,
              const EnvironmentLighting& environment,
              const Mat4& view,
              const Mat4& projection,
              const SkyOptions& options = {});

    static Mat4 inverseSkyViewProjection(const Mat4& view, const Mat4& projection);

private:
    struct PipelineKey
    {
        GPU::PixelFormat colorFormat = GPU::PixelFormat::RGBA16Float;
        int sampleCount = 1;
        bool depth = true;
        bool reversedZ = false;

        bool operator==(const PipelineKey&) const = default;
    };

    struct PipelineEntry
    {
        PipelineKey key;
        OwningPointer<SkyShader> shader;
    };

    SkyShader& shaderFor(const PipelineKey& key);

    Vector<PipelineEntry> pipelines;
};
} // namespace EACPModels::Render
