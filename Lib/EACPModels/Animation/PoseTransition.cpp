#include "PoseTransition.h"

#include "BoneTurns.h"

#include "../Physics/Rotations.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace EACPModels
{
namespace
{
// Over a shorter step, rounding errors look like speed.
constexpr auto shortestMeasuredStep = 1e-4f;

float weightOrZero(const Vector<float>& weights, int index)
{
    return index < weights.size() ? weights[index] : 0.f;
}

Vec3 limitedTo(const Vec3& value, float longest)
{
    auto size = length(value);
    return size > longest ? value * (longest / size) : value;
}

// A shrinking scale slows down on its way to zero, so it never turns inside out.
float carriedScale(float scale, float speed, float seconds)
{
    if (scale * speed < 0.f)
        return scale * std::exp(speed / scale * seconds);

    return scale + speed * seconds;
}
} // namespace

PoseTransition::PoseTransition(const PoseTransitionSettings& settingsToUse)
    : settings(settingsToUse)
{
}

void PoseTransition::start(float durationSeconds)
{
    auto canCarry = durationSeconds > 0.f && !shown.locals.empty();
    duration = canCarry ? durationSeconds : 0.f;
    elapsed = 0.f;

    if (!canCarry)
        return;

    outgoing = shown;
    outgoingMotion = motion;
    lastTurns.clear();
    lastTurns.resize(outgoing.locals.size(), Quat::identity());
}

const Pose& PoseTransition::apply(const Pose& incoming, float deltaSeconds)
{
    auto step = std::max(0.f, deltaSeconds);

    if (isActive())
        elapsed += step;

    auto next = isActive() ? blendInto(incoming) : incoming;

    if (step >= shortestMeasuredStep)
        measureMotion(next, step);

    shown = std::move(next);
    return shown;
}

void PoseTransition::reset()
{
    shown = {};
    motion.clear();
    duration = 0.f;
    elapsed = 0.f;
}

bool PoseTransition::isActive() const
{
    return elapsed < duration;
}

float PoseTransition::getAmount() const
{
    return isActive() ? easedThrough(elapsed / duration) : 1.f;
}

const Pose& PoseTransition::getPose() const
{
    return shown;
}

void PoseTransition::measureMotion(const Pose& next, float deltaSeconds)
{
    motion.clear();
    motion.resize(next.locals.size());

    auto perSecond = 1.f / deltaSeconds;
    auto nodes = std::min(shown.locals.size(), next.locals.size());

    for (int i = 0; i < nodes; ++i)
    {
        const auto& from = shown.locals[i];
        const auto& to = next.locals[i];
        motion[i].translation = (to.translation - from.translation) * perSecond;
        motion[i].rotation =
            Physics::rotationBetween(from.rotation, to.rotation) * perSecond;
        motion[i].scale = (to.scale - from.scale) * perSecond;
    }

    auto weighted =
        std::min({nodes, (int) shown.weights.size(), (int) next.weights.size()});

    for (int i = 0; i < weighted; ++i)
    {
        const auto& from = shown.weights[i];
        const auto& to = next.weights[i];
        auto count = std::min(from.size(), to.size());

        for (int k = 0; k < count; ++k)
            motion[i].weights.add((to[k] - from[k]) * perSecond);
    }
}

Pose PoseTransition::blendInto(const Pose& incoming)
{
    auto result = incoming;
    auto amount = getAmount();
    auto seconds = carriedSeconds();
    auto nodes = std::min(outgoing.locals.size(), incoming.locals.size());

    for (int i = 0; i < nodes; ++i)
    {
        auto from = carriedTransform(i, seconds);
        const auto& to = incoming.locals[i];
        result.locals[i] = {lerp(from.translation, to.translation, amount),
                            blendRotation(i, from.rotation, to.rotation, amount),
                            lerp(from.scale, to.scale, amount)};
    }

    auto weighted = std::min(outgoing.weights.size(), incoming.weights.size());

    for (int i = 0; i < weighted; ++i)
        for (int k = 0; k < result.weights[i].size(); ++k)
            result.weights[i][k] = std::lerp(
                carriedWeight(i, k, seconds), incoming.weights[i][k], amount);

    return result;
}

TRS PoseTransition::carriedTransform(int node, float seconds) const
{
    auto result = outgoing.locals[node];

    if (node >= outgoingMotion.size())
        return result;

    const auto& moving = outgoingMotion[node];
    auto turn = limitedTo(moving.rotation, settings.maxTurnSpeed) * seconds;
    result.translation = result.translation + moving.translation * seconds;
    result.rotation = Physics::fromRotationVector(turn) * result.rotation;
    result.scale = {carriedScale(result.scale.x, moving.scale.x, seconds),
                    carriedScale(result.scale.y, moving.scale.y, seconds),
                    carriedScale(result.scale.z, moving.scale.z, seconds)};
    return result;
}

float PoseTransition::carriedWeight(int node, int weight, float seconds) const
{
    auto start = weightOrZero(outgoing.weights[node], weight);

    if (node >= outgoingMotion.size())
        return start;

    auto speed = weightOrZero(outgoingMotion[node].weights, weight);
    return std::clamp(
        start + speed * seconds, std::min(start, 0.f), std::max(start, 1.f));
}

// How long the old motion would take at its full speed to get as far as it has
// while slowing down.
float PoseTransition::carriedSeconds() const
{
    if (!(settings.halfLife > 0.f))
        return 0.f;

    auto decay = std::numbers::ln2_v<float> / settings.halfLife;
    return -std::expm1(-decay * elapsed) / decay;
}

// The short way round at first, and the same way from then on: both ends move,
// so which way is shorter can change halfway.
Quat PoseTransition::blendRotation(int node,
                                   const Quat& from,
                                   const Quat& to,
                                   float amount)
{
    auto turn = to * from.conjugate();
    auto& last = lastTurns[node];

    if (dot(turn.xyz(), last.xyz()) + turn.w * last.w < 0.f)
        turn = {-turn.x, -turn.y, -turn.z, -turn.w};

    last = turn;
    auto angle = 2.f * std::atan2(length(turn.xyz()), turn.w);
    return normalize(Quat::fromAxisAngle(turn.xyz(), angle * amount) * from);
}
} // namespace EACPModels
