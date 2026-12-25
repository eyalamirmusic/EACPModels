#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

// What several files of the render suite share, beside TestHelpers.h. In a
// unity build they are one translation unit, where a helper repeated in two
// files would clash.
namespace RenderTestHelpers
{
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

inline constexpr auto imageSize = 128;

// The cube's place among the nodes of makeGroundAndCube().
inline constexpr auto cubeNode = 1;

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
inline std::optional<Model> loadSample(std::string_view relativePath)
{
    auto result = importGltf(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / relativePath);
    nano::check(result.model.has_value(), result.error);
    return result.model;
}
#endif

inline RenderOptions flatUnlitOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.unlit = true;
    options.tonemapper = Tonemapper::Clamp;
    options.clearColor = {0.f, 0.f, 0.f, 1.f};
    return options;
}

inline Color centreOf(const Image& image)
{
    return image.at(image.width() / 2, image.height() / 2);
}

// Any device at all; drawsLargeShaders() is for cases that draw the full PBR
// shaders.
inline bool hasDevice()
{
    return eacp::GPU::Device::shared().isValid();
}

inline OrbitCamera frontCamera(float distance = 3.f)
{
    auto camera = OrbitCamera {};
    camera.yaw = 0.f;
    camera.pitch = 0.f;
    camera.distance = distance;
    return camera;
}

// Anything but the black background.
inline bool isLitPixel(const Color& pixel)
{
    return !eacp::Testing::isNearColor(pixel, {0.f, 0.f, 0.f, 1.f}, 0.03f);
}

inline float luminance(const Color& colour)
{
    return 0.2126f * colour.r + 0.7152f * colour.g + 0.0722f * colour.b;
}

// How far red stands above the stronger of green and blue.
inline float redness(const Color& colour)
{
    return colour.r - std::max(colour.g, colour.b);
}

// Of the pixel a world point lands on, in a square image.
inline float
    brightnessAt(const Image& image, const SceneCamera& camera, const Vec3& point)
{
    return brightness(pixelAt(image, camera.viewProjection(1.f), point));
}

// Over red, green and blue, from 0 to 1; eacp::Testing::largestDifference
// rounds to 8-bit steps and counts alpha.
inline float largestChannelDifference(const Image& a, const Image& b)
{
    auto largest = 0.f;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto left = a.at(x, y);
            auto right = b.at(x, y);
            largest = std::max({largest,
                                std::abs(left.r - right.r),
                                std::abs(left.g - right.g),
                                std::abs(left.b - right.b)});
        }

    return largest;
}
} // namespace RenderTestHelpers
