#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto materialExtensionNames =
    R"("KHR_materials_ior","KHR_materials_specular","KHR_materials_clearcoat",
       "KHR_materials_transmission","KHR_materials_volume",
       "KHR_texture_transform")";

// One material per entry of materials, which is the JSON list's contents,
// with two textures over one image. Every material extension is used and
// required.
std::string materialDocument(std::string_view materials)
{
    auto json = std::string(R"({"asset":{"version":"2.0"},"extensionsUsed":[)");
    json += materialExtensionNames;
    json += R"(],"extensionsRequired":[)";
    json += materialExtensionNames;
    json += R"(],"materials":[)";
    json += materials;
    json += R"(],"textures":[{"source":0},{"source":0}],"images":[{"uri":")";
    json += onePixelPng;
    return json + R"("}]})";
}

constexpr auto everyExtension = R"({"name":"Everything",
    "extensions":{
        "KHR_materials_ior":{"ior":1.33},
        "KHR_materials_specular":{
            "specularFactor":0.5,
            "specularTexture":{"index":0,"texCoord":1},
            "specularColorFactor":[1,0.5,0.25],
            "specularColorTexture":{"index":1,"extensions":{
                "KHR_texture_transform":{"offset":[0.25,0.5],"scale":[2,3]}}}},
        "KHR_materials_clearcoat":{
            "clearcoatFactor":0.8,
            "clearcoatTexture":{"index":0},
            "clearcoatRoughnessFactor":0.2,
            "clearcoatRoughnessTexture":{"index":1},
            "clearcoatNormalTexture":{"index":0,"scale":0.5}},
        "KHR_materials_transmission":{
            "transmissionFactor":0.9,
            "transmissionTexture":{"index":1,"texCoord":1}},
        "KHR_materials_volume":{
            "thicknessFactor":0.3,
            "thicknessTexture":{"index":0},
            "attenuationDistance":2,
            "attenuationColor":[0.9,0.6,0.3]}}})";

constexpr auto emptyExtensions = R"({"name":"Defaults","extensions":{
    "KHR_materials_ior":{},"KHR_materials_specular":{},
    "KHR_materials_clearcoat":{},"KHR_materials_transmission":{},
    "KHR_materials_volume":{}}})";
} // namespace

auto tPlainMaterial = test("MaterialExtensions/absentWithoutExtensions") = []
{
    auto model = importDocument(materialDocument(R"({"name":"Plain"})"));
    if (!model || model->materials.size() != 1)
        return;

    const auto& material = model->materials[0];
    check(near(material.ior, 1.5f));
    check(!material.specular.has_value());
    check(!material.clearcoat.has_value());
    check(!material.transmission.has_value());
    check(!material.volume.has_value());
};

auto tEveryExtension = test("MaterialExtensions/factorsAndTextures") = []
{
    auto model = importDocument(materialDocument(everyExtension));
    if (!model || model->materials.size() != 1)
        return;

    const auto& material = model->materials[0];
    check(near(material.ior, 1.33f));

    check(material.specular.has_value());
    if (const auto& specular = material.specular)
    {
        check(near(specular->factor, 0.5f));
        check(specular->texture.textureIndex == 0);
        check(specular->texture.texCoord == 1);
        check(!specular->texture.srgb, "specular strength is linear");
        check(near(specular->colourFactor, {1.f, 0.5f, 0.25f}));
        check(specular->colourTexture.textureIndex == 1);
        check(specular->colourTexture.srgb, "specular colour is sRGB");
        const auto& transform = specular->colourTexture.transform;
        check(near(transform.offset.x, 0.25f) && near(transform.offset.y, 0.5f));
        check(near(transform.scale.x, 2.f) && near(transform.scale.y, 3.f));
    }

    check(material.clearcoat.has_value());
    if (const auto& clearcoat = material.clearcoat)
    {
        check(near(clearcoat->factor, 0.8f));
        check(clearcoat->texture.textureIndex == 0);
        check(near(clearcoat->roughnessFactor, 0.2f));
        check(clearcoat->roughnessTexture.textureIndex == 1);
        check(clearcoat->normalTexture.textureIndex == 0);
        check(near(clearcoat->normalScale, 0.5f));
    }

    check(material.transmission.has_value());
    if (const auto& transmission = material.transmission)
    {
        check(near(transmission->factor, 0.9f));
        check(transmission->texture.textureIndex == 1);
        check(transmission->texture.texCoord == 1);
    }

    check(material.volume.has_value());
    if (const auto& volume = material.volume)
    {
        check(near(volume->thicknessFactor, 0.3f));
        check(volume->thicknessTexture.textureIndex == 0);
        check(near(volume->attenuationDistance, 2.f));
        check(near(volume->attenuationColour, {0.9f, 0.6f, 0.3f}));
    }
};

auto tExtensionDefaults = test("MaterialExtensions/specDefaults") = []
{
    auto model = importDocument(materialDocument(emptyExtensions));
    if (!model || model->materials.size() != 1)
        return;

    const auto& material = model->materials[0];
    check(near(material.ior, 1.5f));

    if (const auto& specular = material.specular)
    {
        check(near(specular->factor, 1.f));
        check(near(specular->colourFactor, {1.f, 1.f, 1.f}));
        check(specular->texture.textureIndex < 0);
        check(specular->colourTexture.textureIndex < 0);
    }
    else
        check(false, "specular present");

    if (const auto& clearcoat = material.clearcoat)
    {
        check(near(clearcoat->factor, 0.f));
        check(near(clearcoat->roughnessFactor, 0.f));
        check(near(clearcoat->normalScale, 1.f));
        check(clearcoat->normalTexture.textureIndex < 0);
    }
    else
        check(false, "clearcoat present");

    if (const auto& transmission = material.transmission)
        check(near(transmission->factor, 0.f));
    else
        check(false, "transmission present");

    if (const auto& volume = material.volume)
    {
        check(near(volume->thicknessFactor, 0.f));
        check(std::isinf(volume->attenuationDistance));
        check(near(volume->attenuationColour, {1.f, 1.f, 1.f}));
    }
    else
        check(false, "volume present");
};

auto tIorBelowOne = test("MaterialExtensions/iorBelowOneKeepsTheDefault") = []
{
    auto model = importDocument(
        materialDocument(R"({"extensions":{"KHR_materials_ior":{"ior":0.5}}})"));
    if (model && model->materials.size() == 1)
        check(near(model->materials[0].ior, 1.5f));
};

namespace
{
std::optional<Material> importWithSurface(const std::string& material)
{
    auto json = std::string(R"({"asset":{"version":"2.0"},
        "extensionsUsed":["EACP_materials_detail"],
        "extensionsRequired":["EACP_materials_detail"],"materials":[)");
    json += material;
    json += R"(],"textures":[{"source":0},{"source":0}],"images":[{"uri":")";
    json += onePixelPng;
    auto model = importDocument(json + R"("}]})");
    if (!model || model->materials.size() != 1)
        return {};
    return model->materials[0];
}

SurfaceSettings importedSurface(const std::string& extras)
{
    auto material = importWithSurface(R"({"extras":{)" + extras + "}}");
    check(material.has_value(), extras);
    return material ? material->surface : SurfaceSettings {};
}

std::optional<DetailLayer> importedDetail(const std::string& extension)
{
    auto material = importWithSurface(R"({"extensions":{"EACP_materials_detail":)"
                                      + extension + "}}");
    check(material.has_value(), extension);
    return material ? material->detail : std::nullopt;
}

void checkDefaultSurface(const SurfaceSettings& surface, const std::string& context)
{
    check(surface.model == SurfaceModel::Standard, context);
    check(near(surface.skinScatterRadius, {0.00367f, 0.00137f, 0.00068f}, 1e-7f),
          context);
    check(near(surface.skinSecondRoughnessScale, 1.3f), context);
    check(near(surface.eyeIrisRadius, 0.15f), context);
    check(near(surface.hairShift, 0.05f), context);
    check(surface.hairAlpha == HairAlpha::FromAlphaMode, context);
}
} // namespace

auto tSurfaceAbsent = test("MaterialExtensions/surfaceDefaultsWithoutExtras") = []
{
    auto material = importWithSurface(R"({"name":"Plain"})");
    if (!material)
        return check(false, "material present");

    checkDefaultSurface(material->surface, "no extras");
    check(!material->detail.has_value());
    checkDefaultSurface(importedSurface(R"("flakeCoverage":0.5)"), "other extras");
};

auto tSurfaceModels = test("MaterialExtensions/surfaceModelFromExtras") = []
{
    check(importedSurface(R"("surfaceModel":"skin")").model == SurfaceModel::Skin);
    check(importedSurface(R"("surfaceModel":"eye")").model == SurfaceModel::Eye);
    check(importedSurface(R"("surfaceModel":"hair")").model == SurfaceModel::Hair);
};

auto tSurfaceValues = test("MaterialExtensions/surfaceValuesFromExtras") = []
{
    auto surface = importedSurface(R"("surfaceModel":"skin",
        "skinScatterRadius":[0.004,0.002,0.001],"skinSecondRoughnessScale":1.6,
        "eyeIrisRadius":0.2,"hairShift":0.08,"hairAlpha":"hashed")");

    check(surface.model == SurfaceModel::Skin);
    check(near(surface.skinScatterRadius, {0.004f, 0.002f, 0.001f}, 1e-7f));
    check(near(surface.skinSecondRoughnessScale, 1.6f));
    check(near(surface.eyeIrisRadius, 0.2f));
    check(near(surface.hairShift, 0.08f));
    check(surface.hairAlpha == HairAlpha::Hashed);

    auto even = importedSurface(R"("skinScatterRadius":0.003)");
    check(near(even.skinScatterRadius, {0.003f, 0.003f, 0.003f}, 1e-7f),
          "one number is every channel's radius");

    auto rough = importedSurface(R"("skinSecondRoughnessScale":9)");
    check(near(rough.skinSecondRoughnessScale, 4.f), "the scale stops at 4");
};

auto tSurfaceBadValues = test("MaterialExtensions/badSurfaceValuesFallBack") = []
{
    for (auto value: {R"("metal")", R"("Skin")", "1", "true", "null", "[]"})
    {
        auto extras = std::string(R"("surfaceModel":)") + value;
        checkDefaultSurface(importedSurface(extras), extras);
        extras = std::string(R"("hairAlpha":)") + value;
        checkDefaultSurface(importedSurface(extras), extras);
    }

    for (auto key: {"skinScatterRadius",
                    "skinSecondRoughnessScale",
                    "eyeIrisRadius",
                    "hairShift"})
        for (auto value:
             {"-0.1", "1e300", "1e999", R"("0.1")", "true", "null", "{}"})
        {
            auto extras = std::string("\"") + key + "\":" + value;
            checkDefaultSurface(importedSurface(extras), extras);
        }

    for (auto value: {"[]",
                      "[0.1,0.1]",
                      "[0.1,0.1,0.1,0.1]",
                      "[0.1,-0.1,0.1]",
                      "[0.1,0.1,1e300]",
                      R"([0.1,"0.1",0.1])"})
    {
        auto extras = std::string(R"("skinScatterRadius":)") + value;
        checkDefaultSurface(importedSurface(extras), extras);
    }

    checkDefaultSurface(importedSurface(R"("eyeIrisRadius":0)"), "no iris");
    checkDefaultSurface(importedSurface(R"("skinSecondRoughnessScale":0)"),
                        "no second highlight");

    auto mixed = importedSurface(R"("surfaceModel":"hair","hairShift":-1)");
    check(mixed.model == SurfaceModel::Hair, "one bad value spoils no other");
    check(near(mixed.hairShift, 0.05f));
};

auto tDetail = test("MaterialExtensions/detailNormalMap") = []
{
    auto detail = importedDetail(R"({"detailNormalTexture":{"index":1,"texCoord":1},
        "detailTiling":24,"detailStrength":0.6})");
    if (!detail)
        return check(false, "detail present");

    check(detail->normalTexture.textureIndex == 1);
    check(detail->normalTexture.texCoord == 1);
    check(!detail->normalTexture.srgb, "a normal map is linear");
    check(near(detail->tiling, 24.f));
    check(near(detail->strength, 0.6f));

    auto defaults = importedDetail(R"({"detailNormalTexture":{"index":0}})");
    if (!defaults)
        return check(false, "detail needs only a texture");

    check(defaults->normalTexture.textureIndex == 0);
    check(defaults->normalTexture.texCoord == 0);
    check(near(defaults->tiling, 1.f));
    check(near(defaults->strength, 1.f));
};

auto tBadDetail = test("MaterialExtensions/badDetailValuesFallBack") = []
{
    for (auto extension: {"{}",
                          R"({"detailTiling":2})",
                          R"({"detailNormalTexture":1})",
                          R"({"detailNormalTexture":{}})",
                          R"({"detailNormalTexture":{"index":-1}})",
                          R"({"detailNormalTexture":{"index":0.5}})",
                          R"({"detailNormalTexture":{"index":2}})"})
        check(!importedDetail(extension), extension);

    for (auto value: {"-1", "1e300", "1e999", R"("2")", "true", "null", "[2]"})
    {
        auto detail = importedDetail(
            std::string(R"({"detailNormalTexture":{"index":0},"detailTiling":)")
            + value + R"(,"detailStrength":)" + value + "}");
        check(detail && near(detail->tiling, 1.f), value);
        check(detail && near(detail->strength, 1.f), value);
    }

    auto flat = importedDetail(R"({"detailNormalTexture":{"index":0},
        "detailTiling":0,"detailStrength":0})");
    check(flat && near(flat->tiling, 1.f), "a tiling of 0 is unusable");
    check(flat && near(flat->strength, 0.f), "a strength of 0 is flat");
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
namespace
{
std::optional<Model> loadExtensionSample(std::string_view fileName)
{
    auto result = importGltf(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / fileName);
    check(result.model.has_value(), result.error);
    if (result.model)
        check(result.model->warnings.empty(), "imports without warnings");
    return result.model;
}

template <typename Checks>
void withMaterial(const Model& model, std::string_view name, Checks&& checks)
{
    if (const auto* material = materialNamed(model, name))
        checks(*material);
    else
        check(false, std::string("material ") + std::string(name));
}
} // namespace

auto tEmissiveStrengthSample = test("MaterialExtensions/EmissiveStrengthTest") = []
{
    auto model = loadExtensionSample("EmissiveStrengthTest.glb");
    if (!model)
        return;

    withMaterial(*model,
                 "Emit1",
                 [](const Material& material)
                 { check(near(material.emissiveStrength, 1.f)); });
    withMaterial(*model,
                 "Emit16",
                 [](const Material& material)
                 {
                     check(near(material.emissiveStrength, 16.f));
                     check(near(material.emissiveFactor, {0.1f, 0.5f, 0.9f}));
                 });
};

auto tUnlitSample = test("MaterialExtensions/UnlitTest") = []
{
    auto model = loadExtensionSample("UnlitTest.glb");
    if (!model)
        return;

    check(model->materials.size() == 2);
    for (const auto& material: model->materials)
        check(material.unlit, material.name);
};

auto tClearcoatSample = test("MaterialExtensions/ClearCoatTest") = []
{
    auto model = loadExtensionSample("ClearCoatTest.glb");
    if (!model)
        return;

    withMaterial(*model,
                 "Simple_Base",
                 [](const Material& material)
                 { check(!material.clearcoat.has_value()); });
    withMaterial(*model,
                 "Simple_Coated",
                 [](const Material& material)
                 {
                     check(material.clearcoat.has_value());
                     if (material.clearcoat)
                     {
                         check(near(material.clearcoat->factor, 1.f));
                         check(near(material.clearcoat->roughnessFactor, 0.03f));
                     }
                 });
    withMaterial(*model,
                 "Partial_Coated",
                 [](const Material& material)
                 {
                     if (material.clearcoat)
                         check(material.clearcoat->texture.textureIndex == 5);
                 });
    withMaterial(*model,
                 "RoughVariations_Coated",
                 [](const Material& material)
                 {
                     if (material.clearcoat)
                         check(material.clearcoat->roughnessTexture.textureIndex
                               == 1);
                 });
    withMaterial(*model,
                 "CoatNorm_Coated",
                 [](const Material& material)
                 {
                     if (material.clearcoat)
                     {
                         check(material.clearcoat->normalTexture.textureIndex == 3);
                         check(material.normalTexture.textureIndex < 0);
                     }
                 });
};

auto tSpecularSample = test("MaterialExtensions/SpecularTest") = []
{
    auto model = loadExtensionSample("SpecularTest.glb");
    if (!model)
        return;

    withMaterial(*model,
                 "M1.1_specFac",
                 [](const Material& material)
                 {
                     check(material.specular.has_value());
                     if (material.specular)
                         check(near(material.specular->factor, 0.f));
                 });
    withMaterial(*model,
                 "M2_SpecTex",
                 [](const Material& material)
                 {
                     if (material.specular)
                     {
                         check(near(material.specular->factor, 1.f));
                         check(material.specular->texture.textureIndex == 1);
                     }
                 });
    withMaterial(*model,
                 "M5.5_yellowFac",
                 [](const Material& material)
                 {
                     if (material.specular)
                         check(near(material.specular->colourFactor, {1, 1, 0}));
                 });
    withMaterial(*model,
                 "M6_yellowTex",
                 [](const Material& material)
                 {
                     if (material.specular)
                     {
                         const auto& texture = material.specular->colourTexture;
                         check(texture.textureIndex == 3);
                         check(texture.srgb);
                     }
                 });
};

auto tTransmissionSample = test("MaterialExtensions/TransmissionTest") = []
{
    auto model = loadExtensionSample("TransmissionTest.glb");
    if (!model)
        return;

    withMaterial(*model,
                 "YellowTrans",
                 [](const Material& material)
                 {
                     check(material.transmission.has_value());
                     if (material.transmission)
                     {
                         check(near(material.transmission->factor, 1.f));
                         check(material.transmission->texture.textureIndex < 0);
                     }
                     check(!material.volume.has_value());
                 });
    withMaterial(*model,
                 "RedTransTexture",
                 [](const Material& material)
                 {
                     if (material.transmission)
                         check(material.transmission->texture.textureIndex == 1);
                 });
};

auto tAttenuationSample = test("MaterialExtensions/AttenuationTest") = []
{
    auto model = loadExtensionSample("AttenuationTest.glb");
    if (!model)
        return;

    withMaterial(
        *model,
        "R2_ThicknessFac_1.5",
        [](const Material& material)
        {
            check(material.volume.has_value());
            if (material.volume)
            {
                check(near(material.volume->thicknessFactor, 1.5f));
                check(near(material.volume->attenuationDistance, 1.f));
                check(near(material.volume->attenuationColour, {0.1f, 0.5f, 0.9f}));
            }
        });
    withMaterial(*model,
                 "R3_ThicknessTex_Mat",
                 [](const Material& material)
                 {
                     if (material.volume)
                         check(material.volume->thicknessTexture.textureIndex == 1);
                 });
};

auto tIorSamples = test("MaterialExtensions/IORTestGrid") = []
{
    auto model = loadExtensionSample("IORTestGrid.glb");
    if (!model)
        return;

    withMaterial(*model,
                 "IOR1.0_Black_R0_M0_T0_S0.25",
                 [](const Material& material)
                 {
                     check(near(material.ior, 1.f));
                     if (material.specular)
                         check(near(material.specular->factor, 0.25f));
                 });
    withMaterial(*model,
                 "IOR1.5_Black_R0_M0_T0_S0.25",
                 [](const Material& material) { check(near(material.ior, 1.5f)); });
    withMaterial(*model,
                 "IOR2.42_Black_R0_M0_T0_S1",
                 [](const Material& material) { check(near(material.ior, 2.42f)); });

    auto roughness = loadExtensionSample("TransmissionRoughnessTest.glb");
    if (!roughness)
        return;

    withMaterial(*roughness,
                 "Mat_IOR_1.76",
                 [](const Material& material)
                 {
                     check(near(material.ior, 1.76f));
                     check(material.transmission.has_value());
                     if (material.volume)
                         check(near(material.volume->thicknessFactor, 0.005f));
                 });
};
#endif
