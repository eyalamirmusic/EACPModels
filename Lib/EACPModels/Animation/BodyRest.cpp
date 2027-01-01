#include "BodyRest.h"

#include "BoneTurns.h"
#include "Hierarchy.h"
#include "SkinPalette.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace EACPModels
{
namespace
{
constexpr auto restUp = Vec3 {0.f, 1.f, 0.f};
constexpr auto restLeft = Vec3 {1.f, 0.f, 0.f};

constexpr auto footAndBall = Array<BodyJoint, 4> {BodyJoint::LeftBall,
                                                  BodyJoint::RightBall,
                                                  BodyJoint::LeftFoot,
                                                  BodyJoint::RightFoot};

std::optional<BodyJoint> topOfTrunk(const BodyRig& rig)
{
    for (auto joint: {BodyJoint::Head, BodyJoint::Neck, BodyJoint::UpperSpine})
    {
        if (rig.has(joint))
            return joint;
    }

    return {};
}

// From the right joint to the left one.
std::optional<Vec3> acrossJoints(const BodyRig& rig, BodyJoint left)
{
    if (!rig.has(left) || !rig.has(mirrored(left)))
        return {};

    return rig.positionOf(left) - rig.positionOf(mirrored(left));
}

Vec3 alongToes(const BodyRig& rig)
{
    auto sum = Vec3 {};

    for (auto ball: {BodyJoint::LeftBall, BodyJoint::RightBall})
    {
        auto ankle = *parentOf(ball);

        if (rig.has(ball) && rig.has(ankle))
            sum += rig.positionOf(ball) - rig.positionOf(ankle);
    }

    return sum;
}

// The axis within that many degrees of the direction, or else the direction.
Vec3 keptToAxis(const Vec3& unit, float degrees)
{
    auto closeEnough = std::cos(eacp::Maths::radians(degrees));

    for (auto axis:
         {Vec3 {1.f, 0.f, 0.f}, Vec3 {0.f, 1.f, 0.f}, Vec3 {0.f, 0.f, 1.f}})
    {
        auto along = dot(unit, axis);

        if (std::abs(along) > closeEnough)
            return axis * (along > 0.f ? 1.f : -1.f);
    }

    return unit;
}

Quat turnStanding(const Vec3& left, const Vec3& up)
{
    if (left == restLeft && up == restUp)
        return {};

    return normalize(turnBetween(restUp, restLeft, up, left));
}

BodyRest facingOf(const BodyRig& rig)
{
    constexpr auto mostLean = 30.f;
    constexpr auto mostTwist = 15.f;
    constexpr auto narrowest = 0.02f;
    constexpr auto furthestBack = -0.25f;

    auto top = topOfTrunk(rig);
    auto hips = acrossJoints(rig, BodyJoint::LeftThigh);
    auto shoulders = acrossJoints(rig, BodyJoint::LeftUpperArm);

    if (!rig.has(BodyJoint::Pelvis) || !top || (!hips && !shoulders))
        return {.finding = RestFinding::JointsMissing};

    auto trunk = rig.positionOf(*top) - rig.positionOf(BodyJoint::Pelvis);
    auto height = length(trunk);

    if (!(height > 0.f))
        return {.finding = RestFinding::Unclear};

    auto up = keptToAxis(trunk / height, mostLean);
    auto across = hips.value_or(Vec3 {}) + shoulders.value_or(Vec3 {});
    auto isWide = [&](const Vec3& way)
    { return length(way - up * dot(way, up)) > narrowest * height; };

    if (hips && shoulders && isWide(*hips) && isWide(*shoulders)
        && dot(*hips, *shoulders) < 0.f)
        return {.finding = RestFinding::Contradictory};

    if (!isWide(across))
        return {.finding = RestFinding::Unclear};

    auto left = acrossOr(keptToAxis(acrossOr(across, up), mostTwist), up);
    auto toes = alongToes(rig);

    if (dot(toes, cross(left, up)) < furthestBack * length(toes))
        return {.finding = RestFinding::Contradictory};

    return {.finding = RestFinding::Found, .turn = turnStanding(left, up)};
}

// 0 without whole legs.
float averageLegLength(const BodyRig& rig)
{
    auto total = 0.f;

    for (auto thigh: {BodyJoint::LeftThigh, BodyJoint::RightThigh})
    {
        auto calf = *boneEndOf(thigh);
        auto foot = *boneEndOf(calf);

        if (!rig.has(thigh) || !rig.has(calf) || !rig.has(foot))
            return 0.f;

        total += length(rig.positionOf(calf) - rig.positionOf(thigh))
                 + length(rig.positionOf(foot) - rig.positionOf(calf));
    }

    return total * 0.5f;
}

float unlessNearZero(float height, float allowed)
{
    return std::abs(height) > allowed ? height : 0.f;
}

// For a rig in the body's space.
float judgedSoleHeight(const BodyRig& rig, float legLength)
{
    constexpr auto ballOverSole = 0.03f;
    constexpr auto ankleOverSole = 0.11f;
    constexpr auto allowed = 0.1f;

    auto hasBalls = rig.has(BodyJoint::LeftBall) && rig.has(BodyJoint::RightBall);
    auto left = hasBalls ? BodyJoint::LeftBall : BodyJoint::LeftFoot;
    auto height = (rig.positionOf(left).y + rig.positionOf(mirrored(left)).y) * 0.5f;
    auto over = hasBalls ? ballOverSole : ankleOverSole;

    return unlessNearZero(height - over * legLength, allowed * legLength);
}

// A flag for each node.
Vector<int> nodesOfFeet(const Model& model, const BodyRig& rig)
{
    auto result = Vector<int> {};

    for (int i = 0; i < model.nodes.size(); ++i)
    {
        auto isOfFoot = false;

        for (auto at = i; at >= 0 && !isOfFoot; at = model.nodes[at].parent)
            isOfFoot = std::any_of(footAndBall.begin(),
                                   footAndBall.end(),
                                   [&](BodyJoint joint)
                                   { return rig.nodeOf(joint) == at; });

        result.add(isOfFoot);
    }

    return result;
}

class LowestPoint
{
public:
    explicit LowestPoint(const Vec3& upToUse)
        : up(upToUse)
    {
    }

    void add(const Vec3& place)
    {
        auto height = dot(place, up);
        lowest = lowest ? std::min(*lowest, height) : height;
    }

    std::optional<float> get() const { return lowest; }

private:
    Vec3 up;
    std::optional<float> lowest;
};

void addSkinned(LowestPoint& lowest,
                const Model& model,
                const Node& node,
                const Vector<Mat4>& worlds,
                const Vector<int>& ofFeet)
{
    constexpr auto mostly = 0.5f;

    const auto& joints = model.skins[node.skinIndex].joints;
    auto isOfFoot = [&](int joint)
    {
        return joint < joints.size() && joints[joint] >= 0
               && joints[joint] < ofFeet.size() && ofFeet[joints[joint]] != 0;
    };

    auto carriesFeet = false;

    for (int i = 0; i < joints.size(); ++i)
        carriesFeet = carriesFeet || isOfFoot(i);

    if (!carriesFeet)
        return;

    auto palette = jointMatrices(model, node.skinIndex, worlds);

    for (const auto& primitive: model.meshes[node.meshIndex].primitives)
    {
        for (const auto& vertex: primitive.vertices)
        {
            auto weights = Array<float, 4> {vertex.weights.x,
                                            vertex.weights.y,
                                            vertex.weights.z,
                                            vertex.weights.w};
            auto place = Vec3 {};
            auto share = 0.f;

            for (int i = 0; i < 4; ++i)
            {
                if (weights[i] > 0.f && isOfFoot(vertex.joints[i]))
                {
                    place +=
                        transformPoint(palette[vertex.joints[i]], vertex.position)
                        * weights[i];
                    share += weights[i];
                }
            }

            if (share > mostly)
                lowest.add(place / share);
        }
    }
}

void addRigid(LowestPoint& lowest, const Mesh& mesh, const Mat4& world)
{
    for (const auto& primitive: mesh.primitives)
    {
        for (const auto& vertex: primitive.vertices)
            lowest.add(transformPoint(world, vertex.position));
    }
}

std::optional<float>
    lowestOfFeet(const Model& model, const BodyRig& rig, const Vec3& up)
{
    auto lowest = LowestPoint {up};
    auto ofFeet = nodesOfFeet(model, rig);
    auto worlds = worldMatrices(model);

    for (int i = 0; i < model.nodes.size(); ++i)
    {
        const auto& node = model.nodes[i];

        if (node.meshIndex < 0 || node.meshIndex >= model.meshes.size())
            continue;

        if (node.skinIndex >= 0 && node.skinIndex < model.skins.size())
            addSkinned(lowest, model, node, worlds, ofFeet);
        else if (ofFeet[i] != 0)
            addRigid(lowest, model.meshes[node.meshIndex], worlds[i]);
    }

    return lowest.get();
}

float lowestJointOfFeet(const BodyRig& rig)
{
    auto lowest = rig.positionOf(BodyJoint::LeftFoot).y;

    for (auto joint: footAndBall)
    {
        if (rig.has(joint))
            lowest = std::min(lowest, rig.positionOf(joint).y);
    }

    return lowest;
}
} // namespace

Vec3 BodyRest::placeInBody(const Vec3& place) const
{
    auto turned = isUnturned() ? place : turn.inverse() * place;
    return {turned.x, turned.y - soleHeight, turned.z};
}

Quat BodyRest::turnInBody(const Quat& rotation) const
{
    return isUnturned() ? rotation : normalize(turn.inverse() * rotation);
}

BodyRig BodyRest::rigInBody(const BodyRig& rig) const
{
    auto result = rig;

    for (auto joint: bodyJoints())
    {
        if (rig.has(joint))
        {
            auto index = static_cast<int>(joint);
            result.positions[index] = placeInBody(rig.positionOf(joint));
            result.rotations[index] = turnInBody(rig.rotationOf(joint));
        }
    }

    return result;
}

BodyRest findBodyRest(const BodyRig& rig)
{
    auto rest = facingOf(rig);
    auto legLength = averageLegLength(rig);

    if (rest.isFound() && legLength > 0.f)
        rest.soleHeight = judgedSoleHeight(rest.rigInBody(rig), legLength);

    return rest;
}

BodyRest findBodyRest(const Model& model, const BodyRig& rig)
{
    constexpr auto allowed = 0.025f;

    auto rest = findBodyRest(rig);
    auto legLength = averageLegLength(rig);

    if (!rest.isFound() || !(legLength > 0.f))
        return rest;

    auto measured = lowestOfFeet(model, rig, rest.turn * restUp);
    auto facing = BodyRest {.turn = rest.turn};

    // A trouser leg alone does not reach the ground.
    if (measured && *measured < lowestJointOfFeet(facing.rigInBody(rig)))
        rest.soleHeight = unlessNearZero(*measured, allowed * legLength);

    return rest;
}

BodyRig makeStandingRig(const Model& model, int firstNode)
{
    auto rig = makeBodyRig(model, firstNode);
    return findBodyRest(rig).rigInBody(rig);
}

Pose standingRestPose(const Model& model, const BodyRest& rest, int firstNode)
{
    auto result = restPose(model);

    for (int i = std::max(firstNode, 0); i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].parent >= 0)
            continue;

        auto& local = result.locals[i];
        local.translation = rest.placeInBody(local.translation);
        local.rotation = rest.turnInBody(local.rotation);
    }

    return result;
}
} // namespace EACPModels
