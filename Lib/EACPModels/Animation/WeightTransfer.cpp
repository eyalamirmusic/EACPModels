#include "WeightTransfer.h"

#include "BodyRest.h"
#include "BoneTurns.h"
#include "StandingLeg.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto transferSmoothing = 0.12f;
constexpr auto sideways = Vec3 {1.f, 0.f, 0.f};

int ballNodeOf(const BodyRig& rig, int foot)
{
    auto ball = foot == 0 ? BodyJoint::LeftBall : BodyJoint::RightBall;
    auto ankle = foot == 0 ? BodyJoint::LeftFoot : BodyJoint::RightFoot;
    return rig.nodeOf(rig.has(ball) ? ball : ankle);
}

float legLengthOf(const BodyRig& rig)
{
    auto hip = rig.positionOf(BodyJoint::LeftThigh);
    auto knee = rig.positionOf(BodyJoint::LeftCalf);
    auto ankle = rig.positionOf(BodyJoint::LeftFoot);
    return length(knee - hip) + length(ankle - knee);
}
} // namespace

WeightTransfer::WeightTransfer(const Model& modelToMove,
                               const WeightTransferSettings& settingsToUse,
                               int firstNode)
    : model(&modelToMove)
    , settings(settingsToUse)
    , rig(makeStandingRig(modelToMove, firstNode))
{
    constexpr auto usualLegLength = 0.9f;

    if (canMove())
        scale = legLengthOf(rig) / usualLegLength;
}

bool WeightTransfer::canMove() const
{
    return rig.has(BodyJoint::Pelvis) && legNodesOf(rig, 0).isWhole()
           && legNodesOf(rig, 1).isWhole();
}

void WeightTransfer::setOff(int steppingFoot, const Pose& standing)
{
    isAdjusting = false;
    shiftFrom(steppingFoot, standing, settings.setOffShift);
}

void WeightTransfer::makeRoom(int steppingFoot, const Pose& standing)
{
    isAdjusting = true;
    shiftFrom(steppingFoot, standing, settings.adjustShift);
}

void WeightTransfer::shiftFrom(int steppingFoot, const Pose& standing, float shift)
{
    if (!canMove() || standing.locals.size() < model->nodes.size())
        return;

    if (phase != Phase::SettingOff)
        seconds = 0.f;

    phase = Phase::SettingOff;
    stepping = steppingFoot;

    auto looked = standing;
    auto shaper = PoseShaper {*model, looked};
    auto steps = shaper.positionOf(ballNodeOf(rig, stepping));
    auto stands = shaper.positionOf(ballNodeOf(rig, 1 - stepping));
    auto across = stands - steps;
    across.y = 0.f;
    way = {};

    if (length(across) < 1e-3f)
        return;

    auto goal = lerp(steps, stands, 0.5f + 0.5f * shift);
    auto pelvis = shaper.positionOf(rig.nodeOf(BodyJoint::Pelvis));
    auto along = normalize(across);
    way = along * std::max(dot(goal - pelvis, along), 0.f);
}

float WeightTransfer::shiftSeconds() const
{
    return isAdjusting ? settings.adjustSeconds : settings.setOffSeconds;
}

bool WeightTransfer::canStep() const
{
    return phase != Phase::SettingOff || seconds >= shiftSeconds();
}

void WeightTransfer::step()
{
    if (phase != Phase::SettingOff)
        return;

    phase = Phase::HandingOver;
    seconds = 0.f;
}

void WeightTransfer::stay()
{
    phase = Phase::Idle;
}

void WeightTransfer::settle()
{
    isSwinging = true;
    sinceStop = 0.f;
}

void WeightTransfer::reset()
{
    phase = Phase::Idle;
    sideX.settle(0.f);
    sideZ.settle(0.f);
    ahead.settle(0.f);
    heels = Array<CriticalSpring, 2> {};
    swing = 0.f;
    swingSpeed = 0.f;
    isSwinging = false;
}

// The pelvis goes first, then the body tips ahead and the heel comes up.
WeightTransfer::Amounts WeightTransfer::wanted() const
{
    constexpr auto shiftedBy = 0.7f;
    constexpr auto tipsFrom = 0.25f;
    constexpr auto heelRisesFrom = 0.3f;

    if (phase == Phase::Idle)
        return {};

    if (phase == Phase::SettingOff)
    {
        auto share = seconds / std::max(shiftSeconds(), 1e-3f);
        auto tips = easedThrough((share - tipsFrom) / (1.f - tipsFrom));
        return {.side = easedThrough(share / shiftedBy),
                .ahead = isAdjusting ? 0.f : tips,
                .heel =
                    easedThrough((share - heelRisesFrom) / (1.f - heelRisesFrom))};
    }

    auto takes = isAdjusting ? settings.adjustStepSeconds : settings.handOverSeconds;
    auto left = 1.f - easedThrough(seconds / std::max(takes, 1e-3f));
    return {.side = left, .ahead = isAdjusting ? 0.f : left};
}

void WeightTransfer::advance(float deltaSeconds)
{
    if (deltaSeconds <= 0.f)
        return;

    seconds += deltaSeconds;
    auto amounts = wanted();
    auto rise = isAdjusting ? settings.adjustHeelRise : settings.heelRise;

    sideX.step(amounts.side * way.x, transferSmoothing, deltaSeconds);
    sideZ.step(amounts.side * way.z, transferSmoothing, deltaSeconds);
    ahead.step(amounts.ahead, transferSmoothing, deltaSeconds);

    for (int i = 0; i < 2; ++i)
        heels[i].step(i == stepping ? amounts.heel * rise : 0.f,
                      transferSmoothing,
                      deltaSeconds);

    swingOn(deltaSeconds);
}

// A body on its ankles: pushed once, over the first moments of the stop, as far as
// brings it to 1.
void WeightTransfer::swingOn(float deltaSeconds)
{
    constexpr auto pushSeconds = 0.25f;
    constexpr auto longestStep = 1.f / 480.f;
    constexpr auto least = 1e-3f;

    if (!isSwinging)
        return;

    auto damping = std::clamp(settings.settleDamping, 0.05f, 1.f);
    auto rate = 2.f * eacp::Maths::pi / std::max(settings.settleSeconds, 0.1f);
    auto undamped = std::sqrt(std::max(1.f - damping * damping, 1e-4f));
    auto push = rate * std::exp(damping / undamped * std::acos(damping));
    auto steps = std::max(1, (int) std::ceil(deltaSeconds / longestStep));
    auto step = deltaSeconds / static_cast<float>(steps);

    for (int i = 0; i < steps; ++i)
    {
        auto share = std::min(sinceStop / pushSeconds, 1.f);
        auto force = push * 6.f * share * (1.f - share) / pushSeconds;
        swingSpeed +=
            (force - rate * rate * swing - 2.f * damping * rate * swingSpeed) * step;
        swing += swingSpeed * step;
        sinceStop += step;
    }

    if (sinceStop > pushSeconds && std::abs(swing) < least
        && std::abs(swingSpeed) < least)
    {
        swing = 0.f;
        swingSpeed = 0.f;
        isSwinging = false;
    }
}

// The ball of the foot stays where it is, and the toes stay flat on the ground.
void WeightTransfer::raiseHeel(PoseShaper& shaper, StandingLeg& leg, float by) const
{
    auto joint = stepping == 0 ? BodyJoint::LeftFoot : BodyJoint::RightFoot;
    auto foot = rig.nodeOf(joint);
    auto toes = ballNodeOf(rig, stepping);
    auto turned = shaper.rotationOf(foot) * rig.rotationOf(joint).inverse();
    auto axis = turnedToHeading(headingOf(turned)) * sideways;
    auto flat = shaper.rotationOf(toes);
    auto ball = shaper.positionOf(toes);

    shaper.turn(foot, Quat::fromAxisAngle(axis, by));
    leg.footRotation = shaper.rotationOf(foot);
    leg.place += ball - shaper.positionOf(toes);

    if (toes != foot)
        shaper.setRotation(toes, flat);
}

void WeightTransfer::applyTo(Pose& pose) const
{
    constexpr auto least = 1e-5f;

    auto tip = ahead.value;
    auto side = Vec3 {sideX.value, 0.f, sideZ.value};
    auto heel = heels[stepping].value;
    auto isStill = length(side) < least && std::abs(tip) < least
                   && std::abs(heel) < least && swing == 0.f;

    if (isStill || !canMove() || pose.locals.size() < model->nodes.size())
        return;

    auto shaper = PoseShaper {*model, pose};
    auto legs = Array<StandingLeg, 2> {standingLegOf(shaper, rig, 0),
                                       standingLegOf(shaper, rig, 1)};

    if (!legs[0].isSolvable() || !legs[1].isSolvable())
        return;

    if (heel > least)
        raiseHeel(shaper, legs[stepping], heel);

    auto pelvis = rig.nodeOf(BodyJoint::Pelvis);
    auto forward =
        scale * (tip * settings.setOffAhead + swing * settings.settleAhead);
    auto lean = tip * settings.setOffLean + swing * settings.settleLean;
    auto head = rig.nodeOf(BodyJoint::Head);
    auto looking = head >= 0 ? shaper.rotationOf(head) : Quat {};

    shaper.setPosition(pelvis,
                       shaper.positionOf(pelvis) + side + Vec3 {0.f, 0.f, forward});

    for (auto& leg: legs)
        leg.yieldSoftly();

    keepWithinReach(shaper, pelvis, legs);

    for (const auto& leg: legs)
        leg.standOn(shaper);

    if (rig.has(BodyJoint::LowerSpine))
        shaper.turn(rig.nodeOf(BodyJoint::LowerSpine),
                    Quat::fromAxisAngle(sideways, lean));

    if (head >= 0)
        shaper.setRotation(head, looking);
}
} // namespace EACPModels
