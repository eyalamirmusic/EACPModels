#include "Fighter.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

namespace OverclockDemo
{
namespace
{
constexpr auto upward = Vec3 {0.f, 1.f, 0.f};
constexpr auto leftward = Vec3 {1.f, 0.f, 0.f};
constexpr auto ahead = Vec3 {0.f, 0.f, 1.f};

// Of the hand's roll, what the skin halfway along the forearm turns by.
constexpr auto forearmShare = 0.6f;

Quat turnedLeft(float radians)
{
    return Quat::fromAxisAngle(upward, radians);
}

Quat leantAhead(float radians)
{
    return Quat::fromAxisAngle(leftward, radians);
}

Quat leantLeft(float radians)
{
    return Quat::fromAxisAngle(ahead, -radians);
}

// The shortest turn from one unit vector to another.
Quat swingBetween(const Vec3& from, const Vec3& to)
{
    auto axis = cross(from, to);
    auto across = length(axis);

    if (across < 1e-5f)
        return {};

    return Quat::fromAxisAngle(axis * (1.f / across),
                               std::atan2(across, dot(from, to)));
}

// How far a turn goes round an axis.
float rollAbout(const Quat& turn, const Vec3& axis)
{
    constexpr auto wholeTurn = 2.f * std::numbers::pi_v<float>;
    auto angle = 2.f * std::atan2(dot(turn.xyz(), axis), turn.w);
    return std::remainder(angle, wholeTurn);
}

Stance::Foot operator+(const Stance::Foot& a, const Stance::Foot& b)
{
    return {.place = a.place + b.place,
            .turn = a.turn + b.turn,
            .lift = a.lift + b.lift};
}

Stance::Foot operator*(const Stance::Foot& foot, float amount)
{
    return {.place = foot.place * amount,
            .turn = foot.turn * amount,
            .lift = foot.lift * amount};
}
} // namespace

Stance operator+(const Stance& a, const Stance& b)
{
    return {.hips = a.hips + b.hips,
            .hipTurn = a.hipTurn + b.hipTurn,
            .hipLean = a.hipLean + b.hipLean,
            .chestTurn = a.chestTurn + b.chestTurn,
            .chestLean = a.chestLean + b.chestLean,
            .chestSide = a.chestSide + b.chestSide,
            .headTurn = a.headTurn + b.headTurn,
            .headNod = a.headNod + b.headNod,
            .leftHand = a.leftHand + b.leftHand,
            .rightHand = a.rightHand + b.rightHand,
            .leftElbow = a.leftElbow + b.leftElbow,
            .rightElbow = a.rightElbow + b.rightElbow,
            .leftRoll = a.leftRoll + b.leftRoll,
            .rightRoll = a.rightRoll + b.rightRoll,
            .fists = a.fists + b.fists,
            .leftFoot = a.leftFoot + b.leftFoot,
            .rightFoot = a.rightFoot + b.rightFoot};
}

Stance operator*(const Stance& stance, float amount)
{
    return {.hips = stance.hips * amount,
            .hipTurn = stance.hipTurn * amount,
            .hipLean = stance.hipLean * amount,
            .chestTurn = stance.chestTurn * amount,
            .chestLean = stance.chestLean * amount,
            .chestSide = stance.chestSide * amount,
            .headTurn = stance.headTurn * amount,
            .headNod = stance.headNod * amount,
            .leftHand = stance.leftHand * amount,
            .rightHand = stance.rightHand * amount,
            .leftElbow = stance.leftElbow * amount,
            .rightElbow = stance.rightElbow * amount,
            .leftRoll = stance.leftRoll * amount,
            .rightRoll = stance.rightRoll * amount,
            .fists = stance.fists * amount,
            .leftFoot = stance.leftFoot * amount,
            .rightFoot = stance.rightFoot * amount};
}

Stance blendStances(const Stance& from, const Stance& to, float amount)
{
    return from * (1.f - amount) + to * amount;
}

Stance standingStance()
{
    return {.hips = {0.f, -0.03f, 0.f},
            .chestLean = 0.05f,
            .headNod = 0.06f,
            .leftHand = {0.27f, 0.86f, 0.16f},
            .rightHand = {-0.27f, 0.86f, 0.16f},
            .fists = 0.7f,
            .leftFoot = {.place = {0.07f, 0.f, 0.04f}, .turn = 0.2f},
            .rightFoot = {.place = {-0.07f, 0.f, -0.06f}, .turn = 0.35f}};
}

Stance guardStance()
{
    return {
        .hips = {0.f, -0.14f, 0.f},
        .hipTurn = -0.55f,
        .chestTurn = -0.4f,
        .chestLean = 0.12f,
        .headTurn = 0.f,
        .headNod = 0.08f,
        .leftHand = {0.12f, 1.34f, 0.5f},
        .rightHand = {-0.1f, 1.2f, 0.3f},
        .fists = 1.f,
        .leftFoot = {.place = {0.02f, 0.f, 0.36f}, .turn = -0.08f},
        .rightFoot = {.place = {-0.1f, 0.f, -0.38f}, .turn = 0.8f, .lift = 0.2f}};
}

Fighter::Fighter(const Model& modelToPose, int firstNode, std::string_view rigName)
    : model(modelToPose)
    , first(firstNode)
    , rig(boneNamed(rigName))
    , pelvis(boneNamed("pelvis"))
    , spine {boneNamed("spine_01"), boneNamed("spine_02"), boneNamed("spine_03")}
    , neck(boneNamed("neck_01"))
    , head(boneNamed("head"))
{
    auto pose = restPose(model);
    auto rest = PoseShaper {model, pose};
    standingHips = rest.positionOf(pelvis);
    standingRig = rest.rotationOf(rig);
    standingPelvis = rest.rotationOf(pelvis);

    for (auto side: {Left, Right})
    {
        auto shoulder = boneNamed("upperarm", side);
        auto elbow = boneNamed("lowerarm", side);
        auto wrist = boneNamed("hand", side);
        auto upperArm = rest.positionOf(elbow) - rest.positionOf(shoulder);
        arms[side] = makeLimb(
            model, shoulder, elbow, wrist, normalize(cross(upperArm, ahead)));

        standingForearms[side] = rest.rotationOf(elbow);
        standingHands[side] = rest.rotationOf(wrist);
        forearmsAlong[side] =
            normalize(rest.positionOf(wrist) - rest.positionOf(elbow));

        feet[side] = boneNamed("foot", side);
        toes[side] = boneNamed("ball", side);
        legs[side] = makeLimb(model,
                              boneNamed("thigh", side),
                              boneNamed("calf", side),
                              feet[side],
                              leftward);
        ankles[side] = rest.positionOf(feet[side]);
        balls[side] = rest.positionOf(toes[side]) - ankles[side];
        soles[side] = rest.rotationOf(feet[side]);
        toesDown[side] = rest.rotationOf(toes[side]);
        addFingers(rest, side);
        addGrip(rest, side);
    }

    addTargets(rest);
    addCloth(rest);
}

int Fighter::findBone(std::string_view name) const
{
    for (int i = first; i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name == name)
            return i;
    }

    return -1;
}

int Fighter::boneNamed(std::string_view name) const
{
    auto found = findBone(name);
    return found >= 0 ? found : first;
}

int Fighter::boneNamed(std::string_view name, Side side) const
{
    return boneNamed(std::string {name} + (side == Left ? "_l" : "_r"));
}

Fighter::TargetSpot
    Fighter::attach(const PoseShaper& rest, int bone, const Vec3& place) const
{
    return {.bone = bone,
            .offset =
                rest.rotationOf(bone).inverse() * (place - rest.positionOf(bone))};
}

void Fighter::addTargets(const PoseShaper& rest)
{
    // The skin's places as the characters stand in rest: the Warden is taller
    // and padded.
    auto isPadded = findBone("skirt_front_l_01") >= 0;
    auto face = isPadded ? Vec3 {0.f, 1.77f, 0.18f} : Vec3 {0.f, 1.59f, 0.135f};
    auto chest = isPadded ? Vec3 {0.f, 1.44f, 0.19f} : Vec3 {0.f, 1.28f, 0.17f};
    auto belly = isPadded ? Vec3 {0.f, 1.18f, 0.2f} : Vec3 {0.f, 1.07f, 0.15f};

    auto back = isPadded ? Vec3 {0.f, 1.4f, -0.15f} : Vec3 {0.f, 1.26f, -0.13f};

    targets = {attach(rest, head, face),
               attach(rest, spine[2], chest),
               attach(rest, spine[0], belly),
               attach(rest, spine[2], back)};

    for (auto side: {Left, Right})
        soleSpots[side] =
            attach(rest,
                   feet[side],
                   {ankles[side].x, 0.f, ankles[side].z + balls[side].z * 0.6f});

    fistLength = isPadded ? 0.105f : 0.09f;
}

void Fighter::addGrip(const PoseShaper& rest, Side side)
{
    constexpr auto intoThePalm = 0.03f;

    auto at = [&](std::string_view name)
    { return rest.positionOf(boneNamed(name, side)); };

    auto hand = arms[side].end;
    auto wrist = rest.positionOf(hand);
    auto knuckles = (at("index_01") + at("pinky_01")) * 0.5f;
    auto across = normalize(at("index_01") - at("pinky_01"));
    auto palm = normalize(cross(at("index_01") - wrist, at("pinky_01") - wrist));

    if (dot(palm, {side == Left ? -0.5f : 0.5f, -1.f, 0.f}) < 0.f)
        palm = palm * -1.f;

    grips[side] = attach(rest, hand, knuckles + palm * intoThePalm);
    gripsAlong[side] = rest.rotationOf(hand).inverse()
                       * normalize(across + normalize(knuckles - wrist) * 0.45f);
}

void Fighter::addCloth(const PoseShaper& rest)
{
    for (int i = first; i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name.ends_with("_trousers"))
        {
            trousers = i;
            break;
        }
    }

    for (auto side: {Left, Right})
    {
        auto suffix = std::string {side == Left ? "_l" : "_r"};

        auto firstOf = [&](const std::string& name)
        {
            auto found = findBone(name + "_01" + suffix);
            return found >= 0 ? found : findBone(name + suffix);
        };

        forearmTwists[side] = firstOf("lowerarm_twist");
        thighTwists[side] = firstOf("thigh_twist");
        thighTwistsStanding[side] = rest.rotationOf(thighTwists[side]);
        standingThighs[side] = rest.rotationOf(legs[side].upper);
        thighsAlong[side] = normalize(rest.positionOf(legs[side].lower)
                                      - rest.positionOf(legs[side].upper));

        auto addPanel = [&](const std::string& name, bool inFront)
        {
            auto upper = findBone(name + "_01");
            auto lower = findBone(name + "_02");

            if (upper >= 0 && lower >= 0)
                panels.add(
                    {.nodes = {upper, lower},
                     .standing = {rest.rotationOf(upper), rest.rotationOf(lower)},
                     .side = side,
                     .inFront = inFront});
        };

        addPanel("skirt_front" + suffix, true);
        addPanel("skirt_back" + suffix, false);

        if (side == Left)
        {
            addPanel("sash_end_a", true);
            addPanel("sash_end_b", true);
        }
    }

    auto addLoose = [&](std::string_view name, float swing)
    {
        if (auto node = findBone(name); node >= 0)
            looseBones.add(
                {.node = node, .swing = swing, .standing = rest.rotationOf(node)});
    };

    addLoose("pouch", 0.6f);
    addLoose("jacket_back", 0.45f);
    addLoose("jacket_front_l", 0.35f);
    addLoose("jacket_front_r", 0.35f);
}

void Fighter::addFingers(const PoseShaper& rest, Side side)
{
    constexpr auto fingerCurl = 1.36f;
    constexpr auto thumbCurl = 0.6f;

    auto at = [&](std::string_view name)
    { return rest.positionOf(boneNamed(name, side)); };

    auto wrist = at("hand");
    auto inward = Vec3 {side == Left ? -0.5f : 0.5f, -1.f, 0.f};
    auto palm = normalize(cross(at("index_01") - wrist, at("pinky_01") - wrist));

    if (dot(palm, inward) < 0.f)
        palm = palm * -1.f;

    auto addFinger = [&](const std::string& finger, const Vec3& toward, float curl)
    {
        auto along = normalize(at(finger + "_03") - at(finger + "_01"));
        auto axis = normalize(cross(along, toward));

        for (const auto* joint: {"_01", "_02", "_03"})
        {
            auto node = boneNamed(finger + joint, side);
            fingers.add({.node = node,
                         .axis = rest.rotationOf(node).inverse() * axis,
                         .fullCurl = curl});
        }
    };

    for (const auto* finger: {"index", "middle", "ring", "pinky"})
        addFinger(finger, palm, fingerCurl);

    addFinger(
        "thumb", palm * 0.5f + normalize(at("ring_01") - at("thumb_01")), thumbCurl);
}

void Fighter::curlFingers(Pose& pose, float amount) const
{
    for (const auto& joint: fingers)
    {
        auto& local = pose.locals[joint.node];
        local.rotation = local.rotation
                         * Quat::fromAxisAngle(joint.axis, joint.fullCurl * amount);
    }
}

void Fighter::bendTrunk(PoseShaper& shaper, const Stance& stance) const
{
    auto facingHips = turnedLeft(stance.hipTurn);
    shaper.setPosition(pelvis, standingHips + stance.hips);
    shaper.turn(pelvis, facingHips * leantAhead(stance.hipLean));

    auto share = 1.f / static_cast<float>(spine.size());
    auto twist = turnedLeft((stance.chestTurn - stance.hipTurn) * share);
    auto facing = turnedLeft(stance.chestTurn);
    auto bend =
        leantAhead(stance.chestLean * share) * leantLeft(stance.chestSide * share);
    auto lean = facing * bend * facing.inverse();

    for (auto bone: spine)
        shaper.turn(bone, lean * twist);

    auto look = turnedLeft(0.5f * (stance.headTurn - stance.chestTurn));
    auto leaning = stance.chestLean + stance.hipLean;
    auto upright = facing * leantLeft(-0.7f * stance.chestSide)
                   * leantAhead(-leaning) * facing.inverse();
    shaper.turn(neck, look);
    shaper.turn(head, leantAhead(stance.headNod) * upright * look);
}

void Fighter::rollHand(PoseShaper& shaper, Side side, float roll) const
{
    const auto& arm = arms[side];
    auto along =
        normalize(shaper.positionOf(arm.end) - shaper.positionOf(arm.lower));
    auto inward = side == Left ? roll : -roll;
    shaper.turn(forearmTwists[side],
                Quat::fromAxisAngle(along, inward * forearmShare));
    shaper.turn(arm.end, Quat::fromAxisAngle(along, inward));
}

void Fighter::followHand(PoseShaper& shaper, Side side) const
{
    const auto& arm = arms[side];
    auto forearm = shaper.rotationOf(arm.lower) * standingForearms[side].inverse();
    auto hand = shaper.rotationOf(arm.end) * standingHands[side].inverse();
    auto roll = rollAbout(forearm.inverse() * hand, forearmsAlong[side]);
    shaper.turn(
        forearmTwists[side],
        Quat::fromAxisAngle(forearm * forearmsAlong[side], roll * forearmShare));
}

Vec3 Fighter::ankleFor(const Stance::Foot& foot, Side side) const
{
    auto turn = turnedLeft(side == Left ? foot.turn : -foot.turn);
    auto lifted = turn * leantAhead(foot.lift);
    return ankles[side] + foot.place + turn * balls[side] - lifted * balls[side];
}

void Fighter::settleHips(PoseShaper& shaper, const Stance& stance) const
{
    constexpr auto rounds = 16;
    constexpr auto straightest = 0.985f;
    constexpr auto offTheGround = 0.2f;

    for (int i = 0; i < rounds; ++i)
    {
        for (auto side: {Left, Right})
        {
            const auto& foot = side == Left ? stance.leftFoot : stance.rightFoot;
            const auto& leg = legs[side];
            auto hip = shaper.positionOf(leg.upper);
            auto knee = shaper.positionOf(leg.lower);
            auto reach =
                length(knee - hip) + length(shaper.positionOf(leg.end) - knee);
            auto toAnkle = ankleFor(foot, side) - hip;
            auto away = length(toAnkle);
            auto beyond = away - reach * straightest;
            auto grounded = 1.f - std::clamp(foot.place.y / offTheGround, 0.f, 1.f);

            if (beyond > 0.f)
                shaper.setPosition(pelvis,
                                   shaper.positionOf(pelvis)
                                       + toAnkle * (beyond * grounded / away));
        }
    }
}

void Fighter::plantFoot(PoseShaper& shaper,
                        const Stance::Foot& foot,
                        Side side) const
{
    auto turn = turnedLeft(side == Left ? foot.turn : -foot.turn);
    auto lifted = turn * leantAhead(foot.lift);
    auto kneeAhead = turn * ahead + ahead * 0.5f + upward * 0.2f;
    auto overBall = turn * balls[side] - lifted * balls[side];
    shaper.reach(legs[side], ankles[side] + foot.place + overBall, kneeAhead);
    shaper.setRotation(feet[side], lifted * soles[side]);

    auto flatToes = turn * leantAhead(std::min(foot.lift, 0.f));
    shaper.setRotation(toes[side], flatToes * toesDown[side]);
}

Fighter::ThighSwing
    Fighter::followThigh(Pose& pose, PoseShaper& shaper, Side side) const
{
    constexpr auto untwist = -0.6f;
    constexpr auto fullFlex = 110.f * std::numbers::pi_v<float> / 180.f;

    auto hips = shaper.rotationOf(pelvis) * standingPelvis.inverse();
    auto thigh =
        shaper.rotationOf(legs[side].upper) * standingThighs[side].inverse();
    auto within = hips.inverse() * thigh;
    auto along = within * thighsAlong[side];
    auto swing = swingBetween(thighsAlong[side], along);
    auto roll = rollAbout(swing.inverse() * within, thighsAlong[side]);

    shaper.setRotation(thighTwists[side],
                       thigh * Quat::fromAxisAngle(thighsAlong[side], untwist * roll)
                           * thighTwistsStanding[side]);

    if (trousers >= 0)
    {
        auto isAhead = along.y < 0.f || along.z > 0.f;
        auto flex = isAhead ? std::atan2(along.z, -along.y) : 0.f;
        auto& weights = pose.weights[trousers];
        weights.resize(2, 0.f);
        weights[static_cast<int>(side)] = std::clamp(flex / fullFlex, 0.f, 1.f);
    }

    return {.turn = hips, .along = along};
}

void Fighter::hangCloth(PoseShaper& shaper,
                        const std::array<ThighSwing, 2>& thighs,
                        const Vec3& pull) const
{
    auto hips = thighs[Left].turn;
    auto hipPull = hips.inverse() * pull;

    for (const auto& panel: panels)
    {
        const auto& along = thighs[panel.side].along;
        const auto& rest = thighsAlong[panel.side];
        auto follows = panel.inFront == (along.z > rest.z);
        auto sideways = std::clamp(along.x, -0.9f, 0.9f);
        auto down = -std::sqrt(std::max(0.05f, 1.f - sideways * sideways));
        auto hang = follows ? along : normalize(Vec3 {sideways, down, rest.z});

        // The legs keep a panel from swinging in through them.
        auto loose = hipPull;
        loose.z = panel.inFront ? std::max(loose.z, 0.f) : std::min(loose.z, 0.f);

        for (int i = 0; i < 2; ++i)
        {
            auto swung = normalize(hang + loose * (i == 0 ? 0.5f : 1.1f));
            shaper.setRotation(panel.nodes[i],
                               hips * swingBetween(rest, swung) * panel.standing[i]);
        }
    }

    for (const auto& bone: looseBones)
    {
        auto carried = shaper.rotationOf(bone.node) * bone.standing.inverse();
        auto down = carried * (upward * -1.f);
        auto swung = normalize(down + pull * bone.swing);
        shaper.turn(bone.node, swingBetween(down, swung));
    }
}

void Fighter::apply(Pose& pose,
                    const Placement& placement,
                    const Stance& stance) const
{
    auto shaper = PoseShaper {model, pose};
    bendTrunk(shaper, stance);
    settleHips(shaper, stance);
    plantFoot(shaper, stance.leftFoot, Left);
    plantFoot(shaper, stance.rightFoot, Right);
    shaper.reach(arms[Left], stance.leftHand, stance.leftElbow);
    shaper.reach(arms[Right], stance.rightHand, stance.rightElbow);
    rollHand(shaper, Left, stance.leftRoll);
    rollHand(shaper, Right, stance.rightRoll);
    curlFingers(pose, stance.fists);
    dressAndPlace(pose, shaper, placement);
}

void Fighter::apply(Pose& pose,
                    const BodyFit& fit,
                    const CapturedMoment& moment) const
{
    auto shaper = PoseShaper {model, pose};
    fit.write(pose, moment.body, {});
    followHand(shaper, Left);
    followHand(shaper, Right);
    curlFingers(pose, moment.fists);
    dressAndPlace(pose, shaper, moment.placement);
}

void Fighter::dressAndPlace(Pose& pose,
                            PoseShaper& shaper,
                            const Placement& placement) const
{
    auto facing = turnedLeft(placement.heading) * leantAhead(placement.pitch);
    auto sag = facing.inverse() * (upward * -1.f) + upward;
    auto pull = facing.inverse() * placement.trail + sag * 0.6f;
    hangCloth(shaper,
              {followThigh(pose, shaper, Left), followThigh(pose, shaper, Right)},
              pull);

    auto pivot = upward * (standingHips.y * placement.scale);
    auto& root = pose.locals[rig];
    root.translation = placement.position + pivot - facing * pivot;
    root.rotation = facing * standingRig;
    root.scale = root.scale * placement.scale;
}

Vec3 Fighter::spotAt(Pose& pose, Spot spot) const
{
    constexpr auto alongForearm = 0.68f;

    auto shaper = PoseShaper {model, pose};

    auto forearm = [&](Side side)
    {
        return lerp(shaper.positionOf(arms[side].lower),
                    shaper.positionOf(arms[side].end),
                    alongForearm);
    };

    switch (spot)
    {
        case Spot::LeftForearm:
            return forearm(Left);
        case Spot::RightForearm:
            return forearm(Right);
        case Spot::LeftAnkle:
            return ankleAt(pose, Left);
        case Spot::RightAnkle:
            return ankleAt(pose, Right);
        case Spot::Face:
        case Spot::Chest:
        case Spot::Belly:
        case Spot::Back:
            break;
    }

    const auto& target = targets[static_cast<int>(spot)];
    return shaper.positionOf(target.bone)
           + shaper.rotationOf(target.bone) * target.offset;
}

Vec3 Fighter::shoulderAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(arms[side].upper);
}

Vec3 Fighter::handAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(arms[side].end);
}

Vec3 Fighter::knucklesAt(Pose& pose, Side side) const
{
    auto wrist = handAt(pose, side);
    return wrist + normalize(wrist - shoulderAt(pose, side)) * fistLength;
}

Vec3 Fighter::gripAt(Pose& pose, Side side) const
{
    auto shaper = PoseShaper {model, pose};
    const auto& grip = grips[side];
    return shaper.positionOf(grip.bone) + shaper.rotationOf(grip.bone) * grip.offset;
}

Vec3 Fighter::gripAlong(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.rotationOf(arms[side].end) * gripsAlong[side];
}

void Fighter::aimGrip(Pose& pose, Side side, const Vec3& along, float amount) const
{
    constexpr auto farthest = 1.25f;

    auto now = gripAlong(pose, side);
    auto axis = cross(now, along);
    auto across = length(axis);

    if (across < 1e-4f)
        return;

    auto angle = std::min(std::atan2(across, dot(now, along)), farthest) * amount;
    PoseShaper {model, pose}.turn(arms[side].end,
                                  Quat::fromAxisAngle(axis * (1.f / across), angle));
}

Vec3 Fighter::ankleAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(feet[side]);
}

Vec3 Fighter::elbowAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(arms[side].lower);
}

Vec3 Fighter::kneeAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(legs[side].lower);
}

Vec3 Fighter::hipAt(Pose& pose, Side side) const
{
    return PoseShaper {model, pose}.positionOf(legs[side].upper);
}

Vec3 Fighter::footholdAt(Pose& pose, Side side) const
{
    auto ball = PoseShaper {model, pose}.positionOf(toes[side]);
    return ball - upward * (ankles[side].y + balls[side].y);
}

Vec3 Fighter::soleAt(Pose& pose, Side side) const
{
    auto shaper = PoseShaper {model, pose};
    return shaper.positionOf(feet[side])
           + shaper.rotationOf(feet[side]) * soleSpots[side].offset;
}

void Fighter::moveHand(Pose& pose, Side side, const Vec3& wrist, float amount) const
{
    auto shaper = PoseShaper {model, pose};
    const auto& arm = arms[side];
    auto shoulder = shaper.positionOf(arm.upper);
    auto elbow = shaper.positionOf(arm.lower);
    auto from = shaper.positionOf(arm.end);
    auto hand = shaper.rotationOf(arm.end);
    auto forearm = shaper.rotationOf(arm.lower);
    auto middle = (shoulder + from) * 0.5f;
    shaper.reach(arm, lerp(from, wrist, amount), elbow - middle);
    shaper.setRotation(arm.end,
                       shaper.rotationOf(arm.lower) * forearm.inverse() * hand);
}

void Fighter::moveFoot(Pose& pose, Side side, const Vec3& ankle, float amount) const
{
    auto shaper = PoseShaper {model, pose};
    const auto& leg = legs[side];
    auto hip = shaper.positionOf(leg.upper);
    auto knee = shaper.positionOf(leg.lower);
    auto from = shaper.positionOf(leg.end);
    auto foot = shaper.rotationOf(leg.end);
    shaper.reach(leg, lerp(from, ankle, amount), knee - (hip + from) * 0.5f);
    shaper.setRotation(leg.end, foot);
}

void Fighter::aimLimb(Pose& pose,
                      const Limb& limb,
                      const Vec3& place,
                      float amount) const
{
    auto shaper = PoseShaper {model, pose};
    auto root = shaper.positionOf(limb.upper);
    auto along = normalize(shaper.positionOf(limb.lower) - root);
    auto wanted = normalize(lerp(along, normalize(place - root), amount));
    shaper.turn(limb.upper, swingBetween(along, wanted));
}

void Fighter::aimElbow(Pose& pose, Side side, const Vec3& place, float amount) const
{
    aimLimb(pose, arms[side], place, amount);
}

void Fighter::aimKnee(Pose& pose, Side side, const Vec3& place, float amount) const
{
    aimLimb(pose, legs[side], place, amount);
}
} // namespace OverclockDemo
