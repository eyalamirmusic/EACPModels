#pragma once

#include "Rehearsal.h"

#include <string>

namespace OverclockDemo
{
// From the wrist of either fighter to what a fist hits with, in metres: the blows
// were set up with it.
inline constexpr auto fistReach = 0.08f;

// A stretch of a take, in seconds of the take.
struct MoveStretch
{
    std::string_view take;
    // Left out, a move sets out shortly before its first strike or guard and ends
    // shortly after its last one.
    std::optional<float> from {};
    std::optional<float> to {};
    TakeSide side = TakeSide::AsPerformed;
    float pace = 1.f;
    float fade = 0.25f;
    // How far a stance or a guard shifts toward the other as it fades in, in
    // metres, or away below 0; an attack goes where it has to.
    float closes = 0.f;
};

enum class BlowTarget
{
    Head,
    Chin,
    Chest,
    Belly
};

enum class BlowOutcome
{
    Blocked,
    Landed,
    Missed
};

// A strike of a take. The limb is the fighter's own, however the take is turned.
struct Blow
{
    BodyLimb limb = BodyLimb::RightHand;
    // Seconds of the take, as in the catalogue.
    float contact = 0.f;
    BlowTarget target = BlowTarget::Chin;
    BlowOutcome outcome = BlowOutcome::Landed;
    // For what it does to who it lands on: 1 for a good punch.
    float strength = 1.f;
    // How far beyond the target it would go, in metres, or short of it below 0;
    // for one that is blocked or misses.
    float past = 0.f;
};

// An arm that meets a blow, at any moment of a take.
struct Guard
{
    BodyLimb limb = BodyLimb::LeftHand;
    float contact = 0.f;
    // How far it pushes the blow aside.
    float parry = 0.08f;
};

// A point of a fighter's body and the movement that brings it to a contact.
struct ContactSide
{
    int fighter = vesper;
    int phrase = 0;
    BodyPoint point {};
    // In seconds of the fight.
    LimbStrike strike {};
};

struct CapturedContact
{
    std::string_view beat;
    float time = 0.f;
    BlowOutcome outcome = BlowOutcome::Landed;
    float strength = 1.f;
    ContactSide striker {};
    // For a blow that is not blocked the strike is empty.
    ContactSide receiver {};
    float parry = 0.f;
};

enum class StepWay
{
    In,
    Out,
    Left,
    Right
};

// Two fighters' phrases and what passes between them, written beat by beat in
// order of time. Someone's move reads where the other is, so what a blow is aimed
// at has to be there before it: first the guard or the stance, then the attack.
class FightScript
{
public:
    // Keeps the library and the model, which outlive it.
    FightScript(const Model& takeLibrary,
                const Model& fightModel,
                const Vector<CharacterStart>& characters);

    // Stands in a stretch from start on, turned so that the face is toward the
    // other: on the mark, or where they are.
    void stand(std::string_view beat,
               int fighter,
               const MoveStretch& stretch,
               float start,
               const std::optional<Vec3>& mark = {});

    // The same with the stretch turned so that it leads that way.
    void step(std::string_view beat,
              int fighter,
              const MoveStretch& stretch,
              float start,
              StepWay way);

    // Brings the first guard up at that time, and the others as the take has
    // them, facing the other from where they are.
    void defend(std::string_view beat,
                int fighter,
                const MoveStretch& stretch,
                const Vector<Guard>& guards,
                float time);

    // Makes the first blow at that time, and the others as the take has them,
    // from where the last one that lands reaches its target; the last of all if
    // none does. A blocked one is met by the guard of the other at its time.
    void attack(std::string_view beat,
                int fighter,
                const MoveStretch& stretch,
                const Vector<Blow>& blows,
                float time);

    const Performance& performanceOf(int fighter) const;
    std::string_view beatOf(int fighter, int phrase) const;
    // Of the take that the phrase plays.
    std::string_view takeOf(int fighter, int phrase) const;
    const Vector<CapturedContact>& getContacts() const { return contacts; }
    float getEnd() const;

    // What could not be done as written, a line for each.
    const std::string& getFaults() const { return faults; }

private:
    struct NamedTake
    {
        std::string name;
        MotionTake take;
        TakeAnalysis analysis;
        TakeAnalysis mirroredAnalysis;
    };

    struct Performer
    {
        Performer(const BodyFit& fitToUse, float scale)
            : fit(fitToUse)
            , performance(fit, scale)
        {
        }

        BodyFit fit;
        Performance performance;
        Vector<std::string_view> beats {};
        Vector<const NamedTake*> takes {};
    };

    struct ReadyGuard
    {
        ContactSide side {};
        float time = 0.f;
        float parry = 0.f;
        bool isUsed = false;
    };

    const NamedTake* takeNamed(std::string_view beat, std::string_view name);
    TakePhrase phraseOf(const NamedTake& take,
                        const MoveStretch& stretch,
                        const LimbStrike& first,
                        const LimbStrike& last,
                        float time) const;
    Vec3 pelvisAt(int fighter, float time) const;
    // The pelvis, that much nearer to the other one's.
    Vec3 shiftedIn(int fighter, float time, float closes) const;
    int add(std::string_view beat,
            int fighter,
            const NamedTake& take,
            const TakePhrase& phrase);
    void fail(std::string_view beat, const std::string& reason);

    const Model& library;
    Vector<OwningPointer<NamedTake>> takes;
    Vector<OwningPointer<Performer>> performers;
    Vector<ReadyGuard> guards;
    Vector<CapturedContact> contacts;
    std::string faults;
};

BodyPoint pointOf(BlowTarget target);
std::string_view nameOf(BlowTarget target);

// The first five seconds: they face each other, the Warden's punch is blocked and
// Vesper answers.
void writeOpeningExchange(FightScript& script);
} // namespace OverclockDemo
