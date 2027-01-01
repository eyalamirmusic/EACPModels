#include "Material.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
bool isUsableLength(float value)
{
    return std::isfinite(value) && value >= 0.f;
}

std::optional<float> usableLength(const Extras& extras, std::string_view key)
{
    auto number = extras.getNumber(key);
    if (!number || !isUsableLength(static_cast<float>(*number)))
        return {};
    return static_cast<float>(*number);
}

std::optional<Vec3> scatterRadiusFrom(const Extras& extras)
{
    if (auto radius = usableLength(extras, SurfaceProperties::skinScatterRadius))
        return Vec3 {*radius, *radius, *radius};

    auto radii = extras.getVec3(SurfaceProperties::skinScatterRadius);
    if (!radii || !isUsableLength(radii->x) || !isUsableLength(radii->y)
        || !isUsableLength(radii->z))
        return {};
    return radii;
}

SurfaceModel surfaceModelFrom(const Extras& extras)
{
    auto name = extras.getString(SurfaceProperties::model);
    if (name == "skin")
        return SurfaceModel::Skin;
    if (name == "eye")
        return SurfaceModel::Eye;
    if (name == "hair")
        return SurfaceModel::Hair;
    return SurfaceModel::Standard;
}
} // namespace

SurfaceSettings surfaceSettingsFrom(const Extras& extras)
{
    auto result = SurfaceSettings {};
    result.model = surfaceModelFrom(extras);

    if (auto radius = scatterRadiusFrom(extras))
        result.skinScatterRadius = *radius;

    if (auto scale =
            usableLength(extras, SurfaceProperties::skinSecondRoughnessScale);
        scale && *scale > 0.f)
        result.skinSecondRoughnessScale = std::min(*scale, 4.f);

    if (auto radius = usableLength(extras, SurfaceProperties::eyeIrisRadius);
        radius && *radius > 0.f)
        result.eyeIrisRadius = *radius;

    if (auto shift = usableLength(extras, SurfaceProperties::hairShift))
        result.hairShift = *shift;

    if (extras.getString(SurfaceProperties::hairAlpha) == "hashed")
        result.hairAlpha = HairAlpha::Hashed;

    return result;
}

const TextureSlot& tangentMapSlot(const Material& material)
{
    if (material.normalTexture.textureIndex < 0 && material.detail)
        return material.detail->normalTexture;
    return material.normalTexture;
}

std::optional<FlakeLayer> flakeLayerFrom(const Extras& extras)
{
    auto coverage = extras.getNumber(FlakeProperties::coverage);
    if (!coverage || *coverage <= 0.0)
        return {};

    auto layer = FlakeLayer {};
    layer.coverage = std::clamp(static_cast<float>(*coverage), 0.f, 1.f);

    if (auto colour = extras.getVec3(FlakeProperties::colour))
        layer.colour = *colour;

    if (auto roughness = extras.getNumber(FlakeProperties::roughness))
        layer.roughness = std::clamp(static_cast<float>(*roughness), 0.f, 1.f);

    if (auto density = extras.getNumber(FlakeProperties::density);
        density && *density > 0.0)
        layer.density = static_cast<float>(*density);

    return layer;
}
} // namespace EACPModels
