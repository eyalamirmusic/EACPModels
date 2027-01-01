#pragma once

#include "FightCameras.h"
#include "FightMoves.h"

#include <memory>
#include <optional>
#include <string_view>

namespace OverclockDemo
{
// Vesper and the first Warden.
inline constexpr auto rehearserCount = 2;

// What the two do instead of the hand-made fight; that by default.
struct RehearsalPlan
{
    bool isWanted() const { return library != nullptr; }

    std::shared_ptr<const Model> library;
    // The captured fight, rather than the takes below.
    bool isFight = false;
    // Of the library's animations, one for each rehearser.
    Array<int, rehearserCount> takes {};
    TakeSide side = TakeSide::AsPerformed;
};

// From "cmu_135_04,cmu_17_10"; both play the first when there is only one.
// Prints what is wrong and gives none when a take is not in the library.
std::optional<RehearsalPlan> planRehearsal(std::string_view takeNames,
                                           TakeSide side);

// Prints what is wrong and gives none when the takes do not load.
std::optional<RehearsalPlan> planCapturedFight();

// Captured movement for the two, in place of the hand-made fight.
class CapturedPair
{
public:
    virtual ~CapturedPair() = default;

    static bool includes(int fighter) { return fighter < rehearserCount; }

    virtual const BodyFit& fitOf(int fighter) const = 0;
    virtual CapturedMoment momentOf(int fighter, double seconds) const = 0;
    // For cameras: on the ground under the pelvis.
    virtual Vec3 placeOf(int fighter, double seconds) const = 0;
};

// Plays the takes from where the fight has the two at its start, and holds each
// take's last moment. The fight's model outlives it.
class Rehearsal final : public CapturedPair
{
public:
    Rehearsal(const RehearsalPlan& planToPlay,
              const Model& fightModel,
              const Vector<CharacterStart>& characters);

    const BodyFit& fitOf(int fighter) const override
    {
        return rehearsers[fighter].fit;
    }

    CapturedMoment momentOf(int fighter, double seconds) const override;

    Vec3 placeOf(int fighter, double seconds) const override
    {
        return footingOf(fighter, seconds).position;
    }

private:
    struct Rehearser
    {
        MotionTake take;
        BodyFit fit;
        Footing mark {};
        float scale = 1.f;
    };

    Footing footingOf(int fighter, double seconds) const;

    RehearsalPlan plan;
    Vector<Rehearser> rehearsers;
};

// Three quarters on, with both in the picture from head to feet.
CameraShot rehearsalShotAt(const CapturedPair& pair, double seconds);
} // namespace OverclockDemo
