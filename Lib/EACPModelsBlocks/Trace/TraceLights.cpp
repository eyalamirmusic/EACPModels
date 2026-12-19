#include "TraceLights.h"

#include "../Program/VectorPacking.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
float kindOf(LightType type)
{
    switch (type)
    {
        case LightType::Directional:
            return 0.f;
        case LightType::Point:
            return 1.f;
        case LightType::Spot:
            return 2.f;
        case LightType::Rect:
            return 3.f;
    }

    return 1.f;
}

float emitterSize(const PunctualLight& light)
{
    if (light.type == LightType::Directional && light.size <= 0.f)
        return sunAngularDiameter;

    return std::max(light.size, 0.f);
}

bool tracesShadow(const PunctualLight& light)
{
    return light.castsShadows || light.type == LightType::Rect;
}
} // namespace

Vector<Vec4> traceLightRecords(Span<const PunctualLight> lights)
{
    auto records = Vector<Vec4> {};

    for (const auto& light: lights)
    {
        auto cone = spotConeFactors(light);
        records.add(withW(light.position, kindOf(light.type)));
        records.add(withW(normalize(light.direction), emitterSize(light)));
        records.add(withW(light.halfWidth, light.range));
        records.add(withW(light.halfHeight, cone.scale));
        records.add(withW(light.colour * light.intensity, cone.offset));
    }

    if (records.empty())
        for (int i = 0; i < traceLightRecordCount; ++i)
            records.add(Vec4 {});

    return records;
}

Array<int, maxTracedShadowLights>
    chooseTracedShadowLights(Span<const PunctualLight> lights)
{
    auto chosen = Array<int, maxTracedShadowLights> {};
    chosen.fill(-1);
    auto used = 0;
    auto choose = [&](bool rectLights)
    {
        for (int i = 0; i < lights.size() && used < maxTracedShadowLights; ++i)
            if (tracesShadow(lights[i])
                && (lights[i].type == LightType::Rect) == rectLights)
                chosen[used++] = i;
    };

    choose(true);
    choose(false);
    return chosen;
}
} // namespace EACPModels::Blocks
