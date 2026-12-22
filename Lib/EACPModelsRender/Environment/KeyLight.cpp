#include "KeyLight.h"

#include "../PbrBinding.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
namespace
{
// Exact for the small angles a light is held through, where acos is not.
float angleBetween(const Vec3& a, const Vec3& b)
{
    return 2.f * std::asin(std::clamp(length(a - b) * 0.5f, 0.f, 1.f));
}

int firstDirectionalLight(const Vector<PunctualLight>& lights)
{
    for (int i = 0; i < lights.size(); ++i)
        if (lights[i].type == LightType::Directional)
            return i;

    return -1;
}
} // namespace

KeyLight::KeyLight(const KeyLightSettings& settingsToUse)
    : settings(settingsToUse)
{
}

void KeyLight::follow(const Blocks::AtmosphereLight& light)
{
    // Moving a dark light shows nowhere, so the next one starts out exact.
    auto isDark = light.intensity <= 0.f;

    if (isDark || !held || angleBetween(*held, light.toward) > settings.holdAngle)
        held = light.toward;

    toward = *held;
}

void KeyLight::apply(GpuModel& model, const Blocks::AtmosphereLight& light)
{
    follow(light);

    auto index = firstDirectionalLight(model.lights);
    auto wanted = index >= 0 ? model.lights[index] : PunctualLight {};
    wanted.type = LightType::Directional;
    wanted.direction = -toward;
    wanted.colour = light.colour;
    wanted.intensity = light.intensity * settings.intensity;

    if (index >= 0)
    {
        const auto& current = model.lights[index];

        if (current.direction == wanted.direction && current.colour == wanted.colour
            && current.intensity == wanted.intensity)
            return;
    }

    auto lights = model.lights;

    if (index >= 0)
        lights[index] = wanted;
    else
        lights.add(wanted);

    replaceLights(model, lights);
}

const Vec3& KeyLight::getToward() const
{
    return toward;
}
} // namespace EACPModels::Render
