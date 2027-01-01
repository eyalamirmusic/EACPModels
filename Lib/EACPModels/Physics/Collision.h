#pragma once

#include "Body.h"

namespace EACPModels::Physics
{
// The points of two surfaces that touch, in world space. The normal points
// from b to a, and they overlap when onA is behind onB along it.
struct Touch
{
    Vec3 onA {};
    Vec3 onB {};
    Vec3 normal {};
};

// Each adds where a touches b, or is within margin of it, to touches. A capsule
// that lies along something touches it at both ends, and boxes that meet at a
// face touch at every corner of the patch they share.
void findTouches(const Shape& a,
                 const Placement& placementA,
                 const Shape& b,
                 const Placement& placementB,
                 float margin,
                 Vector<Touch>& touches);

void findTouches(const Shape& a,
                 const Placement& placementA,
                 const Plane& plane,
                 float margin,
                 Vector<Touch>& touches);

void findTouches(const Shape& a,
                 const Placement& placementA,
                 const OrientedBox& box,
                 float margin,
                 Vector<Touch>& touches);
} // namespace EACPModels::Physics
