#pragma once

#include "../Animation/Pose.h"
#include "../Maths/EasedReturn.h"
#include "RagdollDescription.h"
#include "World.h"

#include <optional>
#include <string_view>

namespace EACPModels::Physics
{
enum class BoneMode
{
    // Kinematic: exactly where the animation has it.
    Follow,
    // Simulated, with its joint turning it toward the animation.
    Drive,
    // Simulated, and left to fall.
    Limp
};

// How hard a driven bone is held to its animated place in the world, on top of
// what its joint does: 0 is not at all and 1 is closely.
struct RagdollPull
{
    float position = 0.f;
    float rotation = 0.f;
};

struct RagdollSettings
{
    // Kilos, shared out as the description says.
    float mass = 75.f;
    Surface surface;
    CollisionFilter filter;
    // Whether limbs collide with the trunk, the head and each other. A bone never
    // collides with its neighbours or with theirs.
    bool selfCollision = true;
    // How quickly a bone at strength 1 returns to the animation, in cycles a
    // second, and how much it is kept from swinging past: 1 is just enough.
    float driveFrequency = 10.f;
    float driveDampingRatio = 1.f;
    float pullFrequency = 10.f;
    // What a limp joint rubs with: the share of its spin it loses, per second.
    float limpDamping = 4.f;
    // How long a bone that goes back to the animation takes to get there, or
    // longer where the speeds below call for it.
    float rejoinSeconds = 0.25f;
    // How fast a bone sets out to go back to the animation, or is pulled there,
    // in metres a second, and how fast its joint turns to, in radians a second.
    // Hands and feet add up what several joints do: up to about twice as fast.
    float fastestMove = 4.f;
    float fastestTurn = 12.f;
};

// A model's skeleton as bodies and joints in a World. Every step: update() with
// the animation's pose, World::step(), then writeTo() a pose to draw. The model
// must outlive it, and so must the world.
//
// `placement` puts the model in the world, and may turn it and scale it
// evenly. So may the nodes above the character in the pose, as where each of
// several in one model has its own rig node; the model's rest pose has them all
// standing on y = 0. The scale has to stay what it was in create().
class Ragdoll
{
public:
    // Every bone starts out following. Nothing when the model lacks a joint the
    // description names, or a bone comes before the one it hangs from. Joints
    // are looked for from firstNode on: the character's first in the model.
    static std::optional<Ragdoll> create(World& worldToUse,
                                         const Model& modelToUse,
                                         const RagdollDescription& description,
                                         const Pose& pose,
                                         const Mat4& placement = {},
                                         const RagdollSettings& settings = {},
                                         int firstNode = 0);

    void removeFromWorld();

    int getBoneCount() const;
    // By the joint the bone moves with, or -1, which nothing below takes. The
    // humanoid's head is "neck_01".
    int findBone(std::string_view joint) const;
    // -1 for a body of something else: whose bone a Contact names.
    int findBone(BodyId body) const;
    BodyId getBody(int bone) const;
    // Where the bone's body is now.
    RoundedSegment getCapsule(int bone) const;
    // noJoint for the first bone.
    JointId getJoint(int bone) const;
    // Where the last update wanted the bone's body.
    const Placement& getTarget(int bone) const;

    // Going from Follow to the others keeps the speed the animation had, and
    // going back eases in from wherever the bone is by then. So does a limp bone
    // that is driven: what drives it sets out from where it lies.
    void setMode(BoneMode mode);
    void setMode(int bone, BoneMode mode);
    BoneMode getMode(int bone) const;

    // Whether no bone is still on its way back to the animation.
    bool hasJoined() const;

    // Of a driven bone's joint: 1 tracks the animation closely, 0 is limp.
    void setStrength(float strength);
    void setStrength(int bone, float strength);
    float getStrength(int bone) const;

    // A driven ragdoll has no balance of its own: pull its first bone at least.
    void setPull(int bone, const RagdollPull& pull);

    // The pose to be in after the next step of that many seconds.
    void update(const Pose& pose, const Mat4& placement, float seconds);

    // Puts every bone in the pose at once and at rest, as when a scene starts
    // over. Leaves the modes as they are.
    void placeAt(const Pose& pose, const Mat4& placement);

    // Turns the joints that have a bone, and moves the first bone's. The other
    // joints of the pose stay as they are: pass the animation's.
    void writeTo(Pose& pose, const Mat4& placement) const;

    // `placement` moved along the ground and turned about y, for the pose to lie
    // over the ragdoll as nearly as it can: where a take that gets a fallen body
    // up should start. For a character placed by its rig node, with `placement`
    // left out: what to multiply that node's matrix by, on its left.
    Mat4 placementOver(const Pose& pose, const Mat4& placement = {}) const;

    // How far the bones are from the pose on average, in metres: tells which of
    // several takes starts nearest to how the body lies.
    float distanceTo(const Pose& pose, const Mat4& placement) const;

private:
    // How far a bone still is from the animation on its way back to it, as seen
    // from the bone before it: so the whole body stays in one piece meanwhile.
    struct Joining
    {
        bool isUnderWay(float ahead) const;
        Vec3 shiftAt(float ahead) const;
        Vec3 turnAt(float ahead) const;

        // Of the first bone's body, and of the others' anchors.
        EasedReturn shift;
        // A rotation vector for the first bone, and the others' joint angles.
        EasedReturn turn;
        float elapsed = 0.f;
        float duration = 0.f;
        // Starts from wherever the bone is at the next update.
        bool isDue = false;
    };

    struct Bone
    {
        int node = -1;
        int parent = -1;
        BodyId body = noBody;
        JointId joint = noJoint;
        Placement bodyInNode;
        // What its joint turns when it bends, in kilo square metres.
        float inertia = 0.f;
        BoneMode mode = BoneMode::Follow;
        float strength = 1.f;
        RagdollPull pull;

        Placement target;
        Vec3 targetVelocity;
        Vec3 targetSpin;
        float animatedSpeed = 0.f;
        float animatedTurn = 0.f;

        // The target, or on the way to it.
        Placement aim;
        Vec3 aimVelocity;
        Vec3 aimSpin;
        Vec3 anchor;
        Joining joining;
    };

    Ragdoll(World& worldToUse,
            const Model& modelToUse,
            const RagdollSettings& settingsToUse);

    bool build(const RagdollDescription& description,
               const Pose& pose,
               const Mat4& placement,
               int firstNode);
    void separateNeighbours();
    void measureInertias();
    Vector<Placement> placementsIn(const Pose& pose, const Mat4& placement) const;
    Vec3 jointPositionOf(const Bone& bone, const Placement& body) const;
    Vec3 anchorIn(int index, const Vector<Placement>& places) const;

    // True when the animation leapt rather than moved.
    bool measureAnimation(const Vector<Placement>& next, float seconds);
    bool findBonesToJoin(bool animationHasCut);
    void beginJoining(const Vector<Placement>& now, const Vector<Placement>& next);
    void beginJoining(int index,
                      const Vector<Placement>& now,
                      const Vector<Placement>& aims);
    float hasteOver(const Vector<Placement>& places, float duration) const;
    Placement aimOf(int index,
                    const Vector<Placement>& places,
                    const Vector<Placement>& aims,
                    float ahead) const;
    Vector<Placement> aimsFor(const Vector<Placement>& places, float ahead) const;
    void liftOffTheGround(Vector<Placement>& aims,
                          const Vector<Placement>& places) const;

    void updateJoint(const Bone& bone, float seconds);
    Vec3 clearanceOfDriven() const;
    void updateGuide(const Bone& bone, const Vec3& clearance);
    void calmWhenLyingStill(float seconds);
    int stepsBetween(int one, int other) const;

    World* world = nullptr;
    const Model* model = nullptr;
    RagdollSettings settings;
    Vector<Bone> bones;
    float stillFor = 0.f;
};
} // namespace EACPModels::Physics
