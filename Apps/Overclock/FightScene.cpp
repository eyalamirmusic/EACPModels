#include "FightScene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace OverclockDemo
{
namespace
{
constexpr auto vesperRig = "vesper_rig";
constexpr auto wardenRig = "warden_rig";

// The three Wardens' differences, as the asset's overclock_variants has them.
struct WardenVariant
{
    std::string_view maskLine;
    Vec3 sash;
};

constexpr auto wardenVariants =
    std::array {WardenVariant {"warden_mask_line_a", {1.f, 1.f, 1.f}},
                WardenVariant {"warden_mask_line_b", {0.62f, 0.42f, 0.3f}},
                WardenVariant {"warden_mask_line_c", {1.25f, 1.35f, 1.75f}}};

// The nodes and the skin of one Warden, between these places in the lists.
struct WardenPlaces
{
    int nodes = 0;
    int nodesEnd = 0;
    int skins = 0;
    int skinsEnd = 0;
};

void drawInScene(Model& model, int node)
{
    if (!model.scenes.empty())
        model.scenes[std::max(model.defaultScene, 0)].roots.add(node);
}

// Another body that draws the same meshes. Returns its first node.
int addAnotherWarden(Model& model, const WardenPlaces& first)
{
    auto nodesOn = model.nodes.size() - first.nodes;
    auto skinsOn = model.skins.size() - first.skins;

    for (int i = first.nodes; i < first.nodesEnd; ++i)
    {
        auto node = model.nodes[i];

        if (node.skinIndex >= 0)
            node.skinIndex += skinsOn;

        for (auto& child: node.children)
            child += nodesOn;

        if (node.parent >= 0)
            node.parent += nodesOn;
        else
            drawInScene(model, i + nodesOn);

        model.nodes.add(std::move(node));
    }

    for (int i = first.skins; i < first.skinsEnd; ++i)
    {
        auto skin = model.skins[i];

        for (auto& joint: skin.joints)
            joint += nodesOn;

        if (skin.skeletonRoot >= 0)
            skin.skeletonRoot += nodesOn;

        model.skins.add(std::move(skin));
    }

    return first.nodes + nodesOn;
}

// The mesh again in another colour, with the same textures.
int addTintedMesh(Model& model, int meshIndex, const Vec3& tint)
{
    auto mesh = model.meshes[meshIndex];

    for (auto& primitive: mesh.primitives)
    {
        auto material = model.materials[primitive.materialIndex];
        material.baseColourFactor = {tint.x, tint.y, tint.z, 1.f};
        primitive.materialIndex = model.materials.size();
        model.materials.add(std::move(material));
    }

    model.meshes.add(std::move(mesh));
    return model.meshes.size() - 1;
}

int sashMeshOf(const Model& model, const WardenPlaces& places)
{
    for (int i = places.nodes; i < places.nodesEnd; ++i)
    {
        if (model.nodes[i].name == "warden_sash")
            return model.nodes[i].meshIndex;
    }

    return -1;
}

void dressWarden(
    Model& model, int from, int to, const WardenVariant& variant, int sashMesh)
{
    for (int i = from; i < to; ++i)
    {
        auto& node = model.nodes[i];
        auto isMaskLine = node.name.starts_with("warden_mask_line_");

        if (isMaskLine && node.name != variant.maskLine)
            node.meshIndex = -1;

        if (node.name == "warden_sash")
            node.meshIndex = sashMesh;
    }
}

void castWardens(FightModel& fight, Model wardenModel)
{
    auto& model = fight.model;
    auto added = appendModel(model, std::move(wardenModel));
    auto first = WardenPlaces {.nodes = added.nodes,
                               .nodesEnd = model.nodes.size(),
                               .skins = added.skins,
                               .skinsEnd = model.skins.size()};
    auto nodeCount = first.nodesEnd - first.nodes;
    auto starts = Vector<int> {first.nodes};

    for (int i = 1; i < wardenCount; ++i)
        starts.add(addAnotherWarden(model, first));

    auto plainSash = sashMeshOf(model, first);
    auto sashes = Vector<int> {};

    for (const auto& variant: wardenVariants)
        sashes.add(plainSash < 0 ? -1
                                 : addTintedMesh(model, plainSash, variant.sash));

    for (int i = 0; i < wardenCount; ++i)
    {
        auto variant = i % static_cast<int>(wardenVariants.size());
        dressWarden(model,
                    starts[i],
                    starts[i] + nodeCount,
                    wardenVariants[variant],
                    sashes[variant]);
        fight.characters.add({starts[i], wardenRig});
    }
}

std::string batonName(int bearer)
{
    return "held_baton_" + std::to_string(bearer);
}

std::string shardName(int shard)
{
    return "thrown_shard_" + std::to_string(shard);
}

std::string fragmentName(int fragment)
{
    return "body_fragment_" + std::to_string(fragment);
}

std::string stackedCrateName(int crate)
{
    return "stacked_crate_" + std::to_string(crate);
}

const Fall* fallBreakingAt(double time)
{
    for (const auto& fall: falls)
    {
        if (time >= fall.breaks && time < fall.breaks + fragmentsLast)
            return &fall;
    }

    return nullptr;
}

void addMeshNode(Model& model, const std::string& name, int meshIndex)
{
    auto node = Node {};
    node.name = name;
    node.meshIndex = meshIndex;
    model.nodes.add(std::move(node));
    drawInScene(model, model.nodes.size() - 1);
}

void handOutBatons(Model& model, Model baton)
{
    auto added = appendModel(model, std::move(baton));
    auto mesh = added.meshes;
    model.nodes[added.nodes].name = batonName(batonBearers[0]);

    for (int i = 1; i < static_cast<int>(batonBearers.size()); ++i)
        addMeshNode(model, batonName(batonBearers[i]), mesh);
}

// A splinter of wall, longer one way, with flat faces and no two alike.
Mesh shardMesh(int materialIndex)
{
    constexpr auto corners = std::array {Vec3 {1.f, 0.12f, -0.2f},
                                         Vec3 {-0.86f, -0.1f, 0.24f},
                                         Vec3 {0.14f, 0.5f, 0.1f},
                                         Vec3 {-0.2f, -0.44f, -0.12f},
                                         Vec3 {0.1f, 0.06f, 0.52f},
                                         Vec3 {-0.12f, 0.16f, -0.46f}};
    constexpr auto faces = std::array {std::array {0, 2, 4},
                                       std::array {0, 4, 3},
                                       std::array {0, 3, 5},
                                       std::array {0, 5, 2},
                                       std::array {1, 4, 2},
                                       std::array {1, 3, 4},
                                       std::array {1, 5, 3},
                                       std::array {1, 2, 5}};

    auto primitive = Primitive {};
    primitive.materialIndex = materialIndex;

    for (const auto& face: faces)
    {
        auto a = corners[face[0]];
        auto b = corners[face[1]];
        auto c = corners[face[2]];
        auto normal = normalize(cross(b - a, c - a));
        auto along = normalize(b - a);

        for (const auto& corner: {a, b, c})
        {
            primitive.indices.add(
                static_cast<std::uint32_t>(primitive.vertices.size()));
            auto vertex = Vertex {};
            vertex.position = corner;
            vertex.normal = normal;
            vertex.tangent = {along.x, along.y, along.z, 1.f};
            primitive.vertices.add(vertex);
            primitive.bounds.include(corner);
        }
    }

    auto mesh = Mesh {};
    mesh.name = "masonry_shard";
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));
    return mesh;
}

void breakOffShards(Model& model)
{
    auto material = Material {};
    material.name = "masonry_shard";
    material.baseColourFactor = {0.5f, 0.33f, 0.2f, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.85f;
    material.emissiveFactor = {1.f, 0.4f, 0.06f};
    material.emissiveStrength = 1.2f;
    model.materials.add(std::move(material));
    model.meshes.add(shardMesh(model.materials.size() - 1));
    auto mesh = model.meshes.size() - 1;

    for (int i = 0; i < static_cast<int>(shardThrows.size()); ++i)
        addMeshNode(model, shardName(i), mesh);

    for (int i = 0; i < fragmentCount; ++i)
        addMeshNode(model, fragmentName(i), mesh);
}

// The stack that someone goes through, of crates that move one by one.
void stackCratesToBreak(Model& model)
{
    for (int i = 0; i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name != "Crate_Empty")
            continue;

        auto mesh = model.nodes[i].meshIndex;

        for (int crate = 0; crate < stackedCrates; ++crate)
            addMeshNode(model, stackedCrateName(crate), mesh);

        return;
    }
}

const WallImpact* impactOf(const std::string& name)
{
    if (name.ends_with(".quantized"))
        return nullptr;

    for (const auto& impact: wallImpacts)
    {
        if (name.starts_with(impact.chunkPrefix))
            return &impact;
    }

    return nullptr;
}

// Two stacks by the east wall, copied from the one that stands farther along.
void stackCratesToClimb(Model& street)
{
    constexpr auto copied = Vec3 {5.4f, 0.f, 8.2f};
    constexpr auto near = 0.3f;

    for (auto& node: street.nodes)
    {
        if (node.name != "Crate_Empty")
            continue;

        auto stack = Vector<TRS> {};

        for (const auto& crate: node.instances)
        {
            auto away = crate.translation - copied;

            if (std::hypot(away.x, away.z) < near)
                stack.add(crate);
        }

        std::sort(stack.begin(),
                  stack.end(),
                  [](const TRS& a, const TRS& b)
                  { return a.translation.y < b.translation.y; });

        if (stack.size() < 2)
            return;

        auto stand = [&](TRS crate, const Vec3& place)
        {
            auto shift = place - copied;
            crate.translation = crate.translation + Vec3 {shift.x, 0.f, shift.z};
            node.instances.add(crate);
        };

        stand(stack[0], lowCrates);
        stand(stack[0], highCrates);
        stand(stack[1], highCrates);
        return;
    }
}

enum class Joint
{
    Hand,
    Foot,
    Elbow,
    Knee
};

Joint jointOf(Contact::Part part)
{
    switch (part)
    {
        case Contact::Part::LeftHand:
        case Contact::Part::RightHand:
            return Joint::Hand;
        case Contact::Part::LeftElbow:
        case Contact::Part::RightElbow:
            return Joint::Elbow;
        case Contact::Part::LeftKnee:
        case Contact::Part::RightKnee:
            return Joint::Knee;
        case Contact::Part::LeftFoot:
        case Contact::Part::RightFoot:
            break;
    }

    return Joint::Foot;
}

Side sideOf(Contact::Part part)
{
    auto isLeft = part == Contact::Part::LeftHand || part == Contact::Part::LeftFoot
                  || part == Contact::Part::LeftElbow
                  || part == Contact::Part::LeftKnee;
    return isLeft ? Left : Right;
}

// From an elbow or a knee joint to the skin over it.
float jointPadding(Joint joint)
{
    return joint == Joint::Elbow ? 0.055f : 0.075f;
}

float standOff(Contact::Kind kind)
{
    constexpr auto twoForearms = 0.085f;
    constexpr auto palmToAnkle = 0.075f;
    return kind == Contact::Kind::Guard ? twoForearms : palmToAnkle;
}

template <typename... Values>
std::string printed(const char* format, Values... values)
{
    auto line = std::array<char, 200> {};
    std::snprintf(line.data(), line.size(), format, values...);
    return line.data();
}
} // namespace

FightModel assembleFight(Model street,
                         Model vesperModel,
                         Model wardenModel,
                         Model batonModel)
{
    auto fight = FightModel {.model = std::move(street)};
    stackCratesToClimb(fight.model);
    stackCratesToBreak(fight.model);
    auto added = appendModel(fight.model, std::move(vesperModel));
    fight.characters.add({added.nodes, vesperRig});

    castWardens(fight, std::move(wardenModel));
    handOutBatons(fight.model, std::move(batonModel));
    breakOffShards(fight.model);
    return fight;
}

FightPoser::FightPoser(const Model& modelToPose,
                       const Vector<CharacterStart>& characters,
                       const RehearsalPlan& plan)
    : model(modelToPose)
    , cast(characters)
    , rest(restPose(modelToPose))
{
    for (const auto& character: characters)
        fighters.add(Fighter {model, character.firstNode, character.rigName});

    for (int i = 0; i < model.nodes.size(); ++i)
    {
        if (const auto* impact = impactOf(model.nodes[i].name))
            chunks.add({.node = i, .seated = rest.locals[i], .impact = impact});
    }

    for (int i = 0; i < static_cast<int>(batonNodes.size()); ++i)
        batonNodes[i] = findNode(model, batonName(batonBearers[i]));

    for (int i = 0; i < static_cast<int>(shardNodes.size()); ++i)
        shardNodes[i] = findNode(model, shardName(i));

    for (int i = 0; i < fragmentCount; ++i)
        fragmentNodes[i] = findNode(model, fragmentName(i));

    for (int i = 0; i < stackedCrates; ++i)
        crateNodes[i] = findNode(model, stackedCrateName(i));

    if (plan.isWanted())
    {
        if (plan.isFight)
        {
            auto fight = makeOwned<CapturedFight>(plan.library, model, characters);
            capturedFight = fight.get();
            captured = std::move(fight);
            stage = makeStage();
        }
        else
        {
            captured = makeOwned<Rehearsal>(plan, model, characters);
        }

        return;
    }

    solveLunges();
    solveThrows();
    solveFragments();
}

// Each fragment starts somewhere in the body as it lies.
void FightPoser::solveFragments()
{
    constexpr auto justBefore = 0.01;

    for (int fall = 0; fall < static_cast<int>(falls.size()); ++fall)
    {
        auto pose = poseAt(falls[fall].breaks - justBefore);
        auto parts = capsulesOf(pose, falls[fall].fighter);

        for (int i = 0; i < fragmentCount; ++i)
        {
            const auto& part = parts[i % parts.size()];
            auto along = std::fmod(0.31f + 0.618f * static_cast<float>(i), 1.f);
            fragmentStarts[fall][i] = lerp(part.from, part.to, along);
        }
    }
}

void FightPoser::carryFragments(Pose& pose, double seconds) const
{
    constexpr auto nothing = 1e-3f;
    constexpr auto outOfSight = Vec3 {0.f, -6.f, 0.f};

    auto time = loopTime(seconds);
    const auto* fall = fallBreakingAt(time);

    for (int i = 0; i < fragmentCount; ++i)
    {
        if (fragmentNodes[i] < 0)
            continue;

        auto shift = fall != nullptr ? fragmentShiftAt(i, time - fall->breaks)
                                     : FragmentShift {};
        auto axis = normalize(Vec3 {0.4f, 1.f, 0.6f - 0.1f * static_cast<float>(i)});
        auto extent = std::max(
            (0.06f + 0.014f * static_cast<float>(i % 5)) * shift.size, nothing);

        auto& local = pose.locals[fragmentNodes[i]];
        local.translation =
            fall != nullptr ? fragmentStarts[fall - falls.data()][i] + shift.offset
                            : outOfSight;
        local.rotation =
            Quat::fromAxisAngle(axis, static_cast<float>(i) + shift.turn);
        local.scale = {extent, extent, extent};
    }

    for (int i = 0; i < stackedCrates; ++i)
    {
        if (crateNodes[i] >= 0)
            pose.locals[crateNodes[i]] = stackedCrateAt(i, time);
    }
}

Vec3 FightPoser::jointAt(Pose& pose, const Fighter& striker, Contact::Part part)
{
    auto side = sideOf(part);

    switch (jointOf(part))
    {
        case Joint::Hand:
            return striker.handAt(pose, side);
        case Joint::Elbow:
            return striker.elbowAt(pose, side);
        case Joint::Knee:
            return striker.kneeAt(pose, side);
        case Joint::Foot:
            break;
    }

    return striker.ankleAt(pose, side);
}

void FightPoser::solveLunges()
{
    constexpr auto rounds = 4;
    constexpr auto farthest = 0.2f;

    const auto& contacts = allContacts();
    lunges.resize(contacts.size(), Vec3 {});

    for (int i = 0; i < contacts.size(); ++i)
    {
        const auto& contact = contacts[i];
        const auto& striker = fighters[contact.striker];

        for (int round = 0; round < rounds; ++round)
        {
            auto pose = poseAt(contact.time);
            auto reached = jointAt(pose, striker, contact.part);
            auto gap = meetingPlace(pose, contact) - reached;
            gap.y = 0.f;

            auto placement =
                fightAt(contact.time).characters[contact.striker].placement;
            auto lunge =
                lunges[i] + Footing {.heading = placement.heading}.toLocal(gap);
            auto distance = length(lunge);
            lunges[i] = distance > farthest ? lunge * (farthest / distance) : lunge;
        }
    }
}

void FightPoser::lungeInto(FightMoment& moment, double seconds) const
{
    constexpr auto earlier = 0.1;
    constexpr auto later = 0.16;

    for (int i = 0; i < lunges.size(); ++i)
    {
        auto contact = allContacts()[i];
        contact.comes += earlier;
        contact.leaves += later;

        auto& hips = moment.characters[contact.striker].stance.hips;
        hips = hips + lunges[i] * contact.amountAt(seconds);
    }
}

void FightPoser::performShare(int share, int shares)
{
    if (stage)
        stage->performShare(share, shares);
}

OwningPointer<FightStage> FightPoser::makeStage() const
{
    return makeOwned<FightStage>(
        model, cast, fighters, *capturedFight, rehearsalSurroundings());
}

Pose FightPoser::rehearsalSurroundings() const
{
    constexpr auto start = 0.0;

    auto opening = fightAt(start);
    auto pose = rest;

    for (int i = rehearserCount; i < fighters.size(); ++i)
    {
        const auto& standing = opening.characters[i];
        fighters[i].apply(pose, standing.placement, standing.stance);
    }

    breakWall(pose, start);
    carryBatons(pose, opening, start);
    carryShards(pose, start);
    carryFragments(pose, start);
    return pose;
}

Pose FightPoser::rehearsedPoseAt(double seconds) const
{
    auto pose = rehearsalSurroundings();

    for (int i = 0; i < rehearserCount; ++i)
        fighters[i].apply(pose, captured->fitOf(i), captured->momentOf(i, seconds));

    return pose;
}

Pose FightPoser::poseAt(double seconds) const
{
    if (stage)
        return stage->performedPoseAt(seconds);

    if (captured)
        return rehearsedPoseAt(seconds);

    auto moment = fightAt(seconds);
    lungeInto(moment, seconds);
    auto pose = rest;

    for (int i = 0; i < fighters.size(); ++i)
        fighters[i].apply(
            pose, moment.characters[i].placement, moment.characters[i].stance);

    for (const auto& contact: contactsAt(seconds))
        meet(pose, contact, contact.amountAt(seconds));

    partForearms(pose, seconds);
    breakWall(pose, seconds);
    carryBatons(pose, moment, seconds);
    carryShards(pose, seconds);
    carryFragments(pose, seconds);
    return pose;
}

void FightPoser::carryBatons(Pose& pose,
                             const FightMoment& moment,
                             double seconds) const
{
    constexpr auto longEnd = Vec3 {0.f, 0.f, -1.f};

    for (int i = 0; i < static_cast<int>(batonNodes.size()); ++i)
    {
        if (batonNodes[i] < 0)
            continue;

        auto bearer = batonBearers[i];
        const auto& fighter = fighters[bearer];
        auto aim = batonAimAt(bearer, loopTime(seconds));

        if (aim.amount > 0.f)
        {
            auto heading = moment.characters[bearer].placement.heading;
            auto along = Quat::fromAxisAngle({0.f, 1.f, 0.f}, heading) * aim.along;
            fighter.aimGrip(pose, Right, along, aim.amount);
        }

        auto along = normalize(fighter.gripAlong(pose, Right));
        auto axis = cross(longEnd, along);
        auto across = length(axis);
        auto turn =
            across < 1e-5f
                ? Quat {}
                : Quat::fromAxisAngle(axis * (1.f / across),
                                      std::atan2(across, dot(longEnd, along)));
        auto& local = pose.locals[batonNodes[i]];
        local.translation = fighter.gripAt(pose, Right);
        local.rotation = turn;
    }
}

void FightPoser::solveThrows()
{
    auto paths = Vector<ThrownPath> {};

    for (const auto& thrown: shardThrows)
    {
        auto pose = poseAt(thrown.released);
        auto path = ThrownPath {.from = fighters[thrown.thrower].gripAt(pose, Right),
                                .through = thrown.through};

        if (thrown.struck >= 0)
        {
            auto struck = poseAt(thrown.passes);
            path.through = fighters[thrown.struck].spotAt(struck, Spot::Chest);
        }

        paths.add(path);
    }

    thrownPaths = std::move(paths);
}

// They fall as slowly as all else moves.
Vec3 FightPoser::shardOnItsWay(int shard, double time) const
{
    constexpr auto rate = 0.25f;
    constexpr auto gravity = 9.81f * rate * rate;

    const auto& thrown = shardThrows[shard];
    const auto& path = thrownPaths[shard];
    return ballisticArc(path.from,
                        path.through,
                        static_cast<float>(thrown.passes - thrown.released),
                        static_cast<float>(time - thrown.released),
                        gravity);
}

std::optional<Vec3> FightPoser::flyingShardAt(int shard, double seconds) const
{
    const auto& thrown = shardThrows[shard];
    auto time = loopTime(seconds);

    if (shard >= thrownPaths.size() || time < thrown.released || time >= thrown.gone)
        return {};

    return shardOnItsWay(shard, time);
}

void FightPoser::carryShards(Pose& pose, double seconds) const
{
    constexpr auto held = 1.1;
    constexpr auto largest = 0.16f;
    constexpr auto spin = 5.f;
    constexpr auto outOfSight = Vec3 {0.f, -6.f, 0.f};
    constexpr auto nothing = 1e-3f;

    auto time = loopTime(seconds);

    for (int i = 0; i < static_cast<int>(shardNodes.size()); ++i)
    {
        if (shardNodes[i] < 0)
            continue;

        const auto& thrown = shardThrows[i];
        auto taken = thrown.released - held;
        auto isStruck = thrown.struck >= 0;
        auto size =
            smoothly(taken, taken + 0.2, time)
            * (1.f
               - smoothly(thrown.gone - (isStruck ? 0.02 : 0.2), thrown.gone, time));
        auto flying = flyingShardAt(i, seconds);
        auto isHeld = time > taken && time < thrown.released;
        auto into = static_cast<float>(std::max(time - thrown.released, 0.0));
        auto axis = normalize(Vec3 {0.6f, 1.f, 0.4f - 0.3f * static_cast<float>(i)});

        auto& local = pose.locals[shardNodes[i]];
        local.translation = flying   ? *flying
                            : isHeld ? fighters[thrown.thrower].gripAt(pose, Right)
                                     : outOfSight;
        local.rotation =
            Quat::fromAxisAngle(axis, static_cast<float>(i) + spin * into);
        auto extent =
            std::max(largest * (0.8f + 0.07f * static_cast<float>(i % 4)), nothing)
            * std::max(size, nothing);
        local.scale = {extent, extent, extent};
    }
}

Vector<Blocks::ParticleField> FightPoser::shardGlowAt(double seconds) const
{
    constexpr auto amber = Vec3 {1.f, 0.42f, 0.06f};
    constexpr auto violet = Vec3 {0.46f, 0.14f, 1.f};
    constexpr auto beads = 14;
    constexpr auto between = 0.035;
    constexpr auto burstLasts = 1.3;

    auto time = loopTime(seconds);
    auto fields = Vector<Blocks::ParticleField> {};

    auto add = [&](const Vec3& place, float reach, int count, const Vec3& colour)
    {
        auto field = Blocks::ParticleField {};
        field.centre = place;
        field.halfExtents = {reach, reach, reach};
        field.count = count;
        field.colour = colour;
        field.lifetime = 0.f;
        field.softDistance = 0.02f;
        field.seed = static_cast<std::uint32_t>(fields.size() + 7);
        fields.add(field);
        return &fields.back();
    };

    for (int i = 0; i < static_cast<int>(shardThrows.size()); ++i)
    {
        const auto& thrown = shardThrows[i];

        if (auto place = flyingShardAt(i, seconds))
        {
            auto* core = add(*place, 0.16f, 16, amber);
            core->minSize = 0.04f;
            core->maxSize = 0.3f;
            core->intensity = 4.f;
        }

        for (int bead = 1; bead <= beads; ++bead)
        {
            auto then = time - between * bead;

            if (then <= thrown.released || then >= thrown.gone)
                continue;

            auto fade = 1.f - static_cast<float>(bead) / (beads + 1);
            auto* trail = add(shardOnItsWay(i, then), 0.07f, 9, violet);
            trail->minSize = 0.03f;
            trail->maxSize = 0.06f + 0.13f * fade;
            trail->intensity = 7.f * fade;
        }

        auto since = time - thrown.gone;

        if (since > 0.0 && since < burstLasts)
        {
            auto spread = static_cast<float>(1.0 - std::exp(-since / 0.4));
            auto fade = 1.f - static_cast<float>(since / burstLasts);
            auto* burst = add(shardOnItsWay(i, thrown.gone),
                              0.12f + 0.55f * spread,
                              thrown.struck >= 0 ? 220 : 60,
                              amber);
            burst->minSize = 0.012f;
            burst->maxSize = 0.045f;
            burst->intensity = 6.f * fade * fade;
        }
    }

    if (const auto* fall = fallBreakingAt(time))
    {
        auto since = static_cast<float>(time - fall->breaks);
        auto spread = 1.f - std::exp(-since / 0.45f);
        auto fade = 1.f - since / static_cast<float>(fragmentsLast);
        auto* sparks = add(fall->lies + Vec3 {0.f, 0.15f + 0.5f * spread, 0.f},
                           0.7f + 0.7f * spread,
                           420,
                           amber);
        sparks->minSize = 0.01f;
        sparks->maxSize = 0.035f;
        sparks->intensity = 7.f * fade * fade;
    }

    struct Splash
    {
        double at = 0.0;
        Vec3 place;
        Vec3 colour;
    };

    static constexpr auto splashes =
        std::array {Splash {75.8, {-0.15f, 0.f, 2.9f}, {0.55f, 0.6f, 0.7f}},
                    Splash {78.62, {1.9f, 0.f, 0.4f}, {0.55f, 0.6f, 0.7f}},
                    Splash {81.0, {5.3f, 0.2f, -2.65f}, {0.6f, 0.45f, 0.3f}}};
    constexpr auto splashLasts = 0.9f;

    for (const auto& splash: splashes)
    {
        auto since = static_cast<float>(time - splash.at);

        if (since <= 0.f || since >= splashLasts)
            continue;

        auto spread = 1.f - std::exp(-since / 0.2f);
        auto fade = 1.f - since / splashLasts;
        auto* spray = add(splash.place, 0.4f + 0.8f * spread, 700, splash.colour);
        spray->style = Blocks::ParticleStyle::Lit;
        spray->halfExtents.y = 0.15f + 0.5f * spread;
        spray->centre.y += spray->halfExtents.y * 0.8f;
        spray->minSize = 0.008f;
        spray->maxSize = 0.035f;
        spray->intensity = 1.2f * fade * fade;
    }

    return fields;
}

Vector<BodyCapsule> FightPoser::capsulesOf(Pose& pose, int index) const
{
    const auto& fighter = fighters[index];
    auto hips = (fighter.hipAt(pose, Left) + fighter.hipAt(pose, Right)) * 0.5f;
    auto shoulders =
        (fighter.shoulderAt(pose, Left) + fighter.shoulderAt(pose, Right)) * 0.5f;
    auto face = fighter.spotAt(pose, Spot::Face);
    auto up = normalize(shoulders - hips);
    auto head = lerp(face, shoulders + up * length(face - shoulders), 0.5f);

    auto capsules = Vector<BodyCapsule> {{"trunk", hips, shoulders, 0.15f},
                                         {"head", head, head, 0.12f}};

    for (auto side: {Left, Right})
    {
        capsules.add(
            {"thigh", fighter.hipAt(pose, side), fighter.kneeAt(pose, side), 0.08f});
        capsules.add({"shin",
                      fighter.kneeAt(pose, side),
                      fighter.ankleAt(pose, side),
                      0.055f});
        capsules.add({"upper arm",
                      fighter.shoulderAt(pose, side),
                      fighter.elbowAt(pose, side),
                      0.055f});
        capsules.add({"forearm",
                      fighter.elbowAt(pose, side),
                      fighter.handAt(pose, side),
                      0.045f});
    }

    return capsules;
}

// Where the striker's wrist or ankle goes.
Vec3 FightPoser::meetingPlace(Pose& pose, const Contact& contact) const
{
    const auto& striker = fighters[contact.striker];
    auto side = sideOf(contact.part);
    auto spot = fighters[contact.struck].spotAt(pose, contact.spot) + contact.beside;

    auto joint = jointOf(contact.part);

    if (joint == Joint::Foot)
        return spot + striker.ankleAt(pose, side) - striker.soleAt(pose, side);

    if (joint != Joint::Hand)
    {
        auto root = joint == Joint::Elbow ? striker.shoulderAt(pose, side)
                                          : striker.hipAt(pose, side);
        return spot + normalize(root - spot) * jointPadding(joint);
    }

    auto shoulder = striker.shoulderAt(pose, side);
    auto toShoulder = normalize(shoulder - spot);

    if (contact.kind == Contact::Kind::Blow)
        return spot + toShoulder * striker.knuckleLength();

    // The two hands close on an ankle from either side.
    auto fromSide = shoulder - striker.shoulderAt(pose, side == Left ? Right : Left);
    auto toward = contact.kind == Contact::Kind::Hold
                      ? normalize(toShoulder * 0.6f + normalize(fromSide))
                      : toShoulder;
    return spot + toward * standOff(contact.kind);
}

void FightPoser::meet(Pose& pose, const Contact& contact, float amount) const
{
    const auto& striker = fighters[contact.striker];
    auto place = meetingPlace(pose, contact);
    auto side = sideOf(contact.part);

    switch (jointOf(contact.part))
    {
        case Joint::Hand:
            striker.moveHand(pose, side, place, amount);
            break;
        case Joint::Foot:
            striker.moveFoot(pose, side, place, amount);
            break;
        case Joint::Elbow:
            striker.aimElbow(pose, side, place, amount);
            break;
        case Joint::Knee:
            striker.aimKnee(pose, side, place, amount);
            break;
    }
}

namespace
{
constexpr auto forearmRadius = 0.045f;

struct Closest
{
    // Along the first, from 0 to 1.
    float along = 0.f;
    // From the second to the first.
    Vec3 apart;
};

Closest closestBetween(const Vec3& from, const Vec3& to, const BodyCapsule& other)
{
    constexpr auto rounds = 4;

    auto way = to - from;
    auto otherWay = other.to - other.from;
    auto along = 0.5f;
    auto otherPlace = Vec3 {};

    auto shareOf = [](const Vec3& place, const Vec3& start, const Vec3& line)
    {
        auto squared = std::max(dot(line, line), 1e-6f);
        return std::clamp(dot(place - start, line) / squared, 0.f, 1.f);
    };

    for (int round = 0; round < rounds; ++round)
    {
        auto place = from + way * along;
        otherPlace = other.from + otherWay * shareOf(place, other.from, otherWay);
        along = shareOf(otherPlace, from, way);
    }

    return {along, from + way * along - otherPlace};
}

bool isLimb(const BodyCapsule& part)
{
    return part.name != "trunk" && part.name != "head";
}
} // namespace

void FightPoser::partForearms(Pose& pose, double seconds) const
{
    // Sleeves and flesh give this much.
    constexpr auto given = 0.02f;
    constexpr auto withinReach = 1.6f;
    constexpr auto rounds = 2;

    auto holding = std::array<std::array<float, 2>, fighterCount> {};

    for (const auto& contact: contactsAt(seconds))
    {
        if (contact.kind == Contact::Kind::Hold)
        {
            auto& held = holding[contact.striker][sideOf(contact.part)];
            held = std::max(held, contact.amountAt(seconds));
        }

        // An arm that stops an elbow or a knee has to stay under it.
        auto joint = jointOf(contact.part);
        auto isStopped = joint == Joint::Elbow || joint == Joint::Knee;

        if (isStopped && contact.spot == Spot::LeftForearm)
        {
            auto& held = holding[contact.struck][Left];
            held = std::max(held, 0.5f * contact.amountAt(seconds));
        }
    }

    auto moveAway = [&](int one, int other, float share)
    {
        const auto& fighter = fighters[one];
        auto limbs = capsulesOf(pose, other);

        for (auto side: {Left, Right})
        {
            auto wrist = fighter.handAt(pose, side);
            auto elbow = fighter.elbowAt(pose, side);
            auto push = Vec3 {};

            for (const auto& limb: limbs)
            {
                if (!isLimb(limb))
                    continue;

                auto closest = closestBetween(elbow, wrist, limb);
                auto distance = length(closest.apart);
                auto depth = forearmRadius + limb.radius - given - distance;

                if (depth <= 0.f || distance < 1e-4f)
                    continue;

                auto lever = std::max(closest.along, 0.4f);
                push = push + closest.apart * (depth * share / (distance * lever));
            }

            if (auto free = 1.f - holding[one][side]; dot(push, push) > 0.f)
                fighter.moveHand(pose, side, wrist + push * free, 1.f);
        }
    };

    auto hipsOfBody = [&](int fighter)
    { return fighters[fighter].hipAt(pose, Left); };

    for (int other = warden; other < fighterCount; ++other)
    {
        if (length(hipsOfBody(other) - hipsOfBody(vesper)) > withinReach)
            continue;

        for (int round = 0; round < rounds; ++round)
        {
            moveAway(vesper, other, 0.6f);
            moveAway(other, vesper, 1.f);
        }
    }
}

float FightPoser::missOf(const Contact& contact) const
{
    auto pose = poseAt(contact.time);
    const auto& striker = fighters[contact.striker];
    auto side = sideOf(contact.part);
    auto spot = fighters[contact.struck].spotAt(pose, contact.spot) + contact.beside;

    auto joint = jointOf(contact.part);

    if (joint == Joint::Foot)
        return length(striker.soleAt(pose, side) - spot);

    if (joint != Joint::Hand)
        return std::abs(length(jointAt(pose, striker, contact.part) - spot)
                        - jointPadding(joint));

    if (contact.kind == Contact::Kind::Blow)
        return length(striker.knucklesAt(pose, side) - spot);

    return std::abs(length(striker.handAt(pose, side) - spot)
                    - standOff(contact.kind));
}

std::string FightPoser::describeMoves() const
{
    constexpr auto step = 1.0 / 60.0;
    constexpr auto names = std::array {"Vesper",
                                       "Warden 1",
                                       "Warden 2",
                                       "Warden 3",
                                       "Warden 4",
                                       "Warden 5",
                                       "Warden 6"};

    auto report = std::string {"Contacts, by how far they miss:\n"};

    for (const auto& contact: allContacts())
        report += printed("  %6.2f s  %5.1f cm  ",
                          contact.time,
                          static_cast<double>(missOf(contact) * 100.f))
                  + std::string {contact.name} + "\n";

    report += "Planted feet, by how far they slide between frames at 60 a second "
              "and how far the soles are from the ground:\n";

    for (int fighter = 0; fighter < fighterCount; ++fighter)
    {
        auto from = fighter > warden ? groupFrom + step : 0.0;

        for (auto side: {Left, Right})
        {
            auto slid = 0.f;
            auto slidAt = 0.0;
            auto highest = 0.f;
            auto highestAt = 0.0;
            auto fastest = 0.f;
            auto fastestAt = 0.0;
            auto before = Vec3 {};
            auto handBefore = Vec3 {};

            for (auto time = from; time < choreographedUntil; time += step)
            {
                auto pose = poseAt(time);
                auto foothold = fighters[fighter].footholdAt(pose, side);
                auto hand = fighters[fighter].handAt(pose, side);
                auto wasPlanted =
                    time > from && isFootPlanted(fighter, side, time - step);

                if (wasPlanted && isFootPlanted(fighter, side, time))
                {
                    auto moved = foothold - before;
                    moved.y = 0.f;

                    if (length(moved) > slid)
                    {
                        slid = length(moved);
                        slidAt = time;
                    }

                    if (foothold.y > highest)
                    {
                        highest = foothold.y;
                        highestAt = time;
                    }
                }

                auto isSeen =
                    !isGoneAt(fighter, time) && !isGoneAt(fighter, time - step);

                if (time > from && isSeen && length(hand - handBefore) > fastest)
                {
                    fastest = length(hand - handBefore);
                    fastestAt = time;
                }

                before = foothold;
                handBefore = hand;
            }

            report +=
                printed("  %-10s %-5s  slides %.1f cm at %.2f s, sole up to %.1f "
                        "cm at %.2f s; hand up to %.1f m/s at %.2f s\n",
                        names[fighter],
                        side == Left ? "left" : "right",
                        static_cast<double>(slid * 100.f),
                        slidAt,
                        static_cast<double>(highest * 100.f),
                        highestAt,
                        static_cast<double>(fastest) / step,
                        fastestAt);
        }
    }

    return report;
}

void FightPoser::breakWall(Pose& pose, double seconds) const
{
    for (const auto& chunk: chunks)
    {
        const auto& seated = chunk.seated;
        auto shift = chunkShiftAt(*chunk.impact,
                                  seated.translation.z - chunk.impact->place.z,
                                  seated.translation.y - chunk.impact->place.y,
                                  seconds);
        auto& local = pose.locals[chunk.node];
        local.translation = seated.translation + Vec3 {shift.outward, 0.f, 0.f};
        local.rotation = Quat::fromAxisAngle({0.f, 0.f, 1.f}, shift.tilt)
                         * Quat::fromAxisAngle({0.f, 1.f, 0.f}, shift.turn)
                         * seated.rotation;
    }
}

Vector<Blocks::ParticleField> wallDustAt(double seconds)
{
    constexpr auto lasts = 3.2f;

    auto time = loopTime(seconds);
    const auto* impact = &wallImpacts.front();

    for (const auto& other: wallImpacts)
    {
        if (time > other.seconds)
            impact = &other;
    }

    auto since = static_cast<float>(time - impact->seconds);

    if (since <= 0.f || since >= lasts)
        return {};

    auto spread = 1.f - std::exp(-since / 0.35f);
    auto fade = 1.f - since / lasts;

    auto dust = Blocks::ParticleField {};
    dust.style = Blocks::ParticleStyle::Lit;
    dust.halfExtents =
        Vec3 {0.15f + 0.9f * spread, 0.3f + 1.2f * spread, 0.3f + 1.35f * spread};
    dust.centre = impact->place
                  + Vec3 {impact->outward * dust.halfExtents.x,
                          -0.12f * since * since - 0.1f,
                          0.f};
    dust.count = 1400;
    dust.minSize = 0.015f;
    dust.maxSize = 0.05f + 0.16f * spread;
    dust.colour = {0.62f, 0.5f, 0.42f};
    dust.intensity = 0.8f * fade * fade * std::min(since / 0.05f, 1.f);
    dust.wanderAmplitude = 0.08f;
    dust.wanderSpeed = 0.3f;
    dust.lifetime = 0.f;
    dust.seed = 28;
    return {dust};
}

FightScene::FightScene(FightModel loaded,
                       OverclockQuality quality,
                       const RehearsalPlan& plan)
    : shown(std::move(loaded.model))
    , poser(shown.getModel(), loaded.characters, plan)
    , street(streetLights(shown.getModel(), quality))
{
    replaceLights(shown.getGpuModel(), street);
    showAt(0.0);
}

void FightScene::showAt(double seconds)
{
    if (auto isLit = !isStreetHidden(streetTimeAt(seconds)); isLit != streetIsLit)
    {
        streetIsLit = isLit;
        replaceLights(shown.getGpuModel(), isLit ? street : lightsUnderTheCircuit());
    }

    shown.showPose(poser.poseAt(seconds));
}
} // namespace OverclockDemo
