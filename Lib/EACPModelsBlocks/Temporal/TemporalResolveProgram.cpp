#include "TemporalResolveProgram.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
Float3 toYCoCg(const Float3& rgb)
{
    auto y = rgb.x() * 0.25f + rgb.y() * 0.5f + rgb.z() * 0.25f;
    auto co = rgb.x() * 0.5f - rgb.z() * 0.5f;
    auto cg = rgb.y() * 0.5f - rgb.x() * 0.25f - rgb.z() * 0.25f;
    return float3(y, co, cg);
}

Float3 fromYCoCg(const Float3& colour)
{
    auto y = colour.x();
    auto co = colour.y();
    auto cg = colour.z();
    return float3(y + co - cg, y + cg, y - co - cg);
}

// Five bilinear taps standing in for the sixteen of a bicubic Catmull-Rom,
// whose corners weigh little: sharper than bilinear, so the history does
// not blur a little more every frame it is carried.
Float3 sampleCatmullRom(const Texture2D& image,
                        const Float2& uv,
                        const Float4& texelSize)
{
    auto texel = texelSize.xy();
    auto position = uv * texelSize.zw();
    auto centre = floor(position - 0.5f) + 0.5f;
    auto f = position - centre;

    auto w0 = f * (f * (f * -0.5f + 1.f) - 0.5f);
    auto w1 = f * f * (f * 1.5f - 2.5f) + 1.f;
    auto w2 = f * (f * (f * -1.5f + 2.f) + 0.5f);
    auto w3 = f * f * (f * 0.5f - 0.5f);
    auto w12 = w1 + w2;

    auto uv0 = (centre - 1.f) * texel;
    auto uv3 = (centre + 2.f) * texel;
    auto uv12 = (centre + w2 / w12) * texel;

    auto tap = [&](const Float& x, const Float& y)
    { return sampleLevel(image, float2(x, y), 0.f).xyz(); };

    auto top = w12.x() * w0.y();
    auto left = w0.x() * w12.y();
    auto middle = w12.x() * w12.y();
    auto right = w3.x() * w12.y();
    auto bottom = w12.x() * w3.y();

    auto sum = tap(uv12.x(), uv0.y()) * top + tap(uv0.x(), uv12.y()) * left
               + tap(uv12.x(), uv12.y()) * middle + tap(uv3.x(), uv12.y()) * right
               + tap(uv12.x(), uv3.y()) * bottom;
    return max(sum / (top + left + middle + right + bottom), 0.f);
}

// Pulls the history towards the box's centre until it lies inside it, which
// keeps its hue where a clamp per channel would not.
Float3 clipToBox(const Float3& history, const Float3& low, const Float3& high)
{
    auto centre = (high + low) * 0.5f;
    auto extents = (high - low) * 0.5f + 1e-4f;
    auto offset = history - centre;
    auto units = abs(offset / extents);
    auto largest = max(units.x(), max(units.y(), units.z()));
    return select(largest > 1.f, centre + offset / largest, history);
}
} // namespace

TemporalResolveProgram::TemporalResolveProgram()
{
    auto exact = TextureSampling {TextureFilter::Nearest, TextureAddressMode::Clamp};
    currentImage.sampling = exact;
    motionImage.sampling = exact;
    historyImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void TemporalResolveProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = texelSize.xy();
    auto uv = fragmentCoordinate().xy() * texel;
    auto at = [&](const Texture2D& image, float x, float y)
    {
        auto offset = float2(texel.x() * x, texel.y() * y);
        return sampleLevel(image, uv + offset, 0.f);
    };

    auto current = at(currentImage, 0.f, 0.f).xyz();
    auto currentColour = toYCoCg(current);
    auto low = currentColour;
    auto high = currentColour;
    auto nearest = at(motionImage, 0.f, 0.f);

    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            if (x == 0 && y == 0)
                continue;

            auto dx = static_cast<float>(x);
            auto dy = static_cast<float>(y);
            auto neighbour = toYCoCg(at(currentImage, dx, dy).xyz());
            low = min(low, neighbour);
            high = max(high, neighbour);

            auto motion = at(motionImage, dx, dy);
            nearest = select(motion.z() < nearest.z(), motion, nearest);
        }

    auto previousUv = uv - nearest.xy();
    auto history = toYCoCg(sampleCatmullRom(historyImage, previousUv, texelSize));
    auto clipped = clipToBox(history, low, high);

    auto weight = parameters.x();
    auto currentWeight = weight / (currentColour.x() + 1.f);
    auto historyWeight = (1.f - weight) / (max(clipped.x(), 0.f) + 1.f);
    auto blended = (currentColour * currentWeight + clipped * historyWeight)
                   / (currentWeight + historyWeight);

    auto onScreen = previousUv.x() >= 0.f && previousUv.x() <= 1.f
                    && previousUv.y() >= 0.f && previousUv.y() <= 1.f;
    auto readsHistory = parameters.y() > 0.5f && onScreen;
    auto resolved = select(readsHistory, fromYCoCg(blended), current);
    setFragment(float4(max(resolved, 0.f), 1.f));
}
} // namespace EACPModels::Blocks
