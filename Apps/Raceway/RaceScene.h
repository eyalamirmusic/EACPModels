#pragma once

#include "RaceLook.h"

#include <string>

namespace RacewayDemo
{
// The circuit and the cars the app carries, as one model with the race's track.
struct RaceModel
{
    Model model;
    std::optional<RaceTrack> track;
    Vector<CarShape> cars;
    // Why there is no race, when track is empty.
    std::string error;
};

RaceModel importRace();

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
