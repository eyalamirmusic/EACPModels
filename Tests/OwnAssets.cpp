#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
using namespace nano;
using namespace EACPModels;

namespace
{
FilePath ownAssetPath(std::string_view name)
{
    return FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / name;
}

bool nearVec3(const Vec3& a, const Vec3& b)
{
    return length(a - b) < 1e-5f;
}

bool nearVec4(const Vec4& a, const Vec4& b)
{
    return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f
           && std::fabs(a.z - b.z) < 1e-5f && std::fabs(a.w - b.w) < 1e-5f;
}

void checkBounds(const Bounds& bounds,
                 const Vec3& expectedMin,
                 const Vec3& expectedMax)
{
    check(nearVec3(bounds.minimum, expectedMin));
    check(nearVec3(bounds.maximum, expectedMax));
}
} // namespace

auto tOwnCheckerCube = test("OwnAssets/checkerCube") = []
{
    auto result = importGltf(ownAssetPath("CheckerCube.glb"));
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
    auto result = importGltf(ownAssetPath("MirroredNode.glb"));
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
        check(nearVec3(model.nodes[0].local.scale, {-1.0f, 1.0f, 1.0f}));

    if (model.materials.size() == 1)
    {
        check(nearVec4(model.materials[0].baseColourFactor,
                       {0.2f, 0.85f, 0.3f, 1.0f}));
        check(!model.materials[0].doubleSided);
    }
};

auto tOwnMultiMaterial = test("OwnAssets/multiMaterial") = []
{
    auto result = importGltf(ownAssetPath("MultiMaterial.glb"));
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
        check(nearVec4(model.materials[0].baseColourFactor,
                       {0.9f, 0.15f, 0.15f, 1.0f}));
        check(nearVec4(model.materials[1].baseColourFactor,
                       {0.15f, 0.25f, 0.9f, 1.0f}));
    }
};

auto tOwnAlphaMaskAndBlend = test("OwnAssets/alphaMaskAndBlend") = []
{
    auto result = importGltf(ownAssetPath("AlphaMaskAndBlend.glb"));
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
    auto result = importGltf(ownAssetPath("DoubleSided.glb"));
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
        check(nearVec4(material.baseColourFactor, {0.15f, 0.85f, 0.9f, 1.0f}));
    }
};

auto tOwnLitRoom = test("OwnAssets/litRoom") = []
{
    auto result = importGltf(ownAssetPath("LitRoom.glb"));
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
        check(nearVec3(lamp->position, {-2.3f, 2.3f, 0.6f}));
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
        check(nearVec3(start.eye, {3.2f, 1.8f, 4.2f}));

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
    auto result = importGltf(ownAssetPath("TwoBoneRig.glb"));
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

auto tOwnVaultHeights = test("OwnAssets/vaultHeightMaps") = []
{
    auto result = importGltf(ownAssetPath("Vault.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    for (const auto& warning: model.warnings)
        check(warning.find("EACP_materials_height") == std::string::npos, warning);

    auto withHeight = 0;
    for (const auto& material: model.materials)
    {
        if (!material.height)
            continue;
        ++withHeight;
        const auto& texture = material.height->texture;
        check(texture.textureIndex >= 0
                  && texture.textureIndex < model.textures.size(),
              material.name);
        check(material.height->scale > 0 && material.height->scale < 0.02f,
              material.name);
    }
    check(withHeight == 7, "every textured exhibit has a height map");

    for (const auto* name: {"Marble", "Plaster", "Stone", "BrushedSteel"})
    {
        auto found = std::ranges::find_if(model.materials,
                                          [&](const auto& material)
                                          { return material.name == name; });
        check(found != model.materials.end() && found->height.has_value(), name);
    }
};
#endif
