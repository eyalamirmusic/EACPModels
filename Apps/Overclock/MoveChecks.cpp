#include "FightScene.h"

#include <algorithm>
#include <cmath>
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

namespace
{
// Where a joint shown is furthest from where the choreography has it.
struct PlaybackGap
{
    float distance = 0.f;
    double time = 0.0;
    int fighter = 0;
    int node = 0;
};

void widen(PlaybackGap& gap, const FightStage& stage, double time)
{
    auto staged = worldMatrices(stage.getModel(), stage.stagedPoseAt(time));
    auto performed = worldMatrices(stage.getModel(), stage.performedPoseAt(time));

    for (int fighter = 0; fighter < rehearserCount; ++fighter)
    {
        for (auto node: stage.getNodesOf(fighter))
        {
            auto distance = length(transformPoint(staged[node], {})
                                   - transformPoint(performed[node], {}));

            if (distance > gap.distance)
                gap = {.distance = distance,
                       .time = time,
                       .fighter = fighter,
                       .node = node};
        }
    }
}

std::string describe(const PlaybackGap& gap, const Model& model)
{
    auto line = std::array<char, 160> {};
    std::snprintf(line.data(),
                  line.size(),
                  "%.4f mm at %.3f s, fighter %d's %s\n",
                  static_cast<double>(gap.distance * 1000.f),
                  gap.time,
                  gap.fighter,
                  model.nodes[gap.node].name.c_str());
    return line.data();
}

// How far a body goes from the choreography between a contact and the next one it
// has a part in.
struct ImpactCourse
{
    PlaybackGap struck {};
    PlaybackGap head {};
    float feet = 0.f;
    float arrivedOff = 0.f;
    float fastest = 0.f;
    std::string_view fastestJoint {};
    double fastestAt = 0.0;
    float fastestStaged = 0.f;
    double awayUntil = 0.0;
    double until = 0.0;
};

int nodeOf(const FightStage& stage, int fighter, std::string_view name)
{
    for (auto node: stage.getNodesOf(fighter))
    {
        if (stage.getModel().nodes[node].name == name)
            return node;
    }

    return stage.getNodesOf(fighter)[0];
}

double courseEndOf(const FightStage& stage, int index)
{
    constexpr auto longest = 2.0;

    const auto& impacts = stage.getImpacts();
    const auto& contacts = stage.getFight().getContacts();
    auto time = static_cast<double>(contacts[impacts[index].contact].time);

    for (int i = index + 1; i < impacts.size(); ++i)
    {
        if (impacts[i].fighter == impacts[index].fighter)
            return std::min(time + longest,
                            static_cast<double>(contacts[impacts[i].contact].time));
    }

    return time + longest;
}

ImpactCourse followImpact(const FightStage& stage, int index)
{
    constexpr auto near = 0.02f;

    const auto& impact = stage.getImpacts()[index];
    const auto& recording = stage.getRecording();
    const auto& model = stage.getModel();
    const auto& contact = stage.getFight().getContacts()[impact.contact];
    auto time = static_cast<double>(contact.time);
    auto struck = nodeOf(stage, impact.fighter, impact.node);
    auto head = nodeOf(stage, impact.fighter, "head");
    auto course =
        ImpactCourse {.awayUntil = time, .until = courseEndOf(stage, index)};
    auto measure = [](PlaybackGap& gap, float distance, double at)
    {
        if (distance > gap.distance)
            gap = {.distance = distance, .time = at};
    };

    auto point = Vec3 {};
    auto stagedBefore = Vector<Mat4> {};
    auto performedBefore = Vector<Mat4> {};

    for (int frame = 1; frame < recording.getFrameCount(); ++frame)
    {
        auto now = recording.getSecondsOf(frame);
        auto between = static_cast<float>(now - recording.getSecondsOf(frame - 1));

        if (now + static_cast<double>(between) < time || now >= course.until)
            continue;

        auto staged = worldMatrices(model, stage.stagedPoseAt(now));
        auto performed = worldMatrices(model, stage.performedPoseAt(now));

        if (stagedBefore.empty())
        {
            const auto& strike = contact.striker;
            auto hand = nodeOf(
                stage, strike.fighter, nodeNameOf(endJointOf(strike.strike.limb)));
            course.arrivedOff = length(performed[hand].column(3).xyz()
                                       - staged[hand].column(3).xyz());
            point = transformPoint(staged[struck].inverted(), impact.point);
        }
        else
        {
            measure(course.struck,
                    length(transformPoint(performed[struck], point)
                           - transformPoint(staged[struck], point)),
                    now);
            measure(course.head,
                    length(performed[head].column(3).xyz()
                           - staged[head].column(3).xyz()),
                    now);

            for (auto joint: bodyJoints())
            {
                auto node = nodeOf(stage, impact.fighter, nodeNameOf(joint));
                auto place = performed[node].column(3).xyz();
                auto stagedPlace = staged[node].column(3).xyz();
                auto away = length(place - stagedPlace);
                const auto& name = model.nodes[node].name;

                if (away > near)
                    course.awayUntil = now;

                if (name.starts_with("foot") || name.starts_with("ball"))
                    course.feet = std::max(course.feet, away);

                auto speed =
                    length(place - performedBefore[node].column(3).xyz()) / between;

                if (speed > course.fastest)
                {
                    course.fastest = speed;
                    course.fastestJoint = nodeNameOf(joint);
                    course.fastestAt = now;
                }

                course.fastestStaged =
                    std::max(course.fastestStaged,
                             length(stagedPlace - stagedBefore[node].column(3).xyz())
                                 / between);
            }
        }

        stagedBefore = std::move(staged);
        performedBefore = std::move(performed);
    }

    return course;
}

std::string describeImpacts(const FightStage& stage)
{
    auto report = std::string {"What the blows do to the bodies:\n"};

    for (int i = 0; i < stage.getImpacts().size(); ++i)
    {
        const auto& impact = stage.getImpacts()[i];
        const auto& contact = stage.getFight().getContacts()[impact.contact];
        auto course = followImpact(stage, i);
        auto time = static_cast<double>(contact.time);
        auto isBlocked = contact.outcome == BlowOutcome::Blocked;
        auto line = std::array<char, 500> {};
        std::snprintf(
            line.data(),
            line.size(),
            "  %.2f s  %s, fighter %d's %s: %.1f m/s gives %.1f Ns (%.1f %.1f "
            "%.1f), the hand %.1f cm off\n"
            "      moved %.1f cm after %.2f s, the head %.1f cm after %.2f s, the "
            "feet %.1f cm\n"
            "      within 2 cm after %.2f s of %.2f; at most %.1f m/s, %s "
            "after %.2f s (%.1f as choreographed)\n",
            time,
            impact.isRebound ? "stopped"
            : isBlocked      ? "blocks"
                             : "is hit",
            impact.fighter,
            std::string {impact.node}.c_str(),
            static_cast<double>(impact.speed),
            static_cast<double>(length(impact.impulse)),
            static_cast<double>(impact.impulse.x),
            static_cast<double>(impact.impulse.y),
            static_cast<double>(impact.impulse.z),
            static_cast<double>(course.arrivedOff * 100.f),
            static_cast<double>(course.struck.distance * 100.f),
            course.struck.time - time,
            static_cast<double>(course.head.distance * 100.f),
            course.head.time - time,
            static_cast<double>(course.feet * 100.f),
            course.awayUntil - time,
            course.until - time,
            static_cast<double>(course.fastest),
            std::string {course.fastestJoint}.c_str(),
            course.fastestAt - time,
            static_cast<double>(course.fastestStaged));
        report += line.data();
    }

    return report;
}

std::string describePerformance(const FightPoser& poser)
{
    const auto& stage = *poser.getStage();
    const auto& recording = stage.getRecording();
    auto frames = recording.getFrameCount();
    auto onFrames = PlaybackGap {};
    auto between = PlaybackGap {};

    for (int i = 0; i < frames; ++i)
    {
        widen(onFrames, stage, recording.getSecondsOf(i));

        if (i > 0)
            widen(between,
                  stage,
                  (recording.getSecondsOf(i - 1) + recording.getSecondsOf(i)) * 0.5);
    }

    auto again = poser.makeStage();
    again->performShare(0, 1);
    auto isSame = again->getRecording().hasSameFramesAs(recording);

    auto line = std::array<char, 240> {};
    std::snprintf(line.data(),
                  line.size(),
                  "Performed %d frames in %.1f ms, and again in %.1f ms\n"
                  "Recorded in %d bytes a frame, %.1f kB in all\n",
                  frames,
                  stage.getMillisecondsSpent(),
                  again->getMillisecondsSpent(),
                  recording.getBytesPerFrame(),
                  static_cast<double>(recording.getBytes()) / 1000.0);
    return std::string {line.data()}
           + (isSame ? "Both recordings are the same to the bit\n"
                     : "The two recordings DIFFER\n")
           + "Furthest from the choreography on a frame: "
           + describe(onFrames, stage.getModel())
           + "Furthest from it halfway between frames: "
           + describe(between, stage.getModel());
}
} // namespace

std::string describeCapturedFight(const FightPoser& poser)
{
    const auto* fight = poser.getCapturedFight();

    if (fight == nullptr)
        return {};

    auto until = static_cast<double>(fight->getScript().getEnd());
    auto nearest = Overlap {.depth = -1000.f, .one = vesper, .other = warden};

    for (auto time = 0.0; time < until; time += clearanceStep)
    {
        auto pose = poser.poseAt(time);
        auto one = poser.capsulesOf(pose, vesper).front();
        auto other = poser.capsulesOf(pose, warden).front();
        auto depth = one.radius + other.radius - distanceBetween(one, other);

        if (depth > nearest.depth)
        {
            nearest.depth = depth;
            nearest.time = time;
        }
    }

    auto line = std::array<char, 120> {};
    std::snprintf(line.data(),
                  line.size(),
                  "The trunks come within %.1f cm of touching, at %.2f s\n",
                  static_cast<double>(-nearest.depth * 100.f),
                  nearest.time);
    return fight->describe() + line.data() + "Bodies inside each other:\n"
           + describeOverlaps(poser, 0.0, std::ceil(until))
           + describePerformance(poser) + describeImpacts(*poser.getStage());
}
} // namespace OverclockDemo
