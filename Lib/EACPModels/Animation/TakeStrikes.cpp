#include "TakeTracks.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
struct LimbJoints
{
    BodyJoint root;
    BodyJoint middle;
    BodyJoint end;
};

// In metres a second, at the fastest. Wrists peak at 4 to 9 in a fight and at 2.4
// to 3.4 in a drill, whose punches still end with the arm out straight; blocks
// peak at 2 to 3.5 with a bent arm. Ankles peak at 5 to 11 in a kick.
constexpr auto fastHand = 4.f;
constexpr auto drilledHand = 2.2f;
constexpr auto sweepingHand = 1.9f;
constexpr auto kickingFoot = 4.f;

constexpr auto bentPunch = 0.6f;
constexpr auto straightPunch = 0.88f;
constexpr auto bentKick = 0.75f;
// Over where the ankle is at rest: a running foot comes forward lower.
constexpr auto lowestKick = 0.25f;
// In radians a second.
constexpr auto swingingHips = 2.4f;

constexpr auto peakApart = 0.07f;
constexpr auto longestThrow = 0.3f;
constexpr auto longestWindUp = 0.8f;
constexpr auto longestRecoil = 1.2f;
// Of the limb's length, from its root along the ground.
constexpr auto leastReach = 0.35f;
// In metres ahead of the pelvis.
constexpr auto leastSweepReach = 0.15f;
constexpr auto restingSpeed = 0.4f;

LimbJoints jointsOf(BodyLimb limb)
{
    switch (limb)
    {
        case BodyLimb::LeftHand:
            return {BodyJoint::LeftUpperArm,
                    BodyJoint::LeftLowerArm,
                    BodyJoint::LeftHand};
        case BodyLimb::RightHand:
            return {BodyJoint::RightUpperArm,
                    BodyJoint::RightLowerArm,
                    BodyJoint::RightHand};
        case BodyLimb::LeftFoot:
            return {BodyJoint::LeftThigh, BodyJoint::LeftCalf, BodyJoint::LeftFoot};
        case BodyLimb::RightFoot:
            break;
    }

    return {BodyJoint::RightThigh, BodyJoint::RightCalf, BodyJoint::RightFoot};
}

struct LimbTrack
{
    int size() const { return ends.size(); }
    float speedAt(int index) const { return length(velocities[index]); }

    float extensionAt(int index) const
    {
        return length(ends[index] - roots[index]) / limbLength;
    }

    bool isValley(int index) const
    {
        return index > 0 && index < size() - 1
               && speedAt(index) <= speedAt(index - 1)
               && speedAt(index) <= speedAt(index + 1);
    }

    // Between two movements: hardly moving, or slowest where one turns into the
    // next. A foot slows less between the lift of the knee and the kick, which
    // are one.
    bool isBetween(int index, float peakSpeed) const
    {
        auto turningSpeed = isHand(limb) ? 0.5f : 0.3f;
        auto speed = speedAt(index);
        return speed < std::max(restingSpeed, peakSpeed * 0.15f)
               || (speed < peakSpeed * turningSpeed && isValley(index));
    }

    BodyLimb limb;
    float limbLength = 1.f;
    float restHeight = 0.f;
    Vector<Vec3> roots {};
    Vector<Vec3> ends {};
    Vector<Vec3> velocities {};
};

LimbTrack trackLimb(const TakeTracks& tracks, BodyLimb limb)
{
    auto joints = jointsOf(limb);
    auto root = tracks.rig.positionOf(joints.root);
    auto middle = tracks.rig.positionOf(joints.middle);
    auto end = tracks.rig.positionOf(joints.end);
    auto track = LimbTrack {.limb = limb, .restHeight = end.y};
    track.limbLength = std::max(length(middle - root) + length(end - middle), 1e-3f);

    for (const auto& body: tracks.bodies)
    {
        track.roots.add(body.of(joints.root));
        track.ends.add(body.of(joints.end));
    }

    for (int i = 0; i < track.size(); ++i)
    {
        auto run = tracks.around(i);
        track.velocities.add((track.ends[run.last] - track.ends[run.first])
                             / tracks.secondsIn(run));
    }

    return track;
}

bool isPeak(const LimbTrack& track, int index, int reach)
{
    auto from = std::max(index - reach, 0);
    auto to = std::min(index + reach, track.size() - 1);

    for (int i = from; i <= to; ++i)
    {
        auto faster = track.speedAt(i) > track.speedAt(index);
        auto sameButEarlier = i < index && track.speedAt(i) == track.speedAt(index);

        if (faster || sameButEarlier)
            return false;
    }

    return true;
}

int contactAfter(const LimbTrack& track, int peak, int longest)
{
    auto last = std::min(peak + longest, track.size() - 2);

    for (int i = peak + 1; i <= last; ++i)
    {
        auto extension = track.extensionAt(i);
        auto isFurthest = extension > track.extensionAt(peak)
                          && extension >= track.extensionAt(i + 1);

        if (isFurthest || track.speedAt(i) < track.speedAt(peak) * 0.4f)
            return i;
    }

    return std::clamp(last, peak, track.size() - 1);
}

int startBefore(const LimbTrack& track, int peak, int longest)
{
    auto first = std::max(peak - longest, 0);

    for (int i = peak - 1; i > first; --i)
    {
        if (track.isBetween(i, track.speedAt(peak)))
            return i;
    }

    return first;
}

int backAfter(const LimbTrack& track, int start, int peak, int contact, int longest)
{
    auto last = std::min(contact + longest, track.size() - 1);
    auto thrown = length(track.ends[contact] - track.ends[start]);
    auto firstRest = last;

    for (int i = contact + 1; i <= last; ++i)
    {
        if (!track.isBetween(i, track.speedAt(peak)))
            continue;

        if (length(track.ends[i] - track.ends[contact]) > thrown * 0.5f)
            return i;

        firstRest = std::min(firstRest, i);
    }

    return firstRest;
}

StrikePath pathOf(const Vec3& direction, const Vec3& outward)
{
    if (dot(direction, outward) > 0.6f)
        return StrikePath::Straight;

    if (std::abs(direction.y) > 0.7f)
        return direction.y > 0.f ? StrikePath::Rising : StrikePath::Falling;

    return StrikePath::Round;
}

std::optional<LimbStrike>
    strikeAround(const TakeTracks& tracks, const LimbTrack& track, int peak)
{
    auto speed = track.speedAt(peak);

    if (speed < (isHand(track.limb) ? sweepingHand : kickingFoot))
        return {};

    auto contact = contactAfter(track, peak, tracks.samplesIn(longestThrow));
    auto start = startBefore(track, peak, tracks.samplesIn(longestWindUp));
    auto back =
        backAfter(track, start, peak, contact, tracks.samplesIn(longestRecoil));
    auto place = track.ends[contact];
    auto thrown = place - track.roots[contact];
    auto direction = track.velocities[peak] / speed;
    auto outward = normalize(thrown);
    auto extension = track.extensionAt(contact);
    auto reach = std::hypot(thrown.x, thrown.z) / track.limbLength;

    auto atPeak = normalize(track.ends[peak] - track.roots[peak]);

    // A limb on its way back, or let fall to the body's side.
    if (dot(direction, outward) < -0.1f || dot(direction, atPeak) < -0.4f
        || reach < leastReach || contact == peak)
        return {};

    auto kind = StrikeKind::Strike;
    auto path = StrikePath::Round;

    if (isHand(track.limb))
    {
        path = pathOf(direction, atPeak);

        if (direction.z < -0.5f)
            return {};

        auto isLevel = thrown.y > -0.5f * track.limbLength;
        auto isFast = speed >= fastHand && extension >= bentPunch;
        auto isDrilled = speed >= drilledHand && extension >= straightPunch
                         && path == StrikePath::Straight && isLevel;

        if (!isFast && !isDrilled)
            kind = StrikeKind::Sweep;

        // A guard that drops, not a block.
        if (kind == StrikeKind::Sweep && place.z < leastSweepReach)
            return {};
    }
    else
    {
        if (extension < bentKick || place.y < track.restHeight + lowestKick)
            return {};

        // A roundhouse is a side kick but for the hips that swing it.
        auto isSwung = std::abs(tracks.turnRateOf(peak)) > swingingHips
                       && std::abs(place.x) > std::abs(place.z);

        if (!isSwung)
            path = pathOf(direction, outward);
    }

    return LimbStrike {.limb = track.limb,
                       .kind = kind,
                       .path = path,
                       .start = tracks.timeAt(start),
                       .peak = tracks.timeAt(peak),
                       .contact = tracks.timeAt(contact),
                       .end = tracks.timeAt(back),
                       .place = place,
                       .direction = direction,
                       .speed = speed,
                       .extension = extension};
}

bool isBetter(const LimbStrike& strike, const LimbStrike& other)
{
    if (strike.kind != other.kind)
        return strike.kind == StrikeKind::Strike;

    return strike.speed > other.speed;
}

void addOrMerge(Vector<LimbStrike>& strikes, const LimbStrike& strike)
{
    if (strikes.empty() || strike.start >= strikes.back().contact)
    {
        if (!strikes.empty())
            strikes.back().end = std::min(strikes.back().end, strike.start);

        strikes.add(strike);
        return;
    }

    auto& before = strikes.back();
    auto start = std::min(before.start, strike.start);

    if (isBetter(strike, before))
        before = strike;

    before.start = start;
}
} // namespace

Vector<LimbStrike> findStrikes(const TakeTracks& tracks)
{
    auto result = Vector<LimbStrike> {};

    for (auto limb: bodyLimbs())
    {
        auto track = trackLimb(tracks, limb);
        auto strikes = Vector<LimbStrike> {};

        for (int i = 1; i < track.size() - 1; ++i)
        {
            if (!isPeak(track, i, tracks.samplesIn(peakApart)))
                continue;

            if (auto strike = strikeAround(tracks, track, i))
                addOrMerge(strikes, *strike);
        }

        for (const auto& strike: strikes)
            result.add(strike);
    }

    return result;
}
} // namespace EACPModels
