#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// The rectangle of normalised device coordinates, [-1, 1] on both axes, a
// shape covers on screen. An empty one covers nothing.
struct ScreenRect final
{
    bool operator==(const ScreenRect&) const = default;

    static ScreenRect wholeScreen() { return {{-1.f, -1.f}, {1.f, 1.f}}; }

    bool empty() const { return minimum.x > maximum.x || minimum.y > maximum.y; }
    bool overlaps(const ScreenRect& other) const;

    Vec2 minimum {1.f, 1.f};
    Vec2 maximum {-1.f, -1.f};
};

// Where a box's corners land on screen under a world-view-projection, clamped
// to the screen. A box reaching behind the eye covers the whole screen, the
// conservative answer, and a box wholly behind it, or an empty one, nothing.
ScreenRect screenRectOf(const Bounds& bounds, const Mat4& worldViewProjection);

// The layer each of a sequence of see-through surfaces, given back to front,
// draws in so that one drawn over another that is behind it sees it: a
// surface lands one layer after the latest layer of any earlier (further)
// surface its rectangle overlaps, and in layer 0 when it overlaps none. Layers
// never exceed maxLayers - 1; what would go further joins the last one.
Vector<int> overlapLayers(const Vector<ScreenRect>& backToFront, int maxLayers);

// One more than the largest layer, 0 for none.
int layerCountOf(const Vector<int>& layers);
} // namespace EACPModels::Blocks
