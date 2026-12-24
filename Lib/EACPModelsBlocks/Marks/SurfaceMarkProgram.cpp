#include "SurfaceMarkProgram.h"

#include "../Shading/Shading.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

SurfaceMarkProgram::SurfaceMarkProgram()
{
    compile();
}

void SurfaceMarkProgram::define()
{
    auto position = vertexInput(&SurfaceMarkVertex::position);
    auto nearer = position + (eye.xyz() - position) * eye.w();
    setPosition(viewProjection * float4(nearer, 1.f));

    auto across = varying(vertexInput(&SurfaceMarkVertex::across));
    auto along = varying(vertexInput(&SurfaceMarkVertex::along));
    auto width = varying(vertexInput(&SurfaceMarkVertex::width));
    auto strength = varying(vertexInput(&SurfaceMarkVertex::strength));
    auto birth = varying(vertexInput(&SurfaceMarkVertex::seconds));

    auto sinceBirth = ageing.x() - birth;
    auto age = sinceBirth - floor(sinceBirth * ageing.y()) * look.w();
    auto left = 1.f - smoothstep(ageing.z(), ageing.w(), age);
    auto laid = select(age < 0.f, 0.f, left);

    auto fromMiddle = abs(across);
    auto edge = 1.f - smoothstep(1.f - look.y(), 1.f, fromMiddle);
    // A loaded tyre presses hardest on its shoulders.
    auto pressed = 0.78f + 0.22f * smoothstep(0.1f, 0.6f, fromMiddle);

    // Long streaks and coarse stones, both gone where a pixel covers them.
    auto side = across * width;
    auto pixel = max(fwidth(side), fwidth(along) * 0.1f);
    auto streaks = Shading::quickValueNoise(float3(side * 45.f, along * 1.3f, 0.f));
    auto stones = Shading::quickValueNoise(float3(side * 90.f, along * 60.f, 7.f));
    auto seesStreaks = 1.f - smoothstep(0.01f, 0.04f, pixel);
    auto seesStones =
        1.f - smoothstep(0.004f, 0.012f, max(fwidth(side), fwidth(along)));
    auto uneven =
        (streaks - 0.5f) * seesStreaks + (stones - 0.5f) * seesStones * 0.6f;
    auto grain = clamp(1.f + uneven * look.z() * 1.6f - look.z() * 0.2f, 0.f, 1.f);

    auto alpha = clamp(strength, 0.f, 1.f) * laid * edge * pressed * grain;
    setFragment(float4(constant(0.f), 0.f, 0.f, alpha * look.x()));
}
} // namespace EACPModels::Blocks
