#pragma once

#include "../Shadows/CascadedShadowMap.h"
#include "../Shadows/SpotShadowMaps.h"
#include "../Trace/CameraRays.h"
#include "LightShaftPrograms.h"

#include <optional>

// Volumetric light shafts for a game's own renderer: the light a thin uniform
// haze scatters toward the camera, marched against the shadow maps at a
// reduced size, then added to the scene. With no pass open, after the scene
// and before its temporal resolve (which smooths the march's jitter):
//
//   auto lights = LightShaftLights {};
//   lights.sun = LightShaftSun {travel, radiance, &cascadedShadowMap};
//   lights.addSpot(spot);
//   if (shafts.render(frame, hdrScene, *gBuffer.getMotion(), camera, lights,
//                     settings))
//       scene = shafts.getResult();
//
// The maps must have been fitted and drawn this frame; a light without one
// lights the haze unshadowed.
namespace EACPModels::Blocks
{
struct LightShaftSettings
{
    bool enabled = false;

    // The haze's scattering per world unit; the light it takes out of the
    // view is the same.
    float density = 0.03f;

    // The phase function's anisotropy: 0 scatters evenly, toward 1 mostly
    // forward, so shafts glow looking toward the light.
    float anisotropy = 0.4f;

    int steps = 24;

    // Smooths the march over its neighbours. With few steps their offsets
    // show as a diagonal hatching that a temporal resolve cannot average away.
    bool smooth = false;

    // The march's size per axis, as a share of the scene's.
    float resolutionScale = 0.5f;

    // How deep the march goes, as a view depth.
    float maxDistance = 40.f;

    // Scales what is added to the scene.
    float intensity = 1.f;

    // The same medium under the water that throws LightShaftLights::caustics,
    // seen only from inside it: density and anisotropy scale the haze's own,
    // and contrast, 0 to below 1, is how much of the even light between the
    // beams is left out, so that dense beams do not veil the view.
    struct UnderWater
    {
        float density = 1.f;
        float anisotropy = 1.f;
        float contrast = 0.f;
    };

    UnderWater underWater;
};

struct LightShaftSun
{
    // The way its light travels, and its colour times intensity.
    Vec3 travel {0.f, -1.f, 0.f};
    Vec3 radiance;
    // Fitted and drawn this frame, or null for unshadowed.
    CascadedShadowMap* shadow = nullptr;
};

struct LightShaftSpot
{
    Vec3 position;
    // The way it points, and its colour times intensity.
    Vec3 axis {0.f, -1.f, 0.f};
    Vec3 radiance;
    // spotConeFactors, and its range (0 unlimited).
    float coneScale = 1.f;
    float coneOffset = 0.f;
    float range = 0.f;
    // Drawn this frame with the spot in layer `layer`, or null. Every
    // shadowed spot reads the same maps: a spot whose maps differ from the
    // first shadowed spot's lights the haze unshadowed.
    SpotShadowMaps* shadow = nullptr;
    int layer = 0;
};

struct LightShaftLights
{
    // False, leaving the spot out, once maxLightShaftSpots are held.
    bool addSpot(const LightShaftSpot& spot);

    bool empty() const { return !sun.has_value() && numSpots == 0; }

    std::optional<LightShaftSun> sun;
    Array<LightShaftSpot, maxLightShaftSpots> spots;
    int numSpots = 0;

    // The web of light water throws (WaterCaustics::getField), which breaks
    // the sun's light under its surface into beams; off by default.
    CausticField caustics;
};

class LightShafts final
{
public:
    LightShafts();
    ~LightShafts();
    LightShafts(LightShafts&&) noexcept;
    LightShafts& operator=(LightShafts&&) noexcept;

    // Marches the lights' haze behind each pixel of scene (RGBA16Float, the
    // camera's view) up to the depth in motion (a G-buffer motion target),
    // and adds it to the scene into the result. False, with no result,
    // while disabled, without a light, or when a target or program could not
    // be made.
    bool render(GPU::Frame& frame,
                const GPU::Texture& scene,
                const GPU::Texture& motion,
                const TraceCamera& camera,
                const LightShaftLights& lights,
                const LightShaftSettings& settings);

    // The scene with the shafts added; null without a result.
    const GPU::Texture* getResult() const;

    // The scattered light alone, at the march's size.
    const GPU::Texture* getScattering() const;

private:
    bool prepare(int width, int height, int marchWidth, int marchHeight);

    OwningPointer<LightShaftMarchProgram> marchProgram;
    OwningPointer<LightShaftCompositeProgram> compositeProgram;
    std::optional<GPU::Texture> scattering;
    std::optional<GPU::Texture> result;
    std::optional<GPU::Texture> standInMaps;
    std::optional<GPU::Buffer> standInCaustics;
    int frameIndex = 0;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
