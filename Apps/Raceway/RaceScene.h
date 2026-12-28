#pragma once

#include "RaceLook.h"

#include <optional>

namespace RacewayDemo
{
// Those the app carries.
ImportResult importCircuit();
ImportResult importCars();

// The circuit and the cars as one model, and the race they run.
struct RaceModel
{
    Model model;
    // Empty when the circuit has no layout.
    std::optional<Race> race {};
};

RaceModel lineUpRace(Model circuit, Model cars);

// The cars' lamps and brake discs, by the materials BrakeLamp_NN, BrakeDisc_NN
// and HeadLamp_NN; a car without them goes dark.
class CarGlow
{
public:
    CarGlow() = default;
    CarGlow(const Model& model, int carCount);

    void apply(GpuModel& gpuModel, const RaceMoment& moment) const;

private:
    struct Lamps
    {
        int brakeLamp = -1;
        int brakeDisc = -1;
        int headLamp = -1;
    };

    Vector<Lamps> lamps;
};

// The model on the GPU with the cars posed where the race has them.
class RaceScene
{
public:
    // A model that has a race.
    explicit RaceScene(RaceModel loaded);

    // Poses the cars and their lamps.
    void showAt(double seconds);

    const Race& getRace() const { return race; }
    const RaceMoment& getMoment() const { return moment; }
    GpuModel& getGpuModel() { return gpuModel; }
    ModelDeformation deformation() const;

private:
    GpuModel gpuModel;
    Race race;
    CarNodes carNodes;
    CarGlow glow;
    Vector<Mat4> nodeMatrices;
    RaceMoment moment;
};
} // namespace RacewayDemo
