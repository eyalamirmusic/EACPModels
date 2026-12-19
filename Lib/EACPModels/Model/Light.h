#pragma once

#include "../Common.h"

#include <numbers>
#include <optional>
#include <string>
#include <string_view>

namespace EACPModels
{
enum class LightType
{
    Directional,
    Point,
    Spot,
    // A one-sided rectangle emitting along its node's local -Z, width along
    // local +X and height along +Y: KHR_lights_punctual has no area lights,
    // so a point or spot light whose extras carry areaLightProperties.
    Rect
};

constexpr std::string_view lightTypeName(LightType type)
{
    switch (type)
    {
        case LightType::Directional:
            return "directional";
        case LightType::Point:
            return "point";
        case LightType::Spot:
            return "spot";
        case LightType::Rect:
            return "rect";
    }

    return "light";
}

// The KHR_lights_punctual light's extras (Blender writes them from the light
// data's custom properties): areaWidth and areaHeight, both above 0, make the
// light a LightType::Rect of that size in its node's units; lightSize is the
// diameter of a spot or point light's emitter, which softens its shadow.
namespace AreaLightProperties
{
inline constexpr auto width = "areaWidth";
inline constexpr auto height = "areaHeight";
inline constexpr auto size = "lightSize";
} // namespace AreaLightProperties

struct Light
{
    std::string name;
    LightType type = LightType::Point;
    Vec3 colour {1, 1, 1};
    // Candela for point, spot and rect lights (a rect's intensity along its
    // axis, spread over its area), lux for directional ones.
    float intensity = 1;
    std::optional<float> range;
    float innerConeAngle = 0;
    float outerConeAngle = std::numbers::pi_v<float> / 4;

    // A rect light's size; 0 for the other kinds.
    float width = 0;
    float height = 0;

    // The emitter's diameter, for soft shadows; 0 is a point.
    float size = 0;
};
} // namespace EACPModels
