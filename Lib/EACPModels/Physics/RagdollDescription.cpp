#include "RagdollDescription.h"

namespace EACPModels::Physics
{
namespace
{
struct BodySide
{
    std::string suffix;
    // Toward this side from the middle.
    float outward = 1.f;
};

// Wide enough for a trained fighter: captured kicks and grips stay inside.
void addTrunk(Vector<RagdollBone>& bones)
{
    bones.add({.joint = "pelvis",
               .end = "thigh_r",
               .start = "thigh_l",
               .radius = 0.52f,
               .startInset = 0.2f,
               .endInset = 0.2f,
               .massShare = 14.2f});
    bones.add({.joint = "spine_01",
               .end = "spine_03",
               .radius = 0.75f,
               .massShare = 13.9f,
               .motion = SwingingMotion {.centre = {0.f, 0.9f, 0.43f},
                                         .swingDegrees = 50.f,
                                         .sideDegrees = 30.f,
                                         .twistDegrees = 35.f}});
    bones.add({.joint = "spine_03",
               .end = "neck_01",
               .radius = 0.42f,
               .startInset = 0.1f,
               .endInset = 0.35f,
               .massShare = 21.6f,
               .motion = SwingingMotion {.swingDegrees = 40.f,
                                         .sideDegrees = 30.f,
                                         .twistDegrees = 40.f}});
    bones.add({.joint = "neck_01",
               .end = "head",
               .radius = 0.8f,
               .startInset = 0.75f,
               .endInset = -0.65f,
               .massShare = 8.1f,
               .motion = SwingingMotion {.centre = {0.f, 1.f, -0.1f},
                                         .swingDegrees = 60.f,
                                         .sideDegrees = 45.f,
                                         .twistDegrees = 65.f}});
}

void addArm(Vector<RagdollBone>& bones, const BodySide& side)
{
    auto reachingForward = Vec3 {0.75f * side.outward, -0.45f, 0.5f};
    bones.add({.joint = "upperarm" + side.suffix,
               .end = "lowerarm" + side.suffix,
               .radius = 0.19f,
               .massShare = 2.8f,
               .motion = SwingingMotion {.centre = reachingForward,
                                         .swingDegrees = 115.f,
                                         .sideDegrees = 105.f,
                                         .twistDegrees = 105.f}});
    bones.add({.joint = "lowerarm" + side.suffix,
               .end = "hand" + side.suffix,
               .radius = 0.17f,
               .massShare = 1.6f,
               .motion = BendingMotion {.towards = {0.f, 0.f, 1.f},
                                        .lowestDegrees = 0.f,
                                        .highestDegrees = 155.f}});
    // Its twist is the forearm's too, which has no joint of its own.
    bones.add({.joint = "hand" + side.suffix,
               .radius = 0.18f,
               .startInset = 0.15f,
               .endInset = 0.45f,
               .massShare = 0.6f,
               .motion = SwingingMotion {.swingDegrees = 85.f,
                                         .sideDegrees = 75.f,
                                         .twistDegrees = 120.f}});
}

void addLeg(Vector<RagdollBone>& bones, const BodySide& side)
{
    auto halfRaised = Vec3 {0.2f * side.outward, -0.7f, 0.7f};
    bones.add({.joint = "thigh" + side.suffix,
               .end = "calf" + side.suffix,
               .radius = 0.17f,
               .massShare = 10.f,
               .motion = SwingingMotion {.centre = halfRaised,
                                         .swingDegrees = 95.f,
                                         .sideDegrees = 78.f,
                                         .twistDegrees = 55.f}});
    bones.add({.joint = "calf" + side.suffix,
               .end = "foot" + side.suffix,
               .radius = 0.12f,
               .massShare = 4.65f,
               .motion = BendingMotion {.towards = {0.f, 0.f, -1.f},
                                        .lowestDegrees = 0.f,
                                        .highestDegrees = 155.f}});
    auto toesLowered = Vec3 {0.05f * side.outward, -0.7f, 0.7f};
    bones.add({.joint = "foot" + side.suffix,
               .end = "ball" + side.suffix,
               .radius = 0.3f,
               .endInset = -0.25f,
               .liesOnGround = true,
               .massShare = 1.45f,
               .motion = SwingingMotion {.centre = toesLowered,
                                         .swingDegrees = 60.f,
                                         .sideDegrees = 50.f,
                                         .twistDegrees = 45.f}});
}
} // namespace

RagdollDescription humanoidRagdoll()
{
    auto description = RagdollDescription {};
    addTrunk(description.bones);

    for (auto& side: {BodySide {"_l", 1.f}, BodySide {"_r", -1.f}})
    {
        addArm(description.bones, side);
        addLeg(description.bones, side);
    }

    return description;
}
} // namespace EACPModels::Physics
