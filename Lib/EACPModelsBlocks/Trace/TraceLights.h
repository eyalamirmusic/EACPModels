#pragma once

#include "../Common.h"

#include <EACPModels/Scene/PunctualLights.h>

// The lights traced kernels read: shadow rays aim at them and reflection hits
// are lit by them. Five float4 records per light, in a storage buffer:
//   (position, kind)          kind 0 directional, 1 point, 2 spot, 3 rect
//   (direction, size)         the way the light travels; the emitter's
//                             diameter in world units (0 a point), or for a
//                             directional light its angular diameter in radians
//   (halfWidth, range)        a rect light's half edges; range 0 is unlimited
//   (halfHeight, spotScale)
//   (radiance, spotOffset)    colour times intensity, in glTF's units
namespace EACPModels::Blocks
{
inline constexpr int traceLightRecordCount = 5;

// How many lights a frame's shadow rays go to: one channel each of the signal
// the denoiser filters, whose fourth holds the history length.
inline constexpr int maxTracedShadowLights = 3;

// The sun's angular diameter, which a directional light without a size of its
// own is given for its soft shadow: about half a degree.
inline constexpr float sunAngularDiameter = 0.0093f;

Vector<Vec4> traceLightRecords(Span<const PunctualLight> lights);

// The lights whose shadows are traced, by index into `lights`, -1 for an
// unused channel: the first maxTracedShadowLights that cast shadows, rect
// lights (which shadow maps leave unshadowed) before the others.
Array<int, maxTracedShadowLights>
    chooseTracedShadowLights(Span<const PunctualLight> lights);
} // namespace EACPModels::Blocks
