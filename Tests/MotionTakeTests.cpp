#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto testedTakes =
    std::array {"cmu_135_04", "cmu_14_01", "cmu_144_20", "cmu_90_16", "cmu_140_01"};

const Model& moveLibrary()
{
    static const auto model = importGltf(ownAsset("OverclockMoves.glb")).model;
    check(model.has_value());
    return *model;
}

MotionTake takeNamed(std::string_view name)
{
    auto index = findAnimation(moveLibrary(), name);
    check(index >= 0);
    return {moveLibrary(), index};
}

Vec3 jointIn(const Model& model, Pose& pose, BodyJoint joint)
{
    auto node = findNode(model, nodeNameOf(joint));
    return PoseShaper {model, pose}.positionOf(node);
}

Vec3 betweenHips(const Model& model, Pose& pose)
{
    return lerp(jointIn(model, pose, BodyJoint::LeftThigh),
                jointIn(model, pose, BodyJoint::RightThigh),
                0.5f);
}

Vec3 boneIn(const Model& model, Pose& pose, BodyJoint joint)
{
    return normalize(jointIn(model, pose, *boneEndOf(joint))
                     - jointIn(model, pose, joint));
}

float degreesApart(const Vec3& a, const Vec3& b)
{
    return eacp::Maths::degrees(std::atan2(length(cross(a, b)), dot(a, b)));
}

bool isTrunkBone(BodyJoint joint)
{
    return joint <= BodyJoint::UpperSpine;
}

void checkBonesAlike(const Model& source,
                     Pose& sourcePose,
                     const Model& target,
                     Pose& targetPose)
{
    for (auto joint: bodyJoints())
    {
        if (boneEndOf(joint) && !isTrunkBone(joint))
            check(degreesApart(boneIn(source, sourcePose, joint),
                               boneIn(target, targetPose, joint))
                  < 0.5f);
    }
}

Vec3 trunkIn(const Model& model, Pose& pose)
{
    return jointIn(model, pose, BodyJoint::Neck)
           - jointIn(model, pose, BodyJoint::Pelvis);
}

float trunksApart(const Model& source,
                  Pose& sourcePose,
                  const Model& target,
                  Pose& targetPose)
{
    return degreesApart(trunkIn(source, sourcePose), trunkIn(target, targetPose));
}

float trunksApartInRest(const Model& source, const Model& target)
{
    auto sourceRest = restPose(source);
    auto targetRest = restPose(target);
    return trunksApart(source, sourceRest, target, targetRest);
}

Pose poseOn(const Model& model, const BodyMoment& moment)
{
    auto pose = restPose(model);
    BodyFit {moveLibrary(), model}.write(pose, moment.body, moment.footing);
    return pose;
}

// The same body with the joint's axes turned: what hangs from it stays.
void turnAxes(Model& model, int node, const Quat& by)
{
    model.nodes[node].local.rotation = model.nodes[node].local.rotation * by;

    for (auto child: model.nodes[node].children)
    {
        auto& local = model.nodes[child].local;
        local.translation = by.inverse() * local.translation;
        local.rotation = by.inverse() * local.rotation;
    }
}

Model longLeggedPerformer(float legScale)
{
    auto model = moveLibrary();

    for (auto joint: {BodyJoint::LeftCalf,
                      BodyJoint::RightCalf,
                      BodyJoint::LeftFoot,
                      BodyJoint::RightFoot})
    {
        auto& local = model.nodes[findNode(model, nodeNameOf(joint))].local;
        local.translation = local.translation * legScale;
    }

    for (auto joint: bodyJoints())
    {
        auto index = static_cast<float>(joint);
        auto node = findNode(model, nodeNameOf(joint));
        auto& local = model.nodes[node].local;
        auto lean = Quat::fromAxisAngle({1.f, index, 0.5f}, 0.12f);
        local.rotation = local.rotation * lean;
        turnAxes(model,
                 node,
                 Quat::fromAxisAngle({0.3f, 1.f, -0.2f * index}, 0.7f + index));
    }

    return model;
}

void checkAtRest(const Model& model, const Pose& pose, int node)
{
    const auto& rest = model.nodes[node].local;
    check(pose.locals[node].translation == rest.translation);
    check(pose.locals[node].rotation == rest.rotation);
    check(pose.locals[node].scale == rest.scale);
}

void checkSameMoment(const BodyMoment& a, const BodyMoment& b)
{
    check(near(a.footing.position, b.footing.position));
    check(near(a.footing.heading, b.footing.heading));
    check(near(a.body.pelvis, b.body.pelvis));

    for (auto joint: bodyJoints())
        check(std::abs(dot(a.body.turnOf(joint), b.body.turnOf(joint))) > 0.99999f);
}
} // namespace

auto tTakePlaysBack = test("MotionTake/playsBackOnItsOwnSkeleton") = []
{
    const auto& model = moveLibrary();

    for (const auto* name: testedTakes)
    {
        auto take = takeNamed(name);
        const auto& animation = model.animations[findAnimation(model, name)];

        for (auto part: {0.f, 0.21f, 0.5f, 0.777f, 1.f})
        {
            auto time = take.getDuration() * part;
            auto played = worldMatrices(model, poseOn(model, take.at(time)));
            auto wanted = worldMatrices(model, animatedPose(model, animation, time));

            for (int i = 0; i < model.nodes.size(); ++i)
                check(near(transformPoint(played[i], {}),
                           transformPoint(wanted[i], {}),
                           1e-3f));
        }
    }
};

auto tTakeFitsOthers = test("MotionTake/pointsTheLimbsOfAnotherSkeletonAlike") = []
{
    const auto& library = moveLibrary();
    auto model = longLeggedPerformer(1.3f);
    auto fit = BodyFit {library, model};
    check(near(fit.getTravelScale(), 1.3f, 1e-3f));

    auto take = takeNamed("cmu_135_04");

    for (auto time: {0.f, 2.3f, 5.1f, 7.7f})
    {
        auto moment = take.at(time);
        auto source = poseOn(library, moment);
        auto target = poseOn(model, moment);
        checkBonesAlike(library, source, model, target);
        check(trunksApart(library, source, model, target)
              < trunksApartInRest(library, model) + 3.f);
    }
};

auto tTrunkKeepsItsBearing = test("MotionTake/turnsTheTrunkAsFarFromRest") = []
{
    const auto& library = moveLibrary();
    auto model = longLeggedPerformer(1.3f);
    auto rig = makeBodyRig(model);
    auto body = takeNamed("cmu_135_04").at(5.1f).body;
    auto pose = poseOn(model, {.body = body});
    auto shaper = PoseShaper {model, pose};

    for (auto joint: {BodyJoint::Pelvis,
                      BodyJoint::LowerSpine,
                      BodyJoint::MiddleSpine,
                      BodyJoint::UpperSpine})
    {
        auto turned =
            shaper.rotationOf(rig.nodeOf(joint)) * rig.rotationOf(joint).inverse();
        check(std::abs(dot(turned, body.turnOf(joint))) > 0.99999f);
    }

    check(near(BodyFit {library, model}.placeOf(body, {.joint = BodyJoint::Neck}),
               jointIn(model, pose, BodyJoint::Neck),
               1e-3f));
};

auto tTakeTravelScales = test("MotionTake/travelsFurtherOnLongerLegs") = []
{
    const auto& library = moveLibrary();
    auto model = longLeggedPerformer(1.3f);
    auto fit = BodyFit {library, model};
    auto take = takeNamed("cmu_135_04");
    auto first = take.footingAt(0.f);

    auto hipsAt = [&](float time)
    {
        auto moment = take.at(time);
        moment.footing =
            travelledFrom(first, first, moment.footing, fit.getTravelScale());
        auto pose = poseOn(model, moment);
        return betweenHips(model, pose);
    };

    auto sourceHipsAt = [&](float time)
    {
        auto pose = poseOn(library, take.at(time));
        return betweenHips(library, pose);
    };

    for (auto time: {1.f, 4.f, 8.f, take.getDuration()})
        check(near(hipsAt(time) - hipsAt(0.f),
                   (sourceHipsAt(time) - sourceHipsAt(0.f)) * 1.3f,
                   2e-3f));
};

auto tTakeMirrorsTwice = test("MotionTake/mirroredTwiceIsAsPerformed") = []
{
    auto take = takeNamed("cmu_144_20");

    for (auto time: {0.f, 3.3f, 12.f})
    {
        auto moment = take.at(time, TakeSide::Mirrored);
        checkSameMoment(
            take.at(time),
            {.footing = mirrored(moment.footing), .body = mirrored(moment.body)});
    }

    for (auto joint: bodyJoints())
        check(mirrored(mirrored(joint)) == joint);

    check(mirrored(BodyJoint::LeftHand) == BodyJoint::RightHand);
    check(mirrored(BodyJoint::Head) == BodyJoint::Head);
};

auto tTakeMirrors = test("MotionTake/mirroredSwapsTheHands") = []
{
    const auto& model = moveLibrary();
    auto take = takeNamed("cmu_144_20");

    for (auto time: {0.f, 3.3f, 7.f, 12.f})
    {
        auto performed = poseOn(model, take.at(time));
        auto swapped = poseOn(model, take.at(time, TakeSide::Mirrored));

        for (auto joint: bodyJoints())
        {
            auto place = jointIn(model, performed, joint);
            check(near(jointIn(model, swapped, mirrored(joint)),
                       {-place.x, place.y, place.z},
                       5e-3f));
        }
    }
};

auto tTakeFootingSmooth = test("MotionTake/footingGlidesUnderThePelvis") = []
{
    constexpr auto step = 1.f / 60.f;
    constexpr auto fastest = 6.f;
    constexpr auto fastestTurn = 12.f;
    constexpr auto jerkiest = 40.f;

    for (const auto* name: testedTakes)
    {
        auto take = takeNamed(name);
        auto before = take.footingAt(0.f);
        auto velocity = Vec3 {};

        for (auto time = step; time < take.getDuration(); time += step)
        {
            auto footing = take.footingAt(time);
            auto now = (footing.position - before.position) / step;
            check(footing.position.y == 0.f);
            check(length(now) < fastest);
            check(std::abs(footing.heading - before.heading) < fastestTurn * step);

            if (time > 1.5f * step)
                check(length(now - velocity) < jerkiest * step);

            before = footing;
            velocity = now;
        }

        for (auto time = 0.f; time < take.getDuration(); time += 0.5f)
        {
            auto pelvis = take.at(time).body.pelvis;
            check(std::hypot(pelvis.x, pelvis.z) < 0.2f);
        }
    }
};

auto tTakePlaced = test("MotionTake/startsWhereItIsPlaced") = []
{
    const auto& model = moveLibrary();
    auto take = takeNamed("cmu_135_04");
    auto moment = take.at(0.f);
    moment.footing = travelledFrom({.position = {3.f, 0.5f, -2.f}, .heading = 1.2f},
                                   moment.footing,
                                   moment.footing);
    auto pose = poseOn(model, moment);
    auto pelvis = jointIn(model, pose, BodyJoint::Pelvis);
    check(near({pelvis.x, 0.f, pelvis.z}, {3.f, 0.f, -2.f}, 1e-3f));
    check(near(pelvis.y, moment.body.pelvis.y + 0.5f, 1e-3f));

    auto left = jointIn(model, pose, BodyJoint::LeftThigh)
                - jointIn(model, pose, BodyJoint::RightThigh);
    check(near(std::atan2(-left.z, left.x), 1.2f, 0.02f));
};

auto tTakesChain = test("MotionTake/continuesFromTheTakeBefore") = []
{
    auto first = takeNamed("cmu_135_04");
    auto second = takeNamed("cmu_144_20");
    auto start = Footing {.position = {1.f, 0.f, 2.f}, .heading = -0.4f};
    auto end = first.getDuration();

    for (auto side: {TakeSide::AsPerformed, TakeSide::Mirrored})
    {
        auto firstAt = [&](float time)
        {
            return travelledFrom(start, first.footingAt(0.f), first.footingAt(time));
        };
        auto secondAt = [&](float time)
        {
            return travelledFrom(firstAt(end),
                                 second.footingAt(0.f, side),
                                 second.footingAt(time, side));
        };

        check(near(firstAt(end).position, secondAt(0.f).position));
        check(near(firstAt(end).heading, secondAt(0.f).heading));
        check(near(firstAt(end).position, secondAt(0.01f).position, 0.03f));
        check(near(firstAt(end).heading, secondAt(0.01f).heading, 0.1f));
    }

    auto ahead = travelledFrom({.heading = eacp::Maths::halfPi},
                               {.position = {5.f, 0.f, 5.f}},
                               {.position = {5.f, 0.f, 6.f}, .heading = 0.5f},
                               2.f);
    check(near(ahead.position, {2.f, 0.f, 0.f}));
    check(near(ahead.heading, eacp::Maths::halfPi + 0.5f));
};

auto tTakeClamps = test("MotionTake/holdsItsFirstAndLastMoment") = []
{
    auto take = takeNamed("cmu_140_01");
    checkSameMoment(take.at(-3.f), take.at(0.f));
    checkSameMoment(take.at(take.getDuration() + 3.f), take.at(take.getDuration()));
};

auto tTakeMissing = test("MotionTake/standsInRestWithoutAnAnimation") = []
{
    const auto& model = moveLibrary();
    auto take = MotionTake {model, -1};
    auto pose = poseOn(model, take.at(1.f));
    check(take.getDuration() == 0.f);

    for (auto joint: bodyJoints())
        check(near(jointIn(model, pose, joint),
                   makeBodyRig(model).positionOf(joint),
                   1e-3f));
};

auto tTakeWithoutJoints = test("MotionTake/leavesOutJointsTheTargetLacks") = []
{
    const auto& library = moveLibrary();
    auto model = library;
    auto spine = findNode(model, "spine_02");
    auto hand = findNode(model, "hand_l");
    model.nodes[spine].name = "waist";
    model.nodes[hand].name = "hook";

    auto moment = takeNamed("cmu_135_04").at(5.f);
    auto source = poseOn(library, moment);
    auto target = poseOn(model, moment);
    checkAtRest(model, target, spine);
    checkAtRest(model, target, hand);
    check(BodyFit {library, model}.nodeOf(BodyJoint::MiddleSpine) == -1);

    for (auto joint:
         {BodyJoint::Neck, BodyJoint::RightLowerArm, BodyJoint::LeftCalf})
    {
        check(degreesApart(boneIn(library, source, joint),
                           boneIn(model, target, joint))
              < 0.5f);
    }
};

auto tTakeLeavesOthers = test("MotionTake/movesOnlyTheBody") = []
{
    const auto& library = moveLibrary();
    auto model = library;
    auto firstNode = appendModel(model, longLeggedPerformer(1.2f)).nodes;
    auto fit = BodyFit {library, model, firstNode};
    auto pose = restPose(model);
    auto moment = takeNamed("cmu_14_01").at(4.f);
    fit.write(pose, moment.body, moment.footing);

    for (int i = 0; i < model.nodes.size(); ++i)
    {
        auto isBody =
            std::any_of(bodyJoints().begin(),
                        bodyJoints().end(),
                        [&](BodyJoint joint) { return fit.nodeOf(joint) == i; });

        if (!isBody)
            checkAtRest(model, pose, i);
        else
            check(i >= firstNode);
    }
};

auto tTakeOnWarden = test("MotionTake/standsAndBendsOnTheWarden") = []
{
    auto loaded = importGltf(ownAsset("OverclockWardenLight.glb"));
    check(loaded.model.has_value());

    const auto& library = moveLibrary();
    const auto& warden = *loaded.model;
    auto performerRest = makeBodyRig(library);
    auto wardenRest = makeBodyRig(warden);
    auto take = takeNamed("cmu_135_04");

    for (auto time = 0.f; time < take.getDuration(); time += 0.4f)
    {
        auto moment = take.at(time);
        auto source = poseOn(library, moment);
        auto target = poseOn(warden, moment);

        checkBonesAlike(library, source, warden, target);
        check(trunksApart(library, source, warden, target) < 5.f);

        for (auto ball: {BodyJoint::LeftBall, BodyJoint::RightBall})
        {
            auto lift =
                jointIn(library, source, ball).y - performerRest.positionOf(ball).y;

            if (std::abs(lift) < 0.02f)
                check(near(jointIn(warden, target, ball).y,
                           wardenRest.positionOf(ball).y,
                           0.05f));
        }
    }
};
