#include "HangingChains.h"

#include "Rotations.h"

#include "../Animation/Hierarchy.h"
#include "../Scene/SceneBuilding.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels::Physics
{
namespace
{
Vec3 acrossDirection(const Vec3& vector, const Vec3& direction)
{
    constexpr auto shortest = 1e-3f;
    auto across = vector - direction * dot(vector, direction);
    return length(across) > shortest ? normalize(across) : Vec3 {};
}

Vec3 directionOr(const Vec3& vector, const Vec3& otherwise)
{
    constexpr auto shortest = 1e-6f;
    return length(vector) > shortest ? normalize(vector) : otherwise;
}

Vec3 withinBend(const Vec3& direction, const Vec3& straight, float furthest)
{
    auto cosine = std::cos(furthest);
    if (dot(direction, straight) >= cosine)
        return direction;

    auto aside = acrossDirection(direction, straight);
    return aside == Vec3 {} ? direction
                            : straight * cosine + aside * std::sin(furthest);
}

float stiffnessFor(float frequency)
{
    auto rate = 2.f * std::numbers::pi_v<float> * frequency;
    return rate * rate;
}

Placement placementBetween(const Placement& from, const Placement& to, float amount)
{
    return {.position = lerp(from.position, to.position, amount),
            .orientation = slerp(from.orientation, to.orientation, amount)};
}
} // namespace

std::optional<HangingChains>
    HangingChains::create(const Model& model,
                          const Vector<ChainDescription>& descriptions,
                          int firstNode,
                          const ChainSettings& settings)
{
    auto worlds = worldMatrices(model);
    auto result = HangingChains {};
    result.settings = settings;

    for (auto& description: descriptions)
    {
        auto chain = build(model, worlds, description, firstNode);
        if (!chain)
            return std::nullopt;

        auto above =
            chain->parent >= 0 ? Quat::fromMat4(worlds[chain->parent]) : Quat {};
        if (description.restsUnderGravity)
            chain->restGravity =
                above.conjugate() * (settings.restTurn * settings.gravity);

        result.chains.add(std::move(*chain));
    }

    return result;
}

std::optional<HangingChains::Chain>
    HangingChains::build(const Model& model,
                         const Vector<Mat4>& restWorlds,
                         const ChainDescription& description,
                         int firstNode)
{
    auto count = description.joints.size();
    if (count == 0 || (count == 1 && description.tip == Vec3 {}))
        return std::nullopt;

    auto chain = Chain {};
    chain.description = description;

    for (auto& joint: description.joints)
    {
        auto node = findNode(model, joint, firstNode);
        if (node < 0
            || (!chain.links.empty()
                && model.nodes[node].parent != chain.links.back().node))
            return std::nullopt;

        chain.links.add(
            {.node = node, .restRotation = model.nodes[node].local.rotation});
    }

    chain.parent = model.nodes[chain.links[0].node].parent;
    auto above = chain.parent >= 0 ? restWorlds[chain.parent] : Mat4 {};
    auto intoParent = above.inverted();

    auto points = Vector<Vec3> {};
    for (auto& link: chain.links)
        points.add(
            transformPoint(intoParent, restWorlds[link.node].column(3).xyz()));

    auto& last = restWorlds[chain.links.back().node];
    points.add(description.tip == Vec3 {}
                   ? points.back() * 2.f - points[count - 2]
                   : transformPoint(intoParent * last, description.tip));

    auto outward = Quat::fromMat4(above).conjugate() * description.outward;
    auto turned = Quat {};
    chain.hem = acrossDirection(cross(points[1] - points[0], outward), {});

    for (int i = 0; i < count; ++i)
    {
        auto& link = chain.links[i];
        auto along = points[i + 1] - points[i];
        link.length = length(along);
        if (link.length <= 0.f)
            return std::nullopt;

        turned = normalize(turned * link.restRotation);
        link.restTip = points[i + 1] - points[0];
        link.restDirection = turned.conjugate() * normalize(along);
        link.outward =
            acrossDirection(turned.conjugate() * outward, link.restDirection);
    }

    return chain;
}

Placement HangingChains::rootOf(const Chain& chain, const Vector<Mat4>& worlds)
{
    auto orientation =
        chain.parent >= 0 ? Quat::fromMat4(worlds[chain.parent]) : Quat {};
    return {.position = worlds[chain.links[0].node].column(3).xyz(),
            .orientation = orientation};
}

float HangingChains::scaleFor(const Chain& chain, const Vector<Mat4>& worlds)
{
    return chain.parent >= 0 ? scaleOf(worlds[chain.parent]) : 1.f;
}

void HangingChains::tie(int first, int second, float frequency)
{
    auto stiffness = stiffnessFor(frequency);
    chains[first].ties.add({.other = second, .stiffness = stiffness});
    chains[second].ties.add({.other = first, .stiffness = stiffness});
}

void HangingChains::carryTo(const Vector<Mat4>& worlds,
                            const ChainSurroundings& surroundings,
                            float seconds)
{
    if (!isPlaced)
        return;

    for (auto& chain: chains)
    {
        auto next = rootOf(chain, worlds);
        auto hasLeapt = isLeap(chain, next, seconds);
        auto before = chain.points;
        chain.carryTo(next);

        for (int i = 0; i < chain.points.size(); ++i)
            chain.velocities[i] =
                hasLeapt ? Vec3 {} : (chain.points[i] - before[i]) / seconds;
    }

    capsules.clear();
    trackCapsules(surroundings.capsules);
}

bool HangingChains::isLeap(const Chain& chain,
                           const Placement& next,
                           float seconds) const
{
    auto moved = length(next.position - chain.root.position);
    auto turned = length(rotationBetween(chain.root.orientation, next.orientation));
    return seconds <= 0.f || moved > settings.fastestMove * seconds
           || turned > settings.fastestTurn * seconds;
}

void HangingChains::placeAt(const Vector<Mat4>& worlds)
{
    for (auto& chain: chains)
        chain.place(rootOf(chain, worlds), scaleFor(chain, worlds));

    capsules.clear();
    isPlaced = true;
}

void HangingChains::settleAt(const Vector<Mat4>& worlds,
                             const ChainSurroundings& surroundings,
                             float seconds)
{
    constexpr auto stepSeconds = 1.f / 60.f;
    placeAt(worlds);

    auto steps = static_cast<int>(std::lround(seconds / stepSeconds));
    for (int i = 0; i < steps; ++i)
        step(worlds, surroundings, stepSeconds);
}

void HangingChains::step(const Vector<Mat4>& worlds,
                         const ChainSurroundings& surroundings,
                         float seconds)
{
    if (!isPlaced)
        placeAt(worlds);

    if (seconds <= 0.f)
        return;

    trackCapsules(surroundings.capsules);

    for (auto& chain: chains)
    {
        chain.scale = scaleFor(chain, worlds);
        prepareStep(chain, rootOf(chain, worlds), seconds);
    }

    constexpr auto mostSubsteps = 64;
    constexpr auto rounding = 1e-3f;
    auto wanted = std::ceil(seconds / settings.longestSubstep - rounding);
    auto substeps = std::clamp(static_cast<int>(wanted), 1, mostSubsteps);

    for (int i = 1; i <= substeps; ++i)
    {
        auto amount = static_cast<float>(i) / static_cast<float>(substeps);
        for (auto& chain: chains)
            chain.substep(placementBetween(chain.from, chain.to, amount),
                          chains,
                          amount,
                          seconds,
                          seconds / static_cast<float>(substeps),
                          settings,
                          surroundings.groundHeight);
    }
}

void HangingChains::trackCapsules(Span<const RoundedSegment> next)
{
    auto count = static_cast<int>(next.size());
    auto areKnown = capsules.size() == count;
    if (!areKnown)
        capsules.resize(count);

    for (int i = 0; i < count; ++i)
    {
        capsules[i].from = areKnown ? capsules[i].to : next[i];
        capsules[i].to = next[i];
    }
}

void HangingChains::gatherNear(Chain& chain,
                               const Placement& next,
                               bool hasLeapt) const
{
    chain.nearby.clear();
    auto travelled = length(next.position - chain.root.position);

    for (auto capsule: capsules)
    {
        if (hasLeapt)
            capsule.from = capsule.to;

        auto swept =
            std::max(length(capsule.travelAt(0.f)), length(capsule.travelAt(1.f)));
        auto along = std::clamp(projectOnto(capsule.to, next.position), 0.f, 1.f);
        auto apart = length(capsule.to.at(along) - next.position);
        auto width = (chain.description.halfWidth + chain.description.thickness)
                     * chain.scale;
        if (apart <= chain.reach() + capsule.to.radius + width + swept + travelled)
            chain.nearby.add(capsule);
    }
}

void HangingChains::prepareStep(Chain& chain,
                                const Placement& next,
                                float seconds) const
{
    auto hasLeapt = isLeap(chain, next, seconds);
    if (hasLeapt)
        chain.carryTo(next);

    gatherNear(chain, next, hasLeapt);
    chain.from = chain.root;
    chain.to = next;
}

void HangingChains::Chain::place(const Placement& placement, float newScale)
{
    root = placement;
    scale = newScale;
    points.resize(links.size() + 1);
    velocities.assign(links.size() + 1, Vec3 {});

    auto turned = placement.orientation;
    for (int i = 0; i < links.size(); ++i)
    {
        turned = normalize(turned * links[i].restRotation);
        links[i].rotation = turned;
        links[i].contact = {};
    }

    for (int i = 0; i < points.size(); ++i)
        points[i] = restPoint(i, placement);

    before = points;
}

void HangingChains::Chain::carryTo(const Placement& placement)
{
    auto turn = placement.orientation * root.orientation.conjugate();

    for (int i = 0; i < points.size(); ++i)
    {
        points[i] = placement.toWorld(root.toLocal(points[i]));
        velocities[i] = turn * velocities[i];
    }

    for (auto& link: links)
        link.rotation = normalize(turn * link.rotation);

    root = placement;
}

Vec3 HangingChains::Chain::restPoint(int point, const Placement& placement) const
{
    return point == 0 ? placement.position
                      : placement.toWorld(links[point - 1].restTip * scale);
}

// Each bone is pulled straight with the one before it: pulled to where they all
// are at rest, a panel that lies on something would crumple.
Vec3 HangingChains::Chain::unbentPoint(int point, const Placement& placement) const
{
    if (point == 1)
        return restPoint(point, placement);

    auto& link = links[point - 1];
    auto turned = links[point - 2].rotation * link.restRotation;
    return points[point - 1] + turned * link.restDirection * (link.length * scale);
}

float HangingChains::Chain::reach() const
{
    auto total = 0.f;
    for (auto& link: links)
        total += link.length * scale;
    return total;
}

void HangingChains::Chain::substep(const Placement& next,
                                   const Vector<Chain>& chains,
                                   float amount,
                                   float stepSeconds,
                                   float seconds,
                                   const ChainSettings& settings,
                                   float groundHeight)
{
    before = points;
    fall(next, chains, seconds, settings);
    root = next;
    holdTogether(nearby, amount);
    straighten(nearby, amount, groundHeight);
    measureVelocities(stepSeconds, seconds, settings.friction);
}

Vec3 HangingChains::Chain::swungBy(int point) const
{
    return points[point] - restPoint(point, root);
}

// The pull, the damping and the drag are taken at the end of the substep, so
// that none is ever too strong for it.
void HangingChains::Chain::fall(const Placement& next,
                                const Vector<Chain>& chains,
                                float seconds,
                                const ChainSettings& settings)
{
    auto stiffness = stiffnessFor(description.restFrequency);
    auto extraSideways =
        std::max(stiffnessFor(description.swayFrequency) - stiffness, 0.f);
    auto sideways = next.orientation * hem;
    auto gravity = (settings.gravity - next.orientation * restGravity)
                   * description.gravityScale;
    points[0] = next.position;

    for (int i = 1; i < points.size(); ++i)
    {
        auto away = unbentPoint(i, next) - points[i];
        auto carried = (restPoint(i, next) - restPoint(i, root)) / seconds;
        auto drag = description.airDrag * length(velocities[i]);
        auto pushes = gravity + away * stiffness + carried * description.damping;
        auto resistance = seconds * stiffness + description.damping + drag;

        for (const auto& tie: ties)
        {
            const auto& other = chains[tie.other];
            if (i >= other.points.size())
                continue;

            auto beside = restPoint(i, next) + other.swungBy(i);
            pushes += (beside - points[i]) * tie.stiffness;
            resistance += seconds * tie.stiffness;
        }

        auto pushed = velocities[i] + pushes * seconds;
        auto share = 1.f + seconds * resistance;

        auto swaying =
            (dot(pushed, sideways) + seconds * extraSideways * dot(away, sideways))
            / (share + seconds * seconds * extraSideways);
        auto swinging = (pushed - sideways * dot(pushed, sideways)) / share;

        velocities[i] = swinging + sideways * swaying;
        points[i] += velocities[i] * seconds;
    }
}

void HangingChains::Chain::holdTogether(Span<const MovingCapsule> capsules,
                                        float amount)
{
    constexpr auto rounds = 4;

    for (int round = 0; round < rounds; ++round)
    {
        for (int i = 0; i < links.size(); ++i)
        {
            auto apart = points[i + 1] - points[i];
            auto distance = length(apart);
            if (distance <= 0.f)
                continue;

            auto excess = apart * (1.f - links[i].length * scale / distance);
            auto startMoves = i == 0 ? 0.f : 0.5f;
            points[i] += excess * startMoves;
            points[i + 1] -= excess * (1.f - startMoves);
        }

        auto isPushed = round % 2 == 0;
        if (!isPushed)
            continue;

        // The first bone can only turn, which it does in straighten().
        for (int i = 1; i < links.size(); ++i)
        {
            auto bone = boneAt(i, points[i + 1] - points[i], links[i].rotation);
            bone.length = length(points[i + 1] - points[i]);
            pushClear(bone, capsules, amount);
            points[i] = bone.start;
            points[i + 1] = bone.tip();
        }
    }
}

ChainLink HangingChains::Chain::boneAt(int index,
                                       const Vec3& along,
                                       const Quat& rotation) const
{
    auto& link = links[index];
    auto turned = rotation * link.restDirection;
    auto direction = directionOr(along, turned);
    return {.start = points[index],
            .direction = direction,
            .length = link.length * scale,
            .clearance = (description.thickness - description.inset) * scale,
            .isPanel = link.outward != Vec3 {},
            .outward = arcBetween(turned, direction) * (rotation * link.outward),
            .halfWidth = description.halfWidth * scale};
}

// From the start outward: each bone is laid at its exact length, turned clear of
// what is in its way, and twisted no more than that takes.
void HangingChains::Chain::straighten(Span<const MovingCapsule> capsules,
                                      float amount,
                                      float groundHeight)
{
    auto above = root.orientation;

    for (int i = 0; i < links.size(); ++i)
    {
        auto degrees = i == 0 ? description.swingDegrees : description.bendDegrees;
        auto furthest = degrees * std::numbers::pi_v<float> / 180.f;
        auto& link = links[i];
        auto unbent = normalize(above * link.restRotation);
        auto straight = unbent * link.restDirection;
        auto along = withinBend(
            directionOr(points[i + 1] - points[i], straight), straight, furthest);
        auto bone = boneAt(i, along, unbent);
        link.contact = turnClear(bone, capsules, amount, groundHeight);
        link.rotation = normalize(arcBetween(straight, bone.direction) * unbent);
        points[i + 1] = bone.tip();
        above = link.rotation;
    }
}

// Being pushed out of something leaves a point moving along with its surface,
// not springing off it.
void HangingChains::Chain::measureVelocities(float stepSeconds,
                                             float seconds,
                                             float friction)
{
    for (int i = 0; i < points.size(); ++i)
        velocities[i] = (points[i] - before[i]) / seconds;

    for (int i = 0; i < links.size(); ++i)
    {
        auto& contact = links[i].contact;
        if (contact.push <= 0.f)
            continue;

        auto surface = contact.travel / stepSeconds;
        auto past = velocities[i + 1] - surface;
        auto leaving = dot(past, contact.normal);
        auto along = past - contact.normal * leaving;
        auto speed = length(along);
        auto grip = friction * contact.push / seconds;
        auto kept = speed > grip ? 1.f - grip / speed : 0.f;

        velocities[i + 1] =
            surface + contact.normal * std::min(leaving, 0.f) + along * kept;
    }
}

void HangingChains::writeTo(Pose& pose) const
{
    if (!isPlaced)
        return;

    for (auto& chain: chains)
    {
        auto above = chain.root.orientation;
        for (auto& link: chain.links)
        {
            pose.locals[link.node].rotation =
                normalize(above.conjugate() * link.rotation);
            above = link.rotation;
        }
    }
}

int HangingChains::getChainCount() const
{
    return chains.size();
}

const Vector<Vec3>& HangingChains::getPoints(int chain) const
{
    return chains[chain].points;
}
} // namespace EACPModels::Physics
