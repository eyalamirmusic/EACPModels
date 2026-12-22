#include "LensStreakProgram.h"

#include "../Program/FullscreenTriangle.h"
#include "../Program/ShaderHelpers.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr const char* lineNames[maxLensStreakLines] = {
    "blocksStreakLine0", "blocksStreakLine1", "blocksStreakLine2"};

float unscaledWeight(int tap)
{
    auto along =
        (static_cast<float>(tap) + 0.5f) / static_cast<float>(lensStreakTaps);
    auto left = 1.f - along;
    return left * left * std::exp(-2.5f * along);
}
} // namespace

float lensStreakWeight(int tap)
{
    auto total = 0.f;

    for (int i = 0; i < lensStreakTaps; ++i)
        total += unscaledWeight(i) * 2.f;

    return unscaledWeight(tap) / total;
}

int lensStreakLines(const LensStreakSettings& settings)
{
    return std::clamp((settings.points + 1) / 2, 1, maxLensStreakLines);
}

Vec2 lensStreakStep(const LensStreakSettings& settings,
                    int line,
                    int width,
                    int height)
{
    auto turn = std::numbers::pi_v<float> * static_cast<float>(line)
                / static_cast<float>(lensStreakLines(settings));
    auto angle = settings.rotation + turn;
    auto high = static_cast<float>(std::max(height, 1));
    auto pixels =
        std::max(settings.length, 0.f) * high / static_cast<float>(lensStreakTaps);
    return {std::cos(angle) * pixels / static_cast<float>(std::max(width, 1)),
            std::sin(angle) * pixels / high};
}

LensStreakProgram::LensStreakProgram()
{
    source.sampling = smoothClamped();
    compile();
    setVertices(fullscreenCorners);
}

void LensStreakProgram::reflectMembers(ShaderVisitor& visitor)
{
    EACP_GPU_FIELDS(visitor, source, targetTexelSize, intensity, threshold)

    for (int line = 0; line < maxLensStreakLines; ++line)
        visitor(lineNames[line], lines[line]);
}

void LensStreakProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() * targetTexelSize;
    auto brightAt = [&](const Float2& at)
    {
        auto colour = sampleLevel(source, at, 0.f).xyz();
        auto brightest = max(colour.x(), max(colour.y(), colour.z()));
        return colour * (max(brightest - threshold, 0.f) / max(brightest, 1e-4f));
    };

    auto gathered = var(float3(constant(0.f), 0.f, 0.f));

    for (auto& line: lines)
        ifThen(line.z() > 0.5f,
               [&]
               {
                   for (int tap = 0; tap < lensStreakTaps; ++tap)
                   {
                       auto along = line.xy() * (static_cast<float>(tap) + 1.f);
                       auto both = brightAt(uv + along) + brightAt(uv - along);
                       gathered = gathered.get() + both * lensStreakWeight(tap);
                   }
               });

    setFragment(float4(gathered.get() * intensity, 1.f));
}
} // namespace EACPModels::Blocks
