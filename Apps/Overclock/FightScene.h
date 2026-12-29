#pragma once

#include "FightLook.h"
#include "GroupMoves.h"

#include <optional>
#include <string>

namespace OverclockDemo
{
struct CharacterStart
{
    int firstNode = 0;
    std::string_view rigName;
};

// The street and everyone in it as one model.
struct FightModel
{
    Model model;
    // Vesper, then the Wardens.
    Vector<CharacterStart> characters {};
};

// The Wardens share one set of meshes, textures and materials but for the sash.
FightModel assembleFight(Model street,
                         Model vesperModel,
                         Model wardenModel,
                         Model batonModel);

// A part of a body, near enough, to see what comes too close to it.
struct BodyCapsule
{
    std::string_view name;
    Vec3 from;
    Vec3 to;
    float radius = 0.1f;
};

// Poses everyone, and the wall they break, as the loop has them. The model
// outlives it.
class FightPoser
{
public:
    explicit FightPoser(const Model& modelToPose,
                        const Vector<CharacterStart>& characters);

    Pose poseAt(double seconds) const;

    // How far a contact is from touching at its time, in metres.
    float missOf(const Contact& contact) const;

    // The contacts' misses and how far planted feet slide, to read.
    std::string describeMoves() const;

    Vector<BodyCapsule> capsulesOf(Pose& pose, int fighter) const;

    // In the air; none while it is held or gone.
    std::optional<Vec3> flyingShardAt(int shard, double seconds) const;
    Vector<Blocks::ParticleField> shardGlowAt(double seconds) const;

private:
    struct WallChunk
    {
        int node = -1;
        TRS seated;
        const WallImpact* impact = nullptr;
    };

    // Finds how far each striker's hips must go for the contact to touch.
    void solveLunges();
    void lungeInto(FightMoment& moment, double seconds) const;
    void meet(Pose& pose, const Contact& contact, float amount) const;
    // Moves forearms out of the other's limbs, but for hands that hold on.
    void partForearms(Pose& pose, double seconds) const;
    Vec3 meetingPlace(Pose& pose, const Contact& contact) const;
    static Vec3 jointAt(Pose& pose, const Fighter& striker, Contact::Part part);
    void breakWall(Pose& pose, double seconds) const;
    void solveThrows();
    void carryBatons(Pose& pose, const FightMoment& moment, double seconds) const;
    void carryShards(Pose& pose, double seconds) const;
    Vec3 shardOnItsWay(int shard, double time) const;
    void solveFragments();
    void carryFragments(Pose& pose, double seconds) const;

    const Model& model;
    Pose rest;
    Vector<Fighter> fighters;
    Vector<WallChunk> chunks;
    // In the striker's space, for each of allContacts().
    Vector<Vec3> lunges;

    struct ThrownPath
    {
        Vec3 from;
        Vec3 through;
    };

    std::array<int, batonBearers.size()> batonNodes {};
    std::array<int, shardThrows.size()> shardNodes {};
    // One for each of shardThrows.
    Vector<ThrownPath> thrownPaths;

    std::array<int, fragmentCount> fragmentNodes {};
    std::array<int, stackedCrates> crateNodes {};
    // For each of falls.
    std::array<std::array<Vec3, fragmentCount>, falls.size()> fragmentStarts {};
};

// Which bodies come too close to each other, to the camera and to the shards.
std::string describeClearances(const FightPoser& poser);

// The dust the wall gives off when it breaks; none at other times.
Vector<Blocks::ParticleField> wallDustAt(double seconds);

// The model on the GPU, with everyone posed.
class FightScene
{
public:
    FightScene(FightModel loaded, OverclockQuality quality);

    void showAt(double seconds);

    const GpuModel& getGpuModel() const { return shown.getGpuModel(); }
    ModelDeformation deformation() const { return shown.deformation(); }

    Vector<Blocks::ParticleField> shardGlowAt(double seconds) const
    {
        return poser.shardGlowAt(seconds);
    }

private:
    AnimatedModel shown;
    FightPoser poser;
    Vector<PunctualLight> street;
    bool streetIsLit = true;
};
} // namespace OverclockDemo
