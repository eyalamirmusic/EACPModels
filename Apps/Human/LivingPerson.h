#pragma once

#include "HumanSequence.h"

namespace HumanDemo
{
struct LifeLayers
{
    bool breathing = true;
    bool gaze = true;
    bool hands = true;
    bool hair = true;
};

// The person of the stage, who goes through humanSequence() over and over.
class LivingPerson
{
public:
    // The stage is the whole drawn model, the person's nodes its last ones. Takes
    // a while: every clip is analysed.
    LivingPerson(const Model& stage, const Model& moves, int firstNode);

    // A layer that goes on or off fades over the next moments of the loop, and at
    // once when it restarts.
    void setLayers(const LifeLayers& layersToUse);

    // Stops at the exact moment of each cue on the way, so that the frame rate
    // hardly changes where the person walks.
    void advance(float deltaSeconds, const Vec3& cameraEye);
    void restart();

    // Of the whole stage.
    Pose pose() const;

    const HumanPerformer& getPerformer() const { return performer; }
    Shot getShot() const { return shot; }
    float getTime() const { return time; }
    // The last time round, how far from its start the loop ended.
    const std::optional<Footing>& getLoopGap() const { return loopGap; }

private:
    struct LayerFade
    {
        bool LifeLayers::* layer;
        void (HumanPerformer::*setAmount)(float);
        CriticalSpring amount {};
    };

    float secondsToNextEvent() const;
    void startOver();
    void runCues();
    void follow(const Cue& cue);
    void look(const Vec3& cameraEye);
    void fadeLayers(float deltaSeconds);

    HumanPerformer performer;
    LifeLayers layers;
    Array<LayerFade, 4> fades;

    int nextCue = 0;
    float time = 0.f;
    Shot shot = Shot::Body;
    std::string_view clip;
    GazeTarget gaze;
    std::optional<Footing> loopGap;
};
} // namespace HumanDemo
