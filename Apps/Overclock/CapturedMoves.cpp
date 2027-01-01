#include "FightScript.h"

namespace OverclockDemo
{
void writeOpeningExchange(FightScript& script)
{
    using enum BodyLimb;
    using enum BlowTarget;
    using enum BlowOutcome;
    using enum TakeSide;

    script.stand("Vesper waits",
                 vesper,
                 {.take = "cmu_13_17", .from = 6.1f, .to = 8.5f},
                 0.f,
                 Vec3 {0.f, 0.f, 1.f});
    script.stand("The Warden waits",
                 warden,
                 {.take = "cmu_15_13", .from = 50.1f, .to = 51.65f},
                 0.f,
                 Vec3 {0.f, 0.f, -1.f});

    script.defend("Vesper blocks",
                  vesper,
                  {.take = "cmu_144_07", .to = 3.6f, .closes = 0.06f},
                  {{.limb = LeftHand, .contact = 2.85f, .parry = 0.14f}},
                  2.45f);
    script.attack(
        "The Warden steps in",
        warden,
        {.take = "cmu_113_13", .from = 4.15f, .to = 5.75f},
        {{.limb = RightHand, .contact = 5.35f, .target = Chin, .outcome = Blocked}},
        2.45f);

    script.defend(
        "The Warden covers",
        warden,
        {.take = "cmu_14_01", .to = 44.2f, .side = Mirrored, .closes = -0.16f},
        {{.limb = LeftHand, .contact = 43.3f},
         {.limb = RightHand, .contact = 43.56f}},
        2.8f);
    script.attack(
        "Vesper answers",
        vesper,
        {.take = "cmu_14_01", .to = 10.8f},
        {{.limb = RightHand, .contact = 8.02f, .target = Chin, .outcome = Blocked},
         {.limb = LeftHand, .contact = 8.28f, .target = Chin, .outcome = Blocked},
         {.limb = RightHand, .contact = 8.62f, .target = Chest}},
        2.8f);
    script.stand(
        "The Warden gives ground",
        warden,
        {.take = "cmu_14_01", .from = 41.55f, .to = 42.75f, .side = Mirrored},
        3.46f);
    script.stand("The Warden is on guard again",
                 warden,
                 {.take = "cmu_15_13", .from = 50.2f, .to = 51.65f},
                 4.4f);
}
} // namespace OverclockDemo
