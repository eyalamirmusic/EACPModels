#pragma once

#include "../PbrEnvironment.h"
#include "../Transmission/SceneColour.h"
#include "WaterSurface.h"

#include <EACPModels/Scene/SceneCamera.h>
#include <EACPModelsBlocks/Mesh/GpuMesh.h>
#include <EACPModelsBlocks/Shading/Haze.h>
#include <EACPModelsBlocks/Shadows/CascadedShadowMap.h>
#include <EACPModelsBlocks/Trace/CameraRays.h>
#include <EACPModelsBlocks/Water/CausticMaths.h>

#include <optional>

namespace EACPModels::Render
{
struct WaterGBufferShader;
struct WaterShader;
struct WaterVolumeShader;
struct WaterLensShader;

// Where the camera is: astride while the surface may stand on its lens
// (WaterSurface::lensDistance), when each pixel is on a side of its own.
enum class WaterSide
{
    Over,
    Astride,
    Under
};

// The camera both of the water's passes are drawn with.
struct WaterFrame
{
    const WaterSurface& water;
    const SceneCamera& camera;
    int width = 0;
    int height = 0;

    // The projection's offset in clip space, already in viewProjection.
    Vec2 jitter;
    Mat4 viewProjection;
    float timeSeconds = 0.f;

    float aspect() const
    {
        return static_cast<float>(width) / static_cast<float>(height);
    }

    WaterSide sideOfEye() const;
    float lensDistance() const;
    Blocks::TraceCamera rays() const;
};

struct WaterMotion
{
    // Both without the jitter.
    Mat4 viewProjection;
    Mat4 previousViewProjection;
    float secondsSincePrevious = 0.f;
};

struct WaterSun
{
    Vec3 travel {0.f, -1.f, 0.f};
    Vec3 radiance;
    // Null for a sun without cascades, which then reaches everywhere.
    Blocks::CascadedShadowMap* shadow = nullptr;
};

struct WaterReflections
{
    const GPU::Buffer* records = nullptr;
    int width = 1;
    int height = 1;
};

// What the surface is seen against: the opaque scene before it, and the light
// it stands in.
struct WaterSurroundings
{
    const SceneColourPyramid& scene;
    // The G-buffer's motion target from before the water.
    const GPU::Texture& motion;
    const PbrEnvironment& environment;
    const GPU::Texture& fallbackCube;
    std::optional<WaterSun> sun;
    WaterReflections reflections;
    // The web of light under the water, off by default.
    Blocks::CausticField caustics;
    Blocks::FogSettings fog;
    float resolveWeight = 0.f;
};

// The finished picture, RGBA16Float, and the G-buffer's motion target under
// it.
struct WaterPicture
{
    const GPU::Texture& scene;
    const GPU::Texture& motion;
    const PbrEnvironment& environment;
    std::optional<WaterSun> sun;
};

// Draws a WaterSurface into the passes the Renderer opens: into the G-buffer
// over what is opaque, then into the scene over a copy of it.
class WaterRenderer
{
public:
    WaterRenderer();
    ~WaterRenderer();
    WaterRenderer(WaterRenderer&&) noexcept;
    WaterRenderer& operator=(WaterRenderer&&) noexcept;

    void drawGBuffer(GPU::RenderPass& pass,
                     const WaterFrame& frame,
                     const WaterMotion& motion);

    // Under water, fogs the scene first.
    void drawScene(GPU::RenderPass& pass,
                   const WaterFrame& frame,
                   const WaterSurroundings& surroundings,
                   GPU::PixelFormat colourFormat,
                   int sampleCount);

    // What the water does to the lens itself, over the picture's temporal
    // resolve and focus, with no pass open: the waterline, the soft distance
    // and specks under it, the water running off after it. Null while the
    // camera is over the water with a dry lens, when it only has its program
    // built, so that going under is no hitch.
    const GPU::Texture* drawLens(GPU::Frame& frame,
                                 const WaterFrame& water,
                                 const WaterPicture& picture);

    // Whether the programs came from the build's precompiled shaders.
    struct Precompilation
    {
        const char* program = "";
        bool precompiled = false;
    };

    Vector<Precompilation> describePrecompilation() const;

private:
    struct SceneKey
    {
        GPU::PixelFormat colourFormat = GPU::PixelFormat::RGBA16Float;
        int sampleCount = 0;

        bool operator==(const SceneKey&) const = default;
    };

    void prepareScenePrograms(const SceneKey& key);
    void prepareGrid(const WaterSurface& water);
    void prepareLensShader();
    const GPU::Buffer& standInRecords();
    const GPU::Texture& standInShadows();
    void drawGrid(GPU::RenderPass& pass, GPU::ShaderProgram& program);

    OwningPointer<WaterGBufferShader> gBufferShader;
    OwningPointer<WaterShader> surfaceShader;
    OwningPointer<WaterVolumeShader> volumeShader;
    OwningPointer<WaterLensShader> lensShader;
    std::optional<GPU::Texture> lensTarget;
    SceneKey sceneKey;
    Blocks::GpuMesh grid;
    int gridColumns = 0;
    int gridRows = 0;
    std::optional<GPU::Buffer> emptyRecords;
    std::optional<GPU::Texture> emptyShadows;
};
} // namespace EACPModels::Render
