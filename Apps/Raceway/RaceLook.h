#pragma once

#include "RaceCameras.h"

#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/GPU/GPU.h>

namespace RacewayDemo
{
using namespace eacp;
using namespace EACPModels::Render;

enum class RaceQuality
{
    // No ray tracing: shadow maps and the live sky's reflections.
    Performance,
    // Traced reflections and occlusion on a coarse grid.
    High,
    // The same traced finer.
    Ultra
};

RaceQuality raceQualityForThisDevice();

// The pixels an automatic render resolution draws at most; a reduced device
// (the web, a phone) keeps to the library's budget at any quality.
double racePixelBudget(RaceQuality quality);

// The last hour of sun over the circuit, as a race broadcast's camera sees it.
RenderOptions makeRaceOptions(RaceQuality quality);

// Reflections and occlusion only: the sun's shadow maps are as good and
// cheaper over a circuit this long. They stay off where the device cannot
// afford them (rayTracingIsAffordable), and a reduced device traces no
// occlusion.
void setRaceRayTracing(RenderOptions& options, bool wanted);

Blocks::AtmosphereSettings raceSky();

// The haze takes its colour from the sky it stands in front of.
void hazeUnder(RenderOptions& options, const Blocks::Atmosphere& atmosphere);

// Sets the lens for a shot: focus, aperture and the focal length its field of
// view asks for.
void setLens(RenderOptions& options, const CameraShot& shot, float pictureHeight);

// Holds the shutter open as long whatever the frame rate.
void setShutter(RenderOptions& options, float frameSeconds, float pictureHeight);
} // namespace RacewayDemo
