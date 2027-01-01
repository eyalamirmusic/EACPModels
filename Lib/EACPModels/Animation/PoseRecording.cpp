#include "PoseRecording.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels
{
namespace
{
constexpr auto packedSteps = 16383.f;
constexpr auto packedBits = 0x7fff;
// No component but the greatest is beyond the root of a half.
constexpr auto packedScale = packedSteps * std::numbers::sqrt2_v<float>;

std::uint16_t packComponent(float value)
{
    auto steps = std::clamp(value * packedScale, -packedSteps, packedSteps);
    return static_cast<std::uint16_t>(std::lround(steps + packedSteps));
}

float unpackComponent(std::uint16_t bits)
{
    return (static_cast<float>(bits & packedBits) - packedSteps) / packedScale;
}

void addComponents(Vector<float>& values, const Vec3& vector)
{
    values.add(vector.x);
    values.add(vector.y);
    values.add(vector.z);
}

Vec3 componentsAt(const float* values)
{
    return {values[0], values[1], values[2]};
}
} // namespace

PackedRotation PackedRotation::pack(const Quat& rotation)
{
    auto unit = normalize(rotation);
    auto parts = Array<float, 4> {unit.x, unit.y, unit.z, unit.w};
    auto greatest = 3;

    for (int i = 0; i < 3; ++i)
    {
        if (std::abs(parts[i]) > std::abs(parts[greatest]))
            greatest = i;
    }

    auto sign = parts[greatest] < 0.f ? -1.f : 1.f;
    auto packed = PackedRotation {};
    auto place = 0;

    for (int i = 0; i < 4; ++i)
    {
        if (i != greatest)
            packed.bits[place++] = packComponent(parts[i] * sign);
    }

    packed.bits[0] |= static_cast<std::uint16_t>((greatest & 1) << 15);
    packed.bits[1] |= static_cast<std::uint16_t>((greatest >> 1) << 15);
    return packed;
}

Quat PackedRotation::unpack() const
{
    auto greatest = (bits[0] >> 15) | ((bits[1] >> 15) << 1);
    auto parts = Array<float, 4> {};
    auto squares = 0.f;
    auto place = 0;

    for (int i = 0; i < 4; ++i)
    {
        if (i == greatest)
            continue;

        parts[i] = unpackComponent(bits[place++]);
        squares += parts[i] * parts[i];
    }

    parts[greatest] = std::sqrt(std::max(1.f - squares, 0.f));
    return {parts[0], parts[1], parts[2], parts[3]};
}

PoseRecording::PoseRecording(const RecordedNodes& nodesToRecord,
                             float framesPerSecond)
    : nodes(nodesToRecord)
    , rate(framesPerSecond)
    , valuesPerFrame(3 * (nodes.translations.size() + nodes.scales.size()))
{
    for (const auto& morph: nodes.morphs)
        valuesPerFrame += morph.weightCount;
}

void PoseRecording::reserve(int frames)
{
    rotations.reserve(frames * nodes.rotations.size());
    values.reserve(frames * valuesPerFrame);
}

void PoseRecording::add(const Pose& pose)
{
    for (auto node: nodes.rotations)
        rotations.add(PackedRotation::pack(pose.locals[node].rotation));

    for (auto node: nodes.translations)
        addComponents(values, pose.locals[node].translation);

    for (auto node: nodes.scales)
        addComponents(values, pose.locals[node].scale);

    for (const auto& morph: nodes.morphs)
    {
        const auto& weights = pose.weights[morph.node];

        for (int i = 0; i < morph.weightCount; ++i)
            values.add(i < weights.size() ? weights[i] : 0.f);
    }

    ++frameCount;
}

double PoseRecording::getSecondsOf(int frame) const
{
    return static_cast<double>(frame) / static_cast<double>(rate);
}

int PoseRecording::getBytesPerFrame() const
{
    return nodes.rotations.size() * static_cast<int>(sizeof(PackedRotation))
           + valuesPerFrame * static_cast<int>(sizeof(float));
}

std::int64_t PoseRecording::getBytes() const
{
    return static_cast<std::int64_t>(frameCount) * getBytesPerFrame();
}

bool PoseRecording::hasSameFramesAs(const PoseRecording& other) const
{
    return frameCount == other.frameCount && rotations == other.rotations
           && values == other.values;
}

PoseRecording::Neighbours PoseRecording::neighboursAt(double frame) const
{
    auto last = frameCount - 1;
    auto held = std::clamp(frame, 0.0, static_cast<double>(last));
    auto before = static_cast<int>(held);
    return {.before = before,
            .after = std::min(before + 1, last),
            .amount = static_cast<float>(held - before)};
}

PoseRecording::Neighbours PoseRecording::neighboursInLoop(double frame,
                                                          double loopFrames) const
{
    constexpr auto rounding = 1e-6;

    auto within = std::fmod(frame, loopFrames);

    if (within < 0.0)
        within += loopFrames;

    auto used = static_cast<int>(std::ceil(loopFrames - rounding));
    auto last = std::clamp(used, 1, frameCount) - 1;

    if (within < last)
        return neighboursAt(within);

    auto leaves = std::max(static_cast<double>(last), loopFrames - 1.0);
    auto into = (within - leaves) / (loopFrames - leaves);
    return {.before = last,
            .after = 0,
            .amount = static_cast<float>(std::clamp(into, 0.0, 1.0))};
}

void PoseRecording::playInto(Pose& pose,
                             double seconds,
                             const std::optional<double>& loopSeconds) const
{
    if (frameCount == 0)
        return;

    auto frame = seconds * static_cast<double>(rate);
    auto loopFrames = loopSeconds.value_or(0.0) * static_cast<double>(rate);
    blendInto(pose,
              loopFrames > 0.0 ? neighboursInLoop(frame, loopFrames)
                               : neighboursAt(frame));
}

void PoseRecording::blendInto(Pose& pose, const Neighbours& between) const
{
    auto turns = nodes.rotations.size();

    for (int i = 0; i < turns; ++i)
    {
        auto from = rotations[between.before * turns + i].unpack();
        auto to = rotations[between.after * turns + i].unpack();
        pose.locals[nodes.rotations[i]].rotation =
            normalize(slerp(from, to, between.amount));
    }

    const auto* from = values.data() + between.before * valuesPerFrame;
    const auto* to = values.data() + between.after * valuesPerFrame;

    auto takeVector = [&]
    {
        auto vector = lerp(componentsAt(from), componentsAt(to), between.amount);
        from += 3;
        to += 3;
        return vector;
    };

    for (auto node: nodes.translations)
        pose.locals[node].translation = takeVector();

    for (auto node: nodes.scales)
        pose.locals[node].scale = takeVector();

    for (const auto& morph: nodes.morphs)
    {
        auto& weights = pose.weights[morph.node];
        weights.resize(morph.weightCount, 0.f);

        for (auto& weight: weights)
            weight = std::lerp(*from++, *to++, between.amount);
    }
}
} // namespace EACPModels
