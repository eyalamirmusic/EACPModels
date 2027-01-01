#pragma once

#include "BodyPose.h"
#include "Pose.h"
#include "PoseShaper.h"
#include "StandingLeg.h"

#include "../Maths/CriticalSpring.h"

#include <optional>

namespace EACPModels
{
// Keeps planted feet where they stand while the motion above them changes from one
// clip to another. Where the new clip stands elsewhere, one quick low step leads
// there, one foot after the other; a foot that either clip has in the air goes on
// from where it is. A foot leaves the ground as gently as it stood, and a knee in
// the air slows down before it is straight, however abruptly the pose does either.
//
// Goes after PoseTransition, every frame. While the pose has each foot where its
// clip holds it, the pose stays as it is.
//
// The poses stand along y, facing +z on a footing with a heading of 0, as BodyFit
// writes them whichever way the model rests. Keeps the model, which must outlive it.
class FootKeeper
{
public:
    explicit FootKeeper(const Model& modelToStand, int firstNode = 0);

    // Where the clip holds the ball of each foot, in the world; none for one in
    // the air.
    using Holds = Array<std::optional<Vec3>, 2>;

    // The footing is where the pose's model stands in the world.
    void applyTo(Pose& pose,
                 const Footing& footing,
                 const Holds& holds,
                 float deltaSeconds);

    // The holds passed from now on are another clip's. A foot that leaves the
    // ground before long is lifted clear of it.
    void changeClip();

    // While the foot is planted from now on, it also faces the way it does now,
    // whatever the pose does. Nothing for a foot that is not planted.
    void keepHeading(int foot);

    // The next step that leads to another place goes like this, and not quickly.
    void stepUnhurried(float seconds, float lift);

    // For a cut or a teleport.
    void reset();

    // The left foot is 0. Of the ball, in the world, as last shown.
    bool isPlanted(int foot) const;
    const Vec3& placeOf(int foot) const { return feet[foot].shown; }

private:
    enum class Phase
    {
        InAir,
        Planted,
        Stepping
    };

    struct Foot
    {
        Phase phase = Phase::InAir;
        Vec3 shown {};
        Vec3 velocity {};
        // Where the pose has it, and how fast it goes there.
        Vec3 natural {};
        Vec3 naturalVelocity {};
        // Where it is planted, or where its step leads.
        Vec3 goal {};
        // In the air: how far it was off the pose as it left the ground, and how
        // much slower than the pose.
        Vec3 offset {};
        Vec3 offsetVelocity {};
        // How much the body gives way for it once it is on its way to the ground,
        // from 0 to 1, and how freely the knee bends in the air.
        float firmness = 1.f;
        float looseness = 0.f;
        // How far off the pose the body gave way for as the foot left the ground,
        // and how long ago that was.
        Vec3 wayGiven {};
        float sinceWayGiven = 1.f;
        // How far its knee was to bend when last measured, how fast that changed,
        // over how long, and the time since. The lag is how far behind it is.
        float bend = 0.f;
        float bendSpeed = 0.f;
        float bendSeconds = 0.f;
        float sinceBend = 0.f;
        CriticalSpring bendLag {};
        int bends = 0;
        Vec3 stepFrom {};
        Vec3 stepVelocity {};
        float seconds = 0.f;
        float stepSeconds = 0.f;
        float stepLift = 0.f;
        bool isLifted = false;
        // In the world, and how far that is turned from the pose.
        float heading = 0.f;
        std::optional<float> keptHeading {};
        CriticalSpring twist {};
    };

    struct StepManner
    {
        float seconds = 0.f;
        float lift = 0.f;
    };

    void startStep(Foot& foot, const Vec3& goal) const;
    // Of a foot that is this far off the pose, in the world.
    Vec3 wayFor(const Foot& foot, const Vec3& shift) const;
    // The body stops giving way for it, little by little.
    void loosen(Foot& foot, const Vec3& shift) const;
    void letGo(Foot& foot, const Vec3& lastNatural) const;
    void chooseStep(const Holds& holds);
    Vec3 placeFor(Foot& foot,
                  const Vec3& lastNatural,
                  const std::optional<Vec3>& hold,
                  float deltaSeconds) const;
    // As the pose has it, in the world.
    float footHeading(const PoseShaper& shaper,
                      const Footing& footing,
                      int side) const;
    // Turns the leg's foot about its ball to face the way it is to.
    void twistFoot(const PoseShaper& shaper,
                   const Footing& footing,
                   StandingLeg& leg,
                   int side,
                   float deltaSeconds);
    void easeKnee(Foot& foot,
                  StandingLeg& leg,
                  const Vec3& hip,
                  float deltaSeconds) const;
    void sinkWithinReach(PoseShaper& shaper,
                         const Array<StandingLeg, 2>& legs,
                         float deltaSeconds);
    void place(PoseShaper& shaper,
               const Footing& footing,
               const Array<Vec3, 2>& shifts,
               float deltaSeconds);

    const Model* model = nullptr;
    BodyRig rig;
    Array<int, 2> balls {};
    bool canStand = false;
    bool hasShown = false;
    // How much longer a foot that leaves the ground is lifted.
    float changing = 0.f;
    std::optional<StepManner> unhurried;
    // How far the pelvis is below where the pose has it.
    CriticalSpring sunk;
    Array<Foot, 2> feet;
};
} // namespace EACPModels
