#include "OrbitControls.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
bool isReframeClick(const Graphics::MouseEvent& event)
{
    return event.button == Graphics::MouseButton::Left && event.clickCount >= 2;
}

bool isPanDrag(const Graphics::MouseEvent& event)
{
    return event.button == Graphics::MouseButton::Middle
           || event.button == Graphics::MouseButton::Right
           || (event.button == Graphics::MouseButton::Left && event.modifiers.shift);
}

bool dragOrbitCamera(OrbitCamera& camera,
                     const Graphics::MouseEvent& event,
                     float viewportHeight,
                     const OrbitLimits& limits)
{
    auto deltaX = event.delta.x * limits.sensitivity;
    auto deltaY = event.delta.y * limits.sensitivity;

    if (isPanDrag(event))
        camera.pan(deltaX, deltaY, std::max(1.f, viewportHeight));
    else if (event.button == Graphics::MouseButton::Left)
        camera.orbit(deltaX, deltaY);
    else
        return false;

    keepWithinLimits(camera, limits);
    return true;
}

float wheelDollyFactor(const Graphics::MouseEvent& event, float sensitivity)
{
    auto step =
        event.preciseScrolling ? event.delta.y * 0.01f : event.delta.y * 0.1f;
    return std::exp(-step * sensitivity);
}

bool wheelOrbitCamera(OrbitCamera& camera,
                      const Graphics::MouseEvent& event,
                      const OrbitLimits& limits)
{
    camera.dolly(wheelDollyFactor(event, limits.sensitivity));
    keepWithinLimits(camera, limits);
    return true;
}

bool magnifyOrbitCamera(OrbitCamera& camera,
                        const Graphics::MouseEvent& event,
                        const OrbitLimits& limits)
{
    if (event.magnifyScale <= 0.f)
        return false;

    camera.dolly(std::pow(1.f / event.magnifyScale, limits.sensitivity));
    keepWithinLimits(camera, limits);
    return true;
}

void keepWithinLimits(OrbitCamera& camera, const OrbitLimits& limits)
{
    if (limits.room)
        camera.keepInside(*limits.room);
}

int digitKeyIndex(std::uint16_t keyCode)
{
    constexpr Array<std::uint16_t, 9> digits {Graphics::KeyCode::Num1,
                                              Graphics::KeyCode::Num2,
                                              Graphics::KeyCode::Num3,
                                              Graphics::KeyCode::Num4,
                                              Graphics::KeyCode::Num5,
                                              Graphics::KeyCode::Num6,
                                              Graphics::KeyCode::Num7,
                                              Graphics::KeyCode::Num8,
                                              Graphics::KeyCode::Num9};

    for (int i = 0; i < static_cast<int>(digits.size()); ++i)
        if (digits[i] == keyCode)
            return i;

    return -1;
}
} // namespace EACPModels::Render
