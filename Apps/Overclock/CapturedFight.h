#pragma once

#include "FightScript.h"

namespace OverclockDemo
{
// How a contact comes out once both bodies are corrected for it.
struct ContactResult
{
    // Between the striking point and what it is to touch.
    float miss = 0.f;
    // How far the correction moved the blow and, for a blocked one, the guard,
    // from where the takes have them.
    float blowMoved = 0.f;
    float guardMoved = 0.f;
    // Of the blow's way, upward.
    float blowRaised = 0.f;
    // Of the striking arm or leg: 1 when it is straight.
    float extension = 0.f;
    // For a blocked one, from the knuckles to the middle of the head, at the
    // nearest from when the blow sets out until it is back.
    float fistFromHead = 0.f;
    bool isCapped = false;
};

// The fight in captured movement. Both fighters' feet hold the ground, their
// blows and guards meet, and they watch each other. Once the script is over they
// stay in their last stance. The fight's model outlives it.
class CapturedFight final : public CapturedPair
{
public:
    CapturedFight(std::shared_ptr<const Model> takeLibrary,
                  const Model& fightModel,
                  const Vector<CharacterStart>& characters);

    const BodyFit& fitOf(int fighter) const override
    {
        return script.performanceOf(fighter).getFit();
    }

    CapturedMoment momentOf(int fighter, double seconds) const override;
    Vec3 placeOf(int fighter, double seconds) const override;

    StagedMoment stagedAt(int fighter, float time) const;
    Vec3 placeAt(int fighter, float time, const BodyPoint& point) const;

    const FightScript& getScript() const { return script; }
    const Vector<CapturedContact>& getContacts() const { return contacts; }
    ContactResult resultOf(int contact) const;

    // What is wrong with the choreography, a line for each; none when it is fine.
    std::string findFaults() const;
    // The phrases, the contacts and the feet, to read.
    std::string describe() const;

private:
    struct AimOfContact
    {
        int contact = 0;
        StrikeAim aim {};
    };

    struct Meeting
    {
        Vec3 blow {};
        Vec3 guard {};
    };

    void partContactsOfOneLimb();
    void chooseWhereArmsMeet();
    void aimContacts();
    Meeting meetingOf(const CapturedContact& contact) const;
    Vec3 heldPlaceAt(int fighter, float time, const BodyPoint& point) const;
    Vec3 worldPlace(int fighter,
                    const BodyMoment& moment,
                    const BodyPoint& point) const;
    float fistsAt(int fighter, float time) const;
    struct FootDrift
    {
        float furthest = 0.f;
        // Seconds that either foot stood.
        float standing = 0.f;
    };

    FootDrift driftOf(int fighter) const;

    std::shared_ptr<const Model> library;
    FightScript script;
    Vector<CapturedContact> contacts;
    Vector<HeldFeet> held;
    Array<Vector<AimOfContact>, rehearserCount> aims;
};
} // namespace OverclockDemo
