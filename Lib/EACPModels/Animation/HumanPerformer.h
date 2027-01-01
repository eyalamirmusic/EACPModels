#pragma once

#include "ArmBalance.h"
#include "FootKeeper.h"
#include "HairSwing.h"
#include "HandLife.h"
#include "IdleLife.h"
#include "LivingGaze.h"
#include "PoseTransition.h"
#include "TravellingClip.h"
#include "WeightTransfer.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace EACPModels
{
// The stances that someone who comes to a stand keeps: the balls of the feet
// from side to side and from front to back, in metres for legs of 0.9 m. Below
// narrowest the feet are about to touch or are crossed. One that the clip stands
// in itself is kept too.
struct StanceSettings
{
    float narrowest = 0.08f;
    float widest = 0.42f;
    float furthestAhead = 0.24f;

    // Out of these limits, how long it stands like that before it moves one foot.
    float pauseSeconds = 0.6f;
};

struct HumanPerformerSettings
{
    IdleLifeSettings idle {};
    LivingGazeSettings gaze {};
    HandLifeSettings hands {};
    HairSwingSettings hair {};
    PoseTransitionSettings transition {};
    // How it sets off from a stand and comes to one.
    WeightTransferSettings weight {};
    StanceSettings stance {};

    // How long one clip takes to replace another, unless play says so.
    float transitionSeconds = 0.4f;

    // Captures tend to carry the head forward and looking down. This lifts it to
    // level on average over each clip, and keeps its own movement. The neck takes
    // on that share of the lift.
    bool levelHead = true;
    float neckShare = 0.5f;

    // How much of the difference between how far the two arms swing is taken out of
    // the clips that walk, from 0 for the capture's own to 1 for none left. People
    // do not swing both arms alike, so some of it belongs there.
    float armBalance = 0.6f;

    // The weight shifts fully below the first speed and not at all from the second
    // one on, in metres a second, and takes about this long to follow.
    float standsBelow = 0.08f;
    float walksFrom = 0.4f;
    float swaySeconds = 0.5f;
};

struct PlayOptions
{
    // Seconds of the clip. Without it, a loop is joined where its feet are nearest
    // to where the character has them, and so is the start of any clip that walks
    // for a character that does. Any other clip plays from its start.
    std::optional<float> from {};
    // Seconds of the clip: goes round from there on, and keeps travelling. Without
    // it, the loop that the file marks: a "loop" of a start and an end in the
    // animation's extras. A clip with neither holds its last moment.
    std::optional<TimeSpan> loop {};
    std::optional<float> transitionSeconds {};
    // Holds the last moment of the clip, whatever its loop.
    bool once = false;
};

// A person who moves: plays captured clips on a humanoid character with its feet
// planted, blends from clip to clip with the momentum of the last, and adds what
// the capture lacks: breath, shifts of the weight, a gaze, blinks, fingers and hair
// that swings.
//
//     auto human = HumanPerformer {character, clips};
//     human.play("idle");
//
//     // each frame
//     human.lookAt(ballInWorld);
//     human.advance(deltaSeconds);
//     draw(character, human.getPlacedPose());
//
//     // at any moment
//     human.play("walk");
//
// Each clip goes on from where the character is, the way it is going. From a stand,
// a clip that walks starts once the weight is over the foot that stays: see
// WeightTransferSettings::setOffSeconds and isSettingOff. In a clip that only
// stands, the feet stay where they landed, with the body over them, and the next
// clip starts from there; out of the limits of StanceSettings, one foot takes one
// slow step to where the clip has it beside the other.
//
// The joints of the character and of the library of clips are found as
// findHumanoidBones does; what either lacks is left out. Both may rest in any way
// that BodyFit takes: whichever way the character rests, it stands upright, and a
// heading of 0 faces +z, before the first clip too. Keeps the character and the
// library, which must outlive it.
class HumanPerformer
{
public:
    // The same seed and calls give the same motion. The character's joints are
    // looked for from firstNode on; see makeBodyRig.
    HumanPerformer(const Model& character,
                   const Model& clipLibrary,
                   const HumanPerformerSettings& settingsToUse = {},
                   std::uint64_t seed = 0,
                   int firstNode = 0);

    // False, and nothing changes, for a clip that the library lacks. The first
    // play of a clip with a loop analyses it, which takes a while: see prepare.
    bool play(std::string_view clip, const PlayOptions& options = {});

    // Does that work ahead of time, for the loop that play would use.
    bool prepare(std::string_view clip, std::optional<TimeSpan> loop = {});

    // Puts the character there at once, with no way in between.
    void placeAt(const Footing& footing);

    void lookAt(const Vec3& targetInWorld);
    void lookAround();
    void setHandShape(HandSide side, const HandShape& shape);
    void setHandShape(const HandShape& shape);
    // See IdleLife::breathe.
    void breathe(float breathsPerMinute, float depth);

    // How much of each layer is added to the capture, from 0 to 1, at once: ease it
    // for a change that is seen. At 0 it is as if the layer were not there: no
    // breath and no shifts of the weight, no looks and no blinks, and the fingers and
    // the hair as the character rests.
    void setBreathingAmount(float amount);
    // Of the shifts of the weight alone, within the amount of breathing.
    void setWeightShiftAmount(float amount);
    // At 0 the feet go where the clips and their transitions have them, and a
    // stance is left as it is.
    void setFootKeepingAmount(float amount);
    void setGazeAmount(float amount);
    void setHandAmount(float amount);
    void setHairAmount(float amount);

    void advance(float deltaSeconds);

    // In the space of the character's model, with the weights of its morph targets.
    // It stands upright there and faces +z, even if the model rests another way.
    const Pose& getPose() const { return pose; }
    // The same pose where the character is in the world, ready to draw. Nodes
    // before firstNode stay as they are.
    Pose getPlacedPose() const;
    // On the ground under the pelvis.
    const Footing& getRoot() const { return root; }
    // The model's space to the world's.
    Mat4 getPlacement() const;
    // What the pose's morph weights were given, for a face with other targets.
    const FaceWeights& getFaceWeights() const { return face; }

    // The library's animation, or -1 before the first. While the character sets off,
    // the one it stands in.
    int getAnimation() const;
    float getClipTime() const { return clipTime; }
    // It moves its weight, and starts the clip last asked for with the first step.
    bool isSettingOff() const { return waiting.has_value(); }
    // A clip without a loop has come to its last moment.
    bool isFinished() const;

    // Of the root over the ground, in metres a second.
    float getSpeed() const { return speed.value; }
    // How much the weight shifts from foot to foot now, from 0 to 1.
    float getSway() const;

    // The left foot is 0. Where the ball of a planted foot is, in the world, with
    // the feet fully kept.
    bool isPlanted(int foot) const { return feet.isPlanted(foot); }
    const Vec3& getFootPlace(int foot) const { return feet.placeOf(foot); }

private:
    // How the feet are under the body, and how fast they go there.
    struct Stance
    {
        float time = 0.f;
        Array<Vec3, 2> places {};
        Array<Vec3, 2> velocities {};
        float speed = 0.f;
    };

    struct PreparedClip
    {
        PreparedClip(const Model& library,
                     int animation,
                     const BodyFit& fit,
                     std::optional<TimeSpan> loop);

        // As asked for, before it is cut to the clip.
        std::optional<TimeSpan> wantedLoop;
        TravellingClip clip;
        Vector<Stance> stances;
        // How far down the head looks on average, in radians.
        float headDown = 0.f;
        // Both feet stay where they are all along.
        bool onlyStands = false;
        // None for a clip that does not walk.
        std::optional<ArmBalance> arms {};
    };

    struct Entry
    {
        PreparedClip* clip = nullptr;
        float time = 0.f;
        float transitionSeconds = 0.f;
    };

    // A foot that stays where it stood, and not where the clip holds it, for as long
    // as the clip has it on the ground.
    struct KeptFoot
    {
        Vec3 place {};
        const FootHold* hold = nullptr;
    };

    enum class Adjustment
    {
        NotYet,
        MakingRoom,
        Done
    };

    std::optional<TimeSpan> loopFor(int animation,
                                    std::optional<TimeSpan> wanted) const;
    PreparedClip& prepared(int animation, std::optional<TimeSpan> loop);
    Stance stanceOf(const TravellingClip& clip, float time) const;
    float entryOf(const PreparedClip& next) const;
    void studyPoses(PreparedClip& added) const;
    void raiseHead(Pose& raised, float by) const;
    bool setsOffInto(const Entry& entry) const;
    int steppingFootOf(const Entry& entry) const;
    void start(const Entry& entry);
    void startAt(const Footing& footing, float course);
    Footing clipFooting() const;
    FootKeeper::Holds clipHolds() const;
    FootKeeper::Holds keptHolds() const;
    bool holdsOnlyStand(const PreparedClip& studied) const;
    bool hasBothFeetDown() const;
    void forgetStance();
    void keepFeet();
    void releaseFeet();
    void plantFeet(float deltaSeconds);
    // From where the clip has the middle of the feet to where it is.
    Vec3 wayToStance() const;
    void standOverFeet();
    // From the right ball to the left one, as the body faces, for legs of 0.9 m.
    Vec3 stanceBetween(const Vec3& left, const Vec3& right) const;
    bool isNaturalStance() const;
    int adjustingFoot() const;
    void adjustStance();
    void tendStance(float deltaSeconds);
    Pose clipPose() const;
    void moveRoot(float deltaSeconds);
    void followSpeed(const Footing& before, float deltaSeconds);
    void rememberStance(float deltaSeconds);
    void show(float deltaSeconds);

    const Model* model = nullptr;
    const Model* library = nullptr;
    HumanPerformerSettings settings;
    int firstNode = 0;
    BodyRig rig;
    // The clips point to it.
    OwningPointer<BodyFit> fit;
    Pose rest;
    Vector<OwningPointer<PreparedClip>> clips;

    PreparedClip* playing = nullptr;
    float clipTime = 0.f;
    std::optional<Entry> waiting;
    // Where the clip's own space is in the world.
    Footing base {};
    Footing root {};
    Vec3 rootVelocity {};

    PoseTransition rootTransition;
    PoseTransition poseTransition;
    FootKeeper feet;
    float footKeeping = 1.f;
    float weightShifting = 1.f;
    WeightTransfer weight;
    bool hasWalked = false;
    Array<std::optional<KeptFoot>, 2> kept;
    Adjustment adjustment = Adjustment::NotYet;
    int adjusting = 0;
    float stoodSeconds = 0.f;
    IdleLife idle;
    LivingGaze gaze;
    HandLife hands;
    HairSwing hair;
    FaceMorphs morphs;

    Stance stance;
    bool hasStance = false;
    CriticalSpring speed;
    CriticalSpring sway;
    Pose pose;
    FaceWeights face;
};
} // namespace EACPModels
