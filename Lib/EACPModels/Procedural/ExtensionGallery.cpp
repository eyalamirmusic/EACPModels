#include "ExtensionGallery.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
float mix(float from, float to, float t)
{
    return from + (to - from) * t;
}

Material dielectric(const Vec3& colour, float roughness)
{
    auto material = Material {};
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = roughness;
    return material;
}

Material emissiveStrength(float t)
{
    auto material = dielectric({0.04f, 0.04f, 0.04f}, 0.5f);
    material.emissiveFactor = {0.25f, 0.1f, 0.02f};
    material.emissiveStrength = std::exp2(4.f * t);
    return material;
}

Material unlit(float t)
{
    auto brightness = mix(0.2f, 1.f, t);
    auto material =
        dielectric({0.2f * brightness, 0.55f * brightness, 0.95f * brightness}, 1.f);
    material.unlit = true;
    return material;
}

Material darkGloss()
{
    return dielectric({0.1f, 0.12f, 0.15f}, 0.08f);
}

Material ior(float t)
{
    auto material = darkGloss();
    material.ior = mix(1.f, 2.5f, t);
    return material;
}

Material specular(float t)
{
    auto material = darkGloss();
    material.specular.emplace().factor = t;
    return material;
}

Material clearcoat(float t)
{
    auto material = dielectric({0.6f, 0.05f, 0.03f}, 0.6f);
    auto& layer = material.clearcoat.emplace();
    layer.factor = t;
    layer.roughnessFactor = 0.04f;
    return material;
}

Material transmission(float t)
{
    auto material = dielectric({0.75f, 0.9f, 1.f}, 0.05f);
    material.transmission.emplace().factor = t;
    return material;
}

// Light fades to the attenuation colour over 4 down to 1/4 of the units the
// sphere's diameter spans.
Material volume(float t, float diameter)
{
    auto material = dielectric({1.f, 1.f, 1.f}, 0.05f);
    material.transmission.emplace().factor = 1.f;

    auto& layer = material.volume.emplace();
    layer.thicknessFactor = diameter;
    layer.attenuationDistance = 4.f * std::pow(1.f / 16.f, t);
    layer.attenuationColour = {1.f, 0.4f, 0.15f};
    return material;
}

Material sheen(float t)
{
    auto material = dielectric({0.06f, 0.05f, 0.25f}, 0.8f);
    auto& layer = material.sheen.emplace();
    layer.colourFactor = Vec3 {1.f, 0.55f, 0.75f} * t;
    layer.roughnessFactor = 0.45f;
    return material;
}

Material anisotropy(float t)
{
    auto material = dielectric({0.92f, 0.92f, 0.95f}, 0.35f);
    material.metallicFactor = 1.f;
    material.anisotropy.emplace().strength = t;
    return material;
}

Material iridescence(float t)
{
    auto material = dielectric({0.6f, 0.6f, 0.62f}, 0.2f);
    material.metallicFactor = 1.f;
    auto& layer = material.iridescence.emplace();
    layer.factor = t;
    layer.ior = 1.33f;
    layer.thicknessMax = 450.f;
    return material;
}

// A diamond's ior, its colours spread from none up to 15 times a diamond's
// (an Abbe number of 55).
Material dispersion(float t, float diameter)
{
    auto material = dielectric({1.f, 1.f, 1.f}, 0.f);
    material.ior = 2.42f;
    material.transmission.emplace().factor = 1.f;
    material.volume.emplace().thicknessFactor = diameter;
    material.dispersion = t * 15.f * 20.f / 55.f;
    return material;
}

Material diffuseTransmission(float t)
{
    auto material = dielectric({0.25f, 0.6f, 0.35f}, 0.4f);
    auto& layer = material.diffuseTransmission.emplace();
    layer.factor = t;
    layer.colourFactor = {0.45f, 0.95f, 0.55f};
    return material;
}

Material flakes(float t)
{
    auto material = dielectric({0.45f, 0.02f, 0.04f}, 0.5f);
    material.metallicFactor = 0.2f;
    auto& coat = material.clearcoat.emplace();
    coat.factor = 1.f;
    coat.roughnessFactor = 0.03f;

    auto& layer = material.flakes.emplace();
    layer.coverage = 0.6f * t;
    layer.colour = {0.95f, 0.85f, 0.75f};
    layer.roughness = 0.3f;
    layer.density = 120.f;
    return material;
}

void addSphere(Model& model,
               Scene& scene,
               Material material,
               const SphereSettings& sphere,
               const Vec3& position)
{
    auto sphereSettings = sphere;
    sphereSettings.materialIndex = model.materials.size();

    auto mesh = Mesh {};
    mesh.name = material.name;
    mesh.primitives.add(makeUvSphere(sphereSettings));
    mesh.bounds = mesh.primitives[0].bounds;

    auto node = Node {};
    node.name = material.name;
    node.meshIndex = model.meshes.size();
    node.local.translation = position;

    model.bounds.include(mesh.bounds.transformed(Mat4::translation(position)));

    scene.roots.add(model.nodes.size());
    model.materials.add(std::move(material));
    model.meshes.add(std::move(mesh));
    model.nodes.add(std::move(node));
}

Material namedGalleryMaterial(GalleryColumn column, float t, float sphereRadius)
{
    auto material = galleryMaterial(column, t, sphereRadius);
    material.name = eacp::Strings::format("{} {:.2f}", extensionName(column), t);
    return material;
}
} // namespace

GalleryColumn galleryColumn(int index)
{
    return static_cast<GalleryColumn>(std::clamp(index, 0, galleryColumnCount - 1));
}

std::string_view extensionName(GalleryColumn column)
{
    switch (column)
    {
        case GalleryColumn::EmissiveStrength:
            return "KHR_materials_emissive_strength";
        case GalleryColumn::Unlit:
            return "KHR_materials_unlit";
        case GalleryColumn::Ior:
            return "KHR_materials_ior";
        case GalleryColumn::Specular:
            return "KHR_materials_specular";
        case GalleryColumn::Clearcoat:
            return "KHR_materials_clearcoat";
        case GalleryColumn::Transmission:
            return "KHR_materials_transmission";
        case GalleryColumn::Volume:
            return "KHR_materials_volume";
        case GalleryColumn::Sheen:
            return "KHR_materials_sheen";
        case GalleryColumn::Anisotropy:
            return "KHR_materials_anisotropy";
        case GalleryColumn::Iridescence:
            return "KHR_materials_iridescence";
        case GalleryColumn::Dispersion:
            return "KHR_materials_dispersion";
        case GalleryColumn::DiffuseTransmission:
            return "KHR_materials_diffuse_transmission";
        case GalleryColumn::Flakes:
            return "metallic flakes (material extras)";
    }

    return {};
}

std::string_view sweepDescription(GalleryColumn column)
{
    switch (column)
    {
        case GalleryColumn::EmissiveStrength:
            return "strength 1 to 16 on a dim orange emission";
        case GalleryColumn::Unlit:
            return "unlit base colour, dark to bright";
        case GalleryColumn::Ior:
            return "ior 1.0 to 2.5 on dark gloss";
        case GalleryColumn::Specular:
            return "specular factor 0 to 1 on dark gloss";
        case GalleryColumn::Clearcoat:
            return "clearcoat factor 0 to 1 on rough red";
        case GalleryColumn::Transmission:
            return "transmission factor 0 to 1 on pale blue";
        case GalleryColumn::Volume:
            return "attenuation distance 4 to 1/4 diameters, orange";
        case GalleryColumn::Sheen:
            return "pink sheen 0 to 1 on dark blue velvet";
        case GalleryColumn::Anisotropy:
            return "anisotropy strength 0 to 1 on brushed steel";
        case GalleryColumn::Iridescence:
            return "a 450 nm film, factor 0 to 1, on grey metal";
        case GalleryColumn::Dispersion:
            return "diamond, dispersion 0 to 15 times a diamond's";
        case GalleryColumn::DiffuseTransmission:
            return "diffuse transmission 0 to 1 on jade";
        case GalleryColumn::Flakes:
            return "flake coverage 0 to 0.6 under clearcoat, red paint";
    }

    return {};
}

Material galleryMaterial(GalleryColumn column, float t, float sphereRadius)
{
    switch (column)
    {
        case GalleryColumn::EmissiveStrength:
            return emissiveStrength(t);
        case GalleryColumn::Unlit:
            return unlit(t);
        case GalleryColumn::Ior:
            return ior(t);
        case GalleryColumn::Specular:
            return specular(t);
        case GalleryColumn::Clearcoat:
            return clearcoat(t);
        case GalleryColumn::Transmission:
            return transmission(t);
        case GalleryColumn::Volume:
            return volume(t, 2.f * sphereRadius);
        case GalleryColumn::Sheen:
            return sheen(t);
        case GalleryColumn::Anisotropy:
            return anisotropy(t);
        case GalleryColumn::Iridescence:
            return iridescence(t);
        case GalleryColumn::Dispersion:
            return dispersion(t, 2.f * sphereRadius);
        case GalleryColumn::DiffuseTransmission:
            return diffuseTransmission(t);
        case GalleryColumn::Flakes:
            return flakes(t);
    }

    return {};
}

Model makeExtensionGallery(const ExtensionGallerySettings& settings)
{
    auto steps = std::max(settings.steps, 1);

    auto model = Model {};
    auto scene = Scene {};
    scene.name = "ExtensionGallery";

    for (int step = 0; step < steps; ++step)
    {
        for (int columnIndex = 0; columnIndex < galleryColumnCount; ++columnIndex)
        {
            auto column = galleryColumn(columnIndex);
            auto t = gridFactor(step, steps);
            auto position = Vec3 {
                centredOffset(columnIndex, galleryColumnCount, settings.spacing),
                centredOffset(step, steps, settings.spacing),
                0.f};
            addSphere(model,
                      scene,
                      namedGalleryMaterial(column, t, settings.sphere.radius),
                      settings.sphere,
                      position);
        }
    }

    model.scenes.add(std::move(scene));
    model.defaultScene = 0;
    return model;
}

Model makeExtensionSweep(GalleryColumn column,
                         const ExtensionGallerySettings& settings)
{
    auto steps = std::max(settings.steps, 1);

    auto model = Model {};
    auto scene = Scene {};
    scene.name = std::string(extensionName(column));

    for (int step = 0; step < steps; ++step)
    {
        auto t = gridFactor(step, steps);
        auto position =
            Vec3 {centredOffset(step, steps, settings.spacing), 0.f, 0.f};
        addSphere(model,
                  scene,
                  namedGalleryMaterial(column, t, settings.sphere.radius),
                  settings.sphere,
                  position);
    }

    model.scenes.add(std::move(scene));
    model.defaultScene = 0;
    return model;
}
} // namespace EACPModels
