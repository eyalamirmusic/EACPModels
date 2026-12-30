#include "FightCameras.h"

#include "GroupMoves.h"

#include <array>
#include <cmath>

namespace OverclockDemo
{
namespace
{
struct Framing
{
    Vec3 eye {};
    Vec3 target {};
    // Kept sharp.
    Vec3 subject {};
    float verticalFov = 0.7f;
    float fNumber = 2.8f;
};

float eased(float into)
{
    return into * into * (3.f - 2.f * into);
}

float mostlyEven(float into)
{
    return std::lerp(into, eased(into), 0.6f);
}

Framing between(const Framing& from, const Framing& to, float amount)
{
    return {.eye = lerp(from.eye, to.eye, amount),
            .target = lerp(from.target, to.target, amount),
            .subject = lerp(from.subject, to.subject, amount),
            .verticalFov = std::lerp(from.verticalFov, to.verticalFov, amount),
            .fNumber = std::lerp(from.fNumber, to.fNumber, amount)};
}

constexpr auto betweenFighters = Vec3 {0.f, 1.15f, 0.f};
constexpr auto vesperFace = Vec3 {0.f, 1.52f, 1.f};
constexpr auto wardenFace = Vec3 {0.f, 1.62f, -1.f};

// The last shot of the loop, which runs on over the seam to where the exchange
// starts.
constexpr auto exchangeCut = 3.6;

Framing aroundThePair(float into)
{
    auto time = std::lerp(
        lastShotFrom, loopSeconds + exchangeCut, static_cast<double>(into));
    // Vesper is still on the way back from the wall as it opens.
    auto arrived = smoothly(85.4, 88.4, time);
    auto target = lerp(
        betweenBodiesAt(time) + Vec3 {0.f, 0.2f, 0.f}, betweenFighters, arrived);
    auto angle = std::lerp(0.75f, 2.3f, mostlyEven(into));
    auto distance = std::lerp(4.2f, 3.5f, eased(into));
    auto eye = Vec3 {std::sin(angle) * distance,
                     std::lerp(1.0f, 1.65f, eased(into)),
                     std::cos(angle) * distance};
    return {.eye = eye,
            .target = target,
            .subject = target,
            .verticalFov = 0.72f,
            .fNumber = 4.f};
}

Framing alongTheWetRoad(float into)
{
    return between({.eye = {-3.3f, 0.28f, 3.9f},
                    .target = {0.f, 1.05f, 0.2f},
                    .subject = vesperFace,
                    .verticalFov = 0.78f},
                   {.eye = {-3.5f, 0.38f, -2.7f},
                    .target = {0.f, 1.1f, -0.2f},
                    .subject = wardenFace,
                    .verticalFov = 0.78f},
                   mostlyEven(into));
}

Framing overVespersShoulder(float into)
{
    return between({.eye = {1.5f, 1.75f, 7.6f},
                    .target = {0.f, 1.25f, 0.f},
                    .subject = vesperFace,
                    .verticalFov = 0.62f},
                   {.eye = {0.95f, 1.62f, 2.7f},
                    .target = {-0.05f, 1.35f, -1.f},
                    .subject = wardenFace,
                    .verticalFov = 0.62f},
                   mostlyEven(into));
}

Framing vesperCloseUp(float into)
{
    return between({.eye = {-1.35f, 1.42f, -1.15f},
                    .target = {0.05f, 1.36f, 1.f},
                    .subject = vesperFace,
                    .verticalFov = 0.5f},
                   {.eye = {-1.0f, 1.5f, -0.45f},
                    .target = {0.02f, 1.47f, 1.f},
                    .subject = vesperFace,
                    .verticalFov = 0.44f},
                   mostlyEven(into));
}

// The shots over the choreographed stretches move with the fight, so they go by
// the loop's time rather than by how far into the shot it is.
float secondsBetween(double from, double to, float into)
{
    return static_cast<float>(std::lerp(from, to, static_cast<double>(into)));
}

constexpr auto wetRoadCut = 8.1;
constexpr auto elbowsCut = 13.1;
constexpr auto sweepsCut = 15.2;
constexpr auto clashCut = 18.0;
constexpr auto shoulderCut = 21.6;
constexpr auto catchCut = 25.0;
constexpr auto wallCut = 27.75;
constexpr auto returnCut = 31.0;
constexpr auto cratesCut = 36.2;
constexpr auto hipThrowCut = 38.5;
constexpr auto eastWallCut = 40.5;
constexpr auto afterCut = 42.8;
constexpr auto closeUpCut = 44.7;
constexpr auto doorsCut = 46.9;
constexpr auto behindCut = 49.6;
constexpr auto ringCut = 52.2;
constexpr auto batonCut = 57.9;
constexpr auto vaultCut = 60.3;
constexpr auto slideCut = 62.9;
constexpr auto layoutCut = 66.0;
constexpr auto turnedCut = 68.5;
constexpr auto lowSweepCut = 72.35;
constexpr auto overCut = 74.62;
constexpr auto kerbCut = 76.5;
constexpr auto brokenStackCut = 79.0;
constexpr auto breathCut = 83.0;

struct Orbit
{
    // From the line between the two, in radians.
    float angle = 0.f;
    float distance = 3.f;
    // From the hips.
    float height = 0.f;
};

// Round the pair, at an angle to the line between them.
Framing roundThePairAt(double time, const Orbit& from, const Orbit& to, float into)
{
    auto middle = betweenBodiesAt(time);
    auto apart = bodyAt(vesper, time) - bodyAt(warden, time);
    auto angle = std::atan2(apart.x, apart.z)
                 + std::lerp(from.angle, to.angle, mostlyEven(into));
    auto distance = std::lerp(from.distance, to.distance, eased(into));
    auto target = middle + Vec3 {0.f, 0.12f, 0.f};
    return {.eye = middle
                   + Vec3 {std::sin(angle) * distance,
                           std::lerp(from.height, to.height, eased(into)),
                           std::cos(angle) * distance},
            .target = target,
            .subject = target,
            .verticalFov = 0.72f,
            .fNumber = 5.6f};
}

Framing insideTheElbows(float into)
{
    return roundThePairAt(secondsBetween(elbowsCut, sweepsCut, into),
                          {.angle = 1.15f, .distance = 2.6f, .height = 0.45f},
                          {.angle = 1.85f, .distance = 2.35f, .height = 0.25f},
                          into);
}

Framing lowForTheSweeps(float into)
{
    auto framing =
        roundThePairAt(secondsBetween(sweepsCut, clashCut, into),
                       {.angle = 1.3f, .distance = 3.1f, .height = -0.5f},
                       {.angle = 1.2f, .distance = 2.7f, .height = -0.15f},
                       into);
    framing.target.y -= 0.22f;
    return framing;
}

Framing backFromTheClash(float into)
{
    return roundThePairAt(secondsBetween(clashCut, shoulderCut, into),
                          {.angle = 1.25f, .distance = 2.9f, .height = -0.1f},
                          {.angle = 1.95f, .distance = 4.4f, .height = 0.7f},
                          into);
}

Framing upTheCrates(float into)
{
    auto time = secondsBetween(cratesCut, hipThrowCut, into);
    auto body = bodyAt(vesper, time);
    auto target = lerp(body, betweenBodiesAt(time), 0.2f);
    return {.eye = lerp(Vec3 {-1.6f, 0.85f, 6.f},
                        Vec3 {2.3f, 1.05f, 7.1f},
                        mostlyEven(into)),
            .target = target,
            .subject = body,
            .verticalFov = std::lerp(0.78f, 0.62f, eased(into)),
            .fNumber = 5.6f};
}

Framing roundTheHipThrow(float into)
{
    auto time = secondsBetween(hipThrowCut, eastWallCut, into);
    auto settled = eased(std::min(into * 2.8f, 1.f));
    auto leap = lerp(bodyAt(vesper, time), betweenBodiesAt(time), 0.35f);
    auto hold = lerp(betweenBodiesAt(time), Vec3 {3.5f, 1.05f, 0.1f}, 0.5f);
    auto target = lerp(leap, hold, settled);
    return {.eye = lerp(
                Vec3 {2.1f, 1.f, 3.9f}, Vec3 {3.5f, 0.6f, 3.5f}, mostlyEven(into)),
            .target = target,
            .subject = target,
            .verticalFov = 0.76f,
            .fNumber = 5.6f};
}

Framing intoTheEastWall(float into)
{
    auto time = secondsBetween(eastWallCut, afterCut, into);
    auto body = bodyAt(warden, time);
    auto closing = eased(std::min(into * 2.6f, 1.f));
    return {.eye =
                lerp(Vec3 {1.2f, 1.4f, 4.5f}, Vec3 {2.5f, 0.7f, 3.1f}, eased(into)),
            .target = body + Vec3 {-0.2f, 0.1f, 0.f},
            .subject = body,
            .verticalFov = std::lerp(0.82f, 0.62f, closing),
            .fNumber = 5.6f};
}

Framing afterTheThrow(float into)
{
    auto time = secondsBetween(afterCut, closeUpCut, into);
    auto target = lerp(bodyAt(vesper, time), betweenBodiesAt(time), 0.7f);
    return {.eye = lerp(
                Vec3 {0.6f, 1.5f, 4.6f}, Vec3 {-1.7f, 1.3f, 4.3f}, mostlyEven(into)),
            .target = target + Vec3 {0.f, 0.15f, 0.f},
            .subject = target,
            .verticalFov = 0.76f,
            .fNumber = 5.6f};
}

// Beside the line between them, a little to one side, drifting round.
Framing besideTheExchange(float into)
{
    auto time = secondsBetween(exchangeCut, wetRoadCut, into);
    auto middle = betweenBodiesAt(time);
    auto apart = bodyAt(vesper, time) - bodyAt(warden, time);
    auto along = std::atan2(apart.x, apart.z);
    auto angle = along + std::lerp(-1.95f, -1.2f, mostlyEven(into));
    auto distance = std::lerp(3.15f, 2.95f, eased(into));
    auto eye = middle
               + Vec3 {std::sin(angle) * distance,
                       std::lerp(0.25f, 0.55f, eased(into)),
                       std::cos(angle) * distance};
    auto target = middle + Vec3 {0.f, 0.03f, 0.f};
    return {.eye = eye,
            .target = target,
            .subject = target,
            .verticalFov = 0.72f,
            .fNumber = 5.6f};
}

Framing partingOnTheWetRoad(float into)
{
    auto time = secondsBetween(wetRoadCut, elbowsCut, into);
    auto framing = alongTheWetRoad(into);
    auto middle = betweenBodiesAt(time);
    framing.target = middle + Vec3 {0.f, 0.15f, 0.f};
    framing.subject = middle;
    framing.fNumber = 4.f;
    return framing;
}

Framing roundTheCatch(float into)
{
    auto time = secondsBetween(catchCut, wallCut, into);
    auto middle = betweenBodiesAt(time);
    auto centre = lerp(middle, Vec3 {0.f, 1.05f, -0.2f}, 0.6f);
    auto angle = std::lerp(1.2f, 2.0f, mostlyEven(into));
    auto distance = std::lerp(3.4f, 4.6f, eased(into));
    return {.eye = centre
                   + Vec3 {std::sin(angle) * distance,
                           std::lerp(0.1f, 0.75f, eased(into)),
                           std::cos(angle) * distance},
            .target = centre,
            .subject = centre,
            .verticalFov = 0.75f,
            .fNumber = 5.6f};
}

Framing upTheWall(float into)
{
    auto time = secondsBetween(wallCut, returnCut, into);
    auto body = bodyAt(vesper, time);
    auto eye = lerp(Vec3 {-0.9f, 2.f, 4.4f}, Vec3 {-2.7f, 1.05f, 2.9f}, eased(into));
    auto closing = eased(std::min(into * 2.6f, 1.f));
    return {.eye = eye,
            .target = body + Vec3 {0.2f, 0.1f, 0.f},
            .subject = body,
            .verticalFov = std::lerp(0.8f, 0.52f, closing),
            .fNumber = 5.6f};
}

Framing backToTheRoad(float into)
{
    auto time = secondsBetween(returnCut, cratesCut, into);
    auto body = bodyAt(vesper, time);
    auto middle = betweenBodiesAt(time);
    auto target = lerp(body, middle, std::lerp(0.35f, 1.f, eased(into)));
    auto eye = lerp(Vec3 {2.9f, 1.9f, 4.1f}, Vec3 {3.6f, 1.25f, 2.4f}, eased(into));
    return {.eye = eye,
            .target = target + Vec3 {0.f, 0.15f, 0.f},
            .subject = target,
            .verticalFov = 0.74f,
            .fNumber = 5.6f};
}

Framing asTheDoorsOpen(float into)
{
    return between({.eye = {2.7f, 1.15f, 4.5f},
                    .target = {0.3f, 1.15f, -2.5f},
                    .subject = {0.f, 1.3f, -1.4f},
                    .verticalFov = 0.78f,
                    .fNumber = 8.f},
                   {.eye = {2.35f, 1.5f, 3.7f},
                    .target = {0.2f, 1.05f, -2.4f},
                    .subject = {0.f, 1.3f, -1.4f},
                    .verticalFov = 0.78f,
                    .fNumber = 8.f},
                   mostlyEven(into));
}

Framing behindTheOthers(float into)
{
    return between({.eye = {0.5f, 0.6f, 14.f},
                    .target = {0.f, 1.2f, 1.f},
                    .subject = {0.f, 1.2f, 4.f},
                    .verticalFov = 0.72f,
                    .fNumber = 8.f},
                   {.eye = {-0.1f, 1.7f, 9.2f},
                    .target = {0.f, 1.f, 0.4f},
                    .subject = {0.f, 1.2f, 2.f},
                    .verticalFov = 0.72f,
                    .fNumber = 8.f},
                   mostlyEven(into));
}

using EyeTrack = MotionTrack<Vec3>;

// Goes its own way among the Wardens with an eye on Vesper.
Framing besideVesper(const EyeTrack& eye, double time, float ahead, float fov)
{
    auto body = bodyAt(vesper, time);
    auto next = bodyAt(vesper, time + 0.5);
    auto target = lerp(body, next, ahead);
    target.y = std::lerp(target.y, 0.9f, 0.45f);
    return {.eye = eye.at(time),
            .target = target,
            .subject = body,
            .verticalFov = fov,
            .fNumber = 8.f};
}

// For shots in the circuit world, whose lines blur only softens, and for wide
// ones, where so little of it shows that it is not worth its time.
Framing allSharp(Framing framing)
{
    framing.fNumber = 0.f;
    return framing;
}

Framing throughTheRing(float into)
{
    static const auto eye = EyeTrack {}
                                .add(ringCut, {0.15f, 2.1f, 6.2f}, 0.8f)
                                .add(53.4, {-0.2f, 1.3f, 4.f}, 1.f)
                                .add(54.5, {-0.7f, 1.55f, 2.4f}, 1.f)
                                .add(55.4, {-0.3f, 1.1f, 1.25f}, 1.f)
                                .add(56.3, {0.2f, 0.55f, -0.05f}, 1.f)
                                .add(57.1, {0.42f, 0.7f, -0.95f}, 1.f)
                                .add(batonCut, {0.5f, 1.1f, -1.6f}, 0.6f);
    return besideVesper(eye, secondsBetween(ringCut, batonCut, into), 0.4f, 0.86f);
}

Framing alongTheBaton(float into)
{
    static const auto eye = EyeTrack {}
                                .add(batonCut, {3.6f, 0.75f, -3.4f}, 0.6f)
                                .add(58.9, {4.f, 1.15f, -2.1f}, 1.f)
                                .add(59.7, {3.9f, 1.5f, -0.8f}, 1.f)
                                .add(vaultCut, {3.4f, 1.3f, 0.4f}, 0.6f);
    auto framing =
        besideVesper(eye, secondsBetween(batonCut, vaultCut, into), 0.2f, 0.8f);
    framing.target.x -= 0.35f;
    return allSharp(framing);
}

Framing overTheBack(float into)
{
    static const auto eye = EyeTrack {}
                                .add(vaultCut, {2.3f, 0.5f, 2.5f}, 0.6f)
                                .add(61.3, {1.3f, 0.75f, 3.3f}, 1.f)
                                .add(62.1, {0.2f, 1.45f, 4.f}, 1.f)
                                .add(slideCut, {-0.4f, 1.7f, 4.1f}, 0.6f);
    return allSharp(
        besideVesper(eye, secondsBetween(vaultCut, slideCut, into), 0.3f, 0.8f));
}

Framing underTheBaton(float into)
{
    static const auto eye = EyeTrack {}
                                .add(slideCut, {0.1f, 0.85f, -1.9f}, 0.5f)
                                .add(63.6, {0.12f, 0.6f, -1.95f}, 1.f)
                                .add(64.4, {0.2f, 0.6f, -2.2f}, 1.f)
                                .add(65.2, {0.2f, 0.85f, -2.7f}, 1.f)
                                .add(layoutCut, {-0.2f, 1.25f, -3.2f}, 0.6f);
    return allSharp(
        besideVesper(eye, secondsBetween(slideCut, layoutCut, into), 0.3f, 0.92f));
}

Framing theRingAgain(float into)
{
    return between({.eye = {-4.2f, 2.7f, -5.4f},
                    .target = {0.1f, 0.9f, -0.5f},
                    .subject = {-0.5f, 1.1f, -1.3f},
                    .verticalFov = 0.78f,
                    .fNumber = 0.f},
                   {.eye = {-3.7f, 1.75f, -5.f},
                    .target = {0.1f, 0.95f, -0.5f},
                    .subject = {-0.5f, 1.1f, -1.3f},
                    .verticalFov = 0.78f,
                    .fNumber = 0.f},
                   mostlyEven(into));
}

Framing batonAgainstBaton(float into)
{
    // Round to where neither hides the other by the time the batons meet.
    static const auto eye = EyeTrack {}
                                .add(turnedCut, {-3.5f, 1.35f, -1.5f}, 0.5f)
                                .add(69.9, {-2.5f, 1.3f, -2.9f}, 1.f)
                                .add(70.5, {-0.5f, 1.2f, -3.6f}, 0.8f)
                                .add(lowSweepCut, {-0.3f, 0.95f, -2.9f}, 0.4f);
    auto framing = between({.target = {-0.9f, 1.05f, -0.2f},
                            .subject = {-0.7f, 1.2f, -0.9f},
                            .verticalFov = 0.8f,
                            .fNumber = 8.f},
                           {.target = {0.35f, 0.75f, 0.f},
                            .subject = {0.2f, 1.f, 0.f},
                            .verticalFov = 0.8f,
                            .fNumber = 8.f},
                           mostlyEven(into));
    framing.eye = eye.at(secondsBetween(turnedCut, lowSweepCut, into));
    return allSharp(framing);
}

Framing underTheLowSweep(float into)
{
    return between({.eye = {-2.8f, 0.4f, 2.f},
                    .target = {0.f, 0.8f, 0.6f},
                    .subject = {0.f, 0.8f, 0.5f},
                    .verticalFov = 0.78f,
                    .fNumber = 8.f},
                   {.eye = {-2.9f, 0.7f, 0.7f},
                    .target = {-0.1f, 0.9f, 0.2f},
                    .subject = {-0.2f, 1.f, 0.f},
                    .verticalFov = 0.78f,
                    .fNumber = 8.f},
                   mostlyEven(into));
}

Framing overTheShoulderThrow(float into)
{
    return between({.eye = {-3.6f, 1.5f, -0.5f},
                    .target = {-0.2f, 1.1f, 0.2f},
                    .subject = {-0.2f, 1.2f, 0.f},
                    .verticalFov = 0.8f,
                    .fNumber = 8.f},
                   {.eye = {-3.f, 0.5f, 1.9f},
                    .target = {0.f, 0.55f, 2.5f},
                    .subject = {-0.1f, 0.4f, 3.4f},
                    .verticalFov = 0.86f,
                    .fNumber = 8.f},
                   mostlyEven(into));
}

Framing offTheKerb(float into)
{
    static const auto eye = EyeTrack {}
                                .add(kerbCut, {4.3f, 1.35f, 4.2f}, 0.6f)
                                .add(77.7, {4.2f, 0.95f, 3.4f}, 1.f)
                                .add(brokenStackCut, {3.5f, 0.75f, 3.3f}, 0.6f);
    auto time = secondsBetween(kerbCut, brokenStackCut, into);
    auto framing = besideVesper(eye, time, 0.4f, 0.8f);
    framing.target.x -= 0.6f * smoothly(77.4, 78.6, time);
    return framing;
}

Framing throughTheStack(float into)
{
    return between({.eye = {2.6f, 1.45f, -5.9f},
                    .target = {3.f, 0.95f, -2.2f},
                    .subject = {3.2f, 1.1f, -2.2f},
                    .verticalFov = 0.8f,
                    .fNumber = 8.f},
                   {.eye = {3.3f, 0.9f, -5.7f},
                    .target = {4.5f, 0.7f, -2.4f},
                    .subject = {4.6f, 0.8f, -2.6f},
                    .verticalFov = 0.8f,
                    .fNumber = 8.f},
                   mostlyEven(into));
}

Framing vesperAfterTheStack(float into)
{
    auto body = bodyAt(vesper, secondsBetween(breathCut, lastShotFrom, into));
    return {.eye = lerp(Vec3 {1.75f, 1.3f, -3.1f},
                        Vec3 {1.3f, 1.42f, -2.85f},
                        mostlyEven(into)),
            .target = {body.x, 1.22f, body.z},
            .subject = {body.x, 1.4f, body.z},
            .verticalFov = 0.56f};
}

struct TableEntry
{
    std::string_view name;
    double start = 0.0;
    Framing (*frame)(float into) = nullptr;
};

constexpr auto shotTable = std::array {
    TableEntry {"Beside the exchange", exchangeCut, besideTheExchange},
    TableEntry {"Along the wet road", wetRoadCut, partingOnTheWetRoad},
    TableEntry {"Inside the elbows", elbowsCut, insideTheElbows},
    TableEntry {"Low for the sweeps", sweepsCut, lowForTheSweeps},
    TableEntry {"Back from the clash", clashCut, backFromTheClash},
    TableEntry {"Over the shoulder", shoulderCut, overVespersShoulder},
    TableEntry {"Round the catch", catchCut, roundTheCatch},
    TableEntry {"Up the wall", wallCut, upTheWall},
    TableEntry {"Back to the road", returnCut, backToTheRoad},
    TableEntry {"Up the crates", cratesCut, upTheCrates},
    TableEntry {"Round the hip throw", hipThrowCut, roundTheHipThrow},
    TableEntry {"Into the east wall", eastWallCut, intoTheEastWall},
    TableEntry {"After the throw", afterCut, afterTheThrow},
    TableEntry {"Vesper", closeUpCut, vesperCloseUp},
    TableEntry {"As the doors open", doorsCut, asTheDoorsOpen},
    TableEntry {"Behind the others", behindCut, behindTheOthers},
    TableEntry {"Through the ring", ringCut, throughTheRing},
    TableEntry {"Along the baton", batonCut, alongTheBaton},
    TableEntry {"Over the back", vaultCut, overTheBack},
    TableEntry {"Under the baton", slideCut, underTheBaton},
    TableEntry {"The ring again", layoutCut, theRingAgain},
    TableEntry {"Baton against baton", turnedCut, batonAgainstBaton},
    TableEntry {"Under the low sweep", lowSweepCut, underTheLowSweep},
    TableEntry {"Over the shoulder throw", overCut, overTheShoulderThrow},
    TableEntry {"Off the kerb", kerbCut, offTheKerb},
    TableEntry {"Through the stack", brokenStackCut, throughTheStack},
    TableEntry {"After the stack", breathCut, vesperAfterTheStack},
    TableEntry {"Around the pair", lastShotFrom, aroundThePair}};

constexpr auto tableSize = static_cast<int>(shotTable.size());

double secondsIntoTable(double seconds)
{
    auto time = loopTime(seconds);
    return time < shotTable.front().start ? time + loopSeconds : time;
}

double endOf(int shot)
{
    return shot + 1 < tableSize ? shotTable[shot + 1].start
                                : shotTable.front().start + loopSeconds;
}

// A hand on the camera; whole waves per loop, so the seam does not show.
Vec3 handUnrest(double seconds)
{
    return {0.6f * loopWave(seconds, 23, 0.3f) + 0.4f * loopWave(seconds, 61, 1.9f),
            0.6f * loopWave(seconds, 31, 2.1f) + 0.4f * loopWave(seconds, 73, 0.7f),
            0.6f * loopWave(seconds, 19, 4.0f) + 0.4f * loopWave(seconds, 53, 3.1f)};
}
} // namespace

int FightCameras::shotCount()
{
    return tableSize;
}

double FightCameras::secondsAt(int shot)
{
    return shotTable[shot].start;
}

int FightCameras::shotAt(double seconds)
{
    auto time = secondsIntoTable(seconds);
    auto index = tableSize - 1;

    while (index > 0 && shotTable[index].start > time)
        --index;

    return index;
}

CameraShot FightCameras::at(double seconds)
{
    constexpr auto nearest = 0.08f;
    constexpr auto farthest = 400.f;
    constexpr auto unsteadiness = 0.006f;

    auto time = secondsIntoTable(seconds);
    auto index = shotAt(seconds);
    const auto& entry = shotTable[index];
    auto into =
        static_cast<float>((time - entry.start) / (endOf(index) - entry.start));
    auto framing = entry.frame(into);
    auto away = length(framing.target - framing.eye);
    auto target = framing.target + handUnrest(seconds) * (unsteadiness * away);

    auto shot = CameraShot {};
    shot.camera =
        cameraLookingAt(framing.eye, target, framing.verticalFov, nearest, farthest);
    shot.name = entry.name;
    shot.index = index;
    shot.focusDistance = depthOf(shot.camera, framing.subject);
    shot.fNumber = framing.fNumber;
    return shot;
}
} // namespace OverclockDemo
