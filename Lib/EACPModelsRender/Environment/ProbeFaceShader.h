#pragma once

#include "../Shaders/FullscreenTriangle.h"

#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// One face of a ReflectionProbe, from the picture a camera drew of it: a
// cube's faces are seen from outside, so each is the camera's mirrored left to
// right. Radiance over radianceLimit is scaled down to it, keeping its hue.
struct ProbeFaceShader final : eacp::GPU::ShaderProgram
{
    static constexpr auto brightestStored = 65504.f;

    eacp::GPU::Uniform<eacp::GPU::Texture2D> picture;
    eacp::GPU::Uniform<eacp::GPU::Float> faceSize;
    eacp::GPU::Uniform<eacp::GPU::Float> radianceLimit;

    EACP_SHADER(picture, faceSize, radianceLimit)

    ProbeFaceShader()
    {
        compile();
        setVertices(fullscreenTriangle);
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, 0.f, 1.f));

        auto pixel = fragmentCoordinate().xy();
        auto texel = toInt(float2(faceSize - pixel.x(), pixel.y()));
        auto drawn = load(picture, texel, 0).xyz();
        auto radiance = float3(min(max(drawn.x(), 0.f), brightestStored),
                               min(max(drawn.y(), 0.f), brightestStored),
                               min(max(drawn.z(), 0.f), brightestStored));
        auto brightest = max(max(radiance.x(), radiance.y()), radiance.z());
        auto scale = min(radianceLimit / max(brightest, 1e-6f), 1.f);
        setFragment(float4(radiance * scale, 1.f));
    }
};
} // namespace EACPModels::Render
