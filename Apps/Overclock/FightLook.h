#pragma once

#include "FightCameras.h"

#include <EACPModelsBlocks/Effects/CircuitWorld.h>
#include <EACPModelsRender/EACPModelsRender.h>

namespace OverclockDemo
{
using namespace eacp;
using namespace EACPModels::Render;

enum class OverclockQuality
{
    Performance,
    High,
    Ultra
};

OverclockQuality overclockQualityForThisDevice();
double overclockPixelBudget(OverclockQuality quality);

// Without ray tracing at any quality: traced rays see skinned characters as
// they stand in rest.
RenderOptions makeFightOptions(OverclockQuality quality);

Blocks::AtmosphereSettings blueHourSky();
void mistUnder(RenderOptions& options, const Blocks::Atmosphere& atmosphere);

// What the wet road and the windows mirror.
ReflectionProbeSettings streetReflections(OverclockQuality quality);

// The lamps at the street's LampLight, DoorLight and ShopLight markers nearest
// the fight; the lamps above it are the ones that cast shadows.
Vector<PunctualLight> streetLights(const Model& model, OverclockQuality quality);

// While the circuit world covers all there is to see, few lights do, with one
// shadow map between them: hardly any of the street's light shows through.
Vector<PunctualLight> lightsUnderTheCircuit();
bool isStreetHidden(double seconds);

Blocks::CircuitWorldSettings circuitLook();
void showCircuitAt(Blocks::CircuitWorldSettings& settings,
                   double seconds,
                   const Vec3& eye);

// Vesper's contours warm and bright, the Wardens' towards violet.
Vector<Blocks::CircuitTint> fighterTintsAt(double seconds);

void setLens(RenderOptions& options, const CameraShot& shot, float pictureHeight);

// The shots are framed for wide pictures. One taller than it is wide, as on a
// phone held upright, sees as far to the sides as a square one.
SceneCamera framedFor(SceneCamera camera, float width, float height);

// Holds the shutter open as long whatever the frame rate.
void setShutter(RenderOptions& options, float frameSeconds, float pictureHeight);
} // namespace OverclockDemo
