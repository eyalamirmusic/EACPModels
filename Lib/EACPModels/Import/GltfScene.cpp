#include "../Scene/SceneBuilding.h"
#include "../Scene/SceneTraversal.h"
#include "AccessorReading.h"

#include <algorithm>
#include <limits>
#include <string_view>

namespace EACPModels::Detail
{
namespace
{
float positiveOr(const Extras& extras, std::string_view key, float fallback)
{
    auto value = extras.getNumber(key);
    return value && *value > 0.0 ? static_cast<float>(*value) : fallback;
}

void readAreaLightExtras(const Extras& extras, Light& light)
{
    light.size = positiveOr(extras, AreaLightProperties::size, 0.f);

    if (light.type == LightType::Directional)
        return;

    auto width = positiveOr(extras, AreaLightProperties::width, 0.f);
    auto height = positiveOr(extras, AreaLightProperties::height, 0.f);

    if (width > 0.f && height > 0.f)
    {
        light.type = LightType::Rect;
        light.width = width;
        light.height = height;
    }
}

bool hasValidInstanceFormat(std::string_view name, const cgltf_accessor& data)
{
    if (name == "ROTATION")
        return data.type == cgltf_type_vec4 && isFloatOrSignedNormalized(data);
    return data.type == cgltf_type_vec3 && isFloatOrSmallInteger(data);
}

bool readInstanceAttribute(std::string_view name,
                           const cgltf_accessor& data,
                           Vector<TRS>& instances)
{
    if (!hasValidInstanceFormat(name, data))
        return false;
    if (name == "TRANSLATION")
        return readAttribute(&data,
                             cgltf_type_vec3,
                             [&](auto i, Vec4 v)
                             { instances[i].translation = v.xyz(); });
    if (name == "SCALE")
        return readAttribute(&data,
                             cgltf_type_vec3,
                             [&](auto i, Vec4 v) { instances[i].scale = v.xyz(); });
    return readAttribute(
        &data,
        cgltf_type_vec4,
        [&](auto i, Vec4 v)
        { instances[i].rotation = normalize(Quat {v.x, v.y, v.z, v.w}); });
}

bool isTransformAttribute(std::string_view name)
{
    return name == "TRANSLATION" || name == "ROTATION" || name == "SCALE";
}

std::string readInstances(const cgltf_node& source, Node& node, Model& model)
{
    if (!source.has_mesh_gpu_instancing)
        return {};
    const auto& instancing = source.mesh_gpu_instancing;
    auto attributes = Span(instancing.attributes, instancing.attributes_count);
    if (attributes.empty() || !attributes[0].data)
        return "Invalid EXT_mesh_gpu_instancing attributes";
    auto count = attributes[0].data->count;
    if (!count || count > static_cast<cgltf_size>(std::numeric_limits<int>::max()))
        return "Invalid EXT_mesh_gpu_instancing instance count";
    node.instances.resize(static_cast<int>(count));
    for (const auto& attribute: attributes)
    {
        auto name = std::string_view(attribute.name ? attribute.name : "");
        if (!attribute.data || attribute.data->count != count)
            return "Invalid EXT_mesh_gpu_instancing attributes";
        if (!isTransformAttribute(name))
        {
            auto warning = "Ignored instance attribute: " + std::string(name);
            if (std::find(model.warnings.begin(), model.warnings.end(), warning)
                == model.warnings.end())
                model.warnings.add(std::move(warning));
            continue;
        }
        if (!readInstanceAttribute(name, *attribute.data, node.instances))
            return "Invalid EXT_mesh_gpu_instancing " + std::string(name);
    }
    return {};
}

Vec3 vector3(const float* v)
{
    return {v[0], v[1], v[2]};
}

TRS localTransform(const cgltf_node& node)
{
    if (node.has_matrix)
    {
        auto matrix = Mat4 {};
        std::copy_n(node.matrix, 16, matrix.values.begin());
        return matrix.decompose();
    }
    auto q = node.rotation;
    return {
        vector3(node.translation), {q[0], q[1], q[2], q[3]}, vector3(node.scale)};
}

} // namespace

std::string importScene(const cgltf_data& data, Model& model)
{
    for (const auto& source: Span(data.cameras, data.cameras_count))
    {
        auto& camera = model.cameras.emplace_back();
        if (source.name)
            camera.name = source.name;
        if (source.type == cgltf_camera_type_perspective)
        {
            const auto& p = source.data.perspective;
            auto projection = Perspective {};
            projection.verticalFov = p.yfov;
            projection.nearPlane = p.znear;
            if (p.has_zfar)
                projection.farPlane = p.zfar;
            if (p.has_aspect_ratio)
                projection.aspectRatio = p.aspect_ratio;
            camera.projection = projection;
        }
        else if (source.type == cgltf_camera_type_orthographic)
        {
            const auto& o = source.data.orthographic;
            camera.projection = Orthographic {o.xmag, o.ymag, o.znear, o.zfar};
        }
        else
            return "Invalid camera projection";
    }
    for (const auto& source: Span(data.lights, data.lights_count))
    {
        auto& light = model.lights.emplace_back();
        if (source.name)
            light.name = source.name;
        light.colour = vector3(source.color);
        light.intensity = source.intensity;
        if (source.range > 0)
            light.range = source.range;
        if (source.type == cgltf_light_type_directional)
            light.type = LightType::Directional;
        else if (source.type == cgltf_light_type_spot)
        {
            light.type = LightType::Spot;
            light.innerConeAngle = source.spot_inner_cone_angle;
            light.outerConeAngle = source.spot_outer_cone_angle;
        }
        else if (source.type != cgltf_light_type_point)
            return "Invalid punctual light";
        readAreaLightExtras(readExtras(data, source.extras), light);
    }
    for (const auto& source: Span(data.nodes, data.nodes_count))
    {
        auto& node = model.nodes.emplace_back();
        if (source.name)
            node.name = source.name;
        node.extras = readExtras(data, source.extras);
        node.local = localTransform(source);
        node.parent = indexOf(source.parent, data.nodes);
        node.meshIndex = indexOf(source.mesh, data.meshes);
        node.cameraIndex = indexOf(source.camera, data.cameras);
        node.lightIndex = indexOf(source.light, data.lights);
        node.skinIndex = indexOf(source.skin, data.skins);
        for (auto child: Span(source.children, source.children_count))
            node.children.add(indexOf(child, data.nodes));
        if (source.weights_count)
            node.weights.assign(source.weights,
                                source.weights + source.weights_count);
        if (auto error = readInstances(source, node, model); !error.empty())
            return error;
    }
    for (const auto& source: Span(data.scenes, data.scenes_count))
    {
        auto& scene = model.scenes.emplace_back();
        if (source.name)
            scene.name = source.name;
        scene.extras = readExtras(data, source.extras);
        for (auto root: Span(source.nodes, source.nodes_count))
            scene.roots.add(indexOf(root, data.nodes));
    }
    model.defaultScene = indexOf(data.scene, data.scenes);
    if (model.defaultScene < 0 && !model.scenes.empty())
        model.defaultScene = 0;
    model.bounds.include(sceneBounds(model));
    for (const auto& source: Span(data.skins, data.skins_count))
    {
        auto& skin = model.skins.emplace_back();
        if (source.name)
            skin.name = source.name;
        skin.skeletonRoot = indexOf(source.skeleton, data.nodes);
        auto matrices = source.inverse_bind_matrices;
        if (matrices
            && (matrices->type != cgltf_type_mat4
                || matrices->component_type != cgltf_component_type_r_32f
                || matrices->count < source.joints_count || matrices->stride != 64))
            return "Invalid inverse bind matrices";
        for (auto i = size_t {}; i < source.joints_count; ++i)
        {
            skin.joints.add(indexOf(source.joints[i], data.nodes));
            auto& matrix = skin.inverseBindMatrices.emplace_back();
            if (matrices
                && !cgltf_accessor_read_float(matrices, i, matrix.values.data(), 16))
                return "Cannot read inverse bind matrix";
        }
    }
    return {};
}
} // namespace EACPModels::Detail
