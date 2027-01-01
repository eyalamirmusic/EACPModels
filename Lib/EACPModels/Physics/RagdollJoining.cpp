#include "Ragdoll.h"

#include "Rotations.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
bool isSamePlace(const Placement& a, const Placement& b)
{
    auto& p = a.orientation;
    auto& q = b.orientation;
    return a.position == b.position && p.x == q.x && p.y == q.y && p.z == q.z
           && p.w == q.w;
}

Vec3 noLongerThan(const Vec3& value, float longest)
{
    auto size = length(value);
    return size > longest ? value * (longest / size) : value;
}

struct JointTurning
{
    Vec3 angles;
    Vec3 speeds;
};

JointTurning
    turningOf(const Joint& joint, const Quat& a, const Quat& b, const Vec3& spin)
{
    constexpr auto moment = 1e-3f;
    auto intoA = a.conjugate();
    auto angles = jointAnglesOf(joint, intoA * b);
    auto later =
        jointAnglesOf(joint, intoA * (fromRotationVector(spin * moment) * b));
    return {.angles = angles, .speeds = (later - angles) / moment};
}
} // namespace

bool Ragdoll::Joining::isUnderWay(float ahead) const
{
    return elapsed + ahead < duration;
}

Vec3 Ragdoll::Joining::shiftAt(float ahead) const
{
    return shift.at(elapsed + ahead, duration);
}

Vec3 Ragdoll::Joining::turnAt(float ahead) const
{
    return turn.at(elapsed + ahead, duration);
}

bool Ragdoll::hasJoined() const
{
    return std::none_of(
        bones.begin(),
        bones.end(),
        [](const Bone& bone)
        { return bone.joining.isDue || bone.joining.isUnderWay(0.f); });
}

bool Ragdoll::measureAnimation(const Vector<Placement>& next, float seconds)
{
    // No limb gains this much in a step, in metres and in radians a second: the
    // animation has cut to another place.
    constexpr auto suddenMove = 8.f;
    constexpr auto suddenTurn = 40.f;

    auto hasCut = false;
    for (int i = 0; i < bones.size(); ++i)
    {
        auto& bone = bones[i];
        auto moved = (next[i].position - bone.target.position) / seconds;
        auto turned =
            rotationBetween(bone.target.orientation, next[i].orientation) / seconds;
        hasCut |= length(moved) > bone.animatedSpeed + suddenMove
                  || length(turned) > bone.animatedTurn + suddenTurn;

        bone.targetVelocity = moved;
        bone.targetSpin = turned;
        bone.animatedSpeed = length(moved);
        bone.animatedTurn = length(turned);
    }

    if (!hasCut)
        return false;

    for (auto& bone: bones)
    {
        bone.targetVelocity = {};
        bone.targetSpin = {};
    }

    return true;
}

bool Ragdoll::findBonesToJoin(bool animationHasCut)
{
    auto any = false;
    for (auto& bone: bones)
    {
        auto& joining = bone.joining;
        if (bone.mode == BoneMode::Limp)
        {
            joining = {};
            continue;
        }

        auto isOnItsWay = bone.mode == BoneMode::Drive || joining.isUnderWay(0.f);
        auto parentIsDue = bone.parent >= 0 && bones[bone.parent].joining.isDue;
        joining.isDue |= parentIsDue || (animationHasCut && isOnItsWay);
        any |= joining.isDue;
    }
    return any;
}

void Ragdoll::beginJoining(const Vector<Placement>& now,
                           const Vector<Placement>& next)
{
    auto aims = Vector<Placement> {};
    for (int i = 0; i < bones.size(); ++i)
    {
        if (bones[i].joining.isDue)
            beginJoining(i, now, aims);

        aims.add(aimOf(i, now, aims, 0.f));
    }

    constexpr auto attempts = 4;
    constexpr auto mostAtOnce = 3.f;
    auto duration = std::max(settings.rejoinSeconds, 1e-3f);

    for (int i = 0; i < attempts; ++i)
    {
        for (auto& bone: bones)
        {
            if (bone.joining.isDue)
                bone.joining.duration = duration;
        }

        auto haste = hasteOver(next, duration);
        if (haste <= 1.f)
            break;

        duration *= std::min(haste, mostAtOnce);
    }

    for (auto& bone: bones)
        bone.joining.isDue = false;
}

void Ragdoll::beginJoining(int index,
                           const Vector<Placement>& now,
                           const Vector<Placement>& aims)
{
    auto& bone = bones[index];
    auto& body = world->getBody(bone.body);
    auto shift = EasedReturn {};
    auto turn = EasedReturn {};

    if (bone.parent < 0)
    {
        shift = {.offset = body.placement.position - now[index].position,
                 .velocity = body.velocity - bone.targetVelocity};
        turn = {.offset = rotationBetween(now[index].orientation,
                                          body.placement.orientation),
                .velocity = body.angularVelocity - bone.targetSpin};
    }
    else
    {
        auto& parent = bones[bone.parent];
        auto& parentBody = world->getBody(parent.body);
        auto isHeldInPlace =
            bone.mode == BoneMode::Follow && parent.mode != BoneMode::Follow;
        auto& from = isHeldInPlace ? aims[bone.parent] : parentBody.placement;
        auto& joint = world->getJoint(bone.joint);

        auto anchor = bone.mode == BoneMode::Drive
                          ? joint.a.frame.position
                          : from.toLocal(jointPositionOf(bone, body.placement));
        auto turning = turningOf(joint,
                                 from.orientation,
                                 body.placement.orientation,
                                 body.angularVelocity - parentBody.angularVelocity);
        auto animated = turningOf(joint,
                                  now[bone.parent].orientation,
                                  now[index].orientation,
                                  bone.targetSpin - parent.targetSpin);

        shift.offset = anchor - anchorIn(index, now);
        turn = {.offset = turning.angles - animated.angles,
                .velocity = turning.speeds - animated.speeds};
    }

    shift.velocity = noLongerThan(shift.velocity, settings.fastestMove);
    turn.velocity = noLongerThan(turn.velocity, settings.fastestTurn);
    bone.joining = {.shift = shift, .turn = turn, .duration = 1.f, .isDue = true};
}

// The most that the bones which are about to join would exceed the speeds they
// are allowed, as a ratio.
float Ragdoll::hasteOver(const Vector<Placement>& places, float duration) const
{
    constexpr auto samples = 16;
    auto between = duration / static_cast<float>(samples);

    auto allowedMove = settings.fastestMove;
    for (auto& bone: bones)
        allowedMove =
            std::max(allowedMove, length(world->getBody(bone.body).velocity));

    auto haste = 0.f;
    auto before = aimsFor(places, 0.f);
    for (int sample = 1; sample <= samples; ++sample)
    {
        auto ahead = between * static_cast<float>(sample);
        auto after = aimsFor(places, ahead);

        for (int i = 0; i < bones.size(); ++i)
        {
            auto& joining = bones[i].joining;
            if (!joining.isDue)
                continue;

            auto moved = length(after[i].position - before[i].position);
            auto turned =
                length(joining.turnAt(ahead) - joining.turnAt(ahead - between));
            haste = std::max({haste,
                              moved / (between * allowedMove),
                              turned / (between * settings.fastestTurn)});
        }

        before = after;
    }
    return haste;
}

// Where the joint is on the bone before it.
Vec3 Ragdoll::anchorIn(int index, const Vector<Placement>& places) const
{
    auto& bone = bones[index];
    return places[bone.parent].toLocal(jointPositionOf(bone, places[index]));
}

Placement Ragdoll::aimOf(int index,
                         const Vector<Placement>& places,
                         const Vector<Placement>& aims,
                         float ahead) const
{
    auto& bone = bones[index];
    auto& place = places[index];
    auto isUnderWay = bone.joining.isUnderWay(ahead);

    if (bone.mode == BoneMode::Limp)
        return place;

    auto shift = bone.joining.shiftAt(ahead);
    auto turn = bone.joining.turnAt(ahead);

    if (bone.parent < 0)
        return isUnderWay
                   ? Placement {.position = place.position + shift,
                                .orientation = normalize(fromRotationVector(turn)
                                                         * place.orientation)}
                   : place;

    auto& parentPlace = places[bone.parent];
    auto& parentAim = aims[bone.parent];
    if (!isUnderWay && isSamePlace(parentPlace, parentAim))
        return place;

    auto relative = parentPlace.orientation.conjugate() * place.orientation;
    if (isUnderWay)
    {
        auto& hinge = world->getJoint(bone.joint);
        relative = turnedToAngles(hinge, jointAnglesOf(hinge, relative) + turn);
    }

    auto orientation = normalize(parentAim.orientation * relative);
    auto node = orientation * bone.bodyInNode.orientation.conjugate();
    auto joint = parentAim.toWorld(anchorIn(index, places) + shift);
    return {.position = joint + node * bone.bodyInNode.position,
            .orientation = orientation};
}

Vector<Placement> Ragdoll::aimsFor(const Vector<Placement>& places,
                                   float ahead) const
{
    auto aims = Vector<Placement> {};
    for (int i = 0; i < bones.size(); ++i)
        aims.add(aimOf(i, places, aims, ahead));

    if (!bones.empty() && bones[0].joining.isUnderWay(ahead))
        liftOffTheGround(aims, places);

    return aims;
}

// No deeper than the animation itself goes, which the way there might be.
void Ragdoll::liftOffTheGround(Vector<Placement>& aims,
                               const Vector<Placement>& places) const
{
    constexpr auto tolerated = 0.01f;
    auto furthest = 0.f;
    auto lift = Vec3 {};

    for (int i = 0; i < bones.size(); ++i)
    {
        auto wayOut = world->wayOutOfPlanes(bones[i].body, aims[i]);
        auto depth = length(wayOut);
        if (depth <= tolerated)
            continue;

        auto animated = length(world->wayOutOfPlanes(bones[i].body, places[i]));
        auto excess = depth - animated - tolerated;
        if (excess > furthest)
        {
            furthest = excess;
            lift = wayOut * (excess / depth);
        }
    }

    for (int i = 0; i < bones.size(); ++i)
    {
        if (bones[i].mode != BoneMode::Limp)
            aims[i].position += lift;
    }
}

Mat4 Ragdoll::placementOver(const Pose& pose, const Mat4& placement) const
{
    auto places = placementsIn(pose, placement);
    auto total = 0.f;
    auto bodyCentre = Vec3 {};
    auto poseCentre = Vec3 {};

    for (int i = 0; i < bones.size(); ++i)
    {
        auto& body = world->getBody(bones[i].body);
        total += body.mass.mass;
        bodyCentre += body.placement.position * body.mass.mass;
        poseCentre += places[i].position * body.mass.mass;
    }

    if (total <= 0.f)
        return placement;

    bodyCentre = Vec3 {bodyCentre.x, 0.f, bodyCentre.z} / total;
    poseCentre = Vec3 {poseCentre.x, 0.f, poseCentre.z} / total;

    auto along = 0.f;
    auto across = 0.f;
    for (int i = 0; i < bones.size(); ++i)
    {
        auto& body = world->getBody(bones[i].body);
        auto wanted = body.placement.position - bodyCentre;
        auto posed = places[i].position - poseCentre;
        along += body.mass.mass * (wanted.x * posed.x + wanted.z * posed.z);
        across += body.mass.mass * (wanted.x * posed.z - wanted.z * posed.x);
    }

    return Mat4::translation(bodyCentre) * Mat4::rotationY(std::atan2(across, along))
           * Mat4::translation(-poseCentre) * placement;
}

float Ragdoll::distanceTo(const Pose& pose, const Mat4& placement) const
{
    auto places = placementsIn(pose, placement);
    auto total = 0.f;
    auto distance = 0.f;

    for (int i = 0; i < bones.size(); ++i)
    {
        auto& body = world->getBody(bones[i].body);
        total += body.mass.mass;
        distance +=
            body.mass.mass * length(body.placement.position - places[i].position);
    }

    return total > 0.f ? distance / total : 0.f;
}
} // namespace EACPModels::Physics
