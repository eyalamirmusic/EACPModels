#include "Flight.h"

namespace SunkenTempleDemo
{
namespace
{
struct FlightKey
{
    float seconds;
    Vec3 position;
    Vec3 target;
    float lens;
};

// SunkenTemple --check-flight measures how close this comes to the stone. The
// water's level is 0 and the pool's floor lies at -1.8.
// clang-format off
const auto flight = Array<FlightKey, 25> {
    // In through the gateway, to the guardian.
    FlightKey {0.f,   {0.35f, 2.0f, 18.0f},  {0.f, 3.3f, -10.7f},   28.f},
    FlightKey {4.5f,  {0.20f, 1.9f, 13.4f},  {0.f, 3.4f, -10.7f},   28.f},
    FlightKey {9.f,   {0.f,   1.5f, 7.6f},   {0.f, 3.5f, -10.7f},   28.f},
    // Down to the water, and slowly in.
    FlightKey {11.5f, {-0.3f, 0.92f, 4.5f},  {0.f, 2.6f, -10.7f},   28.f},
    FlightKey {12.6f, {-0.4f, 0.3f, 3.2f},   {0.f, 1.0f, -10.7f},   28.f},
    FlightKey {13.5f, {-0.4f, 0.0f, 2.2f},   {0.f, 0.0f, -8.f},     27.f},
    // Over the medallion, and a look up through the surface.
    FlightKey {14.2f, {-0.3f, -0.72f, 1.3f}, {0.1f, -1.7f, -6.f},   26.f},
    FlightKey {16.f,  {0.3f, -1.15f, -1.0f}, {0.1f, -0.9f, -6.5f},  25.f},
    FlightKey {17.5f, {0.0f, -1.1f, -2.2f},  {-0.9f, 1.8f, -4.8f},  25.f},
    // Out between the columns.
    FlightKey {18.8f, {-1.3f, -0.38f, -1.7f}, {-5.5f, 2.9f, -4.6f}, 27.f},
    FlightKey {19.6f, {-2.6f, 0.2f, -1.4f},  {-8.5f, 2.4f, -3.0f},  28.f},
    FlightKey {20.5f, {-4.5f, 0.85f, -1.6f}, {-10.5f, 1.8f, -1.6f}, 28.f},
    // Along the arcade, past the reliefs.
    FlightKey {22.6f, {-9.9f, 1.75f, -1.3f}, {-12.1f, 1.9f, 2.2f},  28.f},
    FlightKey {24.8f, {-10.5f, 1.8f, 3.9f},  {-11.6f, 1.9f, 9.0f},  28.f},
    // Out and up into the storm.
    FlightKey {26.4f, {-9.2f, 2.0f, 7.3f},   {-3.5f, 2.6f, 6.0f},   27.f},
    FlightKey {27.7f, {-6.6f, 2.9f, 7.6f},   {-0.8f, 4.0f, -4.f},   26.f},
    // Before the guardian for the strike behind its crown.
    FlightKey {30.f,  {-2.8f, 3.4f, 4.6f},   {0.3f, 5.0f, -10.7f},  24.f},
    FlightKey {34.f,  {1.4f,  3.8f, 5.6f},   {0.2f, 4.4f, -10.7f},  24.f},
    // Down into the dusk.
    FlightKey {38.5f, {1.8f,  2.5f, 5.6f},   {0.3f, 3.2f, -10.7f},  25.f},
    // Slowly round the guardian by night.
    FlightKey {43.f,  {3.9f,  1.9f, 3.4f},   {-0.9f, 2.7f, -10.7f}, 24.f},
    FlightKey {47.f,  {-0.5f, 1.9f, 2.2f},   {-0.2f, 2.5f, -10.7f}, 24.f},
    FlightKey {50.5f, {-1.5f, 1.4f, 1.0f},   {0.f, 2.6f, -10.7f},   24.f},
    // Back out to the gateway.
    FlightKey {52.2f, {-1.4f, 1.75f, 3.1f},  {0.f, 3.0f, -10.7f},   26.f},
    FlightKey {54.f,  {-0.9f, 2.1f, 7.5f},   {-0.1f, 3.4f, -10.7f}, 28.f},
    FlightKey {57.5f, {0.30f, 2.0f, 13.9f},  {0.f, 3.3f, -10.7f},   28.f}};
// clang-format on

constexpr auto fullFrameSensorHeight = 24.f;
constexpr auto nearPlane = 0.05f;
constexpr auto farPlane = 400.f;
} // namespace

float verticalFovForLens(float focalMillimetres)
{
    return 2.f * std::atan(0.5f * fullFrameSensorHeight / focalMillimetres);
}

Vec3 flightTargetAt(float seconds)
{
    return flowThrough(flight, findLoopSpan(flight, seconds), &FlightKey::target);
}

float secondsSinceSurfacing(float seconds, float level)
{
    constexpr auto longestAgo = 4.f;
    constexpr auto step = 1.f / 30.f;

    auto heightAgo = [&](float ago)
    {
        auto at = seconds - ago;
        return flowThrough(flight, findLoopSpan(flight, at), &FlightKey::position).y
               - level;
    };

    auto later = heightAgo(0.f);

    if (later <= 0.f)
        return -1.f;

    for (auto ago = step; ago < longestAgo; ago += step)
    {
        auto height = heightAgo(ago);

        if (height <= 0.f)
            return ago - step * height / (height - later);

        later = height;
    }

    return -1.f;
}

SceneCamera flightCameraAt(float seconds)
{
    auto span = findLoopSpan(flight, seconds);
    auto camera = SceneCamera {};
    camera.eye = flowThrough(flight, span, &FlightKey::position);
    camera.view =
        Mat4::lookAt(camera.eye, flightTargetAt(seconds), Vec3 {0.f, 1.f, 0.f});
    camera.verticalFov =
        verticalFovForLens(easeThrough(flight, span, &FlightKey::lens));
    camera.nearPlane = nearPlane;
    camera.farPlane = farPlane;
    return camera;
}
} // namespace SunkenTempleDemo
