#pragma once

#include "Race.h"

#include <string_view>

namespace RacewayDemo
{
// What a replay camera shows at one moment, and how its lens is set.
struct CameraShot
{
    SceneCamera camera;
    std::string_view name;
    // Which shot of the lap this is, or -1: the picture cuts where it changes.
    int index = -1;
    float focusDistance = 20.f;
    // 0 keeps everything sharp.
    float fNumber = 0.f;
};

// The broadcast of one lap: hard cuts between cameras placed for this circuit,
// a pure function of the race's time that loops with it. The race outlives it.
class RaceCameras
{
public:
    explicit RaceCameras(const Race& raceToShow);

    CameraShot at(double seconds) const;

    // For the whole lap: from behind a car, and over its front wheel.
    CameraShot chaseAt(double seconds) const;
    CameraShot onboardAt(double seconds) const;

    int shotCount() const;
    int shotAt(double seconds) const;
    double secondsAt(int shot) const;

private:
    using Draw = CameraShot (RaceCameras::*)(double seconds, float into) const;

    struct Shot
    {
        std::string_view name;
        // Within the lap; the last one runs on past the start line.
        double start = 0.0;
        double end = 0.0;
        Draw draw = nullptr;
    };

    struct Lens
    {
        // The height of the picture where the subject is, in metres.
        float frameHeight = 6.f;
        float narrowest = 0.045f;
        float widest = 0.75f;
        float fNumber = 4.f;
        // Seconds the operator trails the car by.
        float lag = 0.05f;
        // Metres above the road where the subject is.
        float aimHeight = 0.6f;
    };

    static Vector<Shot> shotList();

    CameraShot intoHairpin(double seconds, float into) const;
    CameraShot hairpinCrane(double seconds, float into) const;
    CameraShot chase(double seconds, float into) const;
    CameraShot helicopter(double seconds, float into) const;
    CameraShot kerb(double seconds, float into) const;
    CameraShot wheelArch(double seconds, float into) const;
    CameraShot essesPan(double seconds, float into) const;
    CameraShot bumper(double seconds, float into) const;
    CameraShot backStraightPan(double seconds, float into) const;
    CameraShot bankedCorner(double seconds, float into) const;
    CameraShot sideBySide(double seconds, float into) const;
    CameraShot finishLine(double seconds, float into) const;

    CameraShot
        panFrom(const Vec3& eye, int car, double seconds, const Lens& lens) const;
    CameraShot chaseCar(int car, double seconds) const;

    // The lap's time counted on past its end until the first shot starts.
    double secondsIntoBroadcast(double seconds) const;
    // On the way from one car to another, by this share of it.
    Vec3
        betweenCars(int first, int second, double seconds, float share = 0.5f) const;
    // Between the two cars fighting for the lead.
    Vec3 betweenLeaders(double seconds) const;
    // A car, or bothLeaders.
    static constexpr auto bothLeaders = -1;
    Vec3 subjectAt(int car, double seconds) const;
    // Beside the road, level however the road is banked.
    Vec3 beside(double distance, float lateral, float height) const;
    // A car of the pack that has others close in front of it.
    int carInPack(int wanted) const;

    const Race& race;
    Vector<Shot> shots = shotList();
};
} // namespace RacewayDemo
