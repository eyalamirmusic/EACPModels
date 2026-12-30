#include "PoseShaper.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
Vec3 withoutPartAlong(const Vec3& vector, const Vec3& unit)
{
    return vector - unit * dot(vector, unit);
}

Vec3 anyAcross(const Vec3& unit)
{
    auto axis =
        std::abs(unit.y) < 0.9f ? Vec3 {0.f, 1.f, 0.f} : Vec3 {1.f, 0.f, 0.f};
    return normalize(cross(unit, axis));
}

Vec3 acrossOr(const Vec3& wanted, const Vec3& unit)
{
    constexpr auto shortest = 1e-5f;
    auto across = withoutPartAlong(wanted, unit);
    return length(across) > shortest ? normalize(across) : anyAcross(unit);
}

float angleAbout(const Vec3& axis, const Vec3& from, const Vec3& to)
{
    return std::atan2(dot(cross(from, to), axis), dot(from, to));
}

// The turn that lays one pair of perpendicular directions over another.
Quat turnBetween(const Vec3& fromAlong,
                 const Vec3& fromAcross,
                 const Vec3& toAlong,
                 const Vec3& toAcross)
{
    auto axis = acrossOr(cross(fromAlong, toAlong), fromAlong);
    auto swing = Quat::fromAxisAngle(axis, angleAbout(axis, fromAlong, toAlong));
    auto swung = acrossOr(swing * fromAcross, toAlong);
    auto twist = Quat::fromAxisAngle(toAlong, angleAbout(toAlong, swung, toAcross));
    return twist * swing;
}
} // namespace

Limb makeLimb(const Model& model, int upper, int lower, int end, const Vec3& hinge)
{
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    return {.upper = upper,
            .lower = lower,
            .end = end,
            .upperHinge = shaper.rotationOf(upper).inverse() * hinge,
            .lowerHinge = shaper.rotationOf(lower).inverse() * hinge};
}

PoseShaper::PoseShaper(const Model& modelToPose, Pose& poseToShape)
    : model(modelToPose)
    , pose(poseToShape)
{
}

Quat PoseShaper::rotationOf(int node) const
{
    auto rotation = Quat {};

    for (auto at = node; at >= 0; at = model.nodes[at].parent)
        rotation = pose.locals[at].rotation * rotation;

    return normalize(rotation);
}

Vec3 PoseShaper::positionOf(int node) const
{
    auto position = Vec3 {};

    for (auto at = node; at >= 0; at = model.nodes[at].parent)
    {
        const auto& local = pose.locals[at];
        position = local.translation + local.rotation * (position * local.scale);
    }

    return position;
}

void PoseShaper::setRotation(int node, const Quat& rotation)
{
    auto parent = model.nodes[node].parent;
    auto above = parent >= 0 ? rotationOf(parent) : Quat {};
    pose.locals[node].rotation = normalize(above.inverse() * rotation);
}

void PoseShaper::setPosition(int node, const Vec3& position)
{
    auto within = position;
    auto chain = Vector<int> {};

    for (auto at = model.nodes[node].parent; at >= 0; at = model.nodes[at].parent)
        chain.add(at);

    for (int i = chain.size() - 1; i >= 0; --i)
    {
        const auto& local = pose.locals[chain[i]];
        within = local.rotation.inverse() * (within - local.translation);
        within = within * (1.f / local.scale.x);
    }

    pose.locals[node].translation = within;
}

void PoseShaper::turn(int node, const Quat& by)
{
    setRotation(node, by * rotationOf(node));
}

void PoseShaper::lay(
    int node, int child, const Vec3& hinge, const Vec3& along, const Vec3& about)
{
    auto toChild = normalize(pose.locals[child].translation);
    setRotation(node, turnBetween(toChild, acrossOr(hinge, toChild), along, about));
}

void PoseShaper::reach(const Limb& limb, const Vec3& target, const Vec3& towardJoint)
{
    constexpr auto straightest = 0.9995f;
    constexpr auto nearest = 1e-4f;

    auto root = positionOf(limb.upper);
    auto joint = positionOf(limb.lower);
    auto upperLength = length(joint - root);
    auto lowerLength = length(positionOf(limb.end) - joint);
    auto wanted = target - root;
    auto away = std::max(length(wanted), nearest);
    auto along = wanted * (1.f / away);
    auto reached = std::clamp(away,
                              std::abs(upperLength - lowerLength) + nearest,
                              (upperLength + lowerLength) * straightest);

    auto side = acrossOr(towardJoint, along);
    auto forward =
        (upperLength * upperLength - lowerLength * lowerLength + reached * reached)
        / (2.f * reached);
    auto out =
        std::sqrt(std::max(upperLength * upperLength - forward * forward, 0.f));
    auto upperAlong = normalize(along * forward + side * out);
    auto lowerAlong = normalize(along * (reached - forward) - side * out);
    auto hinge = normalize(cross(side, along));

    lay(limb.upper, limb.lower, limb.upperHinge, upperAlong, hinge);
    lay(limb.lower, limb.end, limb.lowerHinge, lowerAlong, hinge);
}
} // namespace EACPModels
