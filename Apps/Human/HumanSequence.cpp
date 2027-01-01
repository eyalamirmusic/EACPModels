#include "HumanSequence.h"

namespace HumanDemo
{
namespace
{
constexpr auto lookAround = GazeTarget {};
constexpr auto lookAtCamera = GazeTarget {.kind = GazeTarget::Kind::Camera};

constexpr GazeTarget lookAt(const Vec3& place)
{
    return {.kind = GazeTarget::Kind::Place, .place = place};
}

PlayOptions playFrom(float seconds)
{
    return {.from = seconds};
}
} // namespace

// Round the studio, always to the left: towards the camera, across to a halt and a
// close-up, then away and back. The third turn is left half way, which brings the
// person round to face the way the loop starts.
//
// HumanPerformer finds by itself where to join each clip. Those moments are written
// down here because the loop closes only if each lap walks the same way, whatever
// the frame rate. Human --report shows by how much it misses.
const Vector<Cue>& humanSequence()
{
    static const auto cues = Vector<Cue> {
        {.at = 0.f,
         .clip = "idle",
         .play = playFrom(1.f),
         .gaze = lookAround,
         .hands = relaxedHand(),
         .shot = Shot::Body},
        {.at = 4.f, .gaze = lookAt({2.6f, 1.3f, 2.f})},
        {.at = 5.6f, .gaze = lookAt({-1.8f, 2.1f, 2.4f})},
        {.at = 7.2f, .gaze = lookAt({0.4f, 0.1f, 1.8f})},
        {.at = 8.6f, .gaze = lookAtCamera},
        {.at = 11.2f, .gaze = lookAround},
        {.at = 12.f, .clip = "walk", .play = playFrom(0.25f)},
        {.at = 15.27f, .clip = "walk_turn_left", .play = playFrom(0.2f)},
        {.at = 20.01f, .clip = "walk", .play = playFrom(0.81f)},
        {.at = 25.21f, .clip = "walk_stop", .play = playFrom(0.32f)},
        {.at = 27.41f, .clip = "idle"},
        {.at = 29.7f, .gaze = lookAt({0.2f, 1.55f, 3.f}), .shot = Shot::Portrait},
        {.at = 30.9f, .gaze = lookAt({1.6f, 1.45f, 2.f})},
        {.at = 32.3f, .gaze = lookAtCamera},
        {.at = 35.6f,
         .gaze = lookAt({0.3f, 1.45f, 3.f}),
         .shot = Shot::ThreeQuarter},
        {.at = 37.1f, .gaze = lookAtCamera},
        {.at = 39.7f, .gaze = lookAt({-1.2f, 1.1f, 2.f})},
        {.at = 40.8f, .gaze = lookAround},
        {.at = 41.7f, .shot = Shot::Body},
        {.at = 42.71f, .clip = "walk_start_left"},
        {.at = 45.73f, .clip = "walk", .play = playFrom(0.57f)},
        {.at = 50.49f, .clip = "walk_turn_left", .play = playFrom(1.28f)},
        {.at = 54.68f, .clip = "walk", .play = playFrom(1.33f)},
        {.at = 56.31f, .clip = "walk_turn_left", .play = playFrom(0.24f)},
        {.at = 59.03f, .clip = "walk_stop", .play = playFrom(1.28f)},
        {.at = 61.23f, .clip = "idle"},
        {.at = 62.7f, .gaze = lookAtCamera},
        {.at = 64.2f, .shot = Shot::ThreeQuarter},
    };

    return cues;
}

float sequenceSeconds()
{
    return 67.2f;
}

Footing startingPlace()
{
    return {.position = {-3.35f, 0.f, -0.75f}};
}
} // namespace HumanDemo
