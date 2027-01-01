#pragma once

#include "Pose.h"

#include <cstdint>
#include <optional>

namespace EACPModels
{
// What of a pose is recorded, by node.
struct RecordedNodes
{
    struct Morph
    {
        int node = -1;
        int weightCount = 0;
    };

    Vector<int> rotations;
    Vector<int> translations;
    Vector<int> scales;
    Vector<Morph> morphs;
};

// A unit quaternion in 48 bits, turned into the same rotation within a hundredth
// of a degree: which component is the greatest, which is left out, and the three
// others in 15 bits each. The identity comes back exactly.
struct PackedRotation
{
    static PackedRotation pack(const Quat& rotation);
    Quat unpack() const;

    bool operator==(const PackedRotation&) const = default;

    Array<std::uint16_t, 3> bits {};
};

// Poses taken down one after another at a steady rate, to play back at any time:
// for what has to be simulated in order. Rotations are packed and all else is
// kept as it is.
class PoseRecording
{
public:
    PoseRecording(const RecordedNodes& nodesToRecord, float framesPerSecond);

    // Makes room at once for that many frames in all.
    void reserve(int frames);

    // The next frame. The pose has all of the recorded nodes.
    void add(const Pose& pose);

    // Changes the recorded nodes only. Between two frames it blends them, and
    // before the first and after the last it holds those. With a loop's length,
    // any time is within the loop, and its last frame leads into the first.
    // Does nothing while there are no frames.
    void playInto(Pose& pose,
                  double seconds,
                  const std::optional<double>& loopSeconds = {}) const;

    int getFrameCount() const { return frameCount; }
    float getFramesPerSecond() const { return rate; }
    double getSecondsOf(int frame) const;
    const RecordedNodes& getNodes() const { return nodes; }

    int getBytesPerFrame() const;
    std::int64_t getBytes() const;

    // Whether both hold the same frames of as many nodes.
    bool hasSameFramesAs(const PoseRecording& other) const;

private:
    struct Neighbours
    {
        int before = 0;
        int after = 0;
        float amount = 0.f;
    };

    Neighbours neighboursAt(double frame) const;
    Neighbours neighboursInLoop(double frame, double loopFrames) const;
    void blendInto(Pose& pose, const Neighbours& between) const;

    RecordedNodes nodes;
    float rate = 60.f;
    int valuesPerFrame = 0;
    int frameCount = 0;
    Vector<PackedRotation> rotations;
    // Translations, scales and weights, frame after frame.
    Vector<float> values;
};
} // namespace EACPModels
