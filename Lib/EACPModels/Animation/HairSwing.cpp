#include "HairSwing.h"

#include "BodyRest.h"
#include "Hierarchy.h"
#include "HumanoidBones.h"

#include "../Scene/SceneBuilding.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace EACPModels
{
namespace
{
constexpr auto hairStep = 1.0 / 240.0;
constexpr auto longestHairFrame = 0.25;
constexpr auto hairSettleSeconds = 0.5f;
constexpr auto farBelowHair = -1e6f;

bool isBelow(const Model& model, int node, int ancestor)
{
    while (node >= 0 && node != ancestor)
        node = model.nodes[node].parent;

    return node == ancestor;
}

bool isHairJoint(const Model& model, int node, const std::string& prefix)
{
    return model.nodes[node].meshIndex < 0
           && model.nodes[node].name.starts_with(prefix);
}

int hairJointAfter(const Model& model, int node, const std::string& prefix)
{
    for (auto child: model.nodes[node].children)
    {
        if (isHairJoint(model, child, prefix))
            return child;
    }

    return -1;
}

bool startsHair(const Model& model, int node, const std::string& prefix)
{
    if (!isHairJoint(model, node, prefix))
        return false;

    auto parent = model.nodes[node].parent;
    return parent < 0 || !isHairJoint(model, parent, prefix)
           || hairJointAfter(model, parent, prefix) != node;
}

Vector<Vector<std::string>>
    hairChains(const Model& model, const std::string& prefix, int firstNode)
{
    auto result = Vector<Vector<std::string>> {};
    if (prefix.empty())
        return result;

    auto head = findHumanoidBones(model, firstNode).nodeOf(BodyJoint::Head);
    if (head < 0)
        return result;

    for (int i = firstNode; i < model.nodes.size(); ++i)
    {
        if (!startsHair(model, i, prefix) || !isBelow(model, i, head))
            continue;

        auto names = Vector<std::string> {};
        for (auto node = i; node >= 0; node = hairJointAfter(model, node, prefix))
            names.add(model.nodes[node].name);

        if (names.size() > 1)
            result.add(names);
    }

    return result;
}

TRS placeOf(const Mat4& world)
{
    auto placement = Physics::placementOf(world);
    auto scale = Physics::scaleOf(world);
    return {.translation = placement.position,
            .rotation = placement.orientation,
            .scale = {scale, scale, scale}};
}

TRS placeBetween(const TRS& from, const TRS& to, float amount)
{
    return {.translation = lerp(from.translation, to.translation, amount),
            .rotation = slerp(from.rotation, to.rotation, amount),
            .scale = lerp(from.scale, to.scale, amount)};
}
} // namespace

HairSwing::HairSwing(const Model& modelToMove,
                     const HairSwingSettings& settingsToUse,
                     int firstNode)
    : model(&modelToMove)
    , settings(settingsToUse)
{
    auto names = settings.chains.empty()
                     ? hairChains(modelToMove, settings.prefix, firstNode)
                     : settings.chains;

    if (!names.empty())
        build(names, firstNode);
}

void HairSwing::build(const Vector<Vector<std::string>>& names, int firstNode)
{
    auto descriptions = Vector<Physics::ChainDescription> {};
    for (const auto& joints: names)
        descriptions.add({.joints = joints,
                          .thickness = settings.thickness,
                          .restFrequency = settings.frequency,
                          .damping = settings.damping,
                          .airDrag = settings.airDrag,
                          .gravityScale = settings.weight,
                          .restsUnderGravity = true,
                          .swingDegrees = settings.rootDegrees,
                          .bendDegrees = settings.bendDegrees});

    auto rig = makeBodyRig(*model, firstNode);
    auto restTurn = findBodyRest(rig).turn;

    chains = Physics::HangingChains::create(
        *model,
        descriptions,
        firstNode,
        {.restTurn = restTurn,
         .longestSubstep = static_cast<float>(hairStep),
         .fastestMove = settings.fastestMove,
         .fastestTurn = settings.fastestTurn});

    if (!chains)
        return;

    for (const auto& joints: names)
    {
        for (const auto& name: joints)
            bones.add(findNode(*model, name, firstNode));

        auto root = findNode(*model, joints[0], firstNode);
        track(root);
        track(model->nodes[root].parent);
    }

    worlds = worldMatrices(*model);
    chains->placeAt(worlds);
    tieNeighbours();
    addShapes(rig, restTurn);

    earlier = restPose(*model);
    latest = earlier;
}

void HairSwing::tieNeighbours()
{
    for (int i = 1; i < chains->getChainCount(); ++i)
    {
        auto apart = chains->getPoints(i)[0] - chains->getPoints(i - 1)[0];
        if (length(apart) <= settings.neighbourReach)
            chains->tie(i - 1, i, settings.togetherFrequency);
    }
}

void HairSwing::track(int node)
{
    if (node >= 0
        && std::find(tracked.begin(), tracked.end(), node) == tracked.end())
        tracked.add(node);
}

void HairSwing::addShapes(const BodyRig& rig, const Quat& restTurn)
{
    using enum BodyJoint;

    auto lowInHead = restTurn * Vec3 {0.f, 0.015f, 0.015f};
    auto highInHead = restTurn * Vec3 {0.f, 0.08f, 0.015f};

    addShape(rig, Head, lowInHead, Head, highInHead, settings.headRadius);
    addShape(rig, Neck, {}, Head, {}, settings.neckRadius);
    addShape(rig, Neck, {}, LeftUpperArm, {}, settings.shoulderRadius);
    addShape(rig, Neck, {}, RightUpperArm, {}, settings.shoulderRadius);
}

void HairSwing::addShape(const BodyRig& rig,
                         BodyJoint from,
                         const Vec3& fromOffset,
                         BodyJoint to,
                         const Vec3& toOffset,
                         float radius)
{
    if (!rig.has(from) || !rig.has(to))
        return;

    auto start = rig.positionOf(from) + fromOffset;
    auto end = rig.positionOf(to) + toOffset;
    auto room = roomAround({.start = start, .end = end});
    auto fitted = std::min(radius, room - settings.thickness);
    if (fitted <= 0.f)
        return;

    auto startNode = rig.nodeOf(from);
    auto endNode = rig.nodeOf(to);
    bodyShapes.add({.startNode = startNode,
                    .start = transformPoint(worlds[startNode].inverted(), start),
                    .endNode = endNode,
                    .end = transformPoint(worlds[endNode].inverted(), end),
                    .radius = fitted});
    track(startNode);
    track(endNode);
}

// From its middle line to the nearest bone of the groomed hair.
float HairSwing::roomAround(const Physics::RoundedSegment& shape) const
{
    auto nearest = std::numeric_limits<float>::max();

    for (int i = 0; i < chains->getChainCount(); ++i)
    {
        const auto& points = chains->getPoints(i);
        for (int j = 1; j < points.size(); ++j)
        {
            auto bone = Physics::RoundedSegment {points[j - 1], points[j]};
            auto pair = Physics::closestBetweenSegments(shape, bone);
            auto apart = shape.at(pair.onA) - bone.at(pair.onB);
            nearest = std::min(nearest, length(apart));
        }
    }

    return nearest;
}

void HairSwing::setAmount(float amountToUse)
{
    amount = std::clamp(amountToUse, 0.f, 1.f);
}

void HairSwing::reset()
{
    isPlaced = false;
}

bool HairSwing::canPose(const Pose& pose) const
{
    return chains && pose.locals.size() == model->nodes.size();
}

Vector<TRS> HairSwing::placesIn(const Pose& pose, const Mat4& placement) const
{
    auto posed = worldMatrices(*model, pose);
    auto result = Vector<TRS> {};
    for (auto node: tracked)
        result.add(placeOf(placement * posed[node]));
    return result;
}

void HairSwing::goTo(const Vector<TRS>& next, float share)
{
    for (int i = 0; i < tracked.size(); ++i)
    {
        auto place = placeBetween(places[i], next[i], share);
        worlds[tracked[i]] =
            Mat4::fromTRS(place.translation, place.rotation, place.scale);
    }

    shapes.clear();
    for (const auto& shape: bodyShapes)
    {
        const auto& start = worlds[shape.startNode];
        shapes.add({.start = transformPoint(start, shape.start),
                    .end = transformPoint(worlds[shape.endNode], shape.end),
                    .radius = shape.radius * Physics::scaleOf(start)});
    }
}

Physics::ChainSurroundings HairSwing::surroundings() const
{
    return {.capsules = shapes, .groundHeight = farBelowHair};
}

void HairSwing::hangStill(const Vector<TRS>& next)
{
    places = next;
    goTo(next, 1.f);
    chains->settleAt(worlds, surroundings(), hairSettleSeconds);
    chains->writeTo(latest);
    earlier = latest;
    pending = 0.0;
    isPlaced = true;
    isStarting = true;
}

void HairSwing::step(const Vector<TRS>& next, float share, int steps)
{
    goTo(next, share);
    std::swap(earlier, latest);
    chains->step(worlds, surroundings(), static_cast<float>(steps * hairStep));
    chains->writeTo(latest);
}

void HairSwing::advance(float deltaSeconds, const Pose& pose, const Mat4& placement)
{
    if (!canPose(pose))
        return;

    if (amount <= 0.f)
    {
        reset();
        return;
    }

    auto next = placesIn(pose, placement);
    if (!isPlaced)
    {
        hangStill(next);
        return;
    }

    auto seconds = static_cast<double>(deltaSeconds);
    if (!(seconds > 0.0))
        return;

    auto shareAt = [&](double beforeEnd)
    { return static_cast<float>(std::clamp(1.0 - beforeEnd / seconds, 0.0, 1.0)); };

    pending += seconds;
    auto isHitch = seconds > longestHairFrame;
    if (isStarting || isHitch)
    {
        if (pending < hairStep)
            return;

        goTo(next, 1.f);
        chains->carryTo(worlds, surroundings(), static_cast<float>(pending));
        places = next;
        earlier = latest;
        pending = 0.0;
        isStarting = isHitch;
        return;
    }

    constexpr auto rounding = 1e-4;
    auto steps = static_cast<int>(pending / hairStep + rounding);
    auto left = std::max(pending - steps * hairStep, 0.0);

    if (steps > 1)
        step(next, shareAt(left + hairStep), steps - 1);
    if (steps > 0)
        step(next, shareAt(left), 1);

    pending = left;
    places = next;
}

// What is shown is one step behind, and so moves evenly at any frame rate.
void HairSwing::applyTo(Pose& pose) const
{
    if (!canPose(pose) || !isPlaced || amount <= 0.f)
        return;

    auto share = static_cast<float>(std::min(pending / hairStep, 1.0));
    for (auto bone: bones)
    {
        auto swung = slerp(
            earlier.locals[bone].rotation, latest.locals[bone].rotation, share);
        auto& rotation = pose.locals[bone].rotation;
        rotation = slerp(rotation, swung, amount);
    }
}
} // namespace EACPModels
