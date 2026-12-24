#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::countPixels;
using eacp::Testing::imagesNear;
using eacp::Testing::isNearColor;

namespace
{
constexpr auto imageSize = 128;

struct DeformedModelView final : GPUView
{
    DeformedModelView(const Model& model,
                      const OrbitCamera& cameraToUse,
                      const RenderOptions& optionsToUse)
        : gpuModel(GpuModel::upload(model))
        , camera(cameraToUse)
        , options(optionsToUse)
    {
        setSampleCount(1);
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options, deformation());
    }

    ModelDeformation deformation() const
    {
        auto result = ModelDeformation {};

        for (const auto& palette: palettes)
            result.skinPalettes.add(Span<const Mat4> {palette});

        for (const auto& weights: morphWeights)
            result.morphWeights.add(Span<const float> {weights});

        return result;
    }

    Image renderAt(int size)
    {
        setBounds({0.f, 0.f, static_cast<float>(size), static_cast<float>(size)});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    Vector<Vector<Mat4>> palettes;
    Vector<Vector<float>> morphWeights;
};

OrbitCamera frontCamera()
{
    auto camera = OrbitCamera {};
    camera.yaw = 0.f;
    camera.pitch = 0.f;
    camera.distance = 3.f;
    return camera;
}

RenderOptions flatUnlitOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.unlit = true;
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

RenderOptions directLightOnlyOptions()
{
    auto options = flatUnlitOptions();
    options.unlit = false;
    options.environmentIntensity = 0.f;
    return options;
}

bool coveredAt(const Image& image, const OrbitCamera& camera, const Vec3& point)
{
    auto clip =
        camera.viewProjectionMatrix(1.f) * Vec4 {point.x, point.y, point.z, 1.f};
    auto x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(image.width());
    auto y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(image.height());
    return image.at(static_cast<int>(x), static_cast<int>(y)).r > 0.5f;
}

float centreLuminance(const Image& image)
{
    auto pixel = image.at(image.width() / 2, image.height() / 2);
    return srgbToLinear(pixel.r) + srgbToLinear(pixel.g) + srgbToLinear(pixel.b);
}

EACPModels::Vertex vertexAt(const Vec3& position,
                            const Array<std::uint16_t, 4>& joints,
                            const Vec4& weights)
{
    auto vertex = EACPModels::Vertex {};
    vertex.position = position;
    vertex.normal = {0.f, 0.f, 1.f};
    vertex.tangent = {1.f, 0.f, 0.f, 1.f};
    vertex.joints = joints;
    vertex.weights = weights;
    return vertex;
}

EACPModels::Vertex rigidVertex(const Vec3& position, std::uint16_t joint)
{
    return vertexAt(position, {joint, 0, 0, 0}, {1.f, 0.f, 0.f, 0.f});
}

EACPModels::Material whiteMaterial()
{
    auto material = EACPModels::Material {};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 1.f;
    material.doubleSided = true;
    return material;
}

void addMeshAndNode(Model& model,
                    EACPModels::Primitive primitive,
                    const Vec3& nodeOffset,
                    int skinIndex)
{
    primitive.materialIndex = 0;

    for (const auto& vertex: primitive.vertices)
        primitive.bounds.include(vertex.position);

    auto mesh = EACPModels::Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));
    model.bounds.include(mesh.bounds);
    model.meshes.add(std::move(mesh));
    model.materials.add(whiteMaterial());

    auto node = EACPModels::Node {};
    node.meshIndex = 0;
    node.skinIndex = skinIndex;
    node.local.translation = nodeOffset;
    model.nodes.add(std::move(node));

    if (model.scenes.empty())
        model.scenes.add(EACPModels::Scene {});

    model.scenes[0].roots.add(model.nodes.size() - 1);
    model.defaultScene = 0;
}

// Joints laid out as a chain: joint i's node is a child of joint i-1's, at
// the given offsets from it, with inverse binds that undo its rest world.
int addJointChain(Model& model, const Vector<Vec3>& offsets)
{
    auto skin = EACPModels::Skin {};
    auto world = Vec3 {};

    for (int i = 0; i < offsets.size(); ++i)
    {
        auto node = EACPModels::Node {};
        node.local.translation = offsets[i];
        world = world + offsets[i];

        auto nodeIndex = model.nodes.size();

        if (i > 0)
        {
            node.parent = skin.joints.back();
            model.nodes[skin.joints.back()].children.add(nodeIndex);
        }
        else
        {
            if (model.scenes.empty())
                model.scenes.add(EACPModels::Scene {});

            model.scenes[0].roots.add(nodeIndex);
        }

        model.nodes.add(std::move(node));
        skin.joints.add(nodeIndex);
        skin.inverseBindMatrices.add(Mat4::translation(world * -1.f));
    }

    model.skins.add(std::move(skin));
    return model.skins.size() - 1;
}

// A 0.2-wide bar from y = -0.5 to 0.5 in two segments: the bottom row follows
// joint 0, the middle and top rows joint 1, which pivots at the origin.
EACPModels::Primitive makeBar()
{
    auto bar = EACPModels::Primitive {};

    for (auto row: {-0.5f, 0.f, 0.5f})
    {
        auto joint = static_cast<std::uint16_t>(row < 0.f ? 0 : 1);
        bar.vertices.add(rigidVertex({-0.1f, row, 0.f}, joint));
        bar.vertices.add(rigidVertex({0.1f, row, 0.f}, joint));
    }

    bar.indices.add({0u, 1u, 3u, 0u, 3u, 2u, 2u, 3u, 5u, 2u, 5u, 4u});
    return bar;
}

Model makeSkinnedBar(const Vec3& meshNodeOffset)
{
    auto model = Model {};
    addMeshAndNode(model, makeBar(), meshNodeOffset, 0);
    addJointChain(model, {{0.f, -0.5f, 0.f}, {0.f, 0.5f, 0.f}});
    return model;
}

Model makeUnskinnedBar()
{
    auto model = Model {};
    auto bar = makeBar();

    for (auto& vertex: bar.vertices)
    {
        vertex.joints = Array<std::uint16_t, 4> {};
        vertex.weights = Vec4 {};
    }

    addMeshAndNode(model, std::move(bar), {}, -1);
    return model;
}

EACPModels::Primitive makeSquare(float half,
                                 const Array<std::uint16_t, 4>& joints,
                                 const Vec4& weights)
{
    auto square = EACPModels::Primitive {};
    square.vertices.add(vertexAt({-half, -half, 0.f}, joints, weights));
    square.vertices.add(vertexAt({half, -half, 0.f}, joints, weights));
    square.vertices.add(vertexAt({half, half, 0.f}, joints, weights));
    square.vertices.add(vertexAt({-half, half, 0.f}, joints, weights));
    square.indices.add({0u, 1u, 2u, 0u, 2u, 3u});
    return square;
}

void addDirectionalLight(Model& model, float intensity)
{
    auto light = EACPModels::Light {};
    light.type = LightType::Directional;
    light.intensity = intensity;
    model.lights.add(light);

    auto node = EACPModels::Node {};
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(std::move(node));
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

// A square whose right edge one target moves +0.4 along x; the other
// targets move it by `distractorShift`.
Model makeMorphSquare(int targetCount, int shiftingTarget, float distractorShift)
{
    auto model = Model {};
    auto square = makeSquare(0.25f, {}, {});

    for (int t = 0; t < targetCount; ++t)
    {
        auto target = MorphTarget {};
        auto shift = t == shiftingTarget ? 0.4f : distractorShift;

        for (const auto& vertex: square.vertices)
        {
            auto onRight = vertex.position.x > 0.f;
            target.positions.add({onRight ? shift : 0.f, 0.f, 0.f});
        }

        square.morphTargets.add(std::move(target));
    }

    addMeshAndNode(model, std::move(square), {}, -1);
    return model;
}

// Each node's palette relative to itself, as the renderer takes it: empty
// for nodes without a skin.
Vector<Vector<Mat4>> restPalettes(const Model& model)
{
    auto worlds = worldMatrices(model);
    auto palettes = Vector<Vector<Mat4>> {};

    for (int i = 0; i < model.nodes.size(); ++i)
        palettes.add(jointMatrices(model, model.nodes[i].skinIndex, worlds, i));

    return palettes;
}

bool isLit(const Color& pixel)
{
    return !isNearColor(pixel, {0.f, 0.f, 0.f, 1.f}, 0.03f);
}

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
std::optional<Model> loadSample(std::string_view fileName)
{
    auto path = FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / fileName;
    auto result = importGltf(path);
    check(result.model.has_value(), result.error);
    return result.model;
}

void checkSampleRendersInRestPose(std::string_view fileName)
{
    if (!Device::shared().isValid())
        return;

    auto model = loadSample(fileName);
    if (!model)
        return;

    auto camera = OrbitCamera {};
    auto view = DeformedModelView {*model, camera, flatUnlitOptions()};
    view.camera.frame(view.gpuModel.bounds);
    view.camera.yaw = 0.f;
    view.camera.pitch = 0.f;

    auto rest = view.renderAt(imageSize);
    check(rest.isValid());
    if (!rest.isValid())
        return;

    auto litPixels = countPixels(rest, isLit);
    check(litPixels > imageSize * imageSize / 20, std::to_string(litPixels));

    view.palettes = restPalettes(*model);
    auto supplied = view.renderAt(imageSize);
    check(imagesNear(rest, supplied, 0.02f));
}
#endif
} // namespace

auto tActiveMorphTargetsLargestFirst =
    test("Skinning/ActiveMorphTargetsAreTheLargestEight") = []
{
    auto weights = Vector<float> {
        0.1f, -0.9f, 0.f, 0.3f, 0.2f, 0.05f, 0.6f, 0.7f, 0.15f, 0.25f, 0.01f};
    auto active = selectActiveMorphTargets(weights, weights.size());

    check(active.size() == maxActiveMorphTargets);
    check(active[0].target == 1 && active[0].weight == -0.9f);
    check(active[1].target == 7);
    check(active[2].target == 6);

    for (const auto& entry: active)
        check(entry.target != 2 && entry.target != 5 && entry.target != 10);

    auto clipped = selectActiveMorphTargets(weights, 2);
    check(clipped.size() == 2);
    check(selectActiveMorphTargets({}, 4).empty());
};

auto tBindPoseMatchesUnskinned = test("Skinning/BindPoseMatchesUnskinned") = []
{
    if (!Device::shared().isValid())
        return;

    auto unskinned =
        DeformedModelView {makeUnskinnedBar(), frontCamera(), flatUnlitOptions()};
    auto reference = unskinned.renderAt(imageSize);

    // The mesh node's offset must cancel against the palette's inverse of it.
    auto skinnedBar = makeSkinnedBar({5.f, 0.f, 0.f});
    auto skinned = DeformedModelView {skinnedBar, frontCamera(), flatUnlitOptions()};
    auto rest = skinned.renderAt(imageSize);

    check(reference.isValid() && rest.isValid());
    if (!reference.isValid() || !rest.isValid())
        return;

    check(coveredAt(reference, frontCamera(), {0.f, 0.35f, 0.f}));
    check(imagesNear(reference, rest, 0.02f));

    skinned.palettes = restPalettes(skinnedBar);
    check(skinned.palettes[0].size() == 2);
    check(imagesNear(reference, skinned.renderAt(imageSize), 0.02f));
};

auto tJointRotationBendsBar = test("Skinning/JointRotationBendsBar") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = frontCamera();
    auto view = DeformedModelView {makeSkinnedBar({}), camera, flatUnlitOptions()};

    auto rest = view.renderAt(imageSize);
    view.palettes = {{Mat4 {}, Mat4::rotationZ(-std::numbers::pi_v<float> / 2.f)}};
    auto bent = view.renderAt(imageSize);

    check(rest.isValid() && bent.isValid());
    if (!rest.isValid() || !bent.isValid())
        return;

    check(coveredAt(rest, camera, {0.f, 0.35f, 0.f}));
    check(!coveredAt(rest, camera, {0.35f, 0.f, 0.f}));
    check(!coveredAt(bent, camera, {0.f, 0.35f, 0.f}));
    check(coveredAt(bent, camera, {0.35f, 0.f, 0.f}));
    check(coveredAt(bent, camera, {0.f, -0.35f, 0.f}));
};

auto tFourInfluencesBlend = test("Skinning/FourInfluencesBlend") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = Model {};
    auto square = makeSquare(0.25f, {0, 1, 2, 3}, {0.25f, 0.25f, 0.25f, 0.25f});
    addMeshAndNode(model, std::move(square), {}, 0);
    addJointChain(model, {{}, {}, {}, {}});

    auto camera = frontCamera();
    auto view = DeformedModelView {model, camera, flatUnlitOptions()};
    auto shift = Mat4::translation({0.8f, 0.f, 0.f});
    view.palettes = {{shift, Mat4 {}, shift, Mat4 {}}};
    auto image = view.renderAt(imageSize);

    check(image.isValid());
    if (!image.isValid())
        return;

    check(coveredAt(image, camera, {0.55f, 0.f, 0.f}));
    check(coveredAt(image, camera, {0.2f, 0.f, 0.f}));
    check(!coveredAt(image, camera, {-0.2f, 0.f, 0.f}));
    check(!coveredAt(image, camera, {0.75f, 0.f, 0.f}));
};

auto tSkinnedNormalsFollowJoints = test("Skinning/NormalsFollowJoints") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = Model {};
    addMeshAndNode(model, makeSquare(0.5f, {}, {1.f, 0.f, 0.f, 0.f}), {}, 0);
    model.materials[0].baseColourFactor = {0.5f, 0.5f, 0.5f, 1.f};
    addJointChain(model, {{}});
    addDirectionalLight(model, 2.f);

    auto view = DeformedModelView {model, frontCamera(), directLightOnlyOptions()};
    auto facing = view.renderAt(imageSize);
    view.palettes = {{Mat4::rotationY(std::numbers::pi_v<float> / 3.f)}};
    auto turned = view.renderAt(imageSize);

    check(facing.isValid() && turned.isValid());
    if (!facing.isValid() || !turned.isValid())
        return;

    auto facingLight = centreLuminance(facing);
    auto ratio = centreLuminance(turned) / facingLight;
    check(facingLight > 0.3f, std::to_string(facingLight));
    check(ratio > 0.35f && ratio < 0.65f, std::to_string(ratio));
};

auto tMorphWeightShiftsCoverage = test("Skinning/MorphWeightShiftsCoverage") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = frontCamera();
    auto probe = Vec3 {0.5f, 0.f, 0.f};

    auto model = makeMorphSquare(1, 0, 0.f);
    auto view = DeformedModelView {model, camera, flatUnlitOptions()};
    auto unweighted = view.renderAt(imageSize);

    view.morphWeights = {{1.f}};
    auto weighted = view.renderAt(imageSize);

    model.meshes[0].weights = {1.f};
    auto byDefault = DeformedModelView {model, camera, flatUnlitOptions()};
    auto defaultWeighted = byDefault.renderAt(imageSize);

    check(unweighted.isValid() && weighted.isValid() && defaultWeighted.isValid());
    if (!unweighted.isValid() || !weighted.isValid() || !defaultWeighted.isValid())
        return;

    check(coveredAt(unweighted, camera, {0.f, 0.f, 0.f}));
    check(!coveredAt(unweighted, camera, probe));
    check(coveredAt(weighted, camera, probe));
    check(coveredAt(defaultWeighted, camera, probe));
};

auto tPosedShadows = test("Skinning/ShadowMapsAreDrawnWhenThePoseChanges") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = directLightOnlyOptions();
    options.shadows.enabled = true;
    options.shadows.directionalMapSize = 256;

    auto drawnBy = [](DeformedModelView& view)
    {
        view.renderAt(imageSize);
        return view.renderer.shadowFrame().counts.mapsDrawn;
    };

    auto skinned = makeSkinnedBar({});
    auto bar = DeformedModelView {skinned, frontCamera(), options};
    replaceLights(bar.gpuModel, {makeSunLight({0.5f, -1.f, -1.f})});
    bar.palettes = restPalettes(skinned);
    check(drawnBy(bar) == maxShadowCascades);
    check(drawnBy(bar) == 0, "a still pose");
    bar.palettes[0][1] = Mat4::translation({0.2f, 0.f, 0.f});
    check(drawnBy(bar) == maxShadowCascades, "a joint moved");
    check(drawnBy(bar) == 0, "and stopped");

    auto square =
        DeformedModelView {makeMorphSquare(1, 0, 0.f), frontCamera(), options};
    replaceLights(square.gpuModel, {makeSunLight({0.5f, -1.f, -1.f})});
    square.morphWeights = {{0.5f}};
    check(drawnBy(square) == maxShadowCascades);
    check(drawnBy(square) == 0, "still weights");
    square.morphWeights = {{1.f}};
    check(drawnBy(square) == maxShadowCascades, "a weight changed");
};

auto tMorphUsesLargestWeights = test("Skinning/MorphUsesLargestWeights") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = frontCamera();
    auto view = DeformedModelView {
        makeMorphSquare(10, 9, 0.01f), camera, flatUnlitOptions()};
    view.morphWeights = {
        {0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 1.f}};
    auto image = view.renderAt(imageSize);

    check(image.isValid());
    if (!image.isValid())
        return;

    check(coveredAt(image, camera, {0.5f, 0.f, 0.f}));
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
auto tRiggedSimpleRestPose = test("Skinning/RiggedSimpleRestPose") = []
{ checkSampleRendersInRestPose("RiggedSimple.glb"); };

auto tSimpleSkinRestPose = test("Skinning/SimpleSkinRestPose") = []
{ checkSampleRendersInRestPose("SimpleSkin.gltf"); };

auto tAnimatedMorphCubeRestPose = test("Skinning/AnimatedMorphCubeRestPose") = []
{ checkSampleRendersInRestPose("AnimatedMorphCube.glb"); };
#endif
