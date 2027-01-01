#include "TakeAnalysis.h"

#include "TakeTracks.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto takeSamplesPerSecond = 60.f;

constexpr auto shortestPlant = 0.1f;
constexpr auto plantLift = 0.05f;
constexpr auto plantSpeed = 0.25f;
constexpr auto liftOffLift = 0.08f;
constexpr auto liftOffSpeed = 0.6f;
constexpr auto farthestSlide = 0.03f;

constexpr auto shortestStill = 0.25f;
constexpr auto stillSpeed = 0.3f;
constexpr auto stirringSpeed = 0.45f;

// Of the pelvis's height at rest.
constexpr auto standingHeight = 0.75f;
constexpr auto lowHeight = 0.55f;
constexpr auto risenHeight = 0.65f;
constexpr auto shortestLow = 0.2f;

constexpr auto shortestFlight = 0.12f;
constexpr auto flightSpeed = 0.5f;

BodyJoint ballOf(BodyLimb foot)
{
    return foot == BodyLimb::LeftFoot ? BodyJoint::LeftBall : BodyJoint::RightBall;
}

TimeSpan timesOf(const TakeTracks& tracks, const SampleRun& run)
{
    return {.start = tracks.timeAt(run.first), .end = tracks.timeAt(run.last)};
}

Vec3 meanPlace(const TakeTracks& tracks, const SampleRun& run, BodyJoint joint)
{
    auto sum = Vec3 {};

    for (int i = run.first; i <= run.last; ++i)
        sum += tracks.worldPlace(i, joint);

    return sum / static_cast<float>(run.last - run.first + 1);
}

Vector<SampleRun> findPlants(const TakeTracks& tracks, BodyLimb foot)
{
    auto ball = ballOf(foot);
    auto restHeight = tracks.rig.positionOf(ball).y;

    auto isDown = [&](int at, float lift, float speed)
    {
        return tracks.worldPlace(at, ball).y - restHeight < lift
               && tracks.worldSpeed(at, ball) < speed;
    };

    return findRuns(
        tracks.size(),
        tracks.samplesIn(shortestPlant),
        [&](int at) { return isDown(at, plantLift, plantSpeed); },
        [&](int first, int at)
        {
            auto slide =
                tracks.worldPlace(at, ball) - tracks.worldPlace(first, ball);
            return isDown(at, liftOffLift, liftOffSpeed)
                   && length(slide) < farthestSlide;
        });
}

float fastestJointSpeed(const TakeTracks& tracks, int at)
{
    auto fastest = 0.f;

    for (auto joint: bodyJoints())
        fastest = std::max(fastest, tracks.worldSpeed(at, joint));

    return fastest;
}

float uprightness(const BodyPlaces& body)
{
    return normalize(body.of(BodyJoint::Neck) - body.of(BodyJoint::Pelvis)).y;
}

float stanceWidth(const BodyPlaces& body)
{
    auto apart = body.of(BodyJoint::LeftBall) - body.of(BodyJoint::RightBall);
    return std::hypot(apart.x, apart.z);
}

Vector<StillMoment> findStillMoments(const TakeTracks& tracks)
{
    auto standing = tracks.rig.positionOf(BodyJoint::Pelvis).y * standingHeight;
    auto speeds = Vector<float> {};

    for (int i = 0; i < tracks.size(); ++i)
        speeds.add(fastestJointSpeed(tracks, i));

    auto isStill = [&](int at, float speed)
    {
        return tracks.bodies[at].of(BodyJoint::Pelvis).y > standing
               && speeds[at] < speed;
    };

    auto result = Vector<StillMoment> {};

    for (const auto& run: findRuns(
             tracks.size(),
             tracks.samplesIn(shortestStill),
             [&](int at) { return isStill(at, stillSpeed); },
             [&](int, int at) { return isStill(at, stirringSpeed); }))
    {
        const auto& body = tracks.bodies[(run.first + run.last) / 2];
        result.add({.time = timesOf(tracks, run),
                    .upright = uprightness(body),
                    .stanceWidth = stanceWidth(body)});
    }

    return result;
}

GroundlessMoment groundlessMoment(const TakeTracks& tracks,
                                  const SampleRun& run,
                                  GroundlessKind kind)
{
    auto first = tracks.bodies[run.first].of(BodyJoint::Pelvis).y;
    auto result = GroundlessMoment {.kind = kind,
                                    .time = timesOf(tracks, run),
                                    .lowestPelvis = first,
                                    .highestPelvis = first};

    for (int i = run.first; i <= run.last; ++i)
    {
        auto height = tracks.bodies[i].of(BodyJoint::Pelvis).y;
        result.lowestPelvis = std::min(result.lowestPelvis, height);
        result.highestPelvis = std::max(result.highestPelvis, height);
    }

    return result;
}

Vector<GroundlessMoment> findFlights(const TakeTracks& tracks,
                                     const Vector<PlantedFoot>& planted)
{
    auto result = Vector<GroundlessMoment> {};

    auto lowest = tracks.rig.positionOf(BodyJoint::Pelvis).y * lowHeight;

    auto isLifted = [&](int at, BodyJoint ball)
    { return tracks.liftOf(at, ball) > plantLift; };

    auto isOffFeet = [&](int at)
    {
        auto time = tracks.timeAt(at);
        return tracks.bodies[at].of(BodyJoint::Pelvis).y > lowest
               && isLifted(at, BodyJoint::LeftBall)
               && isLifted(at, BodyJoint::RightBall)
               && std::none_of(planted.begin(),
                               planted.end(),
                               [time](const PlantedFoot& plant)
                               { return plant.time.contains(time); });
    };

    for (const auto& run: findRuns(tracks.size(),
                                   tracks.samplesIn(shortestFlight),
                                   isOffFeet,
                                   [&](int, int at) { return isOffFeet(at); }))
    {
        auto fastest = 0.f;

        for (int i = run.first; i <= run.last; ++i)
            fastest =
                std::max(fastest, std::abs(tracks.climbOf(i, BodyJoint::Pelvis)));

        if (fastest > flightSpeed)
            result.add(groundlessMoment(tracks, run, GroundlessKind::Airborne));
    }

    return result;
}

Vector<GroundlessMoment> findLowMoments(const TakeTracks& tracks)
{
    auto rest = tracks.rig.positionOf(BodyJoint::Pelvis).y;
    auto result = Vector<GroundlessMoment> {};

    auto isUnder = [&](int at, float part)
    { return tracks.bodies[at].of(BodyJoint::Pelvis).y < rest * part; };

    for (const auto& run: findRuns(
             tracks.size(),
             tracks.samplesIn(shortestLow),
             [&](int at) { return isUnder(at, lowHeight); },
             [&](int, int at) { return isUnder(at, risenHeight); }))
        result.add(groundlessMoment(tracks, run, GroundlessKind::Low));

    return result;
}

void measureTravel(TakeAnalysis& analysis, const TakeTracks& tracks)
{
    const auto& footings = tracks.footings;

    for (int i = 1; i < footings.size(); ++i)
        analysis.distanceTravelled +=
            length(footings[i].position - footings[i - 1].position);

    analysis.distanceMoved =
        length(footings.back().position - footings.front().position);
}

void measurePelvis(TakeAnalysis& analysis, const TakeTracks& tracks)
{
    auto whole = groundlessMoment(
        tracks, {.first = 0, .last = tracks.size() - 1}, GroundlessKind::Low);
    analysis.lowestPelvis = whole.lowestPelvis;
    analysis.highestPelvis = whole.highestPelvis;
}

template <typename Moment>
void sortByStart(Vector<Moment>& moments)
{
    std::stable_sort(moments.begin(),
                     moments.end(),
                     [](const Moment& a, const Moment& b)
                     { return a.time.start < b.time.start; });
}

Vec3 acrossMirror(const Vec3& place)
{
    return {-place.x, place.y, place.z};
}
} // namespace

const Array<BodyLimb, 4>& bodyLimbs()
{
    static constexpr auto limbs = Array<BodyLimb, 4> {BodyLimb::LeftHand,
                                                      BodyLimb::RightHand,
                                                      BodyLimb::LeftFoot,
                                                      BodyLimb::RightFoot};
    return limbs;
}

bool isHand(BodyLimb limb)
{
    return limb == BodyLimb::LeftHand || limb == BodyLimb::RightHand;
}

BodyLimb mirrored(BodyLimb limb)
{
    return static_cast<BodyLimb>(static_cast<int>(limb) ^ 1);
}

BodyJoint endJointOf(BodyLimb limb)
{
    switch (limb)
    {
        case BodyLimb::LeftHand:
            return BodyJoint::LeftHand;
        case BodyLimb::RightHand:
            return BodyJoint::RightHand;
        case BodyLimb::LeftFoot:
            return BodyJoint::LeftFoot;
        case BodyLimb::RightFoot:
            break;
    }

    return BodyJoint::RightFoot;
}

int TakeTracks::samplesIn(float seconds) const
{
    return std::max(static_cast<int>(std::lround(seconds / step)), 1);
}

Vec3 TakeTracks::worldPlace(int index, BodyJoint joint) const
{
    return footings[index].toWorld(bodies[index].of(joint));
}

float TakeTracks::liftOf(int index, BodyJoint joint) const
{
    return bodies[index].of(joint).y - rig.positionOf(joint).y;
}

float TakeTracks::worldSpeed(int index, BodyJoint joint) const
{
    auto run = around(index);
    return length(worldPlace(run.last, joint) - worldPlace(run.first, joint))
           / secondsIn(run);
}

float TakeTracks::climbOf(int index, BodyJoint joint) const
{
    auto run = around(index);
    return (bodies[run.last].of(joint).y - bodies[run.first].of(joint).y)
           / secondsIn(run);
}

float TakeTracks::turnRateOf(int index) const
{
    auto run = around(index);
    return (footings[run.last].heading - footings[run.first].heading)
           / secondsIn(run);
}

SampleRun TakeTracks::around(int index) const
{
    return {.first = std::max(index - 1, 0),
            .last = std::min(index + 1, size() - 1)};
}

float TakeTracks::secondsIn(const SampleRun& run) const
{
    return static_cast<float>(std::max(run.last - run.first, 1)) * step;
}

TakeTracks trackTake(const MotionTake& take)
{
    auto steps = std::max(
        static_cast<int>(std::lround(take.getDuration() * takeSamplesPerSecond)), 1);
    auto tracks = TakeTracks {.rig = take.getRig()};

    if (take.getDuration() > 0.f)
        tracks.step = take.getDuration() / static_cast<float>(steps);
    else
        steps = 0;

    for (int i = 0; i <= steps; ++i)
    {
        auto moment = take.at(tracks.timeAt(i));
        tracks.footings.add(moment.footing);
        tracks.bodies.add(jointPlaces(tracks.rig, moment.body));
    }

    return tracks;
}

Vector<SampleRun> findRuns(int count,
                           int shortest,
                           const std::function<bool(int)>& enters,
                           const std::function<bool(int first, int at)>& stays)
{
    auto result = Vector<SampleRun> {};

    for (int i = 0; i < count; ++i)
    {
        if (!enters(i))
            continue;

        auto run = SampleRun {.first = i, .last = i};

        while (run.last + 1 < count && stays(run.first, run.last + 1))
            ++run.last;

        if (run.last - run.first >= shortest)
            result.add(run);

        i = run.last;
    }

    return result;
}

TakeAnalysis analyseTake(const MotionTake& take)
{
    auto tracks = trackTake(take);
    auto result = TakeAnalysis {.duration = take.getDuration()};
    measureTravel(result, tracks);
    measurePelvis(result, tracks);

    for (auto foot: {BodyLimb::LeftFoot, BodyLimb::RightFoot})
    {
        for (const auto& run: findPlants(tracks, foot))
            result.planted.add({.foot = foot,
                                .time = timesOf(tracks, run),
                                .place = meanPlace(tracks, run, ballOf(foot))});
    }

    sortByStart(result.planted);
    result.still = findStillMoments(tracks);
    result.groundless = findFlights(tracks, result.planted);

    auto low = findLowMoments(tracks);

    for (const auto& moment: low)
        result.groundless.add(moment);

    sortByStart(result.groundless);

    for (const auto& strike: findStrikes(tracks))
    {
        auto isOnFloor =
            std::any_of(low.begin(),
                        low.end(),
                        [&](const GroundlessMoment& moment)
                        { return moment.time.contains(strike.contact); });

        if (!isOnFloor)
            result.strikes.add(strike);
    }

    std::stable_sort(result.strikes.begin(),
                     result.strikes.end(),
                     [](const LimbStrike& a, const LimbStrike& b)
                     { return a.peak < b.peak; });

    return result;
}

TakeAnalysis mirrored(const TakeAnalysis& analysis)
{
    auto result = analysis;

    for (auto& strike: result.strikes)
    {
        strike.limb = mirrored(strike.limb);
        strike.place = acrossMirror(strike.place);
        strike.direction = acrossMirror(strike.direction);
    }

    for (auto& plant: result.planted)
    {
        plant.foot = mirrored(plant.foot);
        plant.place = acrossMirror(plant.place);
    }

    return result;
}
} // namespace EACPModels
