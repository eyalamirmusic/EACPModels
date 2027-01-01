#pragma once

#include "FightBasics.h"
#include "FightClock.h"

#include <functional>

namespace OverclockDemo
{
// Something of one fighter's that meets a place on another at one time. The
// stances bring it near; this brings it all the way.
struct Contact
{
    enum class Kind
    {
        // Knuckles or a sole on the spot.
        Blow,
        // A forearm against a forearm.
        Guard,
        // A hand closed round it.
        Hold
    };

    enum class Part
    {
        LeftHand,
        RightHand,
        LeftFoot,
        RightFoot,
        LeftElbow,
        RightElbow,
        LeftKnee,
        RightKnee
    };

    std::string_view name;
    Kind kind = Kind::Blow;
    int striker = vesper;
    Part part = Part::LeftHand;
    int struck = warden;
    Spot spot = Spot::Face;
    // From the spot, in the world: a blow turned aside goes past.
    Vec3 beside {};

    double time = 0.0;
    double hold = 0.03;
    double comes = 0.16;
    double leaves = 0.2;

    // 0 when it is not happening, 1 while it touches.
    float amountAt(double seconds) const;
};

// Those that are happening, blows first, as guards meet them where they are.
Vector<Contact> contactsAt(double seconds);
const Vector<Contact>& allContacts();

// Where each character is and how they stand at one moment.
struct FightMoment
{
    struct Character
    {
        Placement placement;
        Stance stance;
    };

    std::array<Character, fighterCount> characters;
};

FightMoment fightAt(double seconds);

// A Placement's trail behind hips that have moved this way.
Vec3 clothTrail(const std::function<Vec3(double)>& hips, double time);

// Whether a foot stands on the ground: then it must not slide.
bool isFootPlanted(int fighter, Side side, double seconds);

// For cameras: smooth, and about as high as the hips.
Vec3 bodyAt(int fighter, double seconds);
Vec3 betweenBodiesAt(double seconds);

// What the checks go through.
inline constexpr auto choreographedUntil = loopSeconds;

// When Vesper's kick meets the Warden's crossed arms, and where the circuit
// world spreads from.
inline constexpr auto clashSeconds = 20.0;
Vec3 circuitCentreAt(double seconds);

// A wall someone is thrown into, and when.
struct WallImpact
{
    std::string_view chunkPrefix;
    Vec3 place;
    // Along x, out of the wall.
    float outward = 1.f;
    double seconds = 0.0;
    // The wall behind the thrown one's back gives way only once they drop.
    double freed = 0.42;
};

inline constexpr auto wallImpacts =
    std::array {WallImpact {"ImpactWest_", {-6.f, 4.5f, 0.f}, 1.f, 28.8},
                WallImpact {"ImpactEast_", {6.f, 4.5f, 0.f}, -1.f, 41.0}};

// Where the low and the high stack of crates stand that Vesper runs up, and the
// height of their tops.
inline constexpr auto lowCrates = Vec3 {5.3f, 0.402f, 3.35f};
inline constexpr auto highCrates = Vec3 {5.3f, 0.694f, 2.6f};

// A chunk of an impact patch, by where its middle is on the wall from the point
// of impact.
struct ChunkShift
{
    // Along x, in metres.
    float outward = 0.f;
    // About the wall's level and upright axes, in radians.
    float tilt = 0.f;
    float turn = 0.f;
};

ChunkShift
    chunkShiftAt(const WallImpact& impact, float along, float up, double seconds);
} // namespace OverclockDemo
