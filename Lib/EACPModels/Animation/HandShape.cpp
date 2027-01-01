#include "HandShape.h"

namespace EACPModels
{
HandShape relaxedHand()
{
    return {.index = {0.3f, 0.42f, 0.2f, 0.07f},
            .middle = {0.38f, 0.52f, 0.26f, -0.03f},
            .ring = {0.46f, 0.62f, 0.32f, -0.11f},
            .little = {0.54f, 0.72f, 0.38f, -0.2f},
            .thumb = {.out = 0.74f, .opposed = 0.58f, .middle = 0.2f, .tip = 0.22f}};
}

HandShape openHand()
{
    return {.index = {0.02f, 0.05f, 0.03f, 0.18f},
            .middle = {0.02f, 0.05f, 0.03f, -0.02f},
            .ring = {0.03f, 0.06f, 0.04f, -0.2f},
            .little = {0.04f, 0.07f, 0.05f, -0.4f},
            .thumb = {.out = 1.1f, .opposed = 0.4f, .middle = 0.05f, .tip = 0.02f},
            .looseness = 0.5f};
}

HandShape fist()
{
    return {.index = {1.3f, 1.6f, 0.85f, 0.05f},
            .middle = {1.35f, 1.62f, 0.88f, 0.f},
            .ring = {1.38f, 1.62f, 0.88f, -0.05f},
            .little = {1.42f, 1.58f, 0.85f, -0.1f},
            .thumb = {.out = 0.4f, .opposed = 1.f, .middle = 0.65f, .tip = 0.75f},
            .looseness = 0.15f};
}

HandShape pointingHand()
{
    auto shape = fist();
    shape.index = {0.06f, 0.1f, 0.06f, 0.03f};
    shape.looseness = 0.3f;
    return shape;
}

HandShape looseGrip()
{
    return {.index = {0.62f, 0.84f, 0.42f, 0.06f},
            .middle = {0.72f, 0.95f, 0.48f, -0.02f},
            .ring = {0.79f, 1.f, 0.5f, -0.09f},
            .little = {0.84f, 0.98f, 0.48f, -0.16f},
            .thumb = {.out = 0.72f, .opposed = 0.95f, .middle = 0.26f, .tip = 0.3f},
            .looseness = 0.4f};
}
} // namespace EACPModels
