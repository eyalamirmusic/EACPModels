#pragma once

#include "SceneSurfaceProgram.h"

#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

// A small scene assembled from eacp-models-blocks the way a game would:
// meshes in the compact 24-byte layout (a ground quad built here, a cube and a
// sphere extracted from models), one instance list with a per-instance colour
// and look, culled per pass, a shadow map or cascaded shadows, the stylised
// lighting, haze and the gradient sky, all in passes this view opens, at the
// resolution its ResolutionSetting picks. The BlocksScene app shows it;
// BlocksRenderTests checks it.
namespace BlocksSceneDemo
{
namespace Blocks = EACPModels::Blocks;
namespace GPU = eacp::GPU;

using eacp::Vector;
using eacp::Maths::Mat4;
using eacp::Maths::Vec3;
using eacp::Maths::Vec4;

enum class SceneMesh
{
    Ground,
    Cube,
    Sphere
};

// One shadow map fitted round the middle of the scene, or cascades reaching
// from the camera to the far rows.
enum class SceneShadowKind
{
    SingleMap,
    Cascades
};

struct SceneSettings final
{
    SceneShadowKind shadowKind = SceneShadowKind::SingleMap;
    Blocks::ShadowMapSettings shadows;
    Blocks::CascadedShadowMapSettings cascades;
    Blocks::ToneCurve toneCurve = Blocks::ToneCurve::SoftShoulderGamma;
    bool cullInstances = true;
    bool hazeOverSky = false;
};

class BlocksSceneView : public GPU::GPUView
{
public:
    explicit BlocksSceneView(const SceneSettings& settingsToUse = {});

    void setSettings(const SceneSettings& settingsToUse);
    const SceneSettings& getSettings() const { return settings; }

    // Turns the camera slowly round the scene, for the app.
    void setOrbiting(bool shouldOrbit);

    void update(eacp::Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    // U cycles the render resolution.
    void keyDown(const eacp::Graphics::KeyEvent& event) override;

    // Sizes the view to width x height points and renders it at scale 1.
    eacp::Graphics::Image renderImage(int width, int height);

    Mat4 getViewProjection(float aspect) const;
    Vec3 getEye() const;
    EACPModels::SceneCamera getCamera() const;

    // Where on the ground the pillar's shadow falls, halfway up it, or of
    // what is `height` up it.
    Vec3 getPillarShadowPoint() const;
    Vec3 getPillarShadowPointAtHeight(float height) const;
    // Where a post far down the field, beyond what the single map covers,
    // shades the wall behind it.
    Vec3 getFarWallShadowPoint() const;
    // How far along the view a point is: what picks its cascade.
    float getViewDepthOf(const Vec3& point) const;
    // Ground nothing shades.
    static Vec3 getOpenGroundPoint() { return {2.5f, 0.f, 8.f}; }
    static Vec3 getFarGroundPoint() { return {0.f, 0.f, -70.f}; }

    const Blocks::StylisedLight& getLight() const { return light; }
    const Blocks::Haze& getHaze() const { return haze; }

    const Blocks::InstanceLists<SceneInstance>& getInstances() const
    {
        return instances;
    }

    const Vector<Blocks::BoundingSphere>& getMeshSpheres() const { return spheres; }

    const Blocks::PreparedInstances& getScenePass() const { return scenePass; }
    const Blocks::PreparedInstances& getShadowPass() const { return shadowPass; }
    const Blocks::PreparedInstances& getCascadePass(int cascade) const
    {
        return cascadePasses[cascade];
    }

    const Blocks::CascadedShadowMap& getCascadedShadowMap() const
    {
        return cascadedShadowMap;
    }

    // How many of the view's pixels the scene is drawn at.
    Blocks::ResolutionSetting resolution;

private:
    void addInstance(SceneMesh mesh, const Mat4& model, const SceneInstance& look);
    void addPillar(const Vec3& base, float height, float width);
    void placeInstances();
    void preparePipelines(GPU::Frame& frame);
    void drawShadows(GPU::Frame& frame);
    void drawCascadedShadows(GPU::Frame& frame, float aspect);
    void drawScene(GPU::Frame& frame);
    void presentScene(GPU::Frame& frame);

    SceneSettings settings;
    Blocks::StylisedLight light;
    Blocks::Haze haze;
    Blocks::SkyGradient skyGradient;
    float orbitAngle = 0.f;
    bool orbiting = false;

    Vector<Blocks::GpuMesh> meshes;
    Vector<Blocks::BoundingSphere> spheres;
    Blocks::InstanceLists<SceneInstance> instances;
    Blocks::InstanceStreams<SceneInstance> streams;
    Blocks::PreparedInstances scenePass;
    Blocks::PreparedInstances shadowPass;

    Vector<Blocks::PreparedInstances> cascadePasses;

    Blocks::ShadowMap shadowMap;
    Blocks::ShadowCasters<Blocks::PositionNormalVertex> casters;
    Blocks::CascadedShadowMap cascadedShadowMap;
    Blocks::ShadowCasters<Blocks::PositionNormalVertex> cascadeCasters;
    SceneSurfaceProgram surface;
    CascadedSceneSurfaceProgram cascadedSurface;
    Blocks::GradientSkyProgram sky;
    Blocks::ScaledTarget scaledTarget;

    struct PipelineKey final
    {
        bool operator==(const PipelineKey&) const = default;

        GPU::PixelFormat colourFormat = GPU::PixelFormat::BGRA8Unorm;
        int sampleCount = 0;
        SceneShadowKind shadowKind = SceneShadowKind::SingleMap;
        Blocks::ShadowFilter filter = Blocks::ShadowFilter::Off;
        Blocks::ToneCurve toneCurve = Blocks::ToneCurve::None;
    };

    std::optional<PipelineKey> preparedKey;
};
} // namespace BlocksSceneDemo
