#include "HumanPerformer.h"

#include "BoneTurns.h"
#include "FootHolds.h"
#include "PoseEvaluation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace EACPModels
{
namespace
{
constexpr auto stanceInterval = 0.04f;
constexpr auto walkingFrom = 0.3f;
constexpr auto standsStill = 0.12f;

bool isSameLoop(const std::optional<TimeSpan>& a, const std::optional<TimeSpan>& b)
{
    if (!a || !b)
        return a.has_value() == b.has_value();

    return a->start == b->start && a->end == b->end;
}

std::optional<TimeSpan> markedLoopOf(const Animation& animation)
{
    auto marked = animation.extras.getNumbers("loop");

    if (!marked || marked->size() != 2 || (*marked)[0] >= (*marked)[1])
        return {};

    return TimeSpan {.start = static_cast<float>((*marked)[0]),
                     .end = static_cast<float>((*marked)[1])};
}

Vec3 level(const Vec3& way)
{
    return {way.x, 0.f, way.z};
}

Pose poseOfFooting(const Footing& footing)
{
    auto result = Pose {};
    result.locals.add(TRS {.translation = footing.position,
                           .rotation = turnedToHeading(footing.heading)});
    result.weights.add({});
    return result;
}

Footing footingOfPose(const Pose& pose, float nearHeading)
{
    const auto& local = pose.locals[0];
    auto away = nearestAngle(headingOf(local.rotation) - nearHeading);
    return {.position = local.translation, .heading = nearHeading + away};
}
} // namespace

HumanPerformer::PreparedClip::PreparedClip(const Model& library,
                                           int animation,
                                           const BodyFit& fit,
                                           std::optional<TimeSpan> loop)
    : wantedLoop(loop)
    , clip(library, animation, fit, loop)
{
}

HumanPerformer::HumanPerformer(const Model& character,
                               const Model& clipLibrary,
                               const HumanPerformerSettings& settingsToUse,
                               std::uint64_t seed,
                               int firstNodeToUse)
    : model(&character)
    , library(&clipLibrary)
    , settings(settingsToUse)
    , firstNode(firstNodeToUse)
    , rig(makeStandingRig(character, firstNode))
    , fit(makeOwned<BodyFit>(clipLibrary, character, firstNode))
    , rest(standingRestPose(character, fit->getTargetRest(), firstNode))
    , rootTransition(settingsToUse.transition)
    , poseTransition(settingsToUse.transition)
    , feet(character, firstNode)
    , weight(character, settingsToUse.weight, firstNode)
    , idle(character, settingsToUse.idle, seed * 3, firstNode)
    , gaze(character, settingsToUse.gaze, seed * 3 + 1, firstNode)
    , hands(character, settingsToUse.hands, seed * 3 + 2, firstNode)
    , hair(character, settingsToUse.hair, firstNode)
    , morphs(character, firstNode)
{
    sway.settle(1.f);
    hands.settle();
    show(0.f);
}

bool HumanPerformer::prepare(std::string_view clip, std::optional<TimeSpan> loop)
{
    auto animation = findAnimation(*library, clip);

    if (animation < 0)
        return false;

    prepared(animation, loopFor(animation, loop));
    return true;
}

std::optional<TimeSpan> HumanPerformer::loopFor(int animation,
                                                std::optional<TimeSpan> wanted) const
{
    return wanted ? wanted : markedLoopOf(library->animations[animation]);
}

HumanPerformer::PreparedClip& HumanPerformer::prepared(int animation,
                                                       std::optional<TimeSpan> loop)
{
    for (int i = 0; i < clips.size(); ++i)
    {
        if (clips[i]->clip.getAnimation() == animation
            && isSameLoop(clips[i]->wantedLoop, loop))
            return *clips[i];
    }

    clips.add(makeOwned<PreparedClip>(*library, animation, *fit, loop));
    auto& added = *clips.back();
    const auto& clip = added.clip;

    auto from = clip.getLoop() ? clip.getLoop()->start : 0.f;
    auto to = clip.getLoop() ? clip.getLoop()->end : clip.getDuration();

    for (auto time = from; time < to; time += stanceInterval)
        added.stances.add(stanceOf(clip, time));

    studyPoses(added);
    added.onlyStands = holdsOnlyStand(added);
    return added;
}

bool HumanPerformer::holdsOnlyStand(const PreparedClip& studied) const
{
    constexpr auto furthest = 0.03f;

    auto places = Array<std::optional<Vec3>, 2> {};

    for (const auto& each: studied.stances)
    {
        for (int i = 0; i < 2; ++i)
        {
            const auto* hold = studied.clip.holdAt(i, each.time);

            if (hold == nullptr)
                return false;

            if (!places[i])
                places[i] = hold->place;

            if (length(hold->place - *places[i]) > furthest)
                return false;
        }
    }

    return !studied.stances.empty();
}

HumanPerformer::Stance HumanPerformer::stanceOf(const TravellingClip& clip,
                                                float time) const
{
    constexpr auto apart = 0.02f;

    auto now = clip.at(time).body;
    auto soon = clip.at(time + apart).body;
    auto velocity = clip.velocityAt(time);
    auto result = Stance {.time = time, .speed = length(velocity)};

    for (int i = 0; i < 2; ++i)
    {
        auto ball = fit->ballOf(bothFeet[i]);
        result.places[i] = fit->placeOf(now, ball);
        result.velocities[i] =
            (fit->placeOf(soon, ball) - result.places[i]) * (1.f / apart);
    }

    return result;
}

float HumanPerformer::entryOf(const PreparedClip& next) const
{
    constexpr auto searchedStart = 1.35f;
    constexpr auto secondsOfVelocity = 0.12f;
    constexpr auto secondsOfSpeed = 0.3f;
    constexpr auto costOfWaiting = 0.002f;

    auto loops = next.clip.getLoop().has_value();
    auto first = loops ? next.clip.getLoop()->start : 0.f;

    if (!hasStance || (!loops && speed.value < walkingFrom))
        return first;

    auto last = loops ? next.clip.getLoop()->end
                      : std::min(searchedStart, 0.5f * next.clip.getDuration());
    auto best = first;
    auto least = std::numeric_limits<float>::max();

    for (const auto& each: next.stances)
    {
        if (each.time > last)
            break;

        auto faster = (each.speed - stance.speed) * secondsOfSpeed;
        auto cost = faster * faster + costOfWaiting * (each.time - first);

        for (int i = 0; i < 2; ++i)
        {
            auto away = each.places[i] - stance.places[i];
            auto apart =
                (each.velocities[i] - stance.velocities[i]) * secondsOfVelocity;
            cost += dot(away, away) + dot(apart, apart);
        }

        if (cost < least)
        {
            least = cost;
            best = each.time;
        }
    }

    return best;
}

void HumanPerformer::studyPoses(PreparedClip& added) const
{
    constexpr auto interval = 0.05f;

    const auto& clip = added.clip;
    auto head = rig.nodeOf(BodyJoint::Head);
    auto ahead = Vec3 {0.f, 0.f, 1e-6f};
    auto posed = rest;
    auto from = clip.getLoop() ? clip.getLoop()->start : 0.f;
    auto to = clip.getLoop() ? clip.getLoop()->end : clip.getDuration();
    auto travels =
        length(clip.footingAt(to).position - clip.footingAt(from).position);

    if (travels > walkingFrom * (to - from))
        added.arms.emplace(*model, firstNode);

    for (auto time = from; time < to; time += interval)
    {
        fit->write(posed, clip.at(time).body, {});

        if (added.arms)
            added.arms->measure(posed);

        if (head >= 0)
            ahead += PoseShaper {*model, posed}.rotationOf(head)
                     * rig.rotationOf(BodyJoint::Head).inverse()
                     * Vec3 {0.f, 0.f, 1.f};
    }

    added.headDown = std::atan2(-ahead.y, std::hypot(ahead.x, ahead.z));
}

void HumanPerformer::raiseHead(Pose& raised, float by) const
{
    constexpr auto left = Vec3 {1.f, 0.f, 0.f};

    auto shaper = PoseShaper {*model, raised};
    auto head = rig.nodeOf(BodyJoint::Head);
    auto turned = Quat::fromAxisAngle(left, -by) * shaper.rotationOf(head);

    if (rig.has(BodyJoint::Neck))
        shaper.turn(rig.nodeOf(BodyJoint::Neck),
                    Quat::fromAxisAngle(left, -by * settings.neckShare));

    shaper.setRotation(head, turned);
}

bool HumanPerformer::play(std::string_view clip, const PlayOptions& options)
{
    auto animation = findAnimation(*library, clip);

    if (animation < 0)
        return false;

    auto loop = options.once ? std::nullopt : loopFor(animation, options.loop);
    auto& next = prepared(animation, loop);
    auto entry =
        Entry {.clip = &next,
               .time = options.from
                           ? std::clamp(*options.from, 0.f, next.clip.getDuration())
                           : entryOf(next),
               .transitionSeconds =
                   options.transitionSeconds.value_or(settings.transitionSeconds)};
    waiting.reset();

    if (playing == nullptr)
    {
        playing = &next;
        clipTime = entry.time;
        placeAt(root);
        return true;
    }

    if (setsOffInto(entry))
    {
        waiting = entry;
        weight.setOff(steppingFootOf(entry), pose);
        return true;
    }

    if (weight.isSettingOff())
        weight.stay();

    start(entry);
    return true;
}

bool HumanPerformer::setsOffInto(const Entry& entry) const
{
    return settings.weight.setOffSeconds > 0.f && hasStance
           && speed.value < standsStill && hasBothFeetDown()
           && length(entry.clip->clip.velocityAt(entry.time)) > walkingFrom;
}

// The one that the clip has in the air first.
int HumanPerformer::steppingFootOf(const Entry& entry) const
{
    constexpr auto interval = 0.02f;
    constexpr auto searched = 1.f;

    const auto& clip = entry.clip->clip;

    for (auto after = 0.f; after < searched; after += interval)
    {
        auto stands = [&](int foot)
        { return clip.holdAt(foot, entry.time + after) != nullptr; };

        if (stands(0) != stands(1))
            return stands(0) ? 1 : 0;
    }

    return 0;
}

void HumanPerformer::start(const Entry& entry)
{
    auto course = base.heading + playing->clip.courseAt(clipTime);
    auto stands = hasStance && speed.value < walkingFrom && hasBothFeetDown();
    playing = entry.clip;
    clipTime = entry.time;

    // A body that stops coasts on, so the new clip awaits it where it gets to.
    auto coasts = settings.transition.halfLife / std::numbers::ln2_v<float>;
    auto before = length(rootVelocity);
    auto slower = before - length(playing->clip.velocityAt(clipTime));
    auto standing = root;

    if (slower > 0.f)
        standing.position += rootVelocity * (coasts * slower / before);

    startAt(standing, course);
    rootTransition.start(entry.transitionSeconds);
    poseTransition.start(entry.transitionSeconds);
    feet.changeClip();

    forgetStance();

    if (!stands || footKeeping <= 0.f)
        return;

    keepFeet();

    if (playing->onlyStands)
        standOverFeet();
}

bool HumanPerformer::hasBothFeetDown() const
{
    return feet.isPlanted(0) && feet.isPlanted(1);
}

void HumanPerformer::forgetStance()
{
    for (auto& foot: kept)
        foot.reset();

    adjustment = Adjustment::NotYet;
    stoodSeconds = 0.f;
}

void HumanPerformer::keepFeet()
{
    for (int i = 0; i < 2; ++i)
    {
        if (const auto* hold = playing->clip.holdAt(i, clipTime))
        {
            kept[i] = KeptFoot {.place = feet.placeOf(i), .hold = hold};
            feet.keepHeading(i);
        }
    }
}

void HumanPerformer::releaseFeet()
{
    if (playing == nullptr || playing->onlyStands)
        return;

    for (int i = 0; i < 2; ++i)
    {
        if (kept[i] && playing->clip.holdAt(i, clipTime) != kept[i]->hold)
            kept[i].reset();
    }
}

Vec3 HumanPerformer::wayToStance() const
{
    auto holds = clipHolds();

    if (!kept[0] || !kept[1] || !holds[0] || !holds[1])
        return {};

    return level(lerp(kept[0]->place, kept[1]->place, 0.5f)
                 - lerp(*holds[0], *holds[1], 0.5f));
}

void HumanPerformer::standOverFeet()
{
    base.position += wayToStance();
}

Vec3 HumanPerformer::stanceBetween(const Vec3& left, const Vec3& right) const
{
    auto facing = Footing {.heading = clipFooting().heading};
    return facing.toLocal(left - right) * (1.f / weight.getScale());
}

bool HumanPerformer::isNaturalStance() const
{
    constexpr auto sameWithin = 0.05f;

    const auto& limits = settings.stance;
    auto holds = clipHolds();
    auto stands = stanceBetween(kept[0]->place, kept[1]->place);
    auto isWithin = stands.x >= limits.narrowest && stands.x <= limits.widest
                    && std::abs(stands.z) <= limits.furthestAhead;

    return isWithin || !holds[0] || !holds[1]
           || length(level(stands - stanceBetween(*holds[0], *holds[1])))
                  < sameWithin;
}

// The one behind, or else the one that the body is further from.
int HumanPerformer::adjustingFoot() const
{
    auto stands = stanceBetween(kept[0]->place, kept[1]->place);

    if (std::abs(stands.z) > settings.stance.furthestAhead)
        return stands.z < 0.f ? 0 : 1;

    auto away = [&](int foot)
    { return length(level(kept[foot]->place - root.position)); };
    return away(0) > away(1) ? 0 : 1;
}

// The body moves along to the middle of the new stance.
void HumanPerformer::adjustStance()
{
    auto holds = clipHolds();
    adjustment = Adjustment::Done;
    weight.step();

    if (!holds[0] || !holds[1])
        return;

    const auto& stays = kept[1 - adjusting]->place;
    kept[adjusting]->place = stays + *holds[adjusting] - *holds[1 - adjusting];
    feet.stepUnhurried(settings.weight.adjustStepSeconds,
                       settings.weight.adjustStepLift * weight.getScale());
    standOverFeet();
    rootTransition.start(settings.weight.adjustStepSeconds);
}

void HumanPerformer::tendStance(float deltaSeconds)
{
    constexpr auto driftSeconds = 1.5f;

    if (playing == nullptr || !playing->onlyStands || waiting || !hasStance
        || footKeeping <= 0.f)
        return;

    if (!kept[0] || !kept[1])
    {
        if (!hasBothFeetDown() || speed.value > walkingFrom)
            return;

        keepFeet();
    }

    for (int i = 0; i < 2; ++i)
        feet.keepHeading(i);

    base.position += wayToStance() * (1.f - std::exp(-deltaSeconds / driftSeconds));

    if (adjustment == Adjustment::MakingRoom && weight.canStep())
        adjustStance();

    if (adjustment != Adjustment::NotYet || isNaturalStance())
        return;

    if (speed.value < standsStill)
        stoodSeconds += deltaSeconds;

    if (stoodSeconds >= settings.stance.pauseSeconds)
    {
        adjustment = Adjustment::MakingRoom;
        adjusting = adjustingFoot();
        weight.makeRoom(adjusting, pose);
    }
}

void HumanPerformer::startAt(const Footing& footing, float course)
{
    auto own = playing->clip.footingAt(clipTime);
    base.heading = course - playing->clip.courseAt(clipTime);
    base.position = {};
    base.position = footing.position - base.toWorld(own.position);
}

void HumanPerformer::placeAt(const Footing& footing)
{
    root = footing;
    rootVelocity = {};
    hasStance = false;
    hasWalked = false;
    forgetStance();
    weight.reset();

    if (waiting)
    {
        playing = waiting->clip;
        clipTime = waiting->time;
        waiting.reset();
    }

    if (playing != nullptr)
        startAt(footing, footing.heading);

    rootTransition.reset();
    poseTransition.reset();
    feet.reset();
    hair.reset();
    speed.settle(playing != nullptr ? length(playing->clip.velocityAt(clipTime))
                                    : 0.f);
    show(0.f);
}

void HumanPerformer::lookAt(const Vec3& targetInWorld)
{
    gaze.lookAt(targetInWorld);
}

void HumanPerformer::lookAround()
{
    gaze.lookAround();
}

void HumanPerformer::setHandShape(HandSide side, const HandShape& shape)
{
    hands.setShape(side, shape);
}

void HumanPerformer::setHandShape(const HandShape& shape)
{
    hands.setShape(shape);
}

void HumanPerformer::breathe(float breathsPerMinute, float depth)
{
    idle.breathe(breathsPerMinute, depth);
}

void HumanPerformer::setBreathingAmount(float amount)
{
    idle.setAmount(amount);
}

void HumanPerformer::setWeightShiftAmount(float amount)
{
    weightShifting = std::clamp(amount, 0.f, 1.f);
}

void HumanPerformer::setFootKeepingAmount(float amount)
{
    footKeeping = std::clamp(amount, 0.f, 1.f);

    if (footKeeping > 0.f)
        return;

    if (adjustment == Adjustment::MakingRoom)
        weight.stay();

    forgetStance();
}

void HumanPerformer::setGazeAmount(float amount)
{
    gaze.setAmount(amount);
}

void HumanPerformer::setHandAmount(float amount)
{
    hands.setAmount(amount);
}

void HumanPerformer::setHairAmount(float amount)
{
    hair.setAmount(amount);
}

Mat4 HumanPerformer::getPlacement() const
{
    return Mat4::translation(root.position) * Mat4::rotationY(root.heading);
}

Pose HumanPerformer::getPlacedPose() const
{
    auto result = pose;
    auto turn = turnedToHeading(root.heading);

    for (int i = firstNode; i < model->nodes.size(); ++i)
    {
        if (model->nodes[i].parent >= 0)
            continue;

        auto& local = result.locals[i];
        local.translation = root.toWorld(local.translation);
        local.rotation = turn * local.rotation;
    }

    return result;
}

// A spring never quite arrives, and a walk is to be left exactly as it is.
float HumanPerformer::getSway() const
{
    constexpr auto least = 0.01f;
    return weightShifting
           * std::clamp((sway.value - least) / (1.f - 2.f * least), 0.f, 1.f);
}

int HumanPerformer::getAnimation() const
{
    return playing != nullptr ? playing->clip.getAnimation() : -1;
}

bool HumanPerformer::isFinished() const
{
    return playing != nullptr && !waiting && !playing->clip.getLoop()
           && clipTime >= playing->clip.getDuration();
}

Footing HumanPerformer::clipFooting() const
{
    if (playing == nullptr)
        return root;

    auto own = playing->clip.footingAt(clipTime);
    return {.position = base.toWorld(own.position),
            .heading = base.heading + own.heading};
}

FootKeeper::Holds HumanPerformer::clipHolds() const
{
    auto result = FootKeeper::Holds {};

    for (int i = 0; playing != nullptr && i < 2; ++i)
    {
        if (const auto* hold = playing->clip.holdAt(i, clipTime))
            result[i] = base.toWorld(hold->place);
    }

    return result;
}

FootKeeper::Holds HumanPerformer::keptHolds() const
{
    auto result = clipHolds();

    for (int i = 0; i < 2; ++i)
    {
        if (kept[i] && result[i])
            result[i] = Vec3 {kept[i]->place.x, result[i]->y, kept[i]->place.z};
    }

    return result;
}

Pose HumanPerformer::clipPose() const
{
    auto result = rest;

    if (playing == nullptr)
        return result;

    fit->write(result, playing->clip.at(clipTime).body, {});

    if (playing->arms)
        playing->arms->applyTo(result, settings.armBalance);

    if (settings.levelHead && rig.has(BodyJoint::Head))
        raiseHead(result, playing->headDown);

    return result;
}

void HumanPerformer::advance(float deltaSeconds)
{
    if (deltaSeconds <= 0.f)
        return;

    if (waiting && weight.canStep())
    {
        weight.step();
        start(*waiting);
        waiting.reset();
    }

    if (playing != nullptr)
    {
        auto round = playing->clip.wrapped(clipTime + deltaSeconds);
        clipTime = round.time;
        base.position = base.toWorld(round.travelled);

        if (!playing->clip.getLoop())
            clipTime = std::min(clipTime, playing->clip.getDuration());
    }

    releaseFeet();
    tendStance(deltaSeconds);

    show(deltaSeconds);
}

void HumanPerformer::followSpeed(const Footing& before, float deltaSeconds)
{
    constexpr auto smoothing = 0.15f;

    if (deltaSeconds <= 0.f)
        return;

    rootVelocity = (root.position - before.position) * (1.f / deltaSeconds);
    speed.step(length(rootVelocity), smoothing, deltaSeconds);

    auto range = std::max(settings.walksFrom - settings.standsBelow, 1e-3f);
    auto standing = 1.f - easedThrough((speed.value - settings.standsBelow) / range);
    auto steps = waiting || adjustment == Adjustment::MakingRoom;
    sway.step(steps ? 0.f : standing, settings.swaySeconds, deltaSeconds);

    constexpr auto walksAbove = 0.5f;
    constexpr auto stopsBelow = 0.3f;

    if (speed.value > walksAbove)
        hasWalked = true;

    if (hasWalked && speed.value < stopsBelow)
    {
        hasWalked = false;
        weight.settle();
    }
}

void HumanPerformer::moveRoot(float deltaSeconds)
{
    auto before = root;
    auto wanted = clipFooting();
    root = footingOfPose(rootTransition.apply(poseOfFooting(wanted), deltaSeconds),
                         wanted.heading);
    followSpeed(before, deltaSeconds);
}

void HumanPerformer::rememberStance(float deltaSeconds)
{
    auto last = stance;
    stance.speed = length(rootVelocity);

    for (int i = 0; i < 2; ++i)
    {
        stance.places[i] = root.toLocal(feet.placeOf(i));
        stance.velocities[i] = {};

        if (deltaSeconds > 0.f)
            stance.velocities[i] =
                (stance.places[i] - last.places[i]) * (1.f / deltaSeconds);
    }

    hasStance = deltaSeconds > 0.f;
}

// The keeper goes on at no amount, so that the feet may be kept again any time.
void HumanPerformer::plantFeet(float deltaSeconds)
{
    auto planted = pose;
    feet.applyTo(planted, root, keptHolds(), deltaSeconds);
    pose = footKeeping < 1.f ? blendPoses(pose, planted, footKeeping)
                             : std::move(planted);
}

void HumanPerformer::show(float deltaSeconds)
{
    moveRoot(deltaSeconds);

    pose = poseTransition.apply(clipPose(), deltaSeconds);
    plantFeet(deltaSeconds);
    rememberStance(deltaSeconds);

    weight.advance(deltaSeconds);
    weight.applyTo(pose);

    idle.setWeightShift(getSway());
    idle.advance(deltaSeconds);
    idle.applyTo(pose);

    gaze.advance(deltaSeconds, pose, getPlacement());
    face = gaze.applyTo(pose);

    hands.advance(deltaSeconds, pose);
    hands.applyTo(pose);

    hair.advance(deltaSeconds, pose, getPlacement());
    hair.applyTo(pose);

    morphs.addTo(pose, face);
}
} // namespace EACPModels
