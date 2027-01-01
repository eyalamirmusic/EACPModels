#pragma once

#include "BodyPose.h"

#include "../Physics/HangingChains.h"

#include <optional>
#include <string>

namespace EACPModels
{
// Times are in seconds and distances in the model's own units, taken to be metres.
// The defaults are tuned for hair that ends between the chin and the shoulders.
struct HairSwingSettings
{
    // What the names of the hair's joints start with.
    std::string prefix = "hair_";
    // Or the chains themselves, each from the root to the tip. Nothing swings if
    // the model lacks one of them.
    Vector<Vector<std::string>> chains {};

    // How hard the hair springs back to its groomed shape, as the cycles a second
    // that one bone would swing at, and the share of its speed past the head that
    // it loses per second. Longer hair wants both lower.
    float frequency = 6.f;
    float damping = 30.f;
    // What the air slows it by, per metre.
    float airDrag = 0.3f;
    // How much of its weight shows when the head leans. At rest it shows none.
    float weight = 1.f;

    // How far the hair turns at its roots, and bends at each joint after them,
    // unless the head, the neck or a shoulder pushes it further.
    float rootDegrees = 20.f;
    float bendDegrees = 22.f;

    // How hard chains that hang next to each other are held side by side, in the
    // same cycles a second. Those whose roots are further apart than neighbourReach
    // are not.
    float togetherFrequency = 7.f;
    float neighbourReach = 0.1f;

    // How thick the hair is around its bones, and the widest that the shapes it
    // slides off are. Each is made narrower where the groomed hair lies inside it.
    float thickness = 0.008f;
    float headRadius = 0.08f;
    float neckRadius = 0.05f;
    float shoulderRadius = 0.05f;

    // A head that moves or turns faster than this, in metres and radians a second,
    // was put elsewhere, and its hair goes along as it hangs.
    float fastestMove = 12.f;
    float fastestTurn = 25.f;
};

// Makes hair swing: it lags behind when the head turns, bounces a little with each
// step and springs back to the shape it was groomed in, sliding off the head, the
// neck and the shoulders.
//
//     auto hair = HairSwing {model};
//
//     hair.advance(deltaSeconds, pose, placementOfCharacter);
//     hair.applyTo(pose);
//
// It goes last, after all that moves the head, and replaces what the pose has for
// the joints of the hair. Those are chains of two joints or more below the head,
// found by their names, or the ones given. Chains that follow each other in the
// model, or in what is given, are taken to hang side by side.
//
// The physics takes steps of its own, so the frame rate makes next to no
// difference. Over a frame of more than a quarter of a second the hair goes along
// with the head as it hangs, and swings on after it. A model without such joints is left as it is, at no cost. Keeps the
// model, which must outlive it.
class HairSwing
{
public:
    // The joints are looked for from firstNode on; see makeBodyRig.
    explicit HairSwing(const Model& modelToMove,
                       const HairSwingSettings& settingsToUse = {},
                       int firstNode = 0);

    bool hasHair() const { return chains.has_value(); }

    // From 0, which leaves the pose exactly as it is and costs nothing, to 1.
    void setAmount(float amountToUse);

    // After a cut, or when the character was put elsewhere: from the next advance
    // on the hair hangs still from wherever the head is then, and the one after it
    // takes it along at the speed the head has by then.
    void reset();

    // The placement takes the model's space to the world's, without shear.
    void advance(float deltaSeconds, const Pose& pose, const Mat4& placement = {});

    // Turns the joints of the hair.
    void applyTo(Pose& pose) const;

    // What the hair slides off, in the world, as of the last advance.
    Span<const Physics::RoundedSegment> getShapes() const { return shapes; }

private:
    // Between two joints, each end seen from its own.
    struct BodyShape
    {
        int startNode = -1;
        Vec3 start {};
        int endNode = -1;
        Vec3 end {};
        float radius = 0.f;
    };

    void build(const Vector<Vector<std::string>>& names, int firstNode);
    void tieNeighbours();
    void addShapes(const BodyRig& rig, const Quat& restTurn);
    void addShape(const BodyRig& rig,
                  BodyJoint from,
                  const Vec3& fromOffset,
                  BodyJoint to,
                  const Vec3& toOffset,
                  float radius);
    float roomAround(const Physics::RoundedSegment& shape) const;
    void track(int node);

    bool canPose(const Pose& pose) const;
    Vector<TRS> placesIn(const Pose& pose, const Mat4& placement) const;
    void goTo(const Vector<TRS>& next, float share);
    Physics::ChainSurroundings surroundings() const;
    void hangStill(const Vector<TRS>& next);
    void step(const Vector<TRS>& next, float share, int steps);

    const Model* model = nullptr;
    HairSwingSettings settings;
    std::optional<Physics::HangingChains> chains;
    Vector<int> bones;
    Vector<BodyShape> bodyShapes;

    // The nodes that the physics looks at, where they were in the last frame, and
    // in between, listed by node.
    Vector<int> tracked;
    Vector<TRS> places;
    Vector<Mat4> worlds;
    Vector<Physics::RoundedSegment> shapes;

    float amount = 1.f;
    bool isPlaced = false;
    // Hangs still until it is known how fast the head is going.
    bool isStarting = false;
    // Since the last step.
    double pending = 0.0;
    // After the step before the last one and after the last.
    Pose earlier;
    Pose latest;
};
} // namespace EACPModels
