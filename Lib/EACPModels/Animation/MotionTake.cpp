#include "MotionTake.h"

#include "PoseShaper.h"
#include "Sampler.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto footingsPerSecond = 60.f;
constexpr auto smoothingDeviation = 0.17f;

bool hangsFrom(const Model& model, int node, int ancestor)
{
    for (auto at = node; at >= 0; at = model.nodes[at].parent)
    {
        if (at == ancestor)
            return true;
    }

    return false;
}

// Only what moves any of the nodes, to pose them many times over.
Vector<AnimationChannel> channelsMoving(const Model& model,
                                        const Animation& animation,
                                        const Vector<int>& nodes)
{
    auto result = Vector<AnimationChannel> {};

    for (const auto& channel: animation.channels)
    {
        auto moves = std::any_of(
            nodes.begin(),
            nodes.end(),
            [&](int node) { return hangsFrom(model, node, channel.nodeIndex); });

        if (moves)
            result.add(channel);
    }

    return result;
}

Vector<int> bodyNodesOf(const BodyRig& rig)
{
    auto result = Vector<int> {};

    for (auto joint: bodyJoints())
    {
        if (rig.has(joint))
            result.add(rig.nodeOf(joint));
    }

    return result;
}

// Ahead of the line through the hips, which stays level in a dive or a roll.
// None while that line is too upright to tell.
std::optional<float> headingOfHips(const Quat& pelvisTurn)
{
    constexpr auto levelEnough = 0.3f;

    auto left = pelvisTurn * Vec3 {1.f, 0.f, 0.f};

    if (std::hypot(left.x, left.z) < levelEnough)
        return {};

    return std::atan2(-left.z, left.x);
}

float nearestTurnTo(float heading, float reference)
{
    return reference + std::remainder(heading - reference, 2.f * eacp::Maths::pi);
}

Vector<float> continuousHeadings(const Vector<std::optional<float>>& headings)
{
    auto known =
        std::find_if(headings.begin(),
                     headings.end(),
                     [](const auto& heading) { return heading.has_value(); });
    auto current = known == headings.end() ? 0.f : **known;
    auto result = Vector<float> {};

    for (const auto& heading: headings)
    {
        if (heading)
            current = nearestTurnTo(*heading, current);

        result.add(current);
    }

    return result;
}

// Beyond its ends the path goes on as it came, turned about the end, so that
// smoothing leaves the first and the last footing where they are.
Footing footingBeyondEnds(const Vector<Footing>& path, int index)
{
    auto last = path.size() - 1;

    if (index >= 0 && index <= last)
        return path[index];

    const auto& end = index < 0 ? path[0] : path[last];
    const auto& inside =
        path[std::clamp(index < 0 ? -index : 2 * last - index, 0, last)];

    return {.position = end.position * 2.f - inside.position,
            .heading = end.heading * 2.f - inside.heading};
}

Vector<Footing> smoothedPath(const Vector<Footing>& path, float step)
{
    auto reach = static_cast<int>(std::ceil(3.f * smoothingDeviation / step));
    auto result = Vector<Footing> {};

    for (int i = 0; i < path.size(); ++i)
    {
        auto sum = Footing {};
        auto total = 0.f;

        for (int offset = -reach; offset <= reach; ++offset)
        {
            auto away = static_cast<float>(offset) * step / smoothingDeviation;
            auto weight = std::exp(-0.5f * away * away);
            auto footing = footingBeyondEnds(path, i + offset);
            sum.position += footing.position * weight;
            sum.heading += footing.heading * weight;
            total += weight;
        }

        result.add({.position = sum.position * (1.f / total),
                    .heading = sum.heading / total});
    }

    return result;
}
} // namespace

MotionTake::MotionTake(const Model& libraryToPlay, int animationIndex)
    : library(&libraryToPlay)
    , rig(makeBodyRig(libraryToPlay))
    , rest(restPose(libraryToPlay))
{
    standing = findBodyRest(*library, rig);
    rig = standing.rigInBody(rig);

    if (animationIndex >= 0 && animationIndex < library->animations.size())
    {
        const auto& played = library->animations[animationIndex];
        animation = animationIndex;
        duration = animationDuration(played);
        bodyChannels = channelsMoving(*library, played, bodyNodesOf(rig));
    }

    trackFootings();
}

void MotionTake::trackFootings()
{
    auto pelvis = rig.nodeOf(BodyJoint::Pelvis);

    if (animation < 0 || pelvis < 0)
    {
        footings.add(Footing {});
        return;
    }

    const auto& played = library->animations[animation];
    auto moving = channelsMoving(*library, played, {pelvis});
    auto steps =
        std::max(static_cast<int>(std::ceil(duration * footingsPerSecond)), 1);
    auto step = duration / static_cast<float>(steps);
    auto fromRest = rig.rotationOf(BodyJoint::Pelvis).inverse();
    auto pose = rest;
    auto shaper = PoseShaper {*library, pose};
    auto path = Vector<Footing> {};
    auto headings = Vector<std::optional<float>> {};

    for (int i = 0; i <= steps; ++i)
    {
        applyChannels(pose, played, moving, static_cast<float>(i) * step);
        auto place = standing.placeInBody(shaper.positionOf(pelvis));
        path.add({.position = {place.x, 0.f, place.z}});
        headings.add(headingOfHips(standing.turnInBody(shaper.rotationOf(pelvis))
                                   * fromRest));
    }

    auto continuous = continuousHeadings(headings);

    for (int i = 0; i < path.size(); ++i)
        path[i].heading = continuous[i];

    footings = step > 0.f ? smoothedPath(path, step) : path;
}

Footing MotionTake::performedFootingAt(float time) const
{
    auto last = footings.size() - 1;

    if (last == 0 || duration <= 0.f)
        return footings[0];

    auto along = std::clamp(time / duration, 0.f, 1.f) * static_cast<float>(last);
    auto from = std::min(static_cast<int>(along), last - 1);
    auto amount = along - static_cast<float>(from);
    const auto& before = footings[from];
    const auto& after = footings[from + 1];

    return {.position = lerp(before.position, after.position, amount),
            .heading = std::lerp(before.heading, after.heading, amount)};
}

Footing MotionTake::footingAt(float time, TakeSide side) const
{
    auto footing = performedFootingAt(time);
    return side == TakeSide::Mirrored ? mirrored(footing) : footing;
}

Pose MotionTake::bodyPoseAt(float time) const
{
    auto pose = rest;

    if (animation >= 0)
        applyChannels(pose, library->animations[animation], bodyChannels, time);

    return pose;
}

BodyMoment MotionTake::at(float time, TakeSide side) const
{
    auto moment = BodyMoment {.footing = performedFootingAt(time)};
    auto pose = bodyPoseAt(time);
    auto shaper = PoseShaper {*library, pose};
    auto unturned = Quat::fromAxisAngle({0.f, 1.f, 0.f}, -moment.footing.heading);

    for (auto joint: bodyJoints())
    {
        if (rig.has(joint))
            moment.body.turnOf(joint) = normalize(
                unturned * standing.turnInBody(shaper.rotationOf(rig.nodeOf(joint)))
                * rig.rotationOf(joint).inverse());
    }

    if (rig.has(BodyJoint::Pelvis))
        moment.body.pelvis = moment.footing.toLocal(
            standing.placeInBody(shaper.positionOf(rig.nodeOf(BodyJoint::Pelvis))));

    if (side == TakeSide::Mirrored)
        return {.footing = mirrored(moment.footing), .body = mirrored(moment.body)};

    return moment;
}
} // namespace EACPModels
