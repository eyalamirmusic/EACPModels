#pragma once

#include "Collision.h"

namespace EACPModels::Physics
{
// As the others: boxes that meet face to face touch at every corner of the
// patch they share, eight at the most.
void findTouches(const OrientedBox& a,
                 const OrientedBox& b,
                 float margin,
                 Vector<Touch>& touches);
} // namespace EACPModels::Physics
