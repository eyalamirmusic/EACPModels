#pragma once

#include <EACPModels/EACPModels.h>

#include <array>
#include <string_view>

namespace OverclockDemo
{
using namespace EACPModels;

// Where a fighter stands and how, in their own space: metres for a fighter of
// scale 1, x to their left, y up and z ahead, from the ground between the feet.
// Every member can be blended with another stance's (see blendStances), so a
// move is a few of these and the time between them.
struct Stance
{
    struct Foot
    {
        // Of the ankle, from where it is when the sole is on the ground.
        Vec3 place {};
        // Outward, in radians.
        float turn = 0.f;
        // Heel up, in radians, over the ball of the foot; below 0 the toes.
        float lift = 0.f;
    };

    // From where the hips are when standing.
    Vec3 hips;
    // Turns to the left, leans ahead and leans to the left, in radians. The
    // chest's leans add to the hips'.
    float hipTurn = 0.f;
    float hipLean = 0.f;
    float chestTurn = 0.f;
    float chestLean = 0.f;
    float chestSide = 0.f;
    float headTurn = 0.f;
    float headNod = 0.f;

    // Of the wrists, and the side the elbows are on.
    Vec3 leftHand;
    Vec3 rightHand;
    Vec3 leftElbow {0.45f, -1.f, -0.25f};
    Vec3 rightElbow {-0.45f, -1.f, -0.25f};
    // About the forearms, palms down, in radians.
    float leftRoll = 0.f;
    float rightRoll = 0.f;
    // From 0 for a flat hand to 1 for a fist.
    float fists = 1.f;

    Foot leftFoot;
    Foot rightFoot;
};

Stance operator+(const Stance& a, const Stance& b);
Stance operator*(const Stance& stance, float amount);

Stance blendStances(const Stance& from, const Stance& to, float amount);

Stance standingStance();
Stance guardStance();

struct Placement
{
    Vec3 position;
    // Radians about y; 0 faces +z.
    float heading = 0.f;
    float scale = 1.f;
    // Tumbles ahead about the hips, in radians.
    float pitch = 0.f;
    // Where what hangs loose trails to, in the world.
    Vec3 trail {};
};

// A fighter at one moment of captured motion: the placement stands on the
// take's footing, which the body is relative to.
struct CapturedMoment
{
    Placement placement {};
    BodyPose body {};
    // From 0 for a flat hand to 1 for a fist.
    float fists = 1.f;
};

enum Side
{
    Left,
    Right
};

// Places on a fighter that a move can aim at.
enum class Spot
{
    Face,
    Chest,
    Belly,
    Back,
    LeftForearm,
    RightForearm,
    LeftAnkle,
    RightAnkle
};

// One character among the nodes of a model that holds several, posed through
// its bones. The model outlives it.
class Fighter
{
public:
    // The character whose nodes start at firstNode, rigged under rigName.
    Fighter(const Model& modelToPose, int firstNode, std::string_view rigName);

    // Both want the character at rest in the pose.
    void apply(Pose& pose, const Placement& placement, const Stance& stance) const;
    // The fit is from the take's library to this character.
    void apply(Pose& pose, const BodyFit& fit, const CapturedMoment& moment) const;

    // In the world, once the pose has been applied.
    Vec3 spotAt(Pose& pose, Spot spot) const;
    Vec3 shoulderAt(Pose& pose, Side side) const;
    Vec3 handAt(Pose& pose, Side side) const;
    Vec3 knucklesAt(Pose& pose, Side side) const;
    Vec3 soleAt(Pose& pose, Side side) const;
    Vec3 ankleAt(Pose& pose, Side side) const;
    Vec3 elbowAt(Pose& pose, Side side) const;
    Vec3 kneeAt(Pose& pose, Side side) const;
    Vec3 hipAt(Pose& pose, Side side) const;
    // The ground under the ball of the foot, on which its heel rises.
    Vec3 footholdAt(Pose& pose, Side side) const;
    float knuckleLength() const { return fistLength; }

    // Moves a hand or an ankle some of the way from where the stance has it.
    void moveHand(Pose& pose, Side side, const Vec3& wrist, float amount) const;
    void moveFoot(Pose& pose, Side side, const Vec3& ankle, float amount) const;
    // What a fist holds: where it is, and which way it points.
    Vec3 gripAt(Pose& pose, Side side) const;
    Vec3 gripAlong(Pose& pose, Side side) const;
    // Bends the wrist, as far as one goes, to point it another way.
    void aimGrip(Pose& pose, Side side, const Vec3& along, float amount) const;
    // Swings the upper arm or the thigh until the joint points at a place.
    void aimElbow(Pose& pose, Side side, const Vec3& place, float amount) const;
    void aimKnee(Pose& pose, Side side, const Vec3& place, float amount) const;

private:
    struct FingerJoint
    {
        int node = -1;
        // In the joint's own space.
        Vec3 axis;
        float fullCurl = 0.f;
    };

    struct TargetSpot
    {
        int bone = -1;
        // In the bone's own space.
        Vec3 offset;
    };

    // Cloth that swings from a bone.
    struct LooseBone
    {
        int node = -1;
        float swing = 1.f;
        Quat standing;
    };

    struct Panel
    {
        std::array<int, 2> nodes {-1, -1};
        std::array<Quat, 2> standing;
        Side side = Left;
        bool inFront = true;
    };

    struct ThighSwing
    {
        Quat turn;
        Vec3 along;
    };

    int boneNamed(std::string_view name) const;
    int boneNamed(std::string_view name, Side side) const;
    int findBone(std::string_view name) const;
    void addFingers(const PoseShaper& rest, Side side);
    void addTargets(const PoseShaper& rest);
    void addGrip(const PoseShaper& rest, Side side);
    void addCloth(const PoseShaper& rest);
    void bendTrunk(PoseShaper& shaper, const Stance& stance) const;
    // Brings the hips to where both legs reach the feet on the ground.
    void settleHips(PoseShaper& shaper, const Stance& stance) const;
    Vec3 ankleFor(const Stance::Foot& foot, Side side) const;
    void curlFingers(Pose& pose, float amount) const;
    void rollHand(PoseShaper& shaper, Side side, float roll) const;
    // Shares the roll the hand has with the forearm's skin.
    void followHand(PoseShaper& shaper, Side side) const;
    // What the posed bones carry with them, and then where the fighter stands.
    void dressAndPlace(Pose& pose,
                       PoseShaper& shaper,
                       const Placement& placement) const;
    void plantFoot(PoseShaper& shaper, const Stance::Foot& foot, Side side) const;
    ThighSwing followThigh(Pose& pose, PoseShaper& shaper, Side side) const;
    void hangCloth(PoseShaper& shaper,
                   const std::array<ThighSwing, 2>& thighs,
                   const Vec3& pull) const;
    TargetSpot attach(const PoseShaper& rest, int bone, const Vec3& place) const;
    void
        aimLimb(Pose& pose, const Limb& limb, const Vec3& place, float amount) const;

    const Model& model;
    int first = 0;
    int rig = -1;
    int pelvis = -1;
    std::array<int, 3> spine {};
    int neck = -1;
    int head = -1;
    int trousers = -1;
    std::array<int, 2> feet {};
    std::array<int, 2> toes {};
    std::array<int, 2> forearmTwists {};
    std::array<int, 2> thighTwists {};
    std::array<Limb, 2> arms;
    std::array<Limb, 2> legs;
    std::array<Vec3, 2> ankles;
    // From the ankles.
    std::array<Vec3, 2> balls;
    std::array<Quat, 2> soles;
    std::array<Quat, 2> toesDown;
    std::array<Quat, 2> thighTwistsStanding;
    std::array<Vec3, 2> thighsAlong;
    std::array<TargetSpot, 4> targets;
    std::array<TargetSpot, 2> grips;
    // Out of a fist on the thumb's side, in the hand's own space.
    std::array<Vec3, 2> gripsAlong;
    std::array<TargetSpot, 2> soleSpots;
    Vec3 standingHips;
    Quat standingRig;
    Quat standingPelvis;
    std::array<Quat, 2> standingThighs;
    std::array<Quat, 2> standingForearms;
    std::array<Quat, 2> standingHands;
    std::array<Vec3, 2> forearmsAlong;
    float fistLength = 0.09f;
    Vector<FingerJoint> fingers;
    Vector<LooseBone> looseBones;
    Vector<Panel> panels;
};
} // namespace OverclockDemo
