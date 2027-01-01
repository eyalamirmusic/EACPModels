#pragma once

#include "FightHits.h"

namespace OverclockDemo
{
// Performs the captured fight once, in even steps, with a ragdoll for each of the
// two in a world that has the street, and records it to show any moment of it.
// The model and the fight outlive it.
class FightStage
{
public:
    // The surroundings are everyone and everything else as they are to stay,
    // with the two at rest.
    FightStage(const Model& modelToPose,
               const Vector<CharacterStart>& characters,
               const Vector<Fighter>& everyone,
               const CapturedFight& fightToPerform,
               const Pose& surroundingsToUse);

    FightStage(const FightStage&) = delete;
    FightStage& operator=(const FightStage&) = delete;

    // Goes on performing until that share of the fight is done. Shares count
    // from 0 and are performed in order.
    void performShare(int share, int shares);

    // As choreographed, before physics has its say.
    Pose stagedPoseAt(double seconds) const;

    // As performed so far, with the last moment held after it.
    Pose performedPoseAt(double seconds) const;

    const PoseRecording& getRecording() const { return recording; }
    // Of the contacts performed so far, in order of time.
    const Vector<Impact>& getImpacts() const { return impacts; }
    const CapturedFight& getFight() const { return fight; }
    // Those of a fighter that are recorded.
    const Vector<int>& getNodesOf(int fighter) const
    {
        return performers[fighter].nodes;
    }

    const Model& getModel() const { return model; }
    double getMillisecondsSpent() const { return millisecondsSpent; }

private:
    void buildStreet();
    Vector<FightingBody> castPerformers(const Vector<CharacterStart>& characters);
    PoseRecording blankRecording() const;
    void step();
    void takeContactsUntil(double now);
    void record(Pose pose);

    const Model& model;
    const CapturedFight& fight;
    // The two, by their places in the cast.
    Vector<Fighter> fighters;
    Pose surroundings;
    int frames = 1;
    Physics::World world;
    Vector<FightingBody> performers;
    HitSettings hitSettings {};
    Vector<Impact> impacts;
    PoseRecording recording;
    double millisecondsSpent = 0.0;
};
} // namespace OverclockDemo
