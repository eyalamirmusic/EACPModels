#include "BlocksSceneView.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/Program/BlockVariants.h>

#include <cmath>

namespace BlocksSceneDemo
{
namespace
{
constexpr auto fieldOfView = 0.87f;
constexpr auto nearPlane = 0.1f;
constexpr auto farPlane = 300.f;
const auto cameraTarget = Vec3 {0.f, 1.f, -8.f};
const auto cameraOffset = Vec3 {0.f, 4.f, 24.f};
const auto shadowFocus = Vec3 {0.f, 0.f, -4.f};
const auto pillarBase = Vec3 {-2.f, 0.f, 3.f};
constexpr auto pillarHeight = 4.f;
constexpr auto pillarWidth = 0.8f;
// Far down the field, past the single map's square: a clearing among the
// props, a wall at its back facing the camera, and a post in front of it whose
// shadow falls on the wall, where the view sees it face on rather than at the
// grazing angle the ground is seen at from there.
const auto farWallCentre = Vec3 {0.f, 2.5f, -40.f};
const auto farWallSize = Vec3 {10.f, 5.f, 0.4f};
const auto farPostBase = Vec3 {1.25f, 0.f, -37.5f};
constexpr auto farPostHeight = 6.f;
constexpr auto farPostWidth = 1.6f;

bool isInFarClearing(float x, float z)
{
    return std::abs(x) < 6.f && z < -32.f && z > -42.f;
}

int meshIndexOf(SceneMesh mesh)
{
    switch (mesh)
    {
        case SceneMesh::Ground:
            return 0;
        case SceneMesh::Cube:
            return 1;
        case SceneMesh::Sphere:
            return 2;
    }

    return 0;
}

Blocks::GpuMesh makeGroundMesh()
{
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto geometry = Blocks::MeshGeometry<Blocks::PositionNormalVertex> {};
    geometry.vertices = {{{-0.5f, 0.f, 0.5f}, up},
                         {{0.5f, 0.f, 0.5f}, up},
                         {{0.5f, 0.f, -0.5f}, up},
                         {{-0.5f, 0.f, -0.5f}, up}};
    geometry.indices = {0, 1, 2, 0, 2, 3};
    return Blocks::uploadMesh(geometry);
}

EACPModels::Model makeModelOf(const EACPModels::Primitive& primitive)
{
    auto mesh = EACPModels::Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);

    auto model = EACPModels::Model {};
    model.meshes.add(mesh);
    model.bounds.include(mesh.bounds);

    auto node = EACPModels::Node {};
    node.meshIndex = 0;
    model.nodes.add(node);
    return model;
}

Blocks::GpuMesh uploadWholeModel(const EACPModels::Model& model)
{
    auto options = EACPModels::MeshExtractionOptions {};
    options.grouping = EACPModels::MeshGrouping::OneForEverything;

    auto extracted = EACPModels::extractMeshes(model, options);

    if (extracted.empty())
        return {};

    return Blocks::uploadMesh<Blocks::PositionNormalVertex>(extracted[0]);
}

Vec4 colourWithHaze(float r, float g, float b, float hazeShare = 1.f)
{
    return {r, g, b, hazeShare};
}

Vec3 groundShadowOf(const Vec3& point, const Vec3& towardLight)
{
    return point - towardLight * (point.y / towardLight.y);
}

const Vector<Vec4>& propColours()
{
    static const auto colours = Vector<Vec4> {colourWithHaze(0.85f, 0.32f, 0.28f),
                                              colourWithHaze(0.95f, 0.75f, 0.25f),
                                              colourWithHaze(0.3f, 0.6f, 0.9f),
                                              colourWithHaze(0.9f, 0.55f, 0.75f),
                                              colourWithHaze(0.95f, 0.95f, 0.92f)};
    return colours;
}
} // namespace

BlocksSceneView::BlocksSceneView(const SceneSettings& settingsToUse)
    : settings(settingsToUse)
    , shadowMap(settingsToUse.shadows)
    , cascadedShadowMap(settingsToUse.cascades)
{
    cascadePasses.resize(Blocks::maxCascades);

    setDepth(true);
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);

    light.towardKey = eacp::Maths::normalize(Vec3 {0.5f, 0.9f, 0.35f});
    light.keyColour = {1.1f, 1.f, 0.86f};
    light.skyAmbient = {0.3f, 0.42f, 0.58f};
    light.groundAmbient = {0.1f, 0.14f, 0.06f};
    light.rimColour = {1.f, 0.85f, 0.6f};

    haze.colour = {0.62f, 0.74f, 0.9f};
    haze.start = 14.f;
    haze.density = 0.025f;
    haze.heightFalloff = 0.08f;

    skyGradient.horizonColour = haze.colour;

    meshes.add(makeGroundMesh());
    meshes.add(uploadWholeModel(EACPModels::makeColouredCube()));
    meshes.add(uploadWholeModel(makeModelOf(
        EACPModels::makeUvSphere({.radius = 0.5f, .segments = 32, .rings = 16}))));
    spheres = Blocks::boundingSpheresOf(meshes);

    instances.setNumMeshes(meshes.size());
    placeInstances();
}

void BlocksSceneView::setSettings(const SceneSettings& settingsToUse)
{
    settings = settingsToUse;
    shadowMap.setSettings(settings.shadows);
    cascadedShadowMap.setSettings(settings.cascades);
}

void BlocksSceneView::setOrbiting(bool shouldOrbit)
{
    orbiting = shouldOrbit;
    setContinuous(shouldOrbit);
}

void BlocksSceneView::update(eacp::Threads::FrameTime time)
{
    if (orbiting)
        orbitAngle += static_cast<float>(time.delta) * 0.15f;
}

Vec3 BlocksSceneView::getEye() const
{
    auto turn = Mat4::rotationY(orbitAngle);
    return cameraTarget + eacp::Maths::transformPoint(turn, cameraOffset);
}

Mat4 BlocksSceneView::getViewProjection(float aspect) const
{
    auto view = Mat4::lookAt(getEye(), cameraTarget, {0.f, 1.f, 0.f});
    auto projection = Mat4::perspective(aspect, fieldOfView, nearPlane, farPlane);
    return projection * view;
}

EACPModels::SceneCamera BlocksSceneView::getCamera() const
{
    auto camera = EACPModels::SceneCamera {};
    camera.view = Mat4::lookAt(getEye(), cameraTarget, {0.f, 1.f, 0.f});
    camera.eye = getEye();
    camera.verticalFov = fieldOfView;
    camera.nearPlane = nearPlane;
    camera.farPlane = farPlane;
    return camera;
}

Vec3 BlocksSceneView::getPillarShadowPoint() const
{
    return getPillarShadowPointAtHeight(pillarHeight * 0.5f);
}

Vec3 BlocksSceneView::getPillarShadowPointAtHeight(float height) const
{
    return groundShadowOf(pillarBase + Vec3 {0.f, height, 0.f}, light.towardKey);
}

Vec3 BlocksSceneView::getFarWallShadowPoint() const
{
    auto wallFront = farWallCentre.z + farWallSize.z * 0.5f;
    auto postBack = farPostBase.z - farPostWidth * 0.5f;
    auto nearPostTop = Vec3 {farPostBase.x, farPostHeight - 0.5f, postBack};
    auto toward = light.towardKey;
    return nearPostTop - toward * ((postBack - wallFront) / toward.z);
}

float BlocksSceneView::getViewDepthOf(const Vec3& point) const
{
    auto camera = getCamera();
    return eacp::Maths::dot(point - camera.eye, camera.forward());
}

void BlocksSceneView::addInstance(SceneMesh mesh,
                                  const Mat4& model,
                                  const SceneInstance& look)
{
    instances.add(meshIndexOf(mesh), model, look);
}

void BlocksSceneView::addPillar(const Vec3& base, float height, float width)
{
    addInstance(SceneMesh::Cube,
                Mat4::translation(base + Vec3 {0.f, height * 0.5f, 0.f})
                    * Mat4::scale(Vec3 {width, height, width}),
                {colourWithHaze(0.85f, 0.6f, 0.35f), {0.f, 0.4f, 0.f, 0.f}});
}

void BlocksSceneView::placeInstances()
{
    instances.clear();

    addInstance(SceneMesh::Ground,
                Mat4::scale(Vec3 {400.f, 1.f, 400.f}),
                {colourWithHaze(0.3f, 0.55f, 0.2f), {0.f, 0.05f, 0.f, 0.f}});

    addPillar(pillarBase, pillarHeight, pillarWidth);
    addPillar(farPostBase, farPostHeight, farPostWidth);

    addInstance(SceneMesh::Cube,
                Mat4::translation(farWallCentre) * Mat4::scale(farWallSize),
                {colourWithHaze(0.92f, 0.9f, 0.85f, 0.5f), {0.f, 0.3f, 0.f, 0.f}});

    const auto& colours = propColours();

    for (int row = 0; row < 13; ++row)
        for (int column = -6; column <= 6; ++column)
        {
            auto x = static_cast<float>(column) * 5.f + (row % 2 == 0 ? 0.f : 2.5f);
            auto z = -static_cast<float>(row) * 6.f - 4.f;
            auto colour = colours[(row * 13 + column + 6) % colours.size()];

            if (isInFarClearing(x, z))
                continue;

            auto isSphere = (row + column) % 2 == 0;

            if (isSphere)
                addInstance(SceneMesh::Sphere,
                            Mat4::translation(Vec3 {x, 0.8f, z}) * Mat4::scale(1.6f),
                            {colour, {0.6f, 0.2f, 0.f, 0.f}});
            else
                addInstance(
                    SceneMesh::Cube,
                    Mat4::translation(Vec3 {x, 0.7f, z})
                        * Mat4::rotationY(static_cast<float>(row + column) * 0.4f)
                        * Mat4::scale(1.4f),
                    {colour, {0.f, 0.6f, 0.f, 0.f}});
        }

    for (int column = -6; column <= 6; ++column)
        addInstance(
            SceneMesh::Cube,
            Mat4::translation(Vec3 {static_cast<float>(column) * 5.f, 0.7f, 60.f}),
            {colours[0], {0.f, 0.6f, 0.f, 0.f}});

    addInstance(SceneMesh::Sphere,
                Mat4::translation(Vec3 {4.f, 3.f, -2.f}) * Mat4::scale(0.6f),
                {colourWithHaze(1.f, 0.85f, 0.5f), {0.f, 0.f, 1.f, 0.f}});
}

void BlocksSceneView::preparePipelines(GPU::Frame& frame)
{
    auto cascaded = settings.shadowKind == SceneShadowKind::Cascades;
    auto key =
        PipelineKey {GPU::pixelFormatFor(frame.drawableFormat()),
                     sampleCount(),
                     settings.shadowKind,
                     cascaded ? settings.cascades.filter : settings.shadows.filter,
                     settings.toneCurve};

    if (preparedKey == key)
        return;

    auto opaque = GPU::RenderPipelineDescriptor {};
    opaque.colorFormat = key.colourFormat;
    opaque.sampleCount = key.sampleCount;
    opaque.depth = true;
    opaque.depthCompare = GPU::DepthCompare::LessEqual;
    opaque.depthWrite = true;
    opaque.cullMode = GPU::CullMode::Back;

    auto surfaceValues = GPU::OverrideValues {};
    Blocks::setShadowFilter(surfaceValues, key.filter);
    Blocks::setToneCurve(surfaceValues, key.toneCurve);

    if (cascaded)
        cascadedSurface.prepare(opaque, surfaceValues);
    else
        surface.prepare(opaque, surfaceValues);

    auto background = opaque;
    background.depthWrite = false;
    background.cullMode = GPU::CullMode::None;

    auto skyValues = GPU::OverrideValues {};
    Blocks::setToneCurve(skyValues, key.toneCurve);
    sky.prepare(background, skyValues);

    preparedKey = key;
}

void BlocksSceneView::drawShadows(GPU::Frame& frame)
{
    auto pass = shadowMap.beginCasterPass(frame);

    if (!shadowMap.isEnabled())
        return;

    auto lightFrustum =
        Blocks::Frustum::fromViewProjection(shadowMap.getLightViewProjection());

    streams.prepare(instances,
                    spheres,
                    settings.cullInstances ? &lightFrustum : nullptr,
                    Blocks::InstanceData::TransformsOnly,
                    shadowPass);

    casters.draw(pass, shadowMap, meshes, shadowPass);
}

void BlocksSceneView::drawCascadedShadows(GPU::Frame& frame, float aspect)
{
    cascadedShadowMap.fitAround(getCamera(), aspect, light.towardKey);

    auto numDrawn =
        cascadedShadowMap.isEnabled() ? cascadedShadowMap.getNumCascades() : 0;

    for (int cascade = numDrawn; cascade < cascadePasses.size(); ++cascade)
        cascadePasses[cascade] = {};

    for (int cascade = 0; cascade < numDrawn; ++cascade)
    {
        auto pass = cascadedShadowMap.beginCasterPass(frame, cascade);
        auto casterFrustum = cascadedShadowMap.getCasterFrustum(cascade);
        auto& prepared = cascadePasses[cascade];

        streams.prepare(instances,
                        spheres,
                        settings.cullInstances ? &casterFrustum : nullptr,
                        Blocks::InstanceData::TransformsOnly,
                        prepared);

        cascadeCasters.draw(pass, cascadedShadowMap, cascade, meshes, prepared);
    }
}

void BlocksSceneView::keyDown(const eacp::Graphics::KeyEvent& event)
{
    if (event.keyCode != eacp::Graphics::KeyCode::U)
        return passKeyOn();

    resolution.cycle();
    repaint();
}

void BlocksSceneView::render(GPU::Frame& frame)
{
    preparePipelines(frame);
    scaledTarget.prepare(frame,
                         resolution.update(frame.pixelSize()),
                         {.sampleCount = sampleCount(), .depth = true});

    auto bounds = getLocalBounds();
    auto aspect = bounds.h > 0.f ? bounds.w / bounds.h : 1.f;
    auto viewProjection = getViewProjection(aspect);
    auto cascaded = settings.shadowKind == SceneShadowKind::Cascades;

    if (cascaded)
    {
        drawCascadedShadows(frame, aspect);
    }
    else
    {
        shadowMap.fitAround(light.towardKey, shadowFocus);
        drawShadows(frame);
    }

    auto viewFrustum = Blocks::Frustum::fromViewProjection(viewProjection);
    streams.prepare(instances,
                    spheres,
                    settings.cullInstances ? &viewFrustum : nullptr,
                    Blocks::InstanceData::TransformsAndAttributes,
                    scenePass);

    auto setSurfaceUniforms = [&](auto& program, auto& shadowMapToRead)
    {
        program.camera.set(viewProjection, getEye());
        program.light.set(light);
        program.shadow.set(shadowMapToRead);
        program.haze.set(haze);
    };

    if (cascaded)
        setSurfaceUniforms(cascadedSurface, cascadedShadowMap);
    else
        setSurfaceUniforms(surface, shadowMap);

    auto eye = getEye();
    auto forward = eacp::Maths::normalize(cameraTarget - eye);
    auto right =
        eacp::Maths::normalize(eacp::Maths::cross(forward, {0.f, 1.f, 0.f}));
    auto up = eacp::Maths::cross(right, forward);

    sky.gradient.set(skyGradient);
    sky.setView(forward, right, up, fieldOfView, aspect);
    sky.towardSun = light.towardKey;
    sky.sunColour = Vec3 {1.f, 0.9f, 0.7f};

    auto skyFog = Blocks::FogSettings {};
    skyFog.enabled = settings.hazeOverSky;
    skyFog.haze = haze;
    sky.setHaze(skyFog, eye);

    drawScene(frame);
    presentScene(frame);
}

void BlocksSceneView::drawScene(GPU::Frame& frame)
{
    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "scene";
    auto pass = scaledTarget.beginScenePass(frame, descriptor);

    if (settings.shadowKind == SceneShadowKind::Cascades)
        Blocks::drawInstances(pass, cascadedSurface, meshes, scenePass);
    else
        Blocks::drawInstances(pass, surface, meshes, scenePass);

    sky.draw(pass);
}

void BlocksSceneView::presentScene(GPU::Frame& frame)
{
    if (!scaledTarget.isScaled())
        return;

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "present";
    auto pass = frame.beginPass(descriptor);
    scaledTarget.present(pass);
}

eacp::Graphics::Image BlocksSceneView::renderImage(int width, int height)
{
    setBounds({0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
    return renderToImage(1.f);
}
} // namespace BlocksSceneDemo
