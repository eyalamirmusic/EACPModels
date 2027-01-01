#pragma once

#include "../Animation/Pose.h"
#include "ChainContacts.h"

#include <optional>
#include <string>

namespace EACPModels::Physics
{
// A string of bones that swings from the body: the end of a sash, or a panel of
// a skirt or a jacket. Lengths and directions are those of the model as it
// stands in its rest pose, and grow with the character it is posed as.
struct ChainDescription
{
    // Each hangs from the one before it, and the first from a posed node.
    Vector<std::string> joints;
    // Where the last bone ends, in its joint's own space: bones made in Blender
    // run along y. Left at zero, it goes on from the bone before it, as far
    // again as that one is long.
    Vec3 tip {};
    float thickness = 0.01f;

    // How hard it is pulled back to its rest shape, seen from the bone it hangs
    // from, as the cycles a second it would swing at with no gravity: 0 hangs
    // free, 1 gives easily, and at 3 it is stiff.
    float restFrequency = 1.f;
    // The share of its speed past the body that it loses, per second.
    float damping = 1.5f;
    // What the air slows it by: per metre, as it goes with the speed squared.
    // Something heavy has 0.1, and a light cloth 1.
    float airDrag = 0.5f;
    float gravityScale = 1.f;
    // The rest shape is what gravity has made of it already, as hair is groomed:
    // it only pulls at the chain as far as what that hangs from leans away from
    // the model's rest pose.
    bool restsUnderGravity = false;
    // How far the first bone may swing from its rest shape, and how far each of
    // the others may bend from the one before it, unless something pushes them
    // there: so that a chain does not fold over on itself.
    float swingDegrees = 140.f;
    float bendDegrees = 60.f;

    // For a panel: which way the side away from the body faces. Legs and the
    // trunk then keep on its other side, over halfWidth either way of the bone.
    // Left at zero it is a cord, and slides off whichever way is nearest.
    Vec3 outward {};
    float halfWidth = 0.05f;
    // As restFrequency, for swaying along the edge a panel hangs by, where that
    // is the stiffer way.
    float swayFrequency = 4.f;
    // How far below the cloth its bones run, where they start inside a leg or
    // the hips: they may go that deep into a capsule.
    float inset = 0.f;
};

struct ChainSettings
{
    Vec3 gravity {0.f, -9.81f, 0.f};
    // From the space that gravity is in to the model's as it rests, for a model that
    // rests with another axis up: see restsUnderGravity.
    Quat restTurn {};
    float friction = 0.2f;
    float longestSubstep = 1.f / 480.f;
    // A body that moves or turns faster than this, in metres and radians a
    // second, was put elsewhere: its chains go along as they hang.
    float fastestMove = 40.f;
    float fastestTurn = 60.f;
};

struct ChainSurroundings
{
    // In world space, always the same ones in the same order: how they move
    // between steps is worked out from that.
    Span<const RoundedSegment> capsules {};
    float groundHeight = 0.f;
};

// Chains that hang from one character, pushed about by its body without pushing
// back. Every step, once all else has posed the body: step() with the pose's
// world matrices, then writeTo() the pose. Nodes above the chains may move, turn
// and scale evenly.
class HangingChains
{
public:
    // Nothing when a joint is missing or does not hang from the one before it,
    // or when a chain of one bone has no tip. Joints are looked for from
    // firstNode on: the character's first in the model.
    static std::optional<HangingChains>
        create(const Model& model,
               const Vector<ChainDescription>& descriptions,
               int firstNode = 0,
               const ChainSettings& settings = {});

    // Keeps two chains side by side: each is pulled to swing from its rest shape
    // as the other does, joint by joint, as hard as restFrequency pulls.
    void tie(int first, int second, float frequency);

    // In the rest shape and still, as when a scene starts over.
    void placeAt(const Vector<Mat4>& worlds);

    // Moved there as they hang, as one with what they hang from, which took this
    // long: they go on as fast, or stand still if it was put there.
    void carryTo(const Vector<Mat4>& worlds,
                 const ChainSurroundings& surroundings,
                 float seconds);

    // Placed there, then left to hang for a while with the body held still.
    void settleAt(const Vector<Mat4>& worlds,
                  const ChainSurroundings& surroundings,
                  float seconds = 1.f);

    // `worlds` is worldMatrices() of the pose to be in at the end of the step.
    // The first one places the chains if nothing has.
    void step(const Vector<Mat4>& worlds,
              const ChainSurroundings& surroundings,
              float seconds);

    // Turns the chains' bones, and changes nothing else.
    void writeTo(Pose& pose) const;

    // As they were described.
    int getChainCount() const;
    // Where each bone starts, and the end of the last, in world space.
    const Vector<Vec3>& getPoints(int chain) const;

private:
    struct Link
    {
        int node = -1;
        Quat restRotation {};
        // In the node's own space.
        Vec3 restDirection {};
        Vec3 outward {};
        // Before scaling.
        float length = 0.f;
        // From the chain's start, seen from what it hangs from, and unscaled.
        Vec3 restTip {};

        // In the world.
        Quat rotation {};
        ChainContact contact {};
    };

    struct Tie
    {
        int other = -1;
        float stiffness = 0.f;
    };

    struct Chain
    {
        void place(const Placement& placement, float newScale);
        void carryTo(const Placement& placement);
        void substep(const Placement& next,
                     const Vector<Chain>& chains,
                     float amount,
                     float stepSeconds,
                     float seconds,
                     const ChainSettings& settings,
                     float groundHeight);
        void fall(const Placement& next,
                  const Vector<Chain>& chains,
                  float seconds,
                  const ChainSettings& settings);
        Vec3 swungBy(int point) const;
        void holdTogether(Span<const MovingCapsule> capsules, float amount);
        ChainLink boneAt(int index, const Vec3& along, const Quat& rotation) const;
        void straighten(Span<const MovingCapsule> capsules,
                        float amount,
                        float groundHeight);
        void measureVelocities(float stepSeconds, float seconds, float friction);
        Vec3 restPoint(int point, const Placement& placement) const;
        Vec3 unbentPoint(int point, const Placement& placement) const;
        float reach() const;

        ChainDescription description;
        int parent = -1;
        // Of a panel: the way its top edge runs, seen from what it hangs from.
        Vec3 hem;
        // As it pulls in the rest pose, seen from there too.
        Vec3 restGravity;
        Vector<Link> links;
        Vector<Tie> ties;

        // Its start, turned as what it hangs from, and where the step takes that.
        Placement root;
        Placement from;
        Placement to;
        Vector<MovingCapsule> nearby;
        float scale = 1.f;
        Vector<Vec3> points;
        Vector<Vec3> before;
        Vector<Vec3> velocities;
    };

    static std::optional<Chain> build(const Model& model,
                                      const Vector<Mat4>& restWorlds,
                                      const ChainDescription& description,
                                      int firstNode);
    static Placement rootOf(const Chain& chain, const Vector<Mat4>& worlds);
    static float scaleFor(const Chain& chain, const Vector<Mat4>& worlds);

    void trackCapsules(Span<const RoundedSegment> next);
    void gatherNear(Chain& chain, const Placement& next, bool hasLeapt) const;
    bool isLeap(const Chain& chain, const Placement& next, float seconds) const;
    void prepareStep(Chain& chain, const Placement& next, float seconds) const;

    ChainSettings settings;
    Vector<Chain> chains;
    Vector<MovingCapsule> capsules;
    bool isPlaced = false;
};
} // namespace EACPModels::Physics
