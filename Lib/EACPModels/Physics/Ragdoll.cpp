#include "Ragdoll.h"

#include "Rotations.h"

#include "../Animation/Hierarchy.h"
#include "../Animation/HumanoidBones.h"
#include "../Animation/PoseShaper.h"
#include "../Scene/SceneBuilding.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
// A driven bone this far from the animation is pulled no harder for being
// further: one that is picked up off the ground takes a moment to get there.
constexpr auto furthestPull = 0.05f;
constexpr auto furthestTurn = 0.25f;

float inRadians(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.f;
}

Placement combine(const Placement& outer, const Placement& inner)
{
    return {.position = outer.toWorld(inner.position),
            .orientation = normalize(outer.orientation * inner.orientation)};
}

Placement within(const Placement& outer, const Placement& inner)
{
    return {.position = outer.toLocal(inner.position),
            .orientation =
                normalize(outer.orientation.conjugate() * inner.orientation)};
}

struct RestSegment
{
    Vec3 along() const { return end - start; }

    Vec3 start;
    Vec3 end;
};

// A bone as it stands in the rest pose.
struct RestBone
{
    int node = -1;
    int parent = -1;
    Placement joint;
    RestSegment segment;
};

int nearestBoneAbove(const Model& model, const Vector<int>& boneNodes, int node)
{
    for (auto at = model.nodes[node].parent; at >= 0; at = model.nodes[at].parent)
    {
        auto found = std::find(boneNodes.begin(), boneNodes.end(), at);
        if (found != boneNodes.end())
            return static_cast<int>(found - boneNodes.begin());
    }

    return -1;
}

std::optional<Vector<RestBone>> restBonesOf(const Model& model,
                                            const RagdollDescription& description,
                                            const Pose& pose,
                                            const Mat4& placement,
                                            int firstNode)
{
    auto body = findHumanoidBones(model, firstNode);
    auto nodeNamed = [&](std::string_view name)
    {
        auto joint = bodyJointNamed(name);
        return joint ? body.nodeOf(*joint) : findNode(model, name, firstNode);
    };

    auto nodes = Vector<int> {};
    for (auto& bone: description.bones)
        nodes.add(nodeNamed(bone.joint));

    if (nodes.empty() || nodes[0] < 0)
        return std::nullopt;

    auto worlds = worldMatrices(model);
    auto posed = placement * worldMatrices(model, pose)[nodes[0]];
    auto scale = scaleOf(posed) / scaleOf(worlds[nodes[0]]);
    auto positionOf = [&](int node) { return worlds[node].column(3).xyz() * scale; };

    auto bones = Vector<RestBone> {};
    for (int i = 0; i < nodes.size(); ++i)
    {
        auto& described = description.bones[i];
        auto node = nodes[i];
        auto start = described.start.empty() ? node : nodeNamed(described.start);
        if (node < 0 || start < 0)
            return std::nullopt;

        auto parent = nearestBoneAbove(model, nodes, node);
        auto isFirst = i == 0;
        if (parent >= i || (parent < 0) != isFirst)
            return std::nullopt;

        auto segment = RestSegment {.start = positionOf(start), .end = {}};
        if (!described.end.empty())
        {
            auto end = nodeNamed(described.end);
            if (end < 0)
                return std::nullopt;
            segment.end = positionOf(end);
        }
        else if (!isFirst)
            segment.end = segment.start + bones[parent].segment.along();

        if (length(segment.along()) <= 0.f)
            return std::nullopt;

        bones.add({.node = node,
                   .parent = parent,
                   .joint = {.position = positionOf(node),
                             .orientation = Quat::fromMat4(worlds[node])},
                   .segment = segment});
    }

    return bones;
}

RestSegment capsuleSegmentOf(const RagdollBone& described,
                             const RestSegment& bone,
                             float radius)
{
    auto inset =
        RestSegment {.start = bone.start + bone.along() * described.startInset,
                     .end = bone.end - bone.along() * described.endInset};

    if (described.liesOnGround)
    {
        inset.start.y = radius;
        inset.end.y = radius;
    }

    return inset;
}

Placement lyingAlong(const RestSegment& segment)
{
    auto direction = normalize(segment.along());
    return {.position = lerp(segment.start, segment.end, 0.5f),
            .orientation = arcBetween({0.f, 1.f, 0.f}, direction)};
}

struct JointFrames
{
    Quat a;
    Quat b;
    JointLimits limits;
};

JointFrames framesFor(const SwingingMotion& motion, const Vec3&, const Vec3& bone)
{
    auto direction = normalize(bone);
    auto centre = motion.centre == Vec3 {} ? direction : normalize(motion.centre);
    auto frame = facingAlong(direction, motion.axis);
    auto twist = inRadians(motion.twistDegrees);

    return {.a = arcBetween(direction, centre) * frame,
            .b = frame,
            .limits = BallLimits {.swingAboutY = inRadians(motion.swingDegrees),
                                  .swingAboutZ = inRadians(motion.sideDegrees),
                                  .twist = {-twist, twist}}};
}

JointFrames
    framesFor(const BendingMotion& motion, const Vec3& parentBone, const Vec3& bone)
{
    auto axis = cross(parentBone, motion.towards);
    return {.a = facingAlong(axis, parentBone),
            .b = facingAlong(axis, bone),
            .limits = HingeLimits {{.lowest = inRadians(motion.lowestDegrees),
                                    .highest = inRadians(motion.highestDegrees)}}};
}

float largestOf(const Vec3& value)
{
    return std::max({value.x, value.y, value.z});
}

struct SpringRates
{
    float stiffness = 0.f;
    float damping = 0.f;
};

// The critical damping goes with the root of the stiffness, so a weakened
// spring stays as well damped.
SpringRates
    springFor(float inertia, float frequency, float dampingRatio, float strength)
{
    auto rate = 2.f * std::numbers::pi_v<float> * frequency;
    return {.stiffness = inertia * rate * rate * strength,
            .damping = 2.f * dampingRatio * inertia * rate * std::sqrt(strength)};
}
} // namespace

Ragdoll::Ragdoll(World& worldToUse,
                 const Model& modelToUse,
                 const RagdollSettings& settingsToUse)
    : world(&worldToUse)
    , model(&modelToUse)
    , settings(settingsToUse)
{
}

std::optional<Ragdoll> Ragdoll::create(World& worldToUse,
                                       const Model& modelToUse,
                                       const RagdollDescription& description,
                                       const Pose& pose,
                                       const Mat4& placement,
                                       const RagdollSettings& settings,
                                       int firstNode)
{
    auto ragdoll = Ragdoll {worldToUse, modelToUse, settings};
    if (!ragdoll.build(description, pose, placement, firstNode))
        return std::nullopt;

    ragdoll.placeAt(pose, placement);
    return ragdoll;
}

bool Ragdoll::build(const RagdollDescription& description,
                    const Pose& pose,
                    const Mat4& placement,
                    int firstNode)
{
    auto rest = restBonesOf(*model, description, pose, placement, firstNode);
    if (!rest)
        return false;

    auto shares = 0.f;
    for (auto& bone: description.bones)
        shares += bone.massShare;

    auto placements = Vector<Placement> {};
    for (int i = 0; i < rest->size(); ++i)
    {
        auto& described = description.bones[i];
        auto& standing = (*rest)[i];
        auto radius = length(standing.segment.along()) * described.radius;
        auto segment = capsuleSegmentOf(described, standing.segment, radius);
        auto shape =
            Capsule {.radius = radius, .halfLength = length(segment.along()) * 0.5f};
        placements.add(lyingAlong(segment));

        auto bone = Bone {};
        bone.node = standing.node;
        bone.parent = standing.parent;
        bone.bodyInNode = within(standing.joint, placements[i]);
        bone.body =
            world->addBody({.shape = shape,
                            .placement = placements[i],
                            .mass = massForWeight(
                                shape, settings.mass * described.massShare / shares),
                            .surface = settings.surface,
                            .filter = settings.filter,
                            .kinematic = true});

        if (bone.parent >= 0)
        {
            auto& parent = (*rest)[bone.parent];
            auto frames = std::visit(
                [&](const auto& motion)
                {
                    return framesFor(
                        motion, parent.segment.along(), standing.segment.along());
                },
                described.motion);
            auto place = standing.joint.position;
            bone.joint = world->addJoint(
                {.a = {bones[bone.parent].body,
                       within(placements[bone.parent], {place, frames.a})},
                 .b = {bone.body, within(placements[i], {place, frames.b})},
                 .limits = frames.limits});
        }

        bones.add(bone);
    }

    measureInertias();
    separateNeighbours();
    return true;
}

void Ragdoll::measureInertias()
{
    for (int i = 0; i < bones.size(); ++i)
    {
        auto& bone = bones[i];
        auto pivot = jointPositionOf(bone, world->getBody(bone.body).placement);

        for (int j = i; j < bones.size(); ++j)
        {
            auto above = j;
            while (above > i)
                above = bones[above].parent;

            if (above != i)
                continue;

            auto& body = world->getBody(bones[j].body);
            auto arm = body.placement.position - pivot;
            bone.inertia +=
                body.mass.mass * dot(arm, arm) + largestOf(body.mass.inertia);
        }
    }
}

int Ragdoll::stepsBetween(int one, int other) const
{
    auto steps = 0;
    while (one != other)
    {
        auto& further = one > other ? one : other;
        further = bones[further].parent;
        ++steps;
    }
    return steps;
}

void Ragdoll::separateNeighbours()
{
    constexpr auto tooClose = 2;

    for (int i = 0; i < bones.size(); ++i)
    {
        for (int j = i + 1; j < bones.size(); ++j)
        {
            if (!settings.selfCollision || stepsBetween(i, j) <= tooClose)
                world->neverCollide(bones[i].body, bones[j].body);
        }
    }
}

void Ragdoll::removeFromWorld()
{
    for (auto& bone: bones)
        world->removeBody(bone.body);

    bones.clear();
}

int Ragdoll::getBoneCount() const
{
    return bones.size();
}

int Ragdoll::findBone(std::string_view joint) const
{
    for (int i = 0; i < bones.size(); ++i)
    {
        if (model->nodes[bones[i].node].name == joint)
            return i;
    }

    return -1;
}

int Ragdoll::findBone(BodyId body) const
{
    for (int i = 0; i < bones.size(); ++i)
    {
        if (bones[i].body == body)
            return i;
    }

    return -1;
}

BodyId Ragdoll::getBody(int bone) const
{
    return bones[bone].body;
}

RoundedSegment Ragdoll::getCapsule(int bone) const
{
    auto& body = world->getBody(bones[bone].body);
    return placeRounded(std::get<Capsule>(body.shape), body.placement);
}

JointId Ragdoll::getJoint(int bone) const
{
    return bones[bone].joint;
}

const Placement& Ragdoll::getTarget(int bone) const
{
    return bones[bone].target;
}

void Ragdoll::setMode(BoneMode mode)
{
    for (int i = 0; i < bones.size(); ++i)
        setMode(i, mode);
}

void Ragdoll::setMode(int index, BoneMode mode)
{
    auto& bone = bones[index];
    if (bone.mode == mode)
        return;

    bone.joining.isDue |= mode == BoneMode::Follow || bone.mode == BoneMode::Limp;
    world->getBody(bone.body).kinematic = mode == BoneMode::Follow;
    bone.mode = mode;
}

BoneMode Ragdoll::getMode(int bone) const
{
    return bones[bone].mode;
}

void Ragdoll::setStrength(float strength)
{
    for (int i = 0; i < bones.size(); ++i)
        setStrength(i, strength);
}

void Ragdoll::setStrength(int bone, float strength)
{
    bones[bone].strength = std::max(strength, 0.f);
}

float Ragdoll::getStrength(int bone) const
{
    return bones[bone].strength;
}

void Ragdoll::setPull(int bone, const RagdollPull& pull)
{
    bones[bone].pull = {.position = std::max(pull.position, 0.f),
                        .rotation = std::max(pull.rotation, 0.f)};
}

Vector<Placement> Ragdoll::placementsIn(const Pose& pose,
                                        const Mat4& placement) const
{
    auto worlds = worldMatrices(*model, pose);
    auto placements = Vector<Placement> {};

    for (auto& bone: bones)
        placements.add(
            combine(placementOf(placement * worlds[bone.node]), bone.bodyInNode));

    return placements;
}

Vec3 Ragdoll::jointPositionOf(const Bone& bone, const Placement& body) const
{
    auto node = body.orientation * bone.bodyInNode.orientation.conjugate();
    return body.position - node * bone.bodyInNode.position;
}

void Ragdoll::placeAt(const Pose& pose, const Mat4& placement)
{
    auto placements = placementsIn(pose, placement);

    for (int i = 0; i < bones.size(); ++i)
    {
        auto& bone = bones[i];
        bone.target = placements[i];
        bone.targetVelocity = {};
        bone.targetSpin = {};
        bone.animatedSpeed = 0.f;
        bone.animatedTurn = 0.f;
        bone.aim = bone.target;
        bone.aimVelocity = {};
        bone.aimSpin = {};
        bone.joining = {};

        auto& body = world->getBody(bone.body);
        body.placement = bone.target;
        body.velocity = {};
        body.angularVelocity = {};

        if (bone.joint == noJoint)
            continue;

        bone.anchor = anchorIn(i, placements);

        auto& joint = world->getJoint(bone.joint);
        joint.a.frame.position = bone.anchor;
        joint.anchorVelocity = {};
        world->easeIntoLimits(bone.joint);
    }
}

void Ragdoll::update(const Pose& pose, const Mat4& placement, float seconds)
{
    if (seconds <= 0.f)
        return;

    auto next = placementsIn(pose, placement);
    auto hasCut = measureAnimation(next, seconds);
    auto now = Vector<Placement> {};
    for (int i = 0; i < bones.size(); ++i)
        now.add(hasCut ? next[i] : bones[i].target);

    if (findBonesToJoin(hasCut))
        beginJoining(now, next);

    auto from = aimsFor(now, 0.f);
    auto to = aimsFor(next, seconds);

    for (int i = 0; i < bones.size(); ++i)
    {
        auto& bone = bones[i];
        bone.joining.elapsed += seconds;
        bone.target = next[i];
        bone.aim = to[i];
        bone.aimVelocity = (to[i].position - from[i].position) / seconds;
        bone.aimSpin =
            rotationBetween(from[i].orientation, to[i].orientation) / seconds;
    }

    auto clearance = clearanceOfDriven();
    for (int i = 0; i < bones.size(); ++i)
    {
        auto& bone = bones[i];
        if (bone.mode == BoneMode::Follow)
            world->moveKinematic(bone.body, bone.aim, seconds);

        if (bone.joint != noJoint)
        {
            bone.anchor = anchorIn(i, next) + bone.joining.shiftAt(0.f);
            updateJoint(bone, seconds);
        }

        updateGuide(bone, clearance);
    }

    calmWhenLyingStill(seconds);
}

void Ragdoll::updateJoint(const Bone& bone, float seconds)
{
    auto& joint = world->getJoint(bone.joint);
    joint.anchorVelocity = {};
    joint.drive = {};
    joint.damping = settings.limpDamping;

    if (bone.mode == BoneMode::Limp)
        return;

    joint.anchorVelocity = (bone.anchor - joint.a.frame.position) / seconds;
    joint.a.frame.position = bone.anchor;

    auto& parent = bones[bone.parent];
    auto intoParent = parent.aim.orientation.conjugate();
    auto spring = springFor(bone.inertia,
                            settings.driveFrequency,
                            settings.driveDampingRatio,
                            bone.strength);
    joint.drive = {.target = normalize(intoParent * bone.aim.orientation),
                   .velocity = intoParent * (bone.aimSpin - parent.aimSpin),
                   .stiffness = spring.stiffness,
                   .damping = spring.damping,
                   .reach = furthestTurn,
                   .fastest = settings.fastestTurn};
    joint.damping *= std::max(1.f - bone.strength, 0.f);
}

// A heap of limp bones would fidget for seconds before it lay still.
void Ragdoll::calmWhenLyingStill(float seconds)
{
    constexpr auto slow = 0.4f;
    constexpr auto slowFor = 0.3f;
    constexpr auto strongest = 20.f;

    auto isLyingStill = [&](const Bone& bone)
    {
        return bone.mode == BoneMode::Limp
               && length(world->getBody(bone.body).velocity) < slow;
    };

    auto still = std::all_of(bones.begin(), bones.end(), isLyingStill);
    stillFor = still ? stillFor + seconds : 0.f;

    auto usual = Body {};
    auto calming = strongest * std::clamp(stillFor - slowFor, 0.f, 1.f);

    for (auto& bone: bones)
    {
        auto& body = world->getBody(bone.body);
        body.linearDamping = std::max(calming, usual.linearDamping);
        body.angularDamping = std::max(calming, usual.angularDamping);
    }
}

// What the driven bones' aims have to rise by for none to be under the ground: a
// body held at the height of a pose that is would press its limbs into it.
Vec3 Ragdoll::clearanceOfDriven() const
{
    constexpr auto tolerated = 0.02f;
    auto deepest = tolerated;
    auto clearance = Vec3 {};

    for (auto& bone: bones)
    {
        if (bone.mode != BoneMode::Drive)
            continue;

        auto wayOut = world->wayOutOfPlanes(bone.body, bone.aim);
        auto depth = length(wayOut);
        if (depth > deepest)
        {
            deepest = depth;
            clearance = wayOut * ((depth - tolerated) / depth);
        }
    }

    return clearance;
}

void Ragdoll::updateGuide(const Bone& bone, const Vec3& clearance)
{
    auto& guide = world->getGuide(bone.body);
    guide = {};

    if (bone.mode != BoneMode::Drive)
        return;

    auto spring = [&](float inertia, float strength)
    { return springFor(inertia, settings.pullFrequency, 1.f, strength); };

    // Unlike a joint, a pull swings all that hangs from the bone round with it.
    constexpr auto shareForWholeBody = 0.5f;
    auto hold = spring(settings.mass, bone.pull.position);
    auto turn = spring(bone.inertia, bone.pull.rotation);
    auto reachable = bone.aim;
    reachable.position += clearance;
    guide = {.target = reachable,
             .velocity = bone.aimVelocity,
             .angularVelocity = bone.aimSpin,
             .stiffness = hold.stiffness,
             .damping = hold.damping,
             .turnStiffness = turn.stiffness,
             .turnDamping = turn.damping,
             .reach = furthestPull,
             .turnReach = furthestTurn,
             .fastest = settings.fastestMove,
             .fastestTurn = settings.fastestTurn * shareForWholeBody};
}

void Ragdoll::writeTo(Pose& pose, const Mat4& placement) const
{
    auto shaper = PoseShaper {*model, pose};
    auto intoModel = placement.inverted();
    auto unturned = Quat::fromMat4(placement).conjugate();

    for (auto& bone: bones)
    {
        auto& body = world->getBody(bone.body).placement;
        auto node = body.orientation * bone.bodyInNode.orientation.conjugate();
        auto before = pose.locals[bone.node].rotation;
        shaper.setRotation(bone.node, unturned * node);

        auto& turned = pose.locals[bone.node].rotation;
        if (dot(before, turned) < 0.f)
            turned = {-turned.x, -turned.y, -turned.z, -turned.w};

        if (bone.parent < 0)
            shaper.setPosition(
                bone.node, transformPoint(intoModel, jointPositionOf(bone, body)));
    }
}
} // namespace EACPModels::Physics
