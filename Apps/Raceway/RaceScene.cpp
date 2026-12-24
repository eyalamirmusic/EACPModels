#include "RaceScene.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace RacewayDemo
{
namespace
{
// The crowd, the trees and the cars down the road, simpler where nobody can
// tell. A figure or a car is many small pieces, whose open edges may move.
UploadSettings distantDetail()
{
    auto settings = UploadSettings {};
    settings.coarserDetailShares = {0.5f, 0.2f, 0.07f};
    settings.simplification.lockBorder = false;
    settings.simplification.maximumError = 0.15f;
    return settings;
}

#ifdef RACEWAY_LIGHT_ASSET
constexpr auto circuitAsset = "RacewayCircuitLight.glb";
constexpr auto carsAsset = "RacewayCarsLight.glb";
#else
constexpr auto circuitAsset = "RacewayCircuit.glb";
constexpr auto carsAsset = "RacewayCars.glb";
#endif
} // namespace

RaceModel importRace()
{
    auto circuit = importBundledGltf(circuitAsset);
    auto cars = importBundledGltf(carsAsset);
    auto loaded = RaceModel {};

    if (!circuit.model || !cars.model)
    {
        loaded.error = circuit.model ? cars.error : circuit.error;
        return loaded;
    }

    loaded.cars = findCarShapes(*cars.model);
    loaded.model = std::move(*circuit.model);
    appendModel(loaded.model, std::move(*cars.model));
    loaded.track = findRaceTrack(loaded.model);

    if (!loaded.track)
        loaded.error = "the circuit has no layout";

    return loaded;
}

CarGlow::CarGlow(const Model& model, int carCount)
{
    for (int car = 0; car < carCount; ++car)
    {
        auto find = [&](const char* name)
        { return findMaterialIndex(model, nameOfCarPart(name, car)); };
        lamps.add({.brakeLamp = find("BrakeLamp"),
                   .brakeDisc = find("BrakeDisc"),
                   .headLamp = find("HeadLamp")});
    }
}

void CarGlow::apply(GpuModel& gpuModel, const RaceMoment& moment) const
{
    constexpr auto tailRed = Vec3 {1.f, 0.012f, 0.006f};
    constexpr auto runningLight = 0.9f;
    constexpr auto brakeLight = 5.f;
    constexpr auto discOrange = Vec3 {1.f, 0.16f, 0.02f};
    constexpr auto discLight = 5.f;
    constexpr auto headWhite = Vec3 {0.93f, 0.97f, 1.f};
    constexpr auto headLight = 14.f;

    auto light = [&](int material, const Vec3& factor)
    {
        if (material >= 0)
            setEmissiveFactor(gpuModel, material, factor);
    };

    for (int car = 0; car < std::min(lamps.size(), moment.cars.size()); ++car)
    {
        const auto& state = moment.cars[car];
        const auto& names = lamps[car];
        auto braking = std::clamp(state.brake * 8.f, 0.f, 1.f);
        light(names.brakeLamp,
              tailRed * std::lerp(runningLight, brakeLight, braking));
        light(names.brakeDisc,
              discOrange * (discLight * std::pow(state.brakeHeat, 3.f)));
        light(names.headLamp, headWhite * headLight);
    }
}

RaceScene::RaceScene(RaceModel loaded)
    : gpuModel(GpuModel::upload(loaded.model, distantDetail()))
    , race(std::move(*loaded.track), RaceSettings {.cars = loaded.cars})
    , carNodes(loaded.model)
    , glow(loaded.model, race.getCarCount())
    , nodeMatrices(worldMatrices(loaded.model))
{
    showAt(0.0);
}

void RaceScene::showAt(double seconds)
{
    moment = race.raceAt(seconds);
    carNodes.place(moment, nodeMatrices);
    glow.apply(gpuModel, moment);
}

ModelDeformation RaceScene::deformation() const
{
    auto posed = ModelDeformation {};
    posed.nodeWorldMatrices = nodeMatrices;
    return posed;
}
} // namespace RacewayDemo
