#pragma once

#include <EACPModels/Lighting/SphericalHarmonics.h>
#include <EACPModelsBlocks/Sky/Atmosphere.h>
#include <EACPModelsBlocks/Sky/AtmosphereSkyProgram.h>
#include <EACPModelsBlocks/Sky/AtmosphereTextures.h>
#include <eacp/GPU/GPU.h>

#include <array>
#include <optional>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

struct PrefilterShader;
struct BrdfLutShader;
struct CubeDownsampleShader;

struct AtmosphereLightingSettings
{
    int cubeSize = 256;
    int specularSize = 256;
    int specularLevels = 6;

    // Fewer than a photographed environment needs: this sky holds no sun disc.
    int specularSampleCount = 32;
    int brdfLutSize = 128;
    int brdfLutSampleCount = 512;

    // False box-filters the sky cube's levels in passes, a frame each, instead
    // of generateMipmaps, the path a device without GPU mip generation for
    // RGBA16Float (the web) always takes.
    bool useGpuMipGeneration = true;
};

// Image-based lighting from a Blocks::Atmosphere that may change every frame:
// EnvironmentLighting's specular cube, BRDF table and irradiance, in textures
// made once and baked over and over.
//
// The irradiance is the newest atmosphere's as soon as update() returns. The
// specular cube follows over the next frames, one frame for the sky and one
// for each face, into a second cube that takes the first one's place when it
// is whole, so a frame never sees half of one. Between two of them
// specularMatch() scales the cube to the newest sky's mean light, so the
// exchange does not show as a step while a sunset darkens.
class AtmosphereLighting
{
public:
    explicit AtmosphereLighting(
        const AtmosphereLightingSettings& settingsToUse = {});
    ~AtmosphereLighting();
    AtmosphereLighting(AtmosphereLighting&&) noexcept;
    AtmosphereLighting& operator=(AtmosphereLighting&&) noexcept;

    // Follows the atmosphere. Costs nothing when its settings did not change.
    void update(const Blocks::Atmosphere& atmosphereToFollow);

    // The next bake() finishes the whole cube at once: stills and jumps in time.
    void updateNow(const Blocks::Atmosphere& atmosphereToFollow);

    // Records this frame's share of the work, with no pass open and before
    // the passes that sample it. The first bake is always a whole one.
    void bake(GPU::Frame& frame);

    // False without a device, or before the first update.
    bool isValid() const;
    bool isBaked() const;

    // Whether the cube shown is of the newest atmosphere.
    bool isSettled() const;

    const Blocks::Atmosphere& atmosphere() const;
    const Blocks::AtmosphereTextures& atmosphereTextures() const;

    const IrradianceSH& irradiance() const;
    const GPU::Texture& specularCube() const;
    const GPU::Texture& brdfLut() const;
    float specularMaxLevel() const;
    float specularMatch() const;

private:
    struct SpecularSet
    {
        std::optional<GPU::Texture> cube;
        float meanLuminance = 0.f;
        int version = 0;
    };

    void makeTextures();
    void preparePrograms();

    // A cube is baked in steps, one a frame: the sky, its levels where the GPU
    // cannot generate them, then the prefiltered faces.
    int stepCount() const;
    int downsampleSteps() const;
    void runStep(GPU::Frame& frame, int step);

    void drawSkyCube(GPU::Frame& frame);
    void downsampleSky(GPU::Frame& frame, int level);
    void prefilterFace(GPU::Frame& frame, int face);
    void showFinishedSet();
    SpecularSet& baking();

    AtmosphereLightingSettings settings;
    Blocks::Atmosphere followed;
    Blocks::AtmosphereTextures textures;
    IrradianceSH irradianceSh;

    std::optional<GPU::Texture> skyCube;
    // Only without GPU mip generation.
    std::optional<GPU::Texture> mipPartner;
    std::optional<GPU::Texture> lut;
    std::array<SpecularSet, 2> sets;
    GPU::Sampler cubeSampler;

    OwningPointer<Blocks::AtmosphereSkyProgram> skyProgram;
    OwningPointer<PrefilterShader> prefilterShader;
    OwningPointer<BrdfLutShader> lutShader;
    OwningPointer<CubeDownsampleShader> downsampleFromPartner;
    OwningPointer<CubeDownsampleShader> downsampleFromSky;

    // Counts the atmospheres followed; 0 before the first.
    int version = 0;
    int shown = 0;
    // 0 while no cube is being baked.
    int nextStep = 0;
    bool finishesNow = false;
    bool baked = false;
};
} // namespace EACPModels::Render
