#pragma once

#include "AtmosphereLighting.h"
#include "SkyRenderer.h"

namespace EACPModels::Render
{
struct AtmosphereBackgroundShader;
struct SkyMotionShader;

struct SkyMotion
{
    // The projection the G-buffer is drawn through, jittered, times the view.
    Mat4 view;
    Mat4 jitteredProjection;

    // Without the jitter.
    Mat4 currentViewProjection;
    Mat4 previousViewProjection;
};

// Draws a live atmosphere behind a scene, in linear radiance: SkyRenderer's
// counterpart for AtmosphereLighting. SkyOptions::blur does not apply.
class AtmosphereBackground
{
public:
    AtmosphereBackground();
    ~AtmosphereBackground();
    AtmosphereBackground(AtmosphereBackground&&) noexcept;
    AtmosphereBackground& operator=(AtmosphereBackground&&) noexcept;

    void draw(GPU::RenderPass& pass,
              const AtmosphereLighting& lighting,
              const Mat4& view,
              const Mat4& projection,
              const SkyOptions& options = {});

    // The sky's motion, into an open pass on Blocks::GBufferTargets, wherever
    // nothing nearer was drawn: without it a temporal resolve reads the sky's
    // history from where it was before the camera turned.
    void drawMotion(GPU::RenderPass& pass, const SkyMotion& motion);

private:
    struct PipelineEntry
    {
        SkyPipelineKey key;
        OwningPointer<AtmosphereBackgroundShader> shader;
    };

    AtmosphereBackgroundShader& shaderFor(const SkyPipelineKey& key);

    Vector<PipelineEntry> pipelines;
    OwningPointer<SkyMotionShader> motionShader;
};
} // namespace EACPModels::Render
