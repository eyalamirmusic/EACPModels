#include "AverageColour.h"

#include "../Extraction/MaterialColours.h"
#include "BlockCompression.h"

#include <algorithm>

namespace EACPModels
{
namespace
{
constexpr auto averagedExtent = 16;

Array<double, 256> makeLinearValues(ColourEncoding encoding)
{
    auto values = Array<double, 256> {};

    for (int i = 0; i < 256; ++i)
    {
        auto stored = static_cast<float>(i) / 255.f;
        values[i] =
            encoding == ColourEncoding::Srgb ? convertSrgbToLinear(stored) : stored;
    }

    return values;
}

int smallLevelOf(const ImageData& image)
{
    auto extent = std::max(image.width, image.height);
    auto level = 0;

    while (level + 1 < image.compressed->levelCount
           && levelExtent(extent, level) > averagedExtent)
        ++level;

    return level;
}

Vec3 meanOf(const Array<double, 3>& sum, double weight)
{
    return {static_cast<float>(sum[0] / weight),
            static_cast<float>(sum[1] / weight),
            static_cast<float>(sum[2] / weight)};
}

AverageColour averageOf(const Vector<std::uint8_t>& rgba, ColourEncoding encoding)
{
    auto linear = makeLinearValues(encoding);
    auto sum = Array<double, 3> {};
    auto visibleSum = Array<double, 3> {};
    auto alphaSum = 0.0;
    auto texels = rgba.size() / 4;

    if (texels == 0)
        return {};

    for (int i = 0; i < texels; ++i)
    {
        const auto* texel = rgba.data() + static_cast<std::ptrdiff_t>(i) * 4;
        auto alpha = texel[3] / 255.0;
        alphaSum += alpha;

        for (int channel = 0; channel < 3; ++channel)
        {
            auto value = linear[texel[channel]];
            sum[channel] += value;
            visibleSum[channel] += value * alpha;
        }
    }

    auto all = meanOf(sum, texels);
    return {all,
            alphaSum > 0.0 ? meanOf(visibleSum, alphaSum) : all,
            static_cast<float>(alphaSum / texels)};
}
} // namespace

AverageColour averageColourOf(const ImageData& image, ColourEncoding encoding)
{
    if (!hasPixels(image))
        return {};

    if (!image.compressed)
        return averageOf(image.rgba, encoding);

    auto level = decodeLevel(
        *image.compressed, image.width, image.height, smallLevelOf(image));
    return level ? averageOf(*level, encoding) : AverageColour {};
}
} // namespace EACPModels
