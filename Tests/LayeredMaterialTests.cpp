#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModels/Lighting/BurleyDiffusion.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto pi = std::numbers::pi_v<float>;

constexpr auto layeredExtensionNames =
    R"("KHR_materials_sheen","KHR_materials_anisotropy",
       "KHR_materials_iridescence","KHR_materials_dispersion",
       "KHR_materials_diffuse_transmission","KHR_materials_transmission",
       "KHR_materials_volume","EACP_materials_height")";

// The materials, used and required, over three textures of one image.
std::string layeredDocument(std::string_view materials)
{
    auto json = std::string(R"({"asset":{"version":"2.0"},"extensionsUsed":[)");
    json += layeredExtensionNames;
    json += R"(],"extensionsRequired":[)";
    json += layeredExtensionNames;
    json += R"(],"materials":[)";
    json += materials;
    json += R"(],"textures":[{"source":0},{"source":0},{"source":0}],)";
    json += R"("images":[{"uri":")";
    json += onePixelPng;
    return json + R"("}]})";
}

std::optional<Material> importMaterial(std::string_view material)
{
    auto model = importDocument(layeredDocument(material));
    if (!model || model->materials.size() != 1)
        return {};
    return model->materials[0];
}
} // namespace

auto tSheen = test("LayeredMaterials/sheenFactorsAndTextures") = []
{
    auto material = importMaterial(R"({"extensions":{"KHR_materials_sheen":{
        "sheenColorFactor":[0.9,0.5,0.25],
        "sheenColorTexture":{"index":1},
        "sheenRoughnessFactor":0.4,
        "sheenRoughnessTexture":{"index":2,"texCoord":1}}}})");
    if (!material)
        return;

    check(material->sheen.has_value());
    if (const auto& sheen = material->sheen)
    {
        check(near(sheen->colourFactor, {0.9f, 0.5f, 0.25f}));
        check(sheen->colourTexture.textureIndex == 1);
        check(sheen->colourTexture.srgb, "sheen colour is sRGB");
        check(near(sheen->roughnessFactor, 0.4f));
        check(sheen->roughnessTexture.textureIndex == 2);
        check(sheen->roughnessTexture.texCoord == 1);
        check(!sheen->roughnessTexture.srgb);
    }
};

auto tSheenDefaults = test("LayeredMaterials/sheenDefaultsToNone") = []
{
    auto material = importMaterial(R"({"extensions":{"KHR_materials_sheen":{}}})");
    if (!material || !material->sheen)
        return check(false, "sheen present");

    check(near(material->sheen->colourFactor, {0.f, 0.f, 0.f}));
    check(near(material->sheen->roughnessFactor, 0.f));
};

auto tAnisotropy = test("LayeredMaterials/anisotropyStrengthRotationTexture") = []
{
    auto material = importMaterial(R"({"extensions":{"KHR_materials_anisotropy":{
        "anisotropyStrength":0.7,"anisotropyRotation":1.25,
        "anisotropyTexture":{"index":0}}}})");
    if (!material || !material->anisotropy)
        return check(false, "anisotropy present");

    check(near(material->anisotropy->strength, 0.7f));
    check(near(material->anisotropy->rotation, 1.25f));
    check(material->anisotropy->texture.textureIndex == 0);
    check(!material->anisotropy->texture.srgb);
};

auto tIridescence = test("LayeredMaterials/iridescenceFilm") = []
{
    auto material = importMaterial(R"({"extensions":{"KHR_materials_iridescence":{
        "iridescenceFactor":0.8,"iridescenceTexture":{"index":0},
        "iridescenceIor":1.45,
        "iridescenceThicknessMinimum":150,"iridescenceThicknessMaximum":650,
        "iridescenceThicknessTexture":{"index":2}}}})");
    if (!material || !material->iridescence)
        return check(false, "iridescence present");

    const auto& film = *material->iridescence;
    check(near(film.factor, 0.8f));
    check(film.texture.textureIndex == 0);
    check(near(film.ior, 1.45f));
    check(near(film.thicknessMin, 150.f));
    check(near(film.thicknessMax, 650.f));
    check(film.thicknessTexture.textureIndex == 2);
};

auto tIridescenceDefaults = test("LayeredMaterials/iridescenceSpecDefaults") = []
{
    auto material =
        importMaterial(R"({"extensions":{"KHR_materials_iridescence":{}}})");
    if (!material || !material->iridescence)
        return check(false, "iridescence present");

    check(near(material->iridescence->factor, 0.f));
    check(near(material->iridescence->ior, 1.3f));
    check(near(material->iridescence->thicknessMin, 100.f));
    check(near(material->iridescence->thicknessMax, 400.f));
};

auto tDispersion = test("LayeredMaterials/dispersionOnAVolume") = []
{
    auto material = importMaterial(R"({"extensions":{
        "KHR_materials_transmission":{"transmissionFactor":1},
        "KHR_materials_volume":{"thicknessFactor":0.5},
        "KHR_materials_dispersion":{"dispersion":0.36}}})");
    if (!material)
        return;

    check(near(material->dispersion, 0.36f));
    check(material->volume.has_value());

    auto plain = importMaterial(R"({"name":"Plain"})");
    if (plain)
        check(near(plain->dispersion, 0.f));
};

auto tDiffuseTransmission =
    test("LayeredMaterials/diffuseTransmissionFactorAndColour") = []
{
    auto material =
        importMaterial(R"({"extensions":{"KHR_materials_diffuse_transmission":{
        "diffuseTransmissionFactor":0.6,
        "diffuseTransmissionTexture":{"index":0},
        "diffuseTransmissionColorFactor":[0.2,0.9,0.4],
        "diffuseTransmissionColorTexture":{"index":1}}}})");
    if (!material || !material->diffuseTransmission)
        return check(false, "diffuse transmission present");

    const auto& layer = *material->diffuseTransmission;
    check(near(layer.factor, 0.6f));
    check(layer.texture.textureIndex == 0);
    check(!layer.texture.srgb);
    check(near(layer.colourFactor, {0.2f, 0.9f, 0.4f}));
    check(layer.colourTexture.textureIndex == 1);
    check(layer.colourTexture.srgb, "the colour is sRGB");
};

auto tAbsent = test("LayeredMaterials/absentWithoutExtensions") = []
{
    auto material = importMaterial(R"({"name":"Plain"})");
    if (!material)
        return;

    check(!material->sheen && !material->anisotropy && !material->iridescence);
    check(!material->diffuseTransmission && !material->flakes);
    check(!material->height);
};

auto tHeight = test("LayeredMaterials/heightTextureAndScale") = []
{
    auto material = importMaterial(R"({"extensions":{"EACP_materials_height":{
        "heightTexture":{"index":2},"heightScale":0.002}}})");
    if (!material || !material->height)
        return check(false, "height present");

    check(material->height->texture.textureIndex == 2);
    check(material->height->texture.texCoord == 0);
    check(!material->height->texture.srgb);
    check(near(material->height->scale, 0.002f));
};

auto tHeightTexCoord = test("LayeredMaterials/heightHonoursTexCoord") = []
{
    auto material = importMaterial(R"({"extensions":{"EACP_materials_height":{
        "heightTexture":{"index":1,"texCoord":1},"heightScale":0.5}}})");
    if (!material || !material->height)
        return check(false, "height present");

    check(material->height->texture.textureIndex == 1);
    check(material->height->texture.texCoord == 1);
};

auto tHeightInvalid = test("LayeredMaterials/heightNeedsTextureAndScale") = []
{
    for (auto extension: {R"({"heightTexture":{"index":0}})",
                          R"({"heightTexture":{"index":0},"heightScale":0})",
                          R"({"heightTexture":{"index":7},"heightScale":1})",
                          R"({"heightTexture":{"index":-1},"heightScale":1})",
                          R"({"heightScale":1})",
                          R"({"heightTexture":[],"heightScale":1})"})
    {
        auto material =
            importMaterial(std::string(R"({"extensions":{"EACP_materials_height":)")
                           + extension + "}}");
        if (material)
            check(!material->height.has_value(), extension);
    }
};

auto tFlakes = test("LayeredMaterials/flakesFromMaterialExtras") = []
{
    auto material = importMaterial(R"({"extras":{
        "flakeCoverage":0.4,"flakeColour":[0.9,0.8,0.7],
        "flakeRoughness":0.25,"flakeDensity":250}})");
    if (!material || !material->flakes)
        return check(false, "flakes present");

    check(near(material->flakes->coverage, 0.4f));
    check(near(material->flakes->colour, {0.9f, 0.8f, 0.7f}));
    check(near(material->flakes->roughness, 0.25f));
    check(near(material->flakes->density, 250.f));

    auto none = importMaterial(R"({"extras":{"flakeCoverage":0}})");
    if (none)
        check(!none->flakes.has_value(), "no coverage, no flakes");

    auto defaults = flakeLayerFrom(parseExtras(R"({"flakeCoverage":2})"));
    check(defaults.has_value());
    if (defaults)
    {
        check(near(defaults->coverage, 1.f), "coverage is clamped");
        check(near(defaults->colour, {1.f, 1.f, 1.f}));
    }
};

namespace
{
std::string lightDocument(std::string_view lights)
{
    auto json = std::string(
        R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_lights_punctual"],)");
    json += R"("extensions":{"KHR_lights_punctual":{"lights":[)";
    json += lights;
    json += R"(]}},"nodes":[{"extensions":{"KHR_lights_punctual":{"light":0}},)";
    json += R"("translation":[0,2,0],"scale":[2,1,1]}],)";
    return json + R"("scenes":[{"nodes":[0]}],"scene":0})";
}
} // namespace

auto tRectLight = test("AreaLights/rectLightFromLightExtras") = []
{
    auto model = importDocument(lightDocument(R"({"type":"point","intensity":30,
        "extras":{"areaWidth":1.5,"areaHeight":0.5}})"));
    if (!model || model->lights.size() != 1)
        return;

    const auto& light = model->lights[0];
    check(light.type == LightType::Rect);
    check(near(light.width, 1.5f) && near(light.height, 0.5f));
    check(lightTypeName(light.type) == "rect");

    auto placed = gatherSceneLights(*model);
    check(placed.size() == 1);
    if (placed.size() != 1)
        return;

    check(placed[0].type == LightType::Rect);
    check(!placed[0].castsShadows, "rect lights cast no shadow map");
    check(near(placed[0].halfWidth, {1.5f, 0.f, 0.f}), "scaled by the node");
    check(near(placed[0].halfHeight, {0.f, 0.25f, 0.f}));
    check(near(placed[0].direction, {0.f, 0.f, -1.f}));
};

auto tLightSize = test("AreaLights/lightSizeSoftensASpot") = []
{
    auto model = importDocument(lightDocument(R"({"type":"spot","intensity":30,
        "spot":{"outerConeAngle":0.6},"extras":{"lightSize":0.3}})"));
    if (!model || model->lights.size() != 1)
        return;

    check(model->lights[0].type == LightType::Spot);
    check(near(model->lights[0].size, 0.3f));

    auto placed = gatherSceneLights(*model);
    if (placed.size() == 1)
    {
        check(near(placed[0].size, 0.3f));
        check(placed[0].castsShadows);
    }

    auto plain = importDocument(lightDocument(R"({"type":"spot"})"));
    if (plain && plain->lights.size() == 1)
    {
        check(plain->lights[0].type == LightType::Spot);
        check(near(plain->lights[0].size, 0.f));
    }
};

auto tNodeRectLight = test("AreaLights/rectLightFromNodeExtras") = []
{
    auto json = std::string(R"({"asset":{"version":"2.0"},"nodes":[
        {"translation":[0,3,0],"extras":{"eacpRectLight":{"width":2,"height":0.5,
            "color":[1,0.8,0.6],"intensity":40},"castsShadows":true}},
        {"translation":[1,0,0],"extras":{"eacpRectLight":{"width":0,"height":1}}}],
        "scenes":[{"nodes":[0,1]}],"scene":0})");
    auto model = importDocument(json);
    if (!model)
        return;

    auto lights = gatherSceneLights(*model);
    check(lights.size() == 1, "a rect with no area is no light");
    if (lights.size() != 1)
        return;

    const auto& light = lights[0];
    check(light.type == LightType::Rect);
    check(near(light.position, {0.f, 3.f, 0.f}));
    check(near(light.direction, {0.f, 0.f, -1.f}));
    check(near(light.colour, {1.f, 0.8f, 0.6f}));
    check(near(light.intensity, 40.f), "40 nits over one square metre");
    check(near(light.halfWidth, {1.f, 0.f, 0.f}));
    check(near(light.halfHeight, {0.f, 0.25f, 0.f}));
    check(!light.castsShadows);
};

auto tShadowRadius = test("AreaLights/shadowRadiusFromNodeExtras") = []
{
    auto json = std::string(R"({"asset":{"version":"2.0"},
        "extensionsUsed":["KHR_lights_punctual"],
        "extensions":{"KHR_lights_punctual":{"lights":[{"type":"spot"}]}},
        "nodes":[{"extensions":{"KHR_lights_punctual":{"light":0}},
            "extras":{"castsShadows":true,"shadowRadius":0.15}}],
        "scenes":[{"nodes":[0]}],"scene":0})");
    auto model = importDocument(json);
    if (!model)
        return;

    auto lights = gatherSceneLights(*model);
    check(lights.size() == 1);
    if (lights.size() == 1)
    {
        check(near(lights[0].size, 0.3f), "the diameter");
        check(lights[0].castsShadows);
    }
};

auto tRectCorners = test("AreaLights/cornersWindAroundTheLight") = []
{
    auto light = makeRectLight({0.f, 2.f, 0.f}, {0.f, 0.f, 0.f}, 2.f, 1.f);
    check(light.type == LightType::Rect);
    check(near(length(light.halfWidth), 1.f));
    check(near(length(light.halfHeight), 0.5f));

    auto corners = rectLightCorners(light);
    auto facing = cross(corners[1] - corners[0], corners[3] - corners[0]);
    check(dot(normalize(facing), light.direction) > 0.999f,
          "the corners' normal is the way the light shines");
};

namespace
{
// The share of a white Lambertian surface's hemisphere a rect light covers,
// integrated over its area: (1 / pi) * integral of cos cos' / r^2 dA.
float lambertFormFactor(const Vec3& position,
                        const Vec3& normal,
                        const PunctualLight& light)
{
    constexpr auto steps = 128;
    auto sum = 0.f;
    auto area = 4.f * length(light.halfWidth) * length(light.halfHeight);

    for (int y = 0; y < steps; ++y)
        for (int x = 0; x < steps; ++x)
        {
            auto u = (static_cast<float>(x) + 0.5f) / steps * 2.f - 1.f;
            auto v = (static_cast<float>(y) + 0.5f) / steps * 2.f - 1.f;
            auto point = light.position + light.halfWidth * u + light.halfHeight * v;
            auto toLight = point - position;
            auto distanceSquared = dot(toLight, toLight);
            auto l = toLight * (1.f / std::sqrt(distanceSquared));
            auto cosSurface = std::max(dot(normal, l), 0.f);
            auto cosLight = std::max(dot(light.direction, l * -1.f), 0.f);
            sum += cosSurface * cosLight / distanceSquared;
        }

    return sum * area / (steps * steps) / pi;
}

// The GGX BRDF (white, F = 1) times the cosine, integrated over a rect
// light's area as seen from `position`.
float ggxOverRect(const Vec3& position,
                  const Vec3& normal,
                  const Vec3& view,
                  float roughness,
                  const PunctualLight& light)
{
    constexpr auto steps = 256;
    auto sum = 0.f;
    auto area = 4.f * length(light.halfWidth) * length(light.halfHeight);
    auto nDotV = dot(normal, view);

    for (int y = 0; y < steps; ++y)
        for (int x = 0; x < steps; ++x)
        {
            auto u = (static_cast<float>(x) + 0.5f) / steps * 2.f - 1.f;
            auto v = (static_cast<float>(y) + 0.5f) / steps * 2.f - 1.f;
            auto point = light.position + light.halfWidth * u + light.halfHeight * v;
            auto toLight = point - position;
            auto distanceSquared = dot(toLight, toLight);
            auto l = toLight * (1.f / std::sqrt(distanceSquared));
            auto nDotL = dot(normal, l);
            auto cosLight = dot(light.direction, l * -1.f);
            if (nDotL <= 0.f || cosLight <= 0.f)
                continue;

            auto h = normalize(l + view);
            auto brdf = ggxDistribution(dot(normal, h), roughness)
                        * smithGgxCorrelatedVisibility(nDotV, nDotL, roughness);
            sum += brdf * nDotL * cosLight / distanceSquared;
        }

    return sum * area / (steps * steps);
}
} // namespace

auto tLtcDiffuse = test("AreaLights/ltcDiffuseMatchesTheFormFactor") = []
{
    auto light = makeRectLight({0.3f, 1.f, 0.2f}, {0.3f, 0.f, 0.2f}, 1.2f, 0.8f);
    auto position = Vec3 {};
    auto normal = Vec3 {0.f, 1.f, 0.f};
    auto view = normalize(Vec3 {0.4f, 1.f, 0.f});
    auto identity = Vec4 {1.f, 0.f, 0.f, 1.f};

    auto ltc = ltcPolygonIntegral(
        normal, view, position, rectLightCorners(light), identity);
    auto reference = lambertFormFactor(position, normal, light);
    check(reference > 0.05f);
    check(near(ltc, reference, reference * 0.02f), "within 2%");

    auto behind = makeRectLight({0.f, 1.f, 0.f}, {0.f, 2.f, 0.f}, 1.f, 1.f);
    check(ltcPolygonIntegral(
              normal, view, position, rectLightCorners(behind), identity)
              == 0.f,
          "a light facing away lights nothing");

    auto huge = makeRectLight({0.f, 0.01f, 0.f}, {0.f, 0.f, 0.f}, 1000.f, 1000.f);
    check(near(ltcPolygonIntegral(
                   normal, view, position, rectLightCorners(huge), identity),
               1.f,
               0.01f),
          "a light over the whole hemisphere integrates to 1");
};

auto tLtcSpecular = test("AreaLights/ltcSpecularMatchesGgxOverTheRect") = []
{
    auto light = makeRectLight({-0.6f, 1.5f, 0.f}, {0.f, 0.f, 0.f}, 1.f, 1.f);
    auto position = Vec3 {};
    auto normal = Vec3 {0.f, 1.f, 0.f};
    auto view = normalize(Vec3 {0.6f, 1.f, 0.f});

    for (auto roughness: {0.35f, 0.6f})
    {
        auto fit = ltcFitAt(roughness, dot(normal, view));
        auto ltc = fit.magnitude.x
                   * ltcPolygonIntegral(
                       normal, view, position, rectLightCorners(light), fit.inverse);
        auto reference = ggxOverRect(position, normal, view, roughness, light);
        check(reference > 0.01f);
        check(near(ltc, reference, reference * 0.15f),
              std::to_string(ltc) + " against " + std::to_string(reference));
    }
};

auto tLtcTables = test("AreaLights/tablesStartAtTheIdentity") = []
{
    auto smooth = ltcFitAt(0.f, 1.f);
    check(near(smooth.inverse.x, 1.f, 1e-3f) && near(smooth.inverse.y, 0.f, 1e-3f));
    check(near(smooth.magnitude.x, 1.f, 0.02f), "a mirror reflects all");

    const auto& records = shadingTableRecords();
    check(records.size() == ShadingTables::recordCount * 4);
    check(records[0] == ltcInverseMatrices[0]);
    auto magnitude = ShadingTables::magnitudes * 4;
    check(records[magnitude] == ltcMagnitudes[0]);
};

auto tSheenAlbedo = test("Sheen/albedoIsAShareOfTheLight") = []
{
    for (auto roughness: {0.1f, 0.5f, 1.f})
        for (auto cosine: {0.1f, 0.5f, 1.f})
        {
            auto albedo = sheenDirectionalAlbedo(cosine, roughness);
            check(albedo > 0.f && albedo < 1.f);
        }

    check(sheenDirectionalAlbedo(0.1f, 0.5f) > sheenDirectionalAlbedo(1.f, 0.5f),
          "sheen grows towards grazing");
    check(charlieDistribution(0.f, 0.5f) > charlieDistribution(1.f, 0.5f),
          "Charlie peaks at grazing half vectors");

    const auto& records = shadingTableRecords();
    auto texel = 10 * ltcTableSize + 32;
    auto stored = records[(ShadingTables::magnitudes + texel) * 4 + 2];
    auto roughness = 32.f / (ltcTableSize - 1);
    auto sinParameter = 10.f / (ltcTableSize - 1);
    auto direct =
        sheenDirectionalAlbedo(1.f - sinParameter * sinParameter, roughness, 256);
    check(near(stored, direct, 1e-4f));
};

// Blocks::SkinProfile's defaults, which this library cannot include.
constexpr auto wrapSkinRadius = Vec3 {0.00367f, 0.00137f, 0.00068f};
constexpr auto wrapSkinAlbedo = Vec3 {0.44f, 0.22f, 0.13f};

float wrapCosine(int step, int steps)
{
    return static_cast<float>(step) * 2.f / static_cast<float>(steps) - 1.f;
}

// The same light the long way: over the whole sphere about the point, patch by
// patch, with no closed form for a ring.
float wrappedLightByPatches(float nDotL, float scaledCurvature)
{
    constexpr auto polarSteps = 2000;
    constexpr auto aroundSteps = 200;
    auto sine = std::sqrt(1.f - nDotL * nDotL);
    auto light = 0.0;
    auto total = 0.0;

    for (int polar = 0; polar < polarSteps; ++polar)
    {
        auto angle = (static_cast<float>(polar) + 0.5f) * pi / polarSteps;
        auto chord = 2.f * std::sin(angle * 0.5f);
        auto weight = burleyDiffusion(chord, scaledCurvature) * std::sin(angle);

        for (int around = 0; around < aroundSteps; ++around)
        {
            auto turn = (static_cast<float>(around) + 0.5f) * 2.f * pi / aroundSteps;
            auto cosine =
                nDotL * std::cos(angle) + sine * std::sin(angle) * std::cos(turn);
            light += weight * std::max(cosine, 0.f);
            total += weight;
        }
    }

    return static_cast<float>(light / total);
}

auto tSkinWrapFlat = test("SkinWrap/flatSkinIsLambert") = []
{
    for (int step = 0; step <= 200; ++step)
    {
        auto cosine = wrapCosine(step, 200);
        check(near(skinWrapAt(cosine, 0.f), std::max(cosine, 0.f), 1e-5f));
        check(near(skinWrappedLight(cosine, 0.f), std::max(cosine, 0.f), 1e-5f));
        check(near(skinWrappedLight(cosine, 1e-4f), std::max(cosine, 0.f), 0.01f));
    }
};

auto tSkinWrapReference = test("SkinWrap/matchesTheIntegralOverTheSphere") = []
{
    for (auto curvature: {0.1f, 0.4f, 1.f})
        for (auto cosine: {-0.5f, 0.f, 0.3f, 1.f})
        {
            auto patches = wrappedLightByPatches(cosine, curvature);
            auto rings = skinWrappedLight(cosine, curvature);
            check(near(rings, patches, 1e-3f),
                  std::to_string(rings) + " against " + std::to_string(patches));
        }
};

auto tSkinWrapCurvature = test("SkinWrap/lightWrapsFurtherAsCurvatureGrows") = []
{
    for (auto cosine: {-0.3f, -0.1f, 0.f})
    {
        auto previous = skinWrapAt(cosine, 0.f);

        for (auto curvature: {0.05f, 0.1f, 0.2f, 0.4f, 0.7f, 1.f})
        {
            auto light = skinWrapAt(cosine, curvature);
            check(light > previous);
            previous = light;
        }
    }
};

auto tSkinWrapRed = test("SkinWrap/redWrapsFurtherThanBlue") = []
{
    auto lightAt = [](int channel, float cosine, float radius)
    {
        auto shape =
            burleyShapeDistance(wrapSkinRadius[channel], wrapSkinAlbedo[channel]);
        return skinWrapAt(cosine, shape / radius);
    };

    for (auto radius: {0.004f, 0.01f, 0.03f})
        for (auto cosine: {-0.05f, 0.f})
        {
            auto red = lightAt(0, cosine, radius);
            auto green = lightAt(1, cosine, radius);
            auto blue = lightAt(2, cosine, radius);
            check(red > green && green > blue);
        }
};

auto tSkinWrapEnergy = test("SkinWrap/noLightIsGainedOrLost") = []
{
    constexpr auto steps = 2000;

    for (auto curvature: {0.f, 0.01f, 0.05f, 0.15f, 0.4f, 0.8f, 1.f})
    {
        auto total = 0.f;

        for (int step = 0; step < steps; ++step)
            total +=
                skinWrapAt((static_cast<float>(step) + 0.5f) * 2.f / steps - 1.f,
                           curvature)
                * 2.f / steps;

        check(near(total, 0.5f, 0.5f * 0.02f), std::to_string(total));
    }
};

auto tSkinWrapOrder = test("SkinWrap/brightensTowardsTheLight") = []
{
    for (int row = 0; row <= 40; ++row)
    {
        auto curvature = static_cast<float>(row) / 32.f;
        auto previous = 0.f;

        for (int step = 0; step <= 200; ++step)
        {
            auto light = skinWrapAt(wrapCosine(step, 200), curvature);
            check(std::isfinite(light) && light >= 0.f && light <= 1.f);
            check(light >= previous - 1e-6f);
            previous = light;
        }
    }
};

auto tSkinWrapError = test("SkinWrap/tableStaysNearTheIntegral") = []
{
    auto worst = 0.f;

    for (int row = 0; row <= 50; ++row)
        for (int step = 0; step <= 130; ++step)
        {
            auto height = static_cast<float>(row) / 50.f;
            auto cosine = wrapCosine(step, 130);
            auto exact = skinWrappedLight(cosine, height * height, 512);
            auto stored = skinWrapAt(cosine, height * height);
            worst = std::max(worst, std::abs(stored - exact));
        }

    check(worst < skinWrapTableError, std::to_string(worst));
};

auto tSoftShadow = test("SoftShadows/penumbraWidensWithTheGap") = []
{
    auto range = ShadowDepthRange {.nearPlane = 0.1f, .farPlane = 20.f};

    for (auto distance: {0.2f, 1.f, 7.5f, 19.f})
        check(near(shadowDepthDistance(pointShadowDepth(distance, range), range),
                   distance,
                   distance * 1e-4f));

    check(softShadowPenumbra(4.f, 4.f, 0.5f) == 0.f, "contact is sharp");
    check(near(softShadowPenumbra(4.f, 2.f, 0.5f), 0.5f));
    check(softShadowPenumbra(4.f, 1.f, 0.5f) > softShadowPenumbra(4.f, 2.f, 0.5f));
    check(softShadowPenumbra(4.f, 2.f, 0.f) == 0.f, "a point light is sharp");

    auto uv = softShadowPenumbraUv(4.f, 2.f, 0.5f, 2.f / 512.f, 512.f);
    check(near(uv, 0.5f / 8.f), "the map is 8 units wide at the receiver");
};
