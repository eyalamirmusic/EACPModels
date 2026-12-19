#include "ScreenFootprint.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto nearestDivisor = 1e-5f;

Vec3 cornerOf(const Bounds& bounds, int corner)
{
    return {corner & 1 ? bounds.maximum.x : bounds.minimum.x,
            corner & 2 ? bounds.maximum.y : bounds.minimum.y,
            corner & 4 ? bounds.maximum.z : bounds.minimum.z};
}

ScreenRect clampedToScreen(ScreenRect rect)
{
    auto screen = ScreenRect::wholeScreen();
    rect.minimum = max(rect.minimum, screen.minimum);
    rect.maximum = min(rect.maximum, screen.maximum);
    return rect;
}
} // namespace

bool ScreenRect::overlaps(const ScreenRect& other) const
{
    if (empty() || other.empty())
        return false;

    return minimum.x < other.maximum.x && other.minimum.x < maximum.x
           && minimum.y < other.maximum.y && other.minimum.y < maximum.y;
}

ScreenRect screenRectOf(const Bounds& bounds, const Mat4& worldViewProjection)
{
    if (bounds.empty())
        return {};

    auto limit = Bounds::limit;
    auto rect = ScreenRect {{limit, limit}, {-limit, -limit}};
    auto cornersBehind = 0;

    for (int corner = 0; corner < 8; ++corner)
    {
        auto point = cornerOf(bounds, corner);
        auto clip = worldViewProjection * Vec4 {point.x, point.y, point.z, 1.f};

        if (clip.w < nearestDivisor)
        {
            ++cornersBehind;
            continue;
        }

        auto ndc = Vec2 {clip.x / clip.w, clip.y / clip.w};
        rect.minimum = min(rect.minimum, ndc);
        rect.maximum = max(rect.maximum, ndc);
    }

    if (cornersBehind == 8)
        return {};

    if (cornersBehind > 0)
        return ScreenRect::wholeScreen();

    return clampedToScreen(rect);
}

Vector<int> overlapLayers(const Vector<ScreenRect>& backToFront, int maxLayers)
{
    auto lastLayer = std::max(maxLayers, 1) - 1;
    auto layers = Vector<int> {};

    for (int index = 0; index < static_cast<int>(backToFront.size()); ++index)
    {
        auto layer = 0;

        for (int behind = 0; behind < index && layer < lastLayer; ++behind)
            if (backToFront[index].overlaps(backToFront[behind]))
                layer = std::max(layer, std::min(layers[behind] + 1, lastLayer));

        layers.add(layer);
    }

    return layers;
}

int layerCountOf(const Vector<int>& layers)
{
    auto count = 0;

    for (auto layer: layers)
        count = std::max(count, layer + 1);

    return count;
}
} // namespace EACPModels::Blocks
