#include "FightHits.h"

#include <algorithm>
#include <cmath>

namespace OverclockDemo
{
namespace
{
bool isArm(std::string_view node)
{
    return node.starts_with("upperarm") || node.starts_with("lowerarm")
           || node.starts_with("hand");
}

bool isSameArm(std::string_view one, std::string_view other)
{
    return isArm(one) && isArm(other) && one.back() == other.back();
}

std::optional<float> firmnessOf(std::string_view node,
                                std::string_view struck,
                                const BodyFirmness& firm)
{
    if (node == struck || isSameArm(node, struck))
        return firm.struck;

    if (isArm(node))
        return firm.arms;

    if (node == "pelvis")
        return firm.hips;

    if (node == "spine_01")
        return firm.waist;

    if (node == "spine_03")
        return firm.chest;

    if (node == "neck_01")
        return firm.head;

    if (node.starts_with("thigh") || node.starts_with("calf"))
        return firm.legs;

    return {};
}

// The joint of the bone that a point of the body belongs to.
std::string_view struckNodeOf(const Physics::Ragdoll& ragdoll, BodyJoint joint)
{
    auto at = std::optional {joint};

    while (at && ragdoll.findBone(nodeNameOf(*at)) < 0)
        at = parentOf(*at);

    return nodeNameOf(at.value_or(BodyJoint::Pelvis));
}

const BlowFeel&
    feelOf(const HitSettings& settings, BlowOutcome outcome, std::string_view struck)
{
    if (outcome == BlowOutcome::Blocked)
        return settings.toGuard;

    return struck == "neck_01" ? settings.toHead : settings.toTrunk;
}

void loosenBody(const BlowFeel& feel,
                std::string_view struck,
                float force,
                const Physics::Ragdoll& ragdoll,
                Physics::HitReaction& reaction)
{
    constexpr auto shortest = 0.5f;

    auto lasts = std::lerp(shortest, 1.f, force);

    for (auto joint: bodyJoints())
    {
        auto node = nodeNameOf(joint);
        auto bone = ragdoll.findBone(node);
        auto firmness = firmnessOf(node, struck, feel.firmness);

        if (bone >= 0 && firmness)
            reaction.loosen(bone,
                            {.firmness = std::lerp(1.f, *firmness, force),
                             .looseSeconds = feel.looseSeconds * lasts,
                             .recoverSeconds = feel.recoverSeconds * lasts});
    }
}
} // namespace

ArrivingBlow arrivingBlowOf(const CapturedFight& fight,
                            const CapturedContact& contact)
{
    constexpr auto moment = 1.f / 120.f;
    constexpr auto watched = 12;
    constexpr auto lastPart = 6;

    const auto& striker = contact.striker;
    auto placeBefore = [&](int moments)
    {
        auto time = contact.time - moment * static_cast<float>(moments);
        return fight.placeAt(striker.fighter, time, striker.point);
    };

    auto blow = ArrivingBlow {};
    auto lands = placeBefore(0);
    auto after = lands;

    for (int i = 1; i <= watched; ++i)
    {
        auto before = placeBefore(i);
        blow.speed = std::max(blow.speed, length(after - before) / moment);
        after = before;
    }

    auto from = fight.placeOf(striker.fighter, contact.time);
    auto to = fight.placeOf(contact.receiver.fighter, contact.time);
    blow.way = normalize(lands - placeBefore(lastPart));
    blow.away = normalize(Vec3 {to.x - from.x, 0.f, to.z - from.z});
    return blow;
}

Vector<Impact> takeContact(const CapturedFight& fight,
                           int index,
                           const HitSettings& settings,
                           Vector<FightingBody>& bodies)
{
    const auto& contact = fight.getContacts()[index];
    auto impacts = Vector<Impact> {};

    if (contact.outcome == BlowOutcome::Missed)
        return impacts;

    auto blow = arrivingBlowOf(fight, contact);
    auto speed = std::min(blow.speed, settings.highestSpeed) * contact.strength;
    auto force = std::clamp(speed / settings.fullSpeed, 0.f, 1.f);
    auto weight = isHand(contact.striker.strike.limb) ? 1.f : settings.legsWeighMore;

    auto hit = [&](const ContactSide& side, const Vec3& way, bool isRebound)
    {
        auto& [ragdoll, nodes, reaction] = bodies[side.fighter];
        auto struck = struckNodeOf(ragdoll, side.point.joint);
        const auto& feel = isRebound ? settings.toStriker
                                     : feelOf(settings, contact.outcome, struck);
        auto toward = normalize(lerp(way, blow.away, feel.turnedAway));
        auto impulse = toward * (feel.kilosBehind * weight * speed);
        auto point = fight.placeAt(side.fighter, contact.time, side.point);

        loosenBody(feel, struck, force, ragdoll, reaction);
        reaction.push(ragdoll.findBone(struck), impulse, point, feel.pushSeconds);
        impacts.add({.contact = index,
                     .fighter = side.fighter,
                     .isRebound = isRebound,
                     .node = struck,
                     .point = point,
                     .impulse = impulse,
                     .speed = blow.speed});
    };

    hit(contact.receiver, blow.way, false);

    if (contact.outcome == BlowOutcome::Blocked)
        hit(contact.striker, blow.way * -1.f, true);

    return impacts;
}
} // namespace OverclockDemo
