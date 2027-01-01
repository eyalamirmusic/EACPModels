#include "GltfInternal.h"

namespace EACPModels::Detail
{
namespace
{
Interpolation interpolationOf(cgltf_interpolation_type type)
{
    switch (type)
    {
        case cgltf_interpolation_type_step:
            return Interpolation::Step;
        case cgltf_interpolation_type_cubic_spline:
            return Interpolation::CubicSpline;
        default:
            return Interpolation::Linear;
    }
}

Vector<float> unpackFloats(const cgltf_accessor& accessor)
{
    auto values = Vector<float> {};
    values.resize(
        static_cast<int>(cgltf_accessor_unpack_floats(&accessor, nullptr, 0)));
    cgltf_accessor_unpack_floats(&accessor, values.data(), values.getSize());
    return values;
}

bool increasing(const Vector<float>& times)
{
    for (int i = 1; i < times.size(); ++i)
    {
        if (!(times[i] >= times[i - 1]))
            return false;
    }
    return true;
}

std::string importSampler(const cgltf_animation_sampler& source,
                          AnimationSampler& sampler)
{
    const auto* input = source.input;
    const auto* output = source.output;
    if (!input || !output || input->type != cgltf_type_scalar || !input->count)
        return "Invalid animation sampler";

    sampler.interpolation = interpolationOf(source.interpolation);
    auto partsPerKey = sampler.interpolation == Interpolation::CubicSpline ? 3 : 1;
    auto keys = input->count * partsPerKey;
    if (output->count % keys != 0)
        return "Animation output does not match its keyframes";

    auto width = cgltf_num_components(output->type);
    sampler.components = static_cast<int>(
        output->type == cgltf_type_scalar ? output->count / keys : width);
    if (output->type != cgltf_type_scalar && output->count != keys)
        return "Animation output does not match its keyframes";

    sampler.times = unpackFloats(*input);
    sampler.values = unpackFloats(*output);
    if (!increasing(sampler.times))
        return "Animation keyframe times are not increasing";
    return {};
}

bool pathOf(cgltf_animation_path_type type, AnimationPath& path)
{
    switch (type)
    {
        case cgltf_animation_path_type_translation:
            path = AnimationPath::Translation;
            return true;
        case cgltf_animation_path_type_rotation:
            path = AnimationPath::Rotation;
            return true;
        case cgltf_animation_path_type_scale:
            path = AnimationPath::Scale;
            return true;
        case cgltf_animation_path_type_weights:
            path = AnimationPath::Weights;
            return true;
        default:
            return false;
    }
}

bool componentsMatch(AnimationPath path, int components)
{
    if (path == AnimationPath::Rotation)
        return components == 4;
    if (path == AnimationPath::Weights)
        return components > 0;
    return components == 3;
}
} // namespace

std::string importAnimations(const cgltf_data& data, Model& model)
{
    for (const auto& source: Span(data.animations, data.animations_count))
    {
        auto& animation = model.animations.emplace_back();
        if (source.name)
            animation.name = source.name;
        animation.extras = readExtras(data, source.extras);
        for (const auto& input: Span(source.samplers, source.samplers_count))
        {
            auto& sampler = animation.samplers.emplace_back();
            if (auto error = importSampler(input, sampler); !error.empty())
                return error;
        }
        for (const auto& input: Span(source.channels, source.channels_count))
        {
            auto path = AnimationPath::Translation;
            if (!input.target_node || !pathOf(input.target_path, path))
                continue;
            auto& channel = animation.channels.emplace_back();
            channel.samplerIndex = indexOf(input.sampler, source.samplers);
            channel.nodeIndex = indexOf(input.target_node, data.nodes);
            channel.path = path;
            if (channel.samplerIndex < 0
                || !componentsMatch(
                    path, animation.samplers[channel.samplerIndex].components))
                return "Animation channel does not match its sampler";
        }
    }
    return {};
}
} // namespace EACPModels::Detail
