#include "GradientSkyProgram.h"

#include <cmath>

namespace EACPModels::Blocks
{
void GradientSkyProgram::setView(const Vec3& forward,
                                 const Vec3& right,
                                 const Vec3& up,
                                 float verticalFieldOfView,
                                 float aspect)
{
    auto halfHeight = std::tan(verticalFieldOfView * 0.5f);

    cameraForward = forward;
    cameraRight = right;
    cameraUp = up;
    lensScale = Vec2 {halfHeight * aspect, halfHeight};
}

void GradientSkyProgram::setHaze(const FogSettings& fog, const Vec3& eye)
{
    haze.set(fog);
    eyePosition = eye;
}

void GradientSkyProgram::draw(GPU::RenderPass& pass)
{
    if (!hasVertices())
    {
        const SkyCornerVertex corners[] = {
            {{-1.f, -1.f}}, {{3.f, -1.f}}, {{-1.f, 3.f}}};
        setVertices(corners);
    }

    pass.draw(*this);
}

void GradientSkyProgram::define()
{
    using namespace eacp::GPU;

    auto corner = vertexInput(&SkyCornerVertex::position);
    setPosition(float4(corner, 1.f, 1.f));

    auto screen = varying(corner);
    auto across = cameraRight * (screen.x() * lensScale.x());
    auto along = cameraUp * (screen.y() * lensScale.y());
    auto direction = normalize(cameraForward + across + along);

    auto hazed =
        haze.applyToward(gradient.colourToward(direction), eyePosition, direction);
    auto sky = hazed + sunColour * Shading::sunGlow(direction, normalize(towardSun));

    setFragment(float4(applyToneCurve(declareToneCurve(*this), sky), 1.f));
}
} // namespace EACPModels::Blocks
