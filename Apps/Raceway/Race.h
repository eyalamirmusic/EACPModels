#pragma once

#include "RaceTrack.h"

#include <string>
#include <string_view>

namespace RacewayDemo
{
inline constexpr auto mostCars = 12;

// The order of a car's wheels in every list of four.
enum class Wheel
{
    FrontLeft,
    FrontRight,
    RearLeft,
    RearRight
};

// What the race needs to know of a car: the `racewayCar` extras.
struct CarShape
{
    float length = 4.7f;
    float width = 2.f;
    float wheelBase = 2.7f;
    float trackFront = 1.68f;
    float trackRear = 1.66f;
    float wheelRadius = 0.34f;
    // In car space: the tailpipes' ends, where the floor meets the road when
    // the car bottoms out, and the headlamps.
    Vector<Vec3> exhausts {};
    Vector<Vec3> skidPoints {};
    Vector<Vec3> headlamps {};

    // The hub in car space, for a Wheel.
    Vec3 hubOf(int wheel) const;
};

// What the model calls a car's node or material: "Car" of car 3 is Car_03.
std::string nameOfCarPart(std::string_view part, int car);

// Cars the model has as Car_00, Car_01 and on, safe values standing in for
// missing extras. Always at least one.
Vector<CarShape> findCarShapes(const Model& model);

struct RaceSettings
{
    // One per car, at most mostCars. Car 0 leads over the start line, car 1
    // follows, and so on.
    Vector<CarShape> cars {CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {},
                           CarShape {}};

    // The kerbs' cross section: from the road edge outward, and how high the
    // far side stands above the road.
    float kerbWidth = 1.2f;
    float kerbHeight = 0.07f;
};

struct WheelState
{
    // Radians about the car's up, positive to the left; 0 at the rear.
    float steer = 0.f;
    // Radians about the axle, in [0, 2 pi): slower than the road at speed, for
    // the eye to follow it.
    float spin = 0.f;
    // Metres the hub stands above its place in the car at rest.
    float travel = 0.f;
    // 0 rolling to 1 fully locked or spinning.
    float slip = 0.f;
    bool onKerb = false;
    bool offRoad = false;
    // Where the tyre meets the ground.
    Vec3 contact;
};

struct CarState
{
    // The car's origin on the road, facing its +Z.
    Vec3 position;
    Quat rotation;
    Vec3 velocity;

    // Metres past the start line, in [0, lap length), and left of the centre
    // line.
    double distance = 0.0;
    float lateral = 0.f;

    // Metres a second along the path.
    float speed = 0.f;

    // The sprung mass on its springs, relative to the car: radians, positive
    // with the left side up and with the nose down, and metres up.
    float roll = 0.f;
    float pitch = 0.f;
    float heave = 0.f;

    float throttle = 0.f;
    float brake = 0.f;
    float brakeHeat = 0.f;
    int gear = 1;
    // 0 to 1: how hard the floor scrapes the road.
    float underbodyContact = 0.f;
    bool onKerb = false;

    Array<WheelState, 4> wheels;

    Mat4 world() const;
    // What the springs add to the body, in car space.
    Mat4 bodyMotion() const;
    Vec3 forward() const { return rotation * Vec3 {0.f, 0.f, 1.f}; }
    Vec3 left() const { return rotation * Vec3 {1.f, 0.f, 0.f}; }
    Vec3 up() const { return rotation * Vec3 {0.f, 1.f, 0.f}; }
    // A point given in car space, carried by the body.
    Vec3 bodyPoint(const Vec3& point) const;
};

struct RaceMoment
{
    Vector<CarState> cars {};
};

// A lap of racing that repeats without a seam. Everything is worked out at
// construction; raceAt and carAt are pure functions of their time.
class Race
{
public:
    explicit Race(RaceTrack trackToUse, const RaceSettings& settingsToUse = {});

    RaceMoment raceAt(double seconds) const;
    // One car of raceAt, for a share of the work.
    CarState carAt(int car, double seconds) const;

    double getLapSeconds() const { return lapSeconds; }
    int getCarCount() const { return runs.size(); }
    const RaceTrack& getTrack() const { return track; }
    const CarShape& getShape(int car) const { return settings.cars[car]; }

    // How high the kerb stands under a point this far past the road edge.
    float kerbRise(float pastEdge) const;

private:
    friend class RaceBuilder;

    struct WheelRun
    {
        LoopCurve slip;
        // Radians ahead of turning evenly.
        LoopCurve spinAhead;
        // Whole ones in a lap.
        double turns = 0.0;
    };

    // A car's lap: its line over distance, the rest over time.
    struct CarRun
    {
        LoopCurve line;
        LoopCurve ahead;
        LoopCurve yaw;
        LoopCurve speed;
        LoopCurve roll;
        LoopCurve pitch;
        LoopCurve heave;
        LoopCurve steer;
        LoopCurve throttle;
        LoopCurve brake;
        LoopCurve brakeHeat;
        LoopCurve underbodyContact;
        Vector<int> gears;
        Array<WheelRun, 4> wheels;
    };

    void placeWheels(CarState& state, int car, double seconds) const;

    RaceTrack track;
    RaceSettings settings;
    Vector<CarRun> runs;
    double lapSeconds = 1.0;
};

// Poses the cars' nodes in a list of world matrices, one per node of the
// model, for ModelDeformation::nodeWorldMatrices. Start the list from
// worldMatrices(model). Nodes below Car_NN, Body_NN, Wheel??_NN and Hub??_NN
// follow the nearest of them; cars the race does not have shrink to nothing.
class CarNodes
{
public:
    CarNodes() = default;
    explicit CarNodes(const Model& model);

    void place(const RaceMoment& moment, Vector<Mat4>& nodeMatrices) const;

private:
    enum class Part
    {
        Car,
        Body,
        Wheel,
        Hub
    };

    struct Piece
    {
        int node = -1;
        int car = 0;
        Part part = Part::Car;
        int wheel = 0;
        // The hub in car space at rest, and the node about that hub; for the
        // rest of the car, the node in car space.
        Vec3 hub {};
        Mat4 rest {};
    };

    void gather(const Model& model,
                Span<const Mat4> worlds,
                const Mat4& intoCar,
                int node,
                Piece piece);

    Vector<Piece> pieces;
};
} // namespace RacewayDemo
