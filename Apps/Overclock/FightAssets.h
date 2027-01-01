#pragma once

#include "FightBasics.h"

namespace OverclockDemo
{
// Those the app carries: the light street and fighters where
// OVERCLOCK_LIGHT_ASSET is on, the full ones elsewhere.
struct FightAssets
{
    static ImportResult street();
    static ImportResult vesper();
    static ImportResult warden();
    static ImportResult baton();
    // The motion-capture takes, on a skeleton of their own.
    static ImportResult moves();
};
} // namespace OverclockDemo
