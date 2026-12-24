#include "RaceCameras.h"

#include <algorithm>
#include <cmath>

namespace RacewayDemo
{
namespace
{
constexpr auto farthest = 4000.f;
constexpr auto up = Vec3 {0.f, 1.f, 0.f};

SceneCamera lookingAt(const Vec3& eye, const Vec3& target, float fov, float nearest)
{
    return cameraLookingAt(eye, target, fov, nearest, farthest);
}

// The angle a picture this high takes up from this far.
float angleOf(float height, float distance)
{
    return 2.f * std::atan2(0.5f * height, distance);
}

// The unrest of a hand on a tripod, or of a mount: -1 to 1, never repeating
// within a shot.
Vec3 unrest(double seconds, float rate)
{
    auto wave = [&](double pace, double phase)
    { return static_cast<float>(std::sin(seconds * rate * pace + phase)); };

    return {0.6f * wave(1.0, 0.3) + 0.4f * wave(2.33, 1.9),
            0.6f * wave(1.27, 2.1) + 0.4f * wave(2.81, 0.7),
            0.6f * wave(0.83, 4.0) + 0.4f * wave(2.09, 3.1)};
}
} // namespace

RaceCameras::RaceCameras(const Race& raceToShow)
    : race(raceToShow)
{
}

Vector<RaceCameras::Shot> RaceCameras::shotList()
{
    using Cameras = RaceCameras;

    return {{"Into the hairpin", 0.9, 5.4, &Cameras::intoHairpin},
            {"Hairpin crane", 5.4, 9.6, &Cameras::hairpinCrane},
            {"Chase", 9.6, 13.4, &Cameras::chase},
            {"Helicopter", 13.4, 17.6, &Cameras::helicopter},
            {"Kerb", 17.6, 20.6, &Cameras::kerb},
            {"Wheel arch", 20.6, 24.2, &Cameras::wheelArch},
            {"Through the esses", 24.2, 27.9, &Cameras::essesPan},
            {"Bumper", 27.9, 31.6, &Cameras::bumper},
            {"Back straight", 31.6, 35.3, &Cameras::backStraightPan},
            {"Banked corner", 35.3, 37.6, &Cameras::bankedCorner},
            {"Side by side", 37.6, 41.1, &Cameras::sideBySide},
            {"Finish line", 41.1, 43.1, &Cameras::finishLine}};
}

int RaceCameras::shotCount() const
{
    return shots.size();
}

double RaceCameras::secondsAt(int shot) const
{
    return shots[shot].start;
}

double RaceCameras::secondsIntoBroadcast(double seconds) const
{
    auto time = wrapped(seconds, race.getLapSeconds());
    return time < shots.front().start ? time + race.getLapSeconds() : time;
}

int RaceCameras::shotAt(double seconds) const
{
    auto time = secondsIntoBroadcast(seconds);
    auto index = shots.size() - 1;

    while (index > 0 && shots[index].start > time)
        --index;

    return index;
}

CameraShot RaceCameras::at(double seconds) const
{
    auto time = secondsIntoBroadcast(seconds);
    auto index = shotAt(seconds);
    const auto& shot = shots[index];
    auto into = static_cast<float>((time - shot.start)
                                   / std::max(shot.end - shot.start, 0.1));
    auto shown = (this->*shot.draw)(time, into);
    shown.name = shot.name;
    shown.index = index;
    return shown;
}

int RaceCameras::carInPack(int wanted) const
{
    return std::min(wanted, race.getCarCount() - 1);
}

Vec3 RaceCameras::betweenCars(int first,
                              int second,
                              double seconds,
                              float share) const
{
    return lerp(race.carAt(carInPack(first), seconds).position,
                race.carAt(carInPack(second), seconds).position,
                share);
}

Vec3 RaceCameras::betweenLeaders(double seconds) const
{
    return betweenCars(0, 1, seconds);
}

Vec3 RaceCameras::subjectAt(int car, double seconds) const
{
    return car == bothLeaders ? betweenLeaders(seconds)
                              : race.carAt(car, seconds).position;
}

Vec3 RaceCameras::beside(double distance, float lateral, float height) const
{
    auto spot = race.getTrack().at(distance);
    auto left = normalize(Vec3 {spot.left.x, 0.f, spot.left.z});
    return spot.position + left * lateral + up * height;
}

CameraShot RaceCameras::panFrom(const Vec3& eye,
                                int car,
                                double seconds,
                                const Lens& lens) const
{
    constexpr auto nearest = 0.5f;
    constexpr auto unsteadiness = 0.012f;
    // As a share of the picture's height.
    constexpr auto furthestBehind = 0.16f;
    auto position = subjectAt(car, seconds);
    auto distance = length(position - eye);
    auto fov =
        std::clamp(angleOf(lens.frameHeight, distance), lens.narrowest, lens.widest);
    auto drift = 1.f + 0.6f * unrest(seconds, 1.7f).x;
    auto behind = subjectAt(car, seconds - lens.lag * drift) - position;
    auto allowed = furthestBehind * 2.f * distance * std::tan(0.5f * fov);
    auto trailing =
        position + behind * (allowed / std::max(length(behind) + allowed, 1e-3f));
    auto shake = unrest(seconds, 4.f) * (unsteadiness * fov * distance);

    auto shot = CameraShot {};
    shot.camera =
        lookingAt(eye, trailing + up * lens.aimHeight + shake, fov, nearest);
    shot.focusDistance =
        std::max(dot(position - eye, shot.camera.forward()), nearest);
    shot.fNumber = lens.fNumber;
    return shot;
}

// Head on from the run-off, the two leaders braking side by side.
CameraShot RaceCameras::intoHairpin(double seconds, float) const
{
    auto brakingEnd = race.getTrack().at(250.0);
    auto eye = brakingEnd.position + brakingEnd.tangent * 58.f + up * 1.9f;
    auto lens = Lens {.frameHeight = 5.4f,
                      .narrowest = 0.028f,
                      .fNumber = 4.f,
                      .lag = 0.02f,
                      .aimHeight = 1.1f};
    return panFrom(eye, bothLeaders, seconds, lens);
}

// Rises over the corner, and leaves the leaders for the cars behind them.
CameraShot RaceCameras::hairpinCrane(double seconds, float into) const
{
    constexpr auto apex = 296.0;
    auto rise = smoothStep(0.f, 1.f, into);
    auto eye = beside(apex + 12.0 * rise, 13.f + 3.f * rise, 2.2f + 8.5f * rise);
    auto subject = lerp(betweenLeaders(seconds - 0.1),
                        betweenCars(2, 3, seconds - 0.1),
                        smoothStep(0.4f, 0.85f, into))
                   + up * 0.4f;

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, subject, std::lerp(0.62f, 0.72f, rise), 0.3f);
    shot.focusDistance = length(subject - eye);
    return shot;
}

CameraShot RaceCameras::chaseCar(int car, double seconds) const
{
    constexpr auto samples = 6;
    constexpr auto swing = 0.42;
    auto state = race.carAt(car, seconds);
    auto heading = Vec3 {};

    for (int i = 0; i < samples; ++i)
    {
        auto before = race.carAt(car, seconds - swing * i / (samples - 1));
        heading = heading + before.forward();
    }

    heading = normalize(heading);
    auto rumble = unrest(seconds, 23.f) * (0.004f + (state.onKerb ? 0.012f : 0.f));
    auto eye = state.position - heading * 5.9f + state.up() * 1.75f + rumble;
    auto target = state.position + heading * 7.f + state.up() * 0.75f;

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, target, 0.86f, 0.15f);
    shot.name = "Chase";
    shot.focusDistance = 7.f;
    return shot;
}

CameraShot RaceCameras::chase(double seconds, float) const
{
    return chaseCar(carInPack(4), seconds);
}

// Swoops down beside the cars leaving the hairpin, the stand behind them.
CameraShot RaceCameras::helicopter(double seconds, float into) const
{
    constexpr auto smoothing = 5;
    auto low = smoothStep(0.f, 1.f, into);
    auto backToTheSecond = std::lerp(0.5f, 0.3f, into);
    auto subject = Vec3 {};

    for (int i = -smoothing; i <= smoothing; ++i)
        subject = subject + betweenCars(9, 10, seconds + 0.08 * i, backToTheSecond);

    subject = subject * (1.f / (2 * smoothing + 1));
    auto turn = std::lerp(0.35f, 1.25f, into);
    auto reach = std::lerp(23.f, 16.5f, low);
    auto offset = Vec3 {
        reach * std::cos(turn), std::lerp(9.5f, 5.2f, low), reach * std::sin(turn)};
    auto hover = unrest(seconds, 1.1f) * 0.2f;

    auto shot = CameraShot {};
    shot.camera = lookingAt(subject + offset + hover,
                            subject + up * 1.6f,
                            std::lerp(0.58f, 0.68f, low),
                            0.5f);
    shot.focusDistance = length(offset);
    return shot;
}

// On the inside kerb's edge, the pack filling the picture as it goes by.
CameraShot RaceCameras::kerb(double seconds, float) const
{
    constexpr auto place = 738.0;
    auto eye = beside(place, -8.1f, 0.42f);
    auto target = beside(place - 26.0, -3.6f, 0.75f);
    auto moment = race.raceAt(seconds);
    auto gust = 0.f;

    for (const auto& car: moment.cars)
    {
        auto away = length(car.position - eye);
        gust += car.speed / (12.f + away * away);
    }

    auto shake = unrest(seconds, 38.f) * std::min(gust * 0.05f, 0.09f);

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, target + shake, 0.62f, 0.08f);
    shot.focusDistance = 14.f;
    shot.fNumber = 4.f;
    return shot;
}

CameraShot RaceCameras::onboardAt(double seconds) const
{
    auto car = carInPack(2);
    auto state = race.carAt(car, seconds);
    const auto& shape = race.getShape(car);
    auto hub = shape.hubOf(static_cast<int>(Wheel::FrontLeft));
    auto buzz = unrest(seconds, 61.f)
                * (0.0012f + 0.00004f * state.speed
                   + (state.wheels[0].onKerb ? 0.007f : 0.f));
    auto eye = state.bodyPoint(Vec3 {0.5f * shape.width + 0.52f, 0.74f, hub.z - 1.5f}
                               + buzz);
    auto target = state.bodyPoint({0.5f * shape.width - 0.05f, 0.42f, hub.z + 0.5f});

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, target, 0.92f, 0.05f);
    shot.name = "Onboard";
    shot.focusDistance = 2.f;
    return shot;
}

CameraShot RaceCameras::wheelArch(double seconds, float) const
{
    return onboardAt(seconds);
}

CameraShot RaceCameras::essesPan(double seconds, float) const
{
    auto lens = Lens {.frameHeight = 4.4f, .widest = 0.42f, .fNumber = 3.2f};
    return panFrom(beside(1096.0, -13.f, 3.1f), carInPack(1), seconds, lens);
}

CameraShot RaceCameras::bumper(double seconds, float) const
{
    auto car = carInPack(3);
    auto state = race.carAt(car, seconds);
    const auto& shape = race.getShape(car);
    auto front = 0.5f * shape.length + 0.12f;
    auto buzz = unrest(seconds, 47.f) * (0.002f + (state.onKerb ? 0.01f : 0.f));
    auto eye = state.bodyPoint(Vec3 {0.f, 0.52f, front} + buzz);
    auto target = state.bodyPoint({0.f, 0.5f, front + 12.f});

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, target, 0.74f, 0.06f);
    shot.focusDistance = 15.f;
    return shot;
}

CameraShot RaceCameras::backStraightPan(double seconds, float) const
{
    auto lens = Lens {.frameHeight = 4.4f, .widest = 0.4f, .fNumber = 3.2f};
    return panFrom(beside(1352.0, -11.5f, 1.9f), carInPack(1), seconds, lens);
}

CameraShot RaceCameras::bankedCorner(double seconds, float) const
{
    auto lens = Lens {.frameHeight = 5.2f, .widest = 0.5f, .fNumber = 4.f};
    return panFrom(beside(1496.0, -10.f, 5.f), 0, seconds, lens);
}

// A camera car ahead of the two leaders, that moves over from the pit side to
// keep the second one in view as it falls in line.
CameraShot RaceCameras::sideBySide(double seconds, float into) const
{
    const auto& track = race.getTrack();
    auto middle = betweenLeaders(seconds);
    auto along = track.locate(middle).distance;
    auto falling = smoothStep(0.2f, 0.8f, into);
    auto rumble = unrest(seconds, 19.f) * 0.006f;
    auto eye = beside(along + std::lerp(9.5f, 15.f, falling),
                      std::lerp(-7.6f, 1.5f, falling),
                      std::lerp(1.15f, 1.9f, falling))
               + rumble;
    auto target = betweenLeaders(seconds - 0.012) + up * 0.55f;

    auto shot = CameraShot {};
    shot.camera = lookingAt(eye, target, std::lerp(0.7f, 0.56f, falling), 0.1f);
    shot.focusDistance = length(target - eye);
    shot.fNumber = 2.8f;
    return shot;
}

CameraShot RaceCameras::finishLine(double seconds, float) const
{
    auto lens =
        Lens {.frameHeight = 5.4f, .widest = 0.66f, .fNumber = 4.f, .lag = 0.03f};
    return panFrom(beside(14.0, -9.4f, 2.3f), 0, seconds, lens);
}

CameraShot RaceCameras::chaseAt(double seconds) const
{
    return chaseCar(carInPack(4), seconds);
}
} // namespace RacewayDemo
