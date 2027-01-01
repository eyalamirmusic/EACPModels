#include "IdleLife.h"

#include "BodyRest.h"
#include "BoneTurns.h"
#include "StandingLeg.h"

#include "../Physics/Rotations.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto idleUp = Vec3 {0.f, 1.f, 0.f};
constexpr auto idleLeft = Vec3 {1.f, 0.f, 0.f};
constexpr auto idleAhead = Vec3 {0.f, 0.f, 1.f};

// Steps the spring and returns what its value adds up to over the step, exactly,
// so that the breath does not depend on the frame rate.
float steppedSum(CriticalSpring& spring,
                 float target,
                 float smoothTime,
                 float seconds)
{
    auto before = spring;
    spring.step(target, smoothTime, seconds);

    if (smoothTime <= 0.f)
        return target * seconds;

    auto omega = 2.f / smoothTime;
    auto gained = spring.velocity - before.velocity
                  + 2.f * omega * (spring.value - before.value);
    return target * seconds - gained / (omega * omega);
}

// Turns the node so that what it carries at end lies toward a place.
void swingToward(PoseShaper& shaper, int node, int end, const Vec3& place)
{
    constexpr auto shortest = 1e-3f;

    auto base = shaper.positionOf(node);
    auto toEnd = shaper.positionOf(end) - base;
    auto toPlace = place - base;

    if (length(toEnd) > shortest && length(toPlace) > shortest)
        shaper.turn(node, turnOnto(toEnd, toPlace));
}

Vec3 levelLeftOf(const Quat& pelvisTurn)
{
    auto left = pelvisTurn * idleLeft;
    auto level = Vec3 {left.x, 0.f, left.z};
    return length(level) > 0.1f ? normalize(level) : acrossOr(idleLeft, idleUp);
}
} // namespace

IdleLife::IdleLife(const Model& modelToMove,
                   const IdleLifeSettings& settingsToUse,
                   std::uint64_t seed,
                   int firstNode)
    : model(&modelToMove)
    , settings(settingsToUse)
    , rig(makeStandingRig(modelToMove, firstNode))
    , depths(seed, 1)
    , shifts(seed, 2)
    , wandering(seed, 3)
    , swaying(seed, 4)
    , turning(seed, 5)
{
    using enum BodyJoint;

    for (auto joint: {LowerSpine, MiddleSpine, UpperSpine})
    {
        if (rig.has(joint))
            spine.add(joint);
    }

    for (int i = 0; rig.has(UpperSpine) && i < model->nodes.size(); ++i)
    {
        if (model->nodes[i].parent == rig.nodeOf(UpperSpine))
            heldByChest.add(i);
    }

    breathe(settings.breathsPerMinute, settings.breathDepth);
    rate.settle(wantedRate);
    depth.settle(wantedDepth);
    breathPhase = 0.5 + 0.5 * SmoothNoise {seed, 6}.at(0.0);
}

void IdleLife::breathe(float breathsPerMinute, float depthToReach)
{
    wantedRate = std::max(breathsPerMinute, 0.f) / 60.f;
    wantedDepth = std::max(depthToReach, 0.f);
}

void IdleLife::setAmount(float amountToUse)
{
    amount = std::clamp(amountToUse, 0.f, 1.f);
}

void IdleLife::setWeightShift(float amountToUse)
{
    weightShift = std::clamp(amountToUse, 0.f, 1.f);
}

void IdleLife::advance(float deltaSeconds)
{
    if (deltaSeconds <= 0.f)
        return;

    time += deltaSeconds;
    breathPhase += steppedSum(rate, wantedRate, settings.breathEasing, deltaSeconds);
    breathPhase -= std::floor(breathPhase);
    depth.step(wantedDepth, settings.breathEasing, deltaSeconds);
}

float IdleLife::getBreath() const
{
    return breathAt(breathPhase);
}

float IdleLife::getBreathsPerMinute() const
{
    return rate.value * 60.f;
}

float IdleLife::getBreathDepth() const
{
    return depth.value;
}

float IdleLife::breathAt(double phase) const
{
    constexpr auto shortest = 0.05f;

    auto at = static_cast<float>(phase - std::floor(phase));
    auto inhale = std::clamp(settings.inhaleShare, shortest, 1.f - shortest);
    auto rest = std::clamp(settings.restShare, 0.f, 1.f - shortest - inhale);

    if (at < inhale)
        return easedThrough(at / inhale);

    return 1.f - easedThrough(std::min((at - inhale) / (1.f - rest - inhale), 1.f));
}

bool IdleLife::canShiftWeight() const
{
    return rig.has(BodyJoint::Pelvis) && legNodesOf(rig, 0).isWhole()
           && legNodesOf(rig, 1).isWhole();
}

Quat IdleLife::turnOf(const PoseShaper& shaper, BodyJoint joint) const
{
    return shaper.rotationOf(rig.nodeOf(joint)) * rig.rotationOf(joint).inverse();
}

Vector<IdleLife::Kept> IdleLife::keptRotations(const PoseShaper& shaper) const
{
    using enum BodyJoint;

    auto kept = Vector<Kept> {};

    for (auto joint: {Head, LeftUpperArm, RightUpperArm})
    {
        if (auto node = rig.nodeOf(joint); node >= 0)
            kept.add(Kept {node, shaper.rotationOf(node)});
    }

    return kept;
}

void IdleLife::applyTo(Pose& pose) const
{
    if (amount <= 0.f || pose.locals.size() < model->nodes.size())
        return;

    auto shaper = PoseShaper {*model, pose};
    auto kept = keptRotations(shaper);

    if (weightShift > 0.f && canShiftWeight())
        shiftWeight(shaper, amount * weightShift);

    breatheInto(shaper, pose);

    for (auto& [node, rotation]: kept)
        shaper.setRotation(node, rotation);
}

void IdleLife::shiftWeight(PoseShaper& shaper, float weight) const
{
    constexpr auto usualLegLength = 0.9f;
    constexpr auto wanderingShare = 0.15f;
    constexpr auto swayShare = 0.25f;

    auto pelvis = rig.nodeOf(BodyJoint::Pelvis);

    auto standing = Array<StandingLeg, 2> {standingLegOf(shaper, rig, 0),
                                           standingLegOf(shaper, rig, 1)};

    if (!standing[0].isSolvable() || !standing[1].isSolvable())
        return;

    auto interval = std::max(settings.shiftInterval, 0.5f);
    auto toSide = std::lerp(
        shifts.stayingAt(time / interval, settings.shiftSeconds / interval),
        wandering.at(time / 3.1),
        wanderingShare);
    auto ahead = swayShare * swaying.at(time / 4.3);
    auto turned = turning.at(time / (0.8 * interval));

    auto scale =
        0.5f * (standing[0].fullLength + standing[1].fullLength) / usualLegLength;
    auto left = levelLeftOf(turnOf(shaper, BodyJoint::Pelvis));
    auto forward = cross(left, idleUp);
    auto distance = weight * scale * settings.shiftDistance;

    // The hip over the leg that carries the weight is the higher one.
    auto turn = forward * (weight * settings.pelvisTilt * toSide)
                + idleUp * (weight * settings.pelvisTurn * turned);

    shaper.setPosition(pelvis,
                       shaper.positionOf(pelvis)
                           + (left * toSide + forward * ahead) * distance);
    shaper.turn(pelvis, Physics::fromRotationVector(turn));
    keepWithinReach(shaper, pelvis, standing);

    for (auto joint: spine)
    {
        auto node = rig.nodeOf(joint);
        auto share = settings.spineCounter / static_cast<float>(spine.size());
        shaper.turn(node, Physics::fromRotationVector(turn * -share));
    }

    for (auto& leg: standing)
        leg.standOn(shaper);
}

void IdleLife::breatheInto(PoseShaper& shaper, Pose& pose) const
{
    using enum BodyJoint;

    auto neck = rig.nodeOf(Neck);
    auto head = rig.nodeOf(Head);
    auto neckRotation = neck >= 0 ? shaper.rotationOf(neck) : Quat {};
    auto neckPlace = neck >= 0 ? shaper.positionOf(neck) : Vec3 {};
    auto headPlace = head >= 0 ? shaper.positionOf(head) : Vec3 {};

    auto deep = amount * depth.value
                * (1.f + settings.breathVariation * depths.at(time / 5.7));
    auto breath = deep * breathAt(breathPhase);
    auto shoulderBreath = deep * breathAt(breathPhase - settings.shoulderLag);

    if (!spine.empty())
    {
        auto chest = spine.back();
        shaper.turn(rig.nodeOf(chest),
                    Quat::fromAxisAngle(turnOf(shaper, chest) * idleLeft,
                                        -breath * settings.chestLift));
    }

    expandChest(pose, 1.f + breath * settings.chestExpansion);

    for (auto joint: {LeftClavicle, RightClavicle})
    {
        if (!rig.has(joint))
            continue;

        auto side = joint == LeftClavicle ? 1.f : -1.f;
        shaper.turn(
            rig.nodeOf(joint),
            Quat::fromAxisAngle(turnOf(shaper, joint) * idleAhead,
                                side * shoulderBreath * settings.shoulderLift));
    }

    if (neck < 0)
        return;

    // The lower spine gives way, so the breastbone rises under a still neck.
    // What is left is a millimetre or so, which the neck takes up.
    if (spine.size() > 1)
    {
        swingToward(shaper, rig.nodeOf(spine.front()), neck, neckPlace);
        shaper.setPosition(neck, neckPlace);
    }

    shaper.setRotation(neck, neckRotation);

    if (head >= 0)
        swingToward(shaper, neck, head, headPlace);
}

// What hangs from the chest keeps its own size. The shoulders move out with the
// ribs, while the neck stays where it is.
void IdleLife::expandChest(Pose& pose, float growth) const
{
    if (!rig.has(BodyJoint::UpperSpine))
        return;

    auto& ribs = pose.locals[rig.nodeOf(BodyJoint::UpperSpine)];
    ribs.scale = ribs.scale * growth;

    for (auto node: heldByChest)
    {
        auto& held = pose.locals[node];
        held.scale = held.scale * (1.f / growth);

        if (node == rig.nodeOf(BodyJoint::Neck))
            held.translation = held.translation * (1.f / growth);
    }
}
} // namespace EACPModels
