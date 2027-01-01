#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
void checkBounds(const Bounds& bounds,
                 const Vec3& expectedMin,
                 const Vec3& expectedMax)
{
    check(near(bounds.minimum, expectedMin));
    check(near(bounds.maximum, expectedMax));
}

const Mesh* meshNamed(const Model& model, std::string_view name)
{
    for (const auto& mesh: model.meshes)
        if (mesh.name == name)
            return &mesh;

    return nullptr;
}

// Where the vertex that this morph target moves furthest is at rest.
Vec3 mostMovedBy(const Mesh& mesh, std::string_view target)
{
    auto names = morphTargetNames(mesh);
    auto index = static_cast<int>(std::find(names.begin(), names.end(), target)
                                  - names.begin());
    auto furthest = 0.f;
    auto place = Vec3 {};

    for (const auto& primitive: mesh.primitives)
    {
        if (index >= static_cast<int>(primitive.morphTargets.size()))
            continue;

        const auto& moves = primitive.morphTargets[index].positions;

        for (int i = 0; i < static_cast<int>(moves.size()); ++i)
        {
            if (length(moves[i]) <= furthest)
                continue;

            furthest = length(moves[i]);
            place = primitive.vertices[i].position;
        }
    }

    return place;
}

struct TriangleCorners
{
    Vec3 a, b, c;
};

Vector<TriangleCorners>
    trianglesAround(const Mesh& mesh, const Vec3& centre, float reach)
{
    auto triangles = Vector<TriangleCorners> {};

    for (const auto& primitive: mesh.primitives)
    {
        for (int i = 0; i + 2 < static_cast<int>(primitive.indices.size()); i += 3)
        {
            auto at = [&](int corner)
            { return primitive.vertices[primitive.indices[i + corner]].position; };
            auto corners = TriangleCorners {.a = at(0), .b = at(1), .c = at(2)};

            if (length(corners.a - centre) < reach)
                triangles.add(corners);
        }
    }

    return triangles;
}

// The z of what is seen at (x, y) from the front, far back where nothing is.
float frontOf(const Vector<TriangleCorners>& triangles, float x, float y)
{
    auto front = -1.f;

    for (const auto& [a, b, c]: triangles)
    {
        auto area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);

        if (area == 0.f)
            continue;

        auto ofB = ((x - a.x) * (c.y - a.y) - (c.x - a.x) * (y - a.y)) / area;
        auto ofC = ((b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y)) / area;

        if (ofB >= 0.f && ofC >= 0.f && ofB + ofC <= 1.f)
            front = std::max(front, a.z + (b.z - a.z) * ofB + (c.z - a.z) * ofC);
    }

    return front;
}
} // namespace

auto tOwnCheckerCube = test("OwnAssets/checkerCube") = []
{
    auto result = importGltf(ownAsset("CheckerCube.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.materials.size() == 1);
    check(model.textures.size() == 1);
    check(model.images.size() == 1);
    checkBounds(model.bounds, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});

    if (model.meshes.size() == 1)
    {
        check(model.meshes[0].primitives.size() == 1);
        if (model.meshes[0].primitives.size() == 1)
        {
            const auto& prim = model.meshes[0].primitives[0];
            check(prim.vertices.size() == 24);
            check(prim.indices.size() == 36);
            check(prim.materialIndex == 0);
        }
    }

    if (model.materials.size() == 1)
    {
        const auto& material = model.materials[0];
        check(material.baseColourTexture.textureIndex == 0);
        check(material.baseColourTexture.srgb);
        check(material.alphaMode == AlphaMode::Opaque);
        check(!material.doubleSided);
    }

    if (model.images.size() == 1)
    {
        check(model.images[0].width == 8);
        check(model.images[0].height == 8);
        check(model.images[0].rgba.size() == 8 * 8 * 4);
    }
};

auto tOwnMirroredNode = test("OwnAssets/mirroredNode") = []
{
    auto result = importGltf(ownAsset("MirroredNode.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.materials.size() == 1);
    check(model.textures.empty());
    check(model.images.empty());
    check(model.nodes.size() == 1);
    checkBounds(model.bounds, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});

    if (model.meshes.size() == 1)
        check(model.meshes[0].primitives.size() == 1);

    if (model.nodes.size() == 1)
        check(near(model.nodes[0].local.scale, {-1.0f, 1.0f, 1.0f}));

    if (model.materials.size() == 1)
    {
        check(nearPerAxis(model.materials[0].baseColourFactor,
                          {0.2f, 0.85f, 0.3f, 1.0f}));
        check(!model.materials[0].doubleSided);
    }
};

auto tOwnMultiMaterial = test("OwnAssets/multiMaterial") = []
{
    auto result = importGltf(ownAsset("MultiMaterial.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.materials.size() == 2);
    check(model.textures.empty());
    check(model.images.empty());
    checkBounds(model.bounds, {-1.2f, -0.5f, -0.5f}, {1.2f, 0.5f, 0.5f});

    if (model.meshes.size() == 1)
    {
        const auto& primitives = model.meshes[0].primitives;
        check(primitives.size() == 2);
        if (primitives.size() == 2)
        {
            check(primitives[0].materialIndex == 0);
            check(primitives[1].materialIndex == 1);
            checkBounds(
                primitives[0].bounds, {-1.2f, -0.5f, -0.5f}, {-0.2f, 0.5f, 0.5f});
            checkBounds(
                primitives[1].bounds, {0.2f, -0.5f, -0.5f}, {1.2f, 0.5f, 0.5f});
        }
    }

    if (model.materials.size() == 2)
    {
        check(!model.materials[0].unlit);
        check(!model.materials[1].unlit);
        check(nearPerAxis(model.materials[0].baseColourFactor,
                          {0.9f, 0.15f, 0.15f, 1.0f}));
        check(nearPerAxis(model.materials[1].baseColourFactor,
                          {0.15f, 0.25f, 0.9f, 1.0f}));
    }
};

auto tOwnAlphaMaskAndBlend = test("OwnAssets/alphaMaskAndBlend") = []
{
    auto result = importGltf(ownAsset("AlphaMaskAndBlend.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.materials.size() == 1);
    check(model.textures.size() == 1);
    check(model.images.size() == 1);
    checkBounds(model.bounds, {-0.8f, -0.8f, 0.0f}, {0.8f, 0.8f, 0.0f});

    if (model.meshes.size() == 1)
    {
        check(model.meshes[0].primitives.size() == 1);
        if (model.meshes[0].primitives.size() == 1)
        {
            const auto& prim = model.meshes[0].primitives[0];
            check(prim.vertices.size() == 4);
            check(prim.indices.size() == 6);
        }
    }

    if (model.materials.size() == 1)
    {
        const auto& material = model.materials[0];
        check(material.alphaMode == AlphaMode::Mask);
        check(std::fabs(material.alphaCutoff - 0.5f) < 1e-5f);
        check(material.baseColourTexture.textureIndex == 0);
        check(material.baseColourTexture.srgb);
    }

    if (model.images.size() == 1)
    {
        const auto& image = model.images[0];
        check(image.width == 16);
        check(image.height == 16);
        check(image.rgba.size() == 16 * 16 * 4);
        if (image.rgba.size() == 16 * 16 * 4)
        {
            check(image.rgba[3] == 255);
            const auto centerPixel = (8 * 16 + 8) * 4;
            check(image.rgba[centerPixel + 3] == 0);
        }
    }
};

auto tOwnDoubleSided = test("OwnAssets/doubleSided") = []
{
    auto result = importGltf(ownAsset("DoubleSided.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.materials.size() == 1);
    check(model.textures.empty());
    check(model.images.empty());
    checkBounds(model.bounds, {-0.8f, -0.8f, 0.0f}, {0.8f, 0.8f, 0.0f});

    if (model.meshes.size() == 1)
    {
        check(model.meshes[0].primitives.size() == 1);
        if (model.meshes[0].primitives.size() == 1)
        {
            const auto& prim = model.meshes[0].primitives[0];
            check(prim.vertices.size() == 4);
            check(prim.indices.size() == 6);
        }
    }

    if (model.materials.size() == 1)
    {
        const auto& material = model.materials[0];
        check(material.doubleSided);
        check(material.alphaMode == AlphaMode::Opaque);
        check(nearPerAxis(material.baseColourFactor, {0.15f, 0.85f, 0.9f, 1.0f}));
    }
};

auto tOwnLitRoom = test("OwnAssets/litRoom") = []
{
    auto result = importGltf(ownAsset("LitRoom.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.lights.size() == 3);
    check(model.cameras.size() == 1);
    check(model.animations.size() == 1);
    checkBounds(model.bounds, {-4.1f, -0.1f, -4.1f}, {4.f, 3.f, 4.1f});

    auto lights = gatherSceneLights(model);
    check(lights.size() == 3);
    auto lightOfType = [&](LightType type) -> const PunctualLight*
    {
        for (const auto& light: lights)
            if (light.type == type)
                return &light;

        return nullptr;
    };

    const auto* sun = lightOfType(LightType::Directional);
    const auto* lamp = lightOfType(LightType::Point);
    const auto* spot = lightOfType(LightType::Spot);
    check(sun != nullptr && lamp != nullptr && spot != nullptr);

    if (sun != nullptr && lamp != nullptr && spot != nullptr)
    {
        auto sunDirection = normalize(Vec3 {-0.45f, -0.75f, -0.5f});
        check(length(sun->direction - sunDirection) < 1e-4f);
        check(near(lamp->position, {-2.3f, 2.3f, 0.6f}));
        check(std::fabs(spot->outerConeAngle - 0.45f) < 1e-5f);
    }

    auto emissive = false;
    for (const auto& material: model.materials)
        emissive = emissive || material.emissiveStrength > 1.f;
    check(emissive);

    auto cameras = cameraNodes(model);
    check(cameras.size() == 1);
    if (cameras.size() == 1 && model.animations.size() == 1)
    {
        auto start =
            cameraFromNode(model.cameras[0], worldMatrices(model)[cameras[0]]);
        check(near(start.eye, {3.2f, 1.8f, 4.2f}));

        auto pose = animatedPose(model, model.animations[0], 4.f);
        auto later =
            cameraFromNode(model.cameras[0], worldMatrices(model, pose)[cameras[0]]);
        check(length(later.eye - Vec3 {-2.6f, 1.7f, 2.6f}) < 1e-4f);

        auto towardsTable = normalize(Vec3 {0.5f, 0.8f, -1.5f} - later.eye);
        check(length(later.forward() - towardsTable) < 1e-3f);
    }
};

namespace
{
bool finiteBounds(const Bounds& bounds)
{
    for (auto value: {bounds.minimum.x,
                      bounds.minimum.y,
                      bounds.minimum.z,
                      bounds.maximum.x,
                      bounds.maximum.y,
                      bounds.maximum.z})
        if (!std::isfinite(value))
            return false;

    return !bounds.empty();
}

// The column is 2 units tall, so no pose reaches further than its length
// plus the half width of its cross-section from the root.
bool withinRigReach(const Bounds& bounds)
{
    constexpr auto reach = 2.3f;
    return length(bounds.minimum) < reach && length(bounds.maximum) < reach
           && bounds.minimum.y > -0.3f;
}
} // namespace

// Made in Blender by Tools/blender/make_two_bone_rig.py: a 0.4 x 2 x 0.4
// column skinned to "Lower" and "Upper", whose "Bend" action folds the upper
// half 70 degrees at the middle joint and back.
auto tOwnTwoBoneRig = test("OwnAssets/twoBoneRig") = []
{
    auto result = importGltf(ownAsset("TwoBoneRig.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.meshes.size() == 1);
    check(model.skins.size() == 1);
    check(model.animations.size() == 1);
    if (model.skins.size() != 1 || model.animations.size() != 1)
        return;

    check(model.skins[0].joints.size() == 2);
    check(model.skins[0].inverseBindMatrices.size() == 2);

    const auto& bend = model.animations[0];
    check(bend.name == "Bend");
    auto duration = animationDuration(bend);
    check(duration > 1.9f && duration < 2.1f, std::to_string(duration));

    auto rest = posedBounds(model, restPose(model));
    checkBounds(rest, {-0.2f, 0.f, -0.2f}, {0.2f, 2.f, 0.2f});

    auto start = posedBounds(model, animatedPose(model, bend, 0.f));
    auto middle = posedBounds(model, animatedPose(model, bend, duration * 0.5f));
    auto end = posedBounds(model, animatedPose(model, bend, duration));

    for (const auto& bounds: {start, middle, end})
        check(finiteBounds(bounds) && withinRigReach(bounds));

    check(start.maximum.y > 1.99f, "the clip starts upright");
    check(middle.maximum.y < 1.7f, std::to_string(middle.maximum.y));
    check(middle.maximum.z - middle.minimum.z > 0.8f,
          "the upper bone folds forwards");
    check(end.maximum.y > 1.99f, "and ends upright again");
};

namespace
{
Vector<std::string> jointNames(const Model& model)
{
    auto names = Vector<std::string> {};

    for (const auto& skin: model.skins)
        for (auto joint: skin.joints)
            names.add(model.nodes[joint].name);

    return names;
}

float furthestMove(const Mesh& mesh, int target)
{
    auto furthest = 0.f;

    for (const auto& primitive: mesh.primitives)
        if (target < static_cast<int>(primitive.morphTargets.size()))
            for (const auto& move: primitive.morphTargets[target].positions)
                furthest = std::max(furthest, length(move));

    return furthest;
}

void checkSameFaceShapes(const Mesh& light, const Mesh& full)
{
    auto names = morphTargetNames(full);
    check(morphTargetNames(light) == names, full.name + " has the same shapes");

    for (int i = 0; i < static_cast<int>(names.size()); ++i)
    {
        auto difference = furthestMove(light, i) - furthestMove(full, i);
        check(std::abs(difference) < 0.0005f,
              full.name + " moves as far with " + names[i]);
    }
}

void checkSameSurfaces(const Model& light, const Model& full)
{
    check(light.materials.size() == full.materials.size());

    for (const auto& material: full.materials)
    {
        auto same =
            std::any_of(light.materials.begin(),
                        light.materials.end(),
                        [&](const Material& other)
                        {
                            return other.name == material.name
                                   && other.surface.model == material.surface.model;
                        });
        check(same, material.name + " is shaded alike");
    }
}

const ImportResult& importedHuman()
{
    static const auto result = importGltf(ownAsset("Human.glb"));
    return result;
}

const ImportResult& importedLightHuman()
{
    static const auto result = importGltf(ownAsset("HumanLight.glb"));
    return result;
}

// Her face is a little uneven on purpose, but a mouth that is not level and shut
// reads as twisted in hard light.
void checkMouthIsLevelAndShut(const ImportResult& result)
{
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    auto body = meshNamed(*result.model, "Body");
    check(body != nullptr);
    if (body == nullptr)
        return;

    auto left = mostMovedBy(*body, "mouthDimpleLeft");
    auto right = mostMovedBy(*body, "mouthDimpleRight");
    check(left.x > 0.02f && right.x < -0.02f, "the corners of the mouth are found");

    auto higher = (left.y - right.y) * 1000.f;
    check(std::abs(higher) < 1.f,
          "the left corner is " + std::to_string(higher) + " mm higher");

    constexpr auto insideTheMouth = 0.02f;
    auto deepest = std::min(left.z, right.z) - insideTheMouth;
    auto around = trianglesAround(*body, (left + right) * 0.5f, 0.03f);

    for (auto x = -0.016f; x < 0.017f; x += 0.004f)
        for (auto up = -0.006f; up < 0.006f; up += 0.00025f)
            check(frontOf(around, x, left.y + up) > deepest,
                  "the lips are apart at x " + std::to_string(x));
}
} // namespace

// Both files are made in Blender by Assets/src/HumanBase.py.
auto tOwnHumanMouth = test("OwnAssets/humanMouthIsLevelAndShut") = []
{ checkMouthIsLevelAndShut(importedHuman()); };

auto tOwnHumanLightMouth = test("OwnAssets/humanLightMouthIsLevelAndShut") = []
{ checkMouthIsLevelAndShut(importedLightHuman()); };

// The performer and the renderer find all of this by name, in either file.
auto tOwnHumanLight = test("OwnAssets/humanLightStandsInForTheFull") = []
{
    const auto& light = importedLightHuman();
    const auto& full = importedHuman();
    check(light.model.has_value(), light.error);
    check(full.model.has_value(), full.error);
    if (!light.model || !full.model)
        return;

    check(jointNames(*light.model) == jointNames(*full.model), "the same joints");
    checkSameSurfaces(*light.model, *full.model);
    check(light.model->meshes.size() == full.model->meshes.size());

    for (const auto& mesh: full.model->meshes)
    {
        auto other = meshNamed(*light.model, mesh.name);
        check(other != nullptr, mesh.name + " is there");

        if (other != nullptr)
            checkSameFaceShapes(*other, mesh);
    }

    auto sole = light.model->bounds.minimum.y;
    check(near(sole, full.model->bounds.minimum.y, 0.0005f), std::to_string(sole));
};
#endif
