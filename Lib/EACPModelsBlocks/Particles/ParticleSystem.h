#pragma once

#include "../Program/PipelinePrograms.h"
#include "../Trace/CameraRays.h"
#include "ParticleBirth.h"
#include "ParticleKernel.h"
#include "ParticleProgram.h"

#include <optional>

// Particles simulated in compute and drawn as instanced quads read straight
// from the simulation's buffer:
//
//   auto particles = ParticleSystem {};
//   auto& rain = particles.add(rainParticles({.wind = {2.f, 0.f, 0.f}}));
//   rain.setIntensity(0.7f);
//   {
//       auto pass = frame.beginCompute("Particles");
//       particles.simulate(pass, frameSeconds);
//   }
//   particles.prepare(pipelineOfTheScenePass);
//   ...
//   particles.draw(scenePass, view);
//
// An emitter bears its particles by itself, in areas that stand still. For what
// moving things throw off (smoke, sparks), set suppliedBirths and hand it each
// particle with bear().
//
// They blend over what the pass has drawn, so draw them last; those of one
// emitter are not sorted, and emitters are drawn in the order they were added.
namespace EACPModels::Blocks
{
struct ParticleLight
{
    Vec3 position;
    // Its colour times intensity, at a distance of 1.
    Vec3 radiance;
    float range = 8.f;
};

// The depth of the scene behind the particles, so they fade into it, and are
// hidden by it in a pass without a depth buffer. The texture must not be an
// attachment of the pass they are drawn in, but may differ from it in size.
struct ParticleSceneDepth
{
    // The view depth (distance along the view axis) in z, and a depth past
    // the scene where nothing was drawn: GBufferTargets::getMotion().
    static ParticleSceneDepth fromMotion(const GPU::Texture& motion);
    // The view depth in x; for the web, a 16-bit float format.
    static ParticleSceneDepth fromViewDepth(const GPU::Texture& viewDepth);
    // A render target whose depth buffer (sampleableDepth) was drawn through
    // Mat4::perspective with these planes.
    static ParticleSceneDepth
        fromDepthBuffer(const GPU::Texture& target, float nearPlane, float farPlane);

    const GPU::Texture* viewDepth = nullptr;
    int channel = 0;
    const GPU::Texture* depthBuffer = nullptr;
    float nearPlane = 0.1f;
    float farPlane = 100.f;
};

struct ParticleSystemView
{
    Mat4 viewProjection;
    TraceCamera camera;

    // The way the sun's light travels, and its colour times intensity.
    Vec3 sunTravel {0.f, -1.f, 0.f};
    Vec3 sunRadiance;
    // The sun's cascades, fitted and drawn for this frame, for the emitters
    // whose settings have shadowing; null leaves them in the sun.
    CascadedShadowMap* sunShadow = nullptr;
    Vec3 ambient {1.f, 1.f, 1.f};
    // The first maxParticleSystemLights are used.
    Vector<ParticleLight> lights;

    ParticleSceneDepth sceneDepth;
};

class ParticleEmitter final
{
public:
    explicit ParticleEmitter(const ParticleSettings& settingsToUse);

    // Changes take effect from the next step, on particles in the air too;
    // the capacity stays what it was made with.
    ParticleSettings& settings() { return currentSettings; }
    const ParticleSettings& settings() const { return currentSettings; }

    // The share of the rate particles are born at, from 0 to 1.
    void setIntensity(float intensityToUse) { intensity = intensityToUse; }
    float getIntensity() const { return intensity; }

    // Starts again as if the emitter had already run for so long with the
    // settings and intensity it has at the next simulate(): how a still, or a
    // loop's first frame, begins with the air full.
    void prewarm(float seconds);

    // With suppliedBirths: adds particles to be born, in order of time and
    // after those added before. Each waits for the simulate() that reaches its
    // time; one that is late is born then, as old as it should be. prewarm()
    // drops those still waiting.
    void bear(Span<const ParticleBirth> births);

    // How many may be alive, which is what drawing costs.
    int getNumAlive() const;

    // The records of ParticleKernel; null before the first simulate().
    const GPU::Buffer* getRecords() const;

private:
    friend class ParticleSystem;

    void simulate(GPU::ComputePass& pass,
                  ParticleKernel& kernel,
                  const GPU::Buffer& openSky,
                  GPU::StreamingBuffers& birthStream,
                  float seconds);
    const Vector<ParticleClock::Step>& advanceSupplied(float seconds);

    ParticleSettings currentSettings;
    int capacity = 1;
    bool suppliedBirths = false;
    float intensity = 1.f;
    float waiting = 0.f;
    ParticleClock clock;
    Vector<ParticleBirth> waitingBirths;
    // Those of the last simulate(), in order of birth.
    Vector<PackedParticleBirth> newborn;
    std::optional<GPU::Buffer> records;
};

class ParticleSystem final
{
public:
    ParticleSystem();
    ~ParticleSystem();
    ParticleSystem(ParticleSystem&&) noexcept;
    ParticleSystem& operator=(ParticleSystem&&) noexcept;

    // The reference holds until clear().
    ParticleEmitter& add(const ParticleSettings& settings);
    void clear();

    // Restarts every emitter: see ParticleEmitter::prewarm.
    void prewarm(float seconds);

    // Adds the frame's time to every emitter. False when the kernel could
    // not be built.
    bool simulate(GPU::ComputePass& pass, float seconds);

    // For passes of these formats and sample count. The depth test is the
    // descriptor's; blending, culling and depth writes are the particles'
    // own. False when the program could not be built. Call it every frame: a
    // pipeline is built only for a descriptor it has not seen.
    bool prepare(GPU::RenderPipelineDescriptor pipeline);
    int getNumPipelines() const { return program.getNumPipelines(); }

    void draw(GPU::RenderPass& pass, const ParticleSystemView& view);
    void draw(GPU::RenderPass& pass,
              const ParticleEmitter& emitter,
              const ParticleSystemView& view);

private:
    void setView(const GPU::RenderPass& pass, const ParticleSystemView& view);
    void drawEmitter(GPU::RenderPass& pass,
                     const ParticleEmitter& emitter,
                     const Vec3& eye);
    bool prepareTextures();
    const GPU::Buffer& openSkyHeights();

    eacp::OwnedVector<ParticleEmitter> emitters;
    OwningPointer<ParticleKernel> kernel;
    PipelinePrograms<ParticleProgram> program;
    std::optional<GPU::Texture> noise;
    std::optional<GPU::Texture> standInDepth;
    std::optional<GPU::Texture> standInCascades;
    std::optional<GPU::Buffer> standInShelter;
    std::optional<GPU::StreamingBuffers> birthStream;
};
} // namespace EACPModels::Blocks
