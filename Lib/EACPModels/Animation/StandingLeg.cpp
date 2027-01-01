#include "StandingLeg.h"

#include "BoneTurns.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
StandingLeg::StandingLeg(const PoseShaper& shaper,
                         const LegNodes& nodesToUse,
                         const Vec3& anatomicalHinge)
    : nodes(nodesToUse)
    , thighRotation(shaper.rotationOf(nodes.thigh))
    , calfRotation(shaper.rotationOf(nodes.calf))
    , footRotation(shaper.rotationOf(nodes.foot))
{
    limb.root = shaper.positionOf(nodes.thigh);
    limb.joint = shaper.positionOf(nodes.calf);
    limb.end = shaper.positionOf(nodes.foot);
    place = limb.end;

    auto upper = limb.joint - limb.root;
    auto lower = limb.end - limb.joint;
    fullLength = length(upper) + length(lower);

    if (!isSolvable())
        return;

    auto stretched = length(limb.end - limb.root) / fullLength;
    auto straightness =
        std::clamp((stretched - 0.99f) / (straightestReach - 0.99f), 0.f, 1.f);
    limb.straightest = std::max(stretched, straightestReach);
    limb.hinge = hingeToBendAbout(upper, lower, anatomicalHinge, straightness);
}

bool StandingLeg::isSolvable() const
{
    constexpr auto shortestBone = 1e-3f;
    return length(limb.joint - limb.root) > shortestBone
           && length(limb.end - limb.joint) > shortestBone
           && length(limb.end - limb.root) > shortestBone;
}

Vec3 StandingLeg::pullOn(const Vec3& hip) const
{
    auto toFoot = place - hip;
    auto away = length(toFoot);
    auto longest = fullLength * limb.straightest;
    auto softFrom = std::min(fullLength * yieldsFrom, longest);

    if (away <= softFrom)
        return {};

    auto left = longest - softFrom;
    auto stretch = left > 0.f
                       ? softFrom + left * (1.f - std::exp((softFrom - away) / left))
                       : longest;
    return toFoot * ((away - stretch) / away);
}

void StandingLeg::yieldSoftly()
{
    constexpr auto leastBend = 0.97f;
    constexpr auto leastGive = 0.004f;

    auto stretched = length(limb.end - limb.root) / fullLength;
    yieldsFrom = std::max(stretched, leastBend);
    limb.straightest = std::max(stretched + leastGive, straightestReach);
}

void StandingLeg::standOn(PoseShaper& shaper) const
{
    auto moved = shaper.positionOf(nodes.thigh) - limb.root;
    auto turns = turnsToReach(limb, place - moved);
    shaper.setRotation(nodes.thigh, turns.upper * thighRotation);
    shaper.setRotation(nodes.calf, turns.lower * calfRotation);
    shaper.setRotation(nodes.foot, footRotation);
}

LegNodes legNodesOf(const BodyRig& rig, int side)
{
    using enum BodyJoint;

    return side == 0 ? LegNodes {rig.nodeOf(LeftThigh),
                                 rig.nodeOf(LeftCalf),
                                 rig.nodeOf(LeftFoot)}
                     : LegNodes {rig.nodeOf(RightThigh),
                                 rig.nodeOf(RightCalf),
                                 rig.nodeOf(RightFoot)};
}

StandingLeg standingLegOf(const PoseShaper& shaper, const BodyRig& rig, int side)
{
    constexpr auto ahead = Vec3 {0.f, 0.f, 1.f};

    auto thigh = side == 0 ? BodyJoint::LeftThigh : BodyJoint::RightThigh;
    auto calf = side == 0 ? BodyJoint::LeftCalf : BodyJoint::RightCalf;
    auto bone = rig.positionOf(calf) - rig.positionOf(thigh);
    auto hinge = acrossOr(cross(bone, ahead * -1.f), normalize(bone));
    auto turn =
        shaper.rotationOf(rig.nodeOf(thigh)) * rig.rotationOf(thigh).inverse();
    return {shaper, legNodesOf(rig, side), turn * hinge};
}

void keepWithinReach(PoseShaper& shaper,
                     int pelvis,
                     const Array<StandingLeg, 2>& standing)
{
    constexpr auto rounds = 16;

    auto pulled = Vec3 {};
    auto hips = Array<Vec3, 2> {shaper.positionOf(standing[0].nodes.thigh),
                                shaper.positionOf(standing[1].nodes.thigh)};

    for (int i = 0; i < rounds; ++i)
    {
        for (int side = 0; side < 2; ++side)
            pulled = pulled + standing[side].pullOn(hips[side] + pulled);
    }

    shaper.setPosition(pelvis, shaper.positionOf(pelvis) + pulled);
}
} // namespace EACPModels
