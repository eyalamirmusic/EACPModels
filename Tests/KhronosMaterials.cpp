#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <optional>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
namespace
{
std::optional<Model> loadSample(std::string_view relativePath)
{
    auto result = importGltf(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / relativePath);
    check(result.model.has_value(), result.error);
    check(result.error.empty(), result.error);

    if (result.model)
        check(result.model->warnings.empty(), "imports without warnings");

    return result.model;
}

bool nearVector(const Vec3& actual, const Vec3& expected)
{
    return length(actual - expected) < 1e-3f;
}

bool nearValue(float actual, float expected)
{
    return std::abs(actual - expected) < 1e-4f;
}

bool boundsAre(const Model& model, const Vec3& minimum, const Vec3& maximum)
{
    return nearVector(model.bounds.minimum, minimum)
           && nearVector(model.bounds.maximum, maximum);
}

int primitiveCount(const Model& model)
{
    auto count = 0;

    for (const auto& mesh: model.meshes)
        count += mesh.primitives.size();

    return count;
}

bool hasTexture(const TextureSlot& slot)
{
    return slot.textureIndex >= 0;
}

bool everyNormalIsUnit(const Model& model)
{
    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
            for (const auto& vertex: primitive.vertices)
                if (std::abs(length(vertex.normal) - 1.f) > 1e-3f)
                    return false;

    return true;
}

struct Handedness
{
    int rightHanded = 0;
    int leftHanded = 0;
};

Handedness tangentHandedness(const Model& model)
{
    auto handedness = Handedness {};

    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
            for (const auto& vertex: primitive.vertices)
            {
                if (vertex.tangent.w > 0.f)
                    ++handedness.rightHanded;
                else if (vertex.tangent.w < 0.f)
                    ++handedness.leftHanded;
            }

    return handedness;
}
} // namespace

auto tBoxTextured = test("KhronosMaterials/BoxTextured") = []
{
    auto model = loadSample("BoxTextured.glb");
    if (!model)
        return;

    check(boundsAre(*model, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}));
    check(primitiveCount(*model) == 1);
    check(model->images.size() == 1);
    check(model->materials.size() == 1);

    if (model->meshes.size() == 1 && model->meshes[0].primitives.size() == 1)
    {
        const auto& primitive = model->meshes[0].primitives[0];
        check(primitive.vertices.size() == 24);
        check(primitive.indices.size() == 36);
    }

    if (const auto* material = materialNamed(*model, "Texture"))
    {
        check(material->metallicFactor == 0.f);
        check(hasTexture(material->baseColourTexture));
        check(material->baseColourTexture.srgb);
        check(material->alphaMode == AlphaMode::Opaque);
    }
    else
        check(false, "material Texture");
};

auto tMetalRoughSpheres = test("KhronosMaterials/MetalRoughSpheres") = []
{
    auto model = loadSample("MetalRoughSpheres.glb");
    if (!model)
        return;

    check(boundsAre(*model, {-4.8746f, -4.9438f, -3.6f}, {4.7499f, 4.388f, 0.4f}));
    check(model->meshes.size() == 5);
    check(primitiveCount(*model) == 5);
    check(model->images.size() == 2);
    check(model->materials.size() == 1);

    if (!model->materials.empty())
    {
        const auto& material = model->materials[0];
        check(material.metallicFactor == 1.f && material.roughnessFactor == 1.f);
        check(hasTexture(material.baseColourTexture));
        check(hasTexture(material.metallicRoughnessTexture));
        check(material.baseColourTexture.srgb);
        check(!material.metallicRoughnessTexture.srgb);
    }

    check(model->samplers.size() == 1);
    if (!model->samplers.empty())
    {
        check(model->samplers[0].wrapS == Wrap::ClampToEdge);
        check(model->samplers[0].wrapT == Wrap::ClampToEdge);
    }
};

auto tNormalTangentMirror = test("KhronosMaterials/NormalTangentMirrorTest") = []
{
    auto model = loadSample("NormalTangentMirrorTest.glb");
    if (!model)
        return;

    check(boundsAre(*model, {-1.4246f, -1.2f, -0.01f}, {1.4139f, 1.0468f, 0.0805f}));
    check(primitiveCount(*model) == 1);
    check(model->images.size() == 3);

    if (model->meshes.size() == 1 && model->meshes[0].primitives.size() == 1)
    {
        const auto& primitive = model->meshes[0].primitives[0];
        check(primitive.vertices.size() == 2770);
        check(primitive.indices.size() == 15720);
    }

    if (const auto* material = materialNamed(*model, "Material"))
    {
        check(material->doubleSided);
        check(hasTexture(material->normalTexture));
        check(!material->normalTexture.srgb);
        check(hasTexture(material->occlusionTexture));
        check(material->occlusionTexture.textureIndex
              == material->metallicRoughnessTexture.textureIndex);
    }
    else
        check(false, "material Material");

    auto handedness = tangentHandedness(*model);
    check(handedness.rightHanded > 0 && handedness.leftHanded > 0,
          "the supplied tangents keep both handednesses");
};

auto tAlphaBlendMode = test("KhronosMaterials/AlphaBlendModeTest") = []
{
    auto model = loadSample("AlphaBlendModeTest.glb");
    if (!model)
        return;

    check(boundsAre(*model, {-4.3f, -0.1f, -0.75f}, {4.3f, 2.2995f, 0.55f}));
    check(model->meshes.size() == 9);
    check(model->materials.size() == 6);
    check(model->images.size() == 4);

    struct ExpectedMode
    {
        std::string_view name;
        AlphaMode mode;
        float cutoff;
    };

    for (const auto& expected:
         {ExpectedMode {"MatBed", AlphaMode::Opaque, 0.5f},
          ExpectedMode {"MatBlend", AlphaMode::Blend, 0.5f},
          ExpectedMode {"MatCutoff25", AlphaMode::Mask, 0.25f},
          ExpectedMode {"MatCutoff75", AlphaMode::Mask, 0.75f},
          ExpectedMode {"MatCutoffDefault", AlphaMode::Mask, 0.5f},
          ExpectedMode {"MatOpaque", AlphaMode::Opaque, 0.5f}})
    {
        const auto* material = materialNamed(*model, expected.name);
        check(material != nullptr, expected.name);

        if (material == nullptr)
            continue;

        check(material->alphaMode == expected.mode, expected.name);
        check(nearValue(material->alphaCutoff, expected.cutoff), expected.name);
    }
};

auto tTextureTransform = test("KhronosMaterials/TextureTransformTest") = []
{
    auto model = loadSample("TextureTransformTest/TextureTransformTest.gltf");
    if (!model)
        return;

    check(boundsAre(*model, {-1.6f, -1.1413f, 0.f}, {1.6f, 1.05f, 0.01f}));
    check(model->materials.size() == 9);
    check(model->images.size() == 5);
    check(model->nodes.size() == 12);
    check(everyNormalIsUnit(*model), "normals are made for a file without any");

    if (const auto* offsetU = materialNamed(*model, "Offset U"))
    {
        const auto& transform = offsetU->baseColourTexture.transform;
        check(nearValue(transform.offset.x, 0.5f)
              && nearValue(transform.offset.y, 0.f));
    }
    else
        check(false, "material Offset U");

    if (const auto* rotation = materialNamed(*model, "Rotation"))
        check(nearValue(rotation->baseColourTexture.transform.rotation, 0.3926991f));
    else
        check(false, "material Rotation");

    if (const auto* all = materialNamed(*model, "All"))
    {
        const auto& transform = all->baseColourTexture.transform;
        check(nearValue(transform.offset.x, -0.2f)
              && nearValue(transform.offset.y, -0.1f));
        check(nearValue(transform.rotation, 0.3f));
        check(nearValue(transform.scale.x, 1.5f)
              && nearValue(transform.scale.y, 1.5f));
    }
    else
        check(false, "material All");

    if (const auto* correct = materialNamed(*model, "Correct"))
    {
        const auto& transform = correct->baseColourTexture.transform;
        check(transform.rotation == 0.f && transform.scale.x == 1.f);
    }
    else
        check(false, "material Correct");

    check(!model->samplers.empty());
    if (!model->samplers.empty())
    {
        check(model->samplers[0].wrapS == Wrap::ClampToEdge);
        check(model->samplers[0].mipFilter == MipFilter::Disabled);
    }
};
#endif
