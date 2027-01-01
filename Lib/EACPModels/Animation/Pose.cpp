#include "Pose.h"

#include "Sampler.h"

#include <algorithm>

namespace EACPModels
{
namespace
{
Vector<float> restWeights(const Model& model, const Node& node)
{
    if (!node.weights.empty())
        return node.weights;

    if (node.meshIndex >= 0 && node.meshIndex < model.meshes.size())
        return model.meshes[node.meshIndex].weights;

    return {};
}

void applyChannel(Pose& pose,
                  const AnimationChannel& channel,
                  const AnimationSampler& sampler,
                  float time)
{
    auto& local = pose.locals[channel.nodeIndex];

    switch (channel.path)
    {
        case AnimationPath::Translation:
            local.translation = sampleVec3(sampler, time);
            break;
        case AnimationPath::Rotation:
            local.rotation = sampleRotation(sampler, time);
            break;
        case AnimationPath::Scale:
            local.scale = sampleVec3(sampler, time);
            break;
        case AnimationPath::Weights:
            pose.weights[channel.nodeIndex] = sampleComponents(sampler, time);
            break;
    }
}

Vector<float>
    blendWeights(const Vector<float>& from, const Vector<float>& to, float amount)
{
    auto count = std::max(from.size(), to.size());
    auto valueAt = [](const Vector<float>& values, int index)
    { return index < values.size() ? values[index] : 0.f; };

    auto result = Vector<float> {};
    result.resize(count, 0.f);

    for (int i = 0; i < count; ++i)
    {
        auto start = valueAt(from, i);
        result[i] = start + (valueAt(to, i) - start) * amount;
    }

    return result;
}

TRS blendTransforms(const TRS& from, const TRS& to, float amount)
{
    return {lerp(from.translation, to.translation, amount),
            normalize(slerp(from.rotation, to.rotation, amount)),
            lerp(from.scale, to.scale, amount)};
}
} // namespace

Pose restPose(const Model& model)
{
    auto pose = Pose {};
    pose.locals.reserve(model.nodes.size());
    pose.weights.reserve(model.nodes.size());

    for (const auto& node: model.nodes)
    {
        pose.locals.add(node.local);
        pose.weights.add(restWeights(model, node));
    }

    return pose;
}

void applyAnimation(Pose& pose, const Animation& animation, float time)
{
    applyChannels(pose, animation, animation.channels, time);
}

void applyChannels(Pose& pose,
                   const Animation& animation,
                   const Vector<AnimationChannel>& channels,
                   float time)
{
    for (const auto& channel: channels)
    {
        if (channel.nodeIndex < 0 || channel.nodeIndex >= pose.locals.size()
            || channel.nodeIndex >= pose.weights.size() || channel.samplerIndex < 0
            || channel.samplerIndex >= animation.samplers.size())
        {
            continue;
        }

        applyChannel(pose, channel, animation.samplers[channel.samplerIndex], time);
    }
}

Pose animatedPose(const Model& model, const Animation& animation, float time)
{
    auto pose = restPose(model);
    applyAnimation(pose, animation, time);
    return pose;
}

Pose blendPoses(const Pose& from, const Pose& to, float amount)
{
    auto result = to;
    auto locals = std::min(from.locals.size(), to.locals.size());
    auto weights = std::min(from.weights.size(), to.weights.size());

    for (int i = 0; i < locals; ++i)
        result.locals[i] = blendTransforms(from.locals[i], to.locals[i], amount);

    for (int i = 0; i < weights; ++i)
        result.weights[i] = blendWeights(from.weights[i], to.weights[i], amount);

    return result;
}

Pose crossfadedPose(const Model& model,
                    const Animation& from,
                    float fromTime,
                    const Animation& to,
                    float toTime,
                    float amount)
{
    return blendPoses(animatedPose(model, from, fromTime),
                      animatedPose(model, to, toTime),
                      amount);
}
} // namespace EACPModels
