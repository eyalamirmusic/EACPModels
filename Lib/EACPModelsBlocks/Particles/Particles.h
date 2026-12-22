#pragma once

#include "../Focus/FocusMaths.h"
#include "../Shadows/CascadedShadowMap.h"
#include "ParticleField.h"
#include "ParticlePrograms.h"

#include <optional>

// Fireflies, pollen and dust motes for a game's own renderer: fields of soft
// round sprites added to the scene, placed on the GPU from the time alone.
// Last in the scene's pass, tested against its depth:
//
//   particles.draw(pass, fields, ParticleView::from(viewMatrix, projection,
//                                                   seconds), lighting);
//
// or, with a G-buffer and no pass open, after the scene's temporal resolve,
// which would smear and dim sprites this small, and after DepthOfField, which
// would blur each one by the depth of what is behind it. Given the same lens,
// each sprite spreads by its own circle of confusion instead:
//
//   view.sceneDepth = gBuffer.getMotion();
//   view.lens = depthOfFieldSettings;
//   if (particles.drawOver(frame, scene, fields, view, lighting))
//       scene = particles.getResult();
namespace EACPModels::Blocks
{
struct ParticleView
{
    static ParticleView
        from(const Mat4& view, const Mat4& projection, float seconds);

    // World to view, looking down -z, and a perspective projection.
    Mat4 view;
    Mat4 projection;
    float seconds = 0.f;

    // A G-buffer's motion target (the view depth in z) covering the same
    // view at any size, to hide and soften the particles against. Without
    // one only the pass's own depth hides them, with a hard edge.
    const GPU::Texture* sceneDepth = nullptr;

    // While enabled, a particle out of focus is a soft disc as wide as
    // DepthOfField would blur a point there, holding the light it had.
    DepthOfFieldSettings lens;
};

// What Lit particles scatter. The first directional light is the sun; of the
// others each field takes the maxParticleLights that reach it most brightly,
// unshadowed.
struct ParticleLighting
{
    Span<const PunctualLight> lights;

    // The sun's cascades, fitted and drawn this frame, so motes glint only
    // where it reaches them; null for an unshadowed sun.
    CascadedShadowMap* sunShadow = nullptr;

    // The mean radiance arriving from the surroundings.
    Vec3 ambient;
};

class Particles final
{
public:
    Particles();
    ~Particles();
    Particles(Particles&&) noexcept;
    Particles& operator=(Particles&&) noexcept;

    // The target draw()'s pass is open on.
    struct Target
    {
        GPU::PixelFormat colourFormat = GPU::PixelFormat::RGBA16Float;
        int sampleCount = 1;
        // Tested against, never written.
        bool depth = true;

        bool operator==(const Target&) const = default;
    };

    void draw(GPU::RenderPass& pass,
              const Target& target,
              Span<const ParticleField> fields,
              const ParticleView& view,
              const ParticleLighting& lighting = {});

    // Copies scene (RGBA16Float, single-sampled) and draws the fields over
    // the copy, hidden by view.sceneDepth alone. False, with no result, when
    // there is nothing to draw.
    bool drawOver(GPU::Frame& frame,
                  const GPU::Texture& scene,
                  Span<const ParticleField> fields,
                  const ParticleView& view,
                  const ParticleLighting& lighting = {});

    // The scene with the particles; null without a result.
    const GPU::Texture* getResult() const;

private:
    struct Programs
    {
        Target target;
        OwningPointer<EmissiveParticleProgram> emissive;
        OwningPointer<LitParticleProgram> lit;
    };

    Programs& programsFor(const Target& target);
    bool prepareStandIns();

    Vector<Programs> programs;
    std::optional<GPU::Texture> standInDepth;
    std::optional<GPU::Texture> standInMaps;
    std::optional<GPU::Texture> result;
    bool hasResult = false;
};

// Whether any of the fields draws a particle.
bool drawsAnyParticles(Span<const ParticleField> fields);
} // namespace EACPModels::Blocks
