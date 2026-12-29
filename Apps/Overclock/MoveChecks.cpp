#include "FightScene.h"

#include <algorithm>
#include <cstdio>

namespace OverclockDemo
{
namespace
{
constexpr auto clearanceStep = 1.0 / 30.0;

float distanceToSegment(const Vec3& place, const Vec3& from, const Vec3& to)
{
    auto along = to - from;
    auto squared = dot(along, along);
    auto into = squared > 0.f
                    ? std::clamp(dot(place - from, along) / squared, 0.f, 1.f)
                    : 0.f;
    return length(place - (from + along * into));
}

// Near enough: the nearest of points along one to the whole of the other.
float distanceBetween(const BodyCapsule& a, const BodyCapsule& b)
{
    constexpr auto samples = 6;

    auto nearest = distanceToSegment(b.from, a.from, a.to);

    for (int i = 1; i <= samples; ++i)
    {
        auto place = lerp(b.from, b.to, static_cast<float>(i) / samples);
        nearest = std::min(nearest, distanceToSegment(place, a.from, a.to));
    }

    return nearest;
}

struct Overlap
{
    float depth = 0.f;
    double time = 0.0;
    int one = 0;
    int other = 0;
    std::string_view part {};
    std::string_view otherPart {};
};

std::string describe(const Overlap& overlap)
{
    auto line = std::array<char, 160> {};
    std::snprintf(line.data(),
                  line.size(),
                  "  %4.1f cm at %6.2f s  fighter %d's %.*s, fighter %d's %.*s\n",
                  static_cast<double>(overlap.depth * 100.f),
                  overlap.time,
                  overlap.one,
                  static_cast<int>(overlap.part.size()),
                  overlap.part.data(),
                  overlap.other,
                  static_cast<int>(overlap.otherPart.size()),
                  overlap.otherPart.data());
    return line.data();
}

using Bodies = Vector<Vector<BodyCapsule>>;

Bodies bodiesIn(const FightPoser& poser, Pose& pose, double time)
{
    auto bodies = Bodies {};

    for (int fighter = 0; fighter < fighterCount; ++fighter)
        bodies.add(isGoneAt(fighter, time) ? Vector<BodyCapsule> {}
                                           : poser.capsulesOf(pose, fighter));

    return bodies;
}

void deepen(Overlap& worst, const Bodies& bodies, double time)
{
    for (const auto& part: bodies[worst.one])
    {
        for (const auto& other: bodies[worst.other])
        {
            auto depth = part.radius + other.radius - distanceBetween(part, other);

            if (depth > worst.depth)
            {
                worst.depth = depth;
                worst.time = time;
                worst.part = part.name;
                worst.otherPart = other.name;
            }
        }
    }
}

std::string describeOverlaps(const FightPoser& poser, double from, double to)
{
    constexpr auto worthTelling = 0.02f;

    auto pairs = Vector<Overlap> {};

    // By the second, as one long clinch would hide the others.
    for (auto second = from; second < to; second += 1.0)
        for (int one = 0; one < fighterCount; ++one)
            for (int other = one + 1; other < fighterCount; ++other)
                pairs.add({.one = one, .other = other});

    constexpr auto pairCount = fighterCount * (fighterCount - 1) / 2;

    for (auto time = from; time < to; time += clearanceStep)
    {
        auto pose = poser.poseAt(time);
        auto bodies = bodiesIn(poser, pose, time);
        auto first = static_cast<int>(time - from) * pairCount;

        for (int i = first; i < first + pairCount; ++i)
            deepen(pairs[i], bodies, time);
    }

    std::sort(pairs.begin(),
              pairs.end(),
              [](const Overlap& a, const Overlap& b) { return a.depth > b.depth; });

    auto report = std::string {};
    auto told = 0;

    for (const auto& pair: pairs)
    {
        if (pair.depth > worthTelling && told++ < 14)
            report += describe(pair);
    }

    return report;
}

float heightOverGround(const BodyCapsule& part)
{
    const auto& end = part.from.y < part.to.y ? part.from : part.to;
    return end.y - part.radius - groundAt(end);
}

// How deep each fallen body's limbs go from the blow to when it breaks up, and
// how far its trunk is from the ground by then.
std::string describeFallen(const FightPoser& poser)
{
    constexpr auto justBefore = 0.05;

    auto report =
        std::string {"Fallen bodies, by how far they are from the ground:\n"};

    for (const auto& fall: falls)
    {
        auto lowest = 1000.f;
        auto trunk = 0.f;
        auto lowestTime = fall.hit;
        auto lowestPart = std::string_view {""};

        for (auto time = fall.hit; time < fall.breaks - justBefore;
             time += clearanceStep)
        {
            auto pose = poser.poseAt(time);

            for (const auto& part: poser.capsulesOf(pose, fall.fighter))
            {
                auto height = heightOverGround(part);

                if (height < lowest)
                {
                    lowest = height;
                    lowestTime = time;
                    lowestPart = part.name;
                }

                if (part.name == "trunk")
                    trunk = height;
            }
        }

        auto line = std::array<char, 160> {};
        std::snprintf(line.data(),
                      line.size(),
                      "  fighter %d: %.1f cm, the %.*s at %.2f s; the trunk %.1f cm "
                      "at the end\n",
                      fall.fighter,
                      static_cast<double>(lowest * 100.f),
                      static_cast<int>(lowestPart.size()),
                      lowestPart.data(),
                      lowestTime,
                      static_cast<double>(trunk * 100.f));
        report += line.data();
    }

    return report;
}

// The last moment of the loop against its first, and how evenly all moves on.
std::string describeSeam(const FightPoser& poser)
{
    constexpr auto moment = 1e-3;
    constexpr auto frame = 1.0 / 60.0;

    auto bodiesAt = [&](double time)
    {
        auto pose = poser.poseAt(time);
        return bodiesIn(poser, pose, time);
    };

    auto last = bodiesAt(loopSeconds - moment);
    auto before = bodiesAt(loopSeconds - frame);
    auto first = bodiesAt(0.0);
    auto after = bodiesAt(frame);
    auto gap = 0.f;
    auto change = 0.f;

    for (int fighter = 0; fighter < first.size(); ++fighter)
    {
        for (int part = 0; part < first[fighter].size(); ++part)
        {
            auto place = first[fighter][part].to;
            auto arriving = place - before[fighter][part].to;
            auto leaving = after[fighter][part].to - place;
            gap = std::max(gap, length(place - last[fighter][part].to));
            change = std::max(change, length(leaving - arriving));
        }
    }

    auto eye = [](double time) { return FightCameras::at(time).camera.eye; };
    auto line = std::array<char, 200> {};
    std::snprintf(line.data(),
                  line.size(),
                  "The seam: bodies %.2f cm apart, speeds change by %.1f cm/s, "
                  "the camera %.2f cm apart\n",
                  static_cast<double>(gap * 100.f),
                  static_cast<double>(change * 100.f) / frame,
                  static_cast<double>(length(eye(0.0) - eye(loopSeconds - moment)))
                      * 100.0);
    return line.data();
}

std::string describeNearest(const std::string& what, float distance, double time)
{
    auto line = std::array<char, 160> {};
    std::snprintf(line.data(),
                  line.size(),
                  "  %5.1f cm at %6.2f s  %s\n",
                  static_cast<double>(distance * 100.f),
                  time,
                  what.c_str());
    return line.data();
}

struct Nearest
{
    float distance = 1000.f;
    double time = 0.0;
    int fighter = 0;

    void measure(const Vec3& place, const Bodies& bodies, double at, int skipped)
    {
        for (int i = 0; i < bodies.size(); ++i)
        {
            for (const auto& part: bodies[i])
            {
                auto away =
                    distanceToSegment(place, part.from, part.to) - part.radius;

                if (i != skipped && away < distance)
                {
                    distance = away;
                    time = at;
                    fighter = i;
                }
            }
        }
    }
};
} // namespace

std::string describeClearances(const FightPoser& poser)
{
    auto cameras = Vector<Nearest> {};
    cameras.resize(FightCameras::shotCount(), {});
    auto shards = Vector<Nearest> {};
    shards.resize(static_cast<int>(shardThrows.size()), {});

    for (auto time = 0.0; time < loopSeconds; time += clearanceStep)
    {
        auto pose = poser.poseAt(time);
        auto bodies = bodiesIn(poser, pose, time);
        auto shot = FightCameras::at(time);
        cameras[shot.index].measure(shot.camera.eye, bodies, time, -1);

        for (int i = 0; i < shards.size(); ++i)
        {
            if (auto place = poser.flyingShardAt(i, time))
                shards[i].measure(*place, bodies, time, shardThrows[i].thrower);
        }
    }

    auto report = std::string {"Bodies inside each other, one against one:\n"}
                  + describeOverlaps(poser, 0.0, groupFrom)
                  + "Bodies inside each other, the group:\n"
                  + describeOverlaps(poser, groupFrom, groupUntil)
                  + "Bodies inside each other, the finale:\n"
                  + describeOverlaps(poser, finaleFrom, loopSeconds)
                  + describeFallen(poser) + describeSeam(poser)
                  + "Cameras, by how near a body comes:\n";

    for (int i = 0; i < cameras.size(); ++i)
        report += describeNearest(
            std::string {FightCameras::at(FightCameras::secondsAt(i)).name}
                + ", fighter " + std::to_string(cameras[i].fighter),
            cameras[i].distance,
            cameras[i].time);

    report += "Shards, by how near they pass a body:\n";

    for (int i = 0; i < shards.size(); ++i)
        report += describeNearest("shard " + std::to_string(i) + ", fighter "
                                      + std::to_string(shards[i].fighter),
                                  shards[i].distance,
                                  shards[i].time);

    return report;
}
} // namespace OverclockDemo
