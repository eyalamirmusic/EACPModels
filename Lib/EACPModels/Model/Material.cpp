#include "Material.h"

#include <algorithm>

namespace EACPModels
{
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
