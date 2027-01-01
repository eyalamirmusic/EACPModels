#include "FightStage.h"

#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <cmath>

namespace OverclockDemo
{
namespace
{
constexpr auto performedRate = 60;
constexpr auto performedStep = 1.f / static_cast<float>(performedRate);

constexpr auto streetGroup = 1u;

// Limbs of one fighter collide with each other and with the street, and never
// with the other fighter.
Physics::CollisionFilter filterOf(int fighter)
{
    auto own = streetGroup << (fighter + 1);
    return {.group = own, .mask = own | streetGroup};
}

// The takes have arms and trunks touch, which would push a loosened body off them.
void letLimbsMeet(Physics::World& world,
                  const Physics::Ragdoll& ragdoll,
                  int fighter,
                  bool areSolid)
{
    auto filter = filterOf(fighter);

    if (!areSolid)
        filter.mask = streetGroup;

    for (int i = 0; i < ragdoll.getBoneCount(); ++i)
        world.getBody(ragdoll.getBody(i)).filter = filter;
}

float kilosOf(int fighter, float scale)
{
    constexpr auto vesperKilos = 60.f;
    constexpr auto wardenKilos = 80.f;

    return fighter == vesper ? vesperKilos : wardenKilos * scale * scale * scale;
}

Vector<Fighter> performersAmong(const Vector<Fighter>& everyone)
{
    auto performers = Vector<Fighter> {};

    for (int i = 0; i < rehearserCount; ++i)
        performers.add(everyone[i]);

    return performers;
}

OrientedBox boxBetween(const Vec3& low, const Vec3& high)
{
    return {.centre = (low + high) * 0.5f,
            .halfExtents = (high - low) * 0.5f,
            .rotation = {}};
}

Vec3 roadAt(float across)
{
    return {across, groundAt({across, 0.f, 0.f}), 0.f};
}

// Its top goes from one place to the other, and as far along the street each way.
OrientedBox slabUnder(const Vec3& from, const Vec3& to, float depth, float along)
{
    auto slope = to - from;
    auto turn = Quat::fromAxisAngle({0.f, 0.f, 1.f}, std::atan2(slope.y, slope.x));
    auto down = turn * Vec3 {0.f, -0.5f * depth, 0.f};
    return {.centre = lerp(from, to, 0.5f) + down,
            .halfExtents = {0.5f * length(slope), 0.5f * depth, along},
            .rotation = turn};
}

void addBonesUnder(Vector<int>& nodes, const Model& model, int node)
{
    if (model.nodes[node].meshIndex < 0)
        nodes.add(node);

    for (auto child: model.nodes[node].children)
        addBonesUnder(nodes, model, child);
}

int framesIn(float seconds)
{
    return static_cast<int>(std::ceil(seconds * static_cast<float>(performedRate)))
           + 1;
}
} // namespace

FightStage::FightStage(const Model& modelToPose,
                       const Vector<CharacterStart>& characters,
                       const Vector<Fighter>& everyone,
                       const CapturedFight& fightToPerform,
                       const Pose& surroundingsToUse)
    : model(modelToPose)
    , fight(fightToPerform)
    , fighters(performersAmong(everyone))
    , surroundings(surroundingsToUse)
    , frames(framesIn(fightToPerform.getScript().getEnd()))
    , performers(castPerformers(characters))
    , recording(blankRecording())
{
    buildStreet();
    recording.reserve(frames);
    record(stagedPoseAt(0.0));
}

void FightStage::buildStreet()
{
    constexpr auto kerb = 5.f;
    constexpr auto facade = 6.f;
    constexpr auto depth = 2.f;
    constexpr auto height = 12.f;
    constexpr auto end = 30.f;

    auto add = [this](const auto& shape)
    {
        world.addStatic(
            {.shape = shape, .surface = {}, .filter = {.group = streetGroup}});
    };

    constexpr auto levelUntil = 1.12f;

    auto addRoad = [&](float from, float to)
    { add(slabUnder(roadAt(from), roadAt(to), depth, end)); };

    addRoad(-levelUntil, levelUntil);
    addRoad(levelUntil, kerb);
    addRoad(-kerb, -levelUntil);

    // Ragdolls keep clear of planes only: one at the lowest of the road.
    add(Physics::Plane {.point = roadAt(kerb)});

    auto addAcross = [&](float from, float to, float top)
    {
        add(boxBetween({from, -depth, -end}, {to, top, end}));
        add(boxBetween({-to, -depth, -end}, {-from, top, end}));
    };

    addAcross(kerb, facade + depth, pavementHeight);
    addAcross(facade, facade + depth, height);
}

Vector<FightingBody>
    FightStage::castPerformers(const Vector<CharacterStart>& characters)
{
    auto opening = stagedPoseAt(0.0);
    auto cast = Vector<FightingBody> {};

    for (int i = 0; i < fighters.size(); ++i)
    {
        auto first = characters[i].firstNode;
        auto scale = fight.getScript().performanceOf(i).getCharacterScale();
        auto ragdoll = Physics::Ragdoll::create(
            world,
            model,
            Physics::humanoidRagdoll(),
            opening,
            {},
            {.mass = kilosOf(i, scale), .surface = {}, .filter = filterOf(i)},
            first);
        auto nodes = Vector<int> {};
        addBonesUnder(nodes, model, findNode(model, characters[i].rigName, first));
        cast.add({.ragdoll = std::move(ragdoll.value()), .nodes = std::move(nodes)});
    }

    return cast;
}

PoseRecording FightStage::blankRecording() const
{
    auto opening = stagedPoseAt(0.0);
    auto recorded = RecordedNodes {};

    for (const auto& performer: performers)
    {
        auto rig = performer.nodes[0];

        for (auto node: performer.nodes)
        {
            recorded.rotations.add(node);

            if (node == rig || model.nodes[node].name == "pelvis")
                recorded.translations.add(node);
        }

        recorded.scales.add(rig);

        for (auto node: model.nodes[rig].children)
        {
            if (auto count = opening.weights[node].size(); count > 0)
                recorded.morphs.add({.node = node, .weightCount = count});
        }
    }

    return {recorded, static_cast<float>(performedRate)};
}

Pose FightStage::stagedPoseAt(double seconds) const
{
    auto pose = surroundings;

    for (int i = 0; i < fighters.size(); ++i)
        fighters[i].apply(pose, fight.fitOf(i), fight.momentOf(i, seconds));

    return pose;
}

Pose FightStage::performedPoseAt(double seconds) const
{
    auto pose = surroundings;
    recording.playInto(pose, seconds);
    return pose;
}

void FightStage::performShare(int share, int shares)
{
    auto watch = eacp::Time::Stopwatch {};
    auto until = frames * (share + 1) / shares;

    while (recording.getFrameCount() < until)
        step();

    millisecondsSpent += watch.elapsedMilliseconds();
}

void FightStage::step()
{
    auto now = recording.getSecondsOf(recording.getFrameCount());
    auto pose = stagedPoseAt(now);
    takeContactsUntil(now);

    for (int i = 0; i < performers.size(); ++i)
    {
        auto& [ragdoll, nodes, reaction] = performers[i];
        letLimbsMeet(world, ragdoll, i, !reaction.isUnderWay());
        reaction.applyTo(ragdoll, performedStep);
        ragdoll.update(pose, {}, performedStep);
        reaction.pushBodies(world, ragdoll, performedStep);
    }

    world.step(performedStep);
    record(std::move(pose));
}

void FightStage::takeContactsUntil(double now)
{
    const auto& contacts = fight.getContacts();
    auto before = now - static_cast<double>(performedStep);

    for (int i = 0; i < contacts.size(); ++i)
    {
        auto time = static_cast<double>(contacts[i].time);

        if (time > before && time <= now)
        {
            for (const auto& impact: takeContact(fight, i, hitSettings, performers))
                impacts.add(impact);
        }
    }
}

void FightStage::record(Pose pose)
{
    for (const auto& performer: performers)
        performer.ragdoll.writeTo(pose, {});

    recording.add(pose);
}
} // namespace OverclockDemo
