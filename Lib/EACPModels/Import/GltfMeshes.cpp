#include "../Geometry/CornerAttributes.h"
#include "AccessorReading.h"
#include "Tangents.h"

#include <limits>
#include <string_view>

namespace EACPModels::Detail
{
namespace
{

// The formats KHR_mesh_quantization allows, which include core glTF's.
bool hasValidFormat(const cgltf_attribute& attribute)
{
    if (!attribute.data)
        return false;
    switch (attribute.type)
    {
        case cgltf_attribute_type_position:
        case cgltf_attribute_type_texcoord:
            return isFloatOrSmallInteger(*attribute.data);
        case cgltf_attribute_type_normal:
        case cgltf_attribute_type_tangent:
            return isFloatOrSignedNormalized(*attribute.data);
        default:
            return true;
    }
}

bool hasValidFormats(const cgltf_primitive& source)
{
    for (const auto& attribute: Span(source.attributes, source.attributes_count))
        if (!hasValidFormat(attribute))
            return false;
    for (const auto& target: Span(source.targets, source.targets_count))
        for (const auto& attribute: Span(target.attributes, target.attributes_count))
            if (!hasValidFormat(attribute))
                return false;
    return true;
}

bool isCoreFormat(const cgltf_attribute& attribute)
{
    if (!attribute.data || isFloat(*attribute.data))
        return true;
    const auto& data = *attribute.data;
    return attribute.type == cgltf_attribute_type_texcoord && data.normalized
           && (data.component_type == cgltf_component_type_r_8u
               || data.component_type == cgltf_component_type_r_16u);
}

bool isQuantized(const cgltf_attribute& attribute)
{
    switch (attribute.type)
    {
        case cgltf_attribute_type_position:
        case cgltf_attribute_type_normal:
        case cgltf_attribute_type_tangent:
        case cgltf_attribute_type_texcoord:
            return !isCoreFormat(attribute);
        default:
            return false;
    }
}

bool usesQuantization(const cgltf_primitive& source)
{
    for (const auto& attribute: Span(source.attributes, source.attributes_count))
        if (isQuantized(attribute))
            return true;
    for (const auto& target: Span(source.targets, source.targets_count))
        for (const auto& attribute: Span(target.attributes, target.attributes_count))
            if (isQuantized(attribute))
                return true;
    return false;
}

bool usesQuantization(const cgltf_data& data)
{
    for (const auto& mesh: Span(data.meshes, data.meshes_count))
        for (const auto& primitive: Span(mesh.primitives, mesh.primitives_count))
            if (usesQuantization(primitive))
                return true;
    return false;
}

bool declares(const cgltf_data& data, std::string_view extension)
{
    for (auto name: Span(data.extensions_used, data.extensions_used_count))
        if (extension == name)
            return true;
    return false;
}

// Quantised directions lose their unit length; a tangent's w must stay +-1.
Vec3 unitNormal(const cgltf_accessor& accessor, const Vec3& normal)
{
    return isFloat(accessor) ? normal : normalize(normal);
}

Vec4 unitTangent(const cgltf_accessor& accessor, const Vec4& tangent)
{
    if (isFloat(accessor))
        return tangent;
    auto direction = normalize(tangent.xyz());
    return {direction.x, direction.y, direction.z, tangent.w < 0 ? -1.f : 1.f};
}

bool readVertices(const cgltf_primitive& source, Primitive& p)
{
    auto find = [&](cgltf_attribute_type type, int index = 0)
    { return cgltf_find_accessor(&source, type, index); };
    auto positions = find(cgltf_attribute_type_position);
    if (!positions || !positions->count
        || positions->count > std::numeric_limits<int>::max())
        return false;
    auto& vertices = p.vertices;
    vertices.resize(positions->count);
    auto colour = find(cgltf_attribute_type_color);
    auto joints = find(cgltf_attribute_type_joints);
    if (joints
        && (joints->normalized
            || (joints->component_type != cgltf_component_type_r_8u
                && joints->component_type != cgltf_component_type_r_16u)))
        return false;

    auto normals = find(cgltf_attribute_type_normal);
    auto tangents = find(cgltf_attribute_type_tangent);

    return readAttribute(positions,
                         cgltf_type_vec3,
                         [&](auto i, Vec4 v) { vertices[i].position = v.xyz(); })
           && readAttribute(normals,
                            cgltf_type_vec3,
                            [&](auto i, Vec4 v)
                            { vertices[i].normal = unitNormal(*normals, v.xyz()); })
           && readAttribute(tangents,
                            cgltf_type_vec4,
                            [&](auto i, Vec4 v)
                            { vertices[i].tangent = unitTangent(*tangents, v); })
           && readAttribute(find(cgltf_attribute_type_texcoord),
                            cgltf_type_vec2,
                            [&](auto i, Vec4 v) { vertices[i].uv0 = v.xy(); })
           && readAttribute(find(cgltf_attribute_type_texcoord, 1),
                            cgltf_type_vec2,
                            [&](auto i, Vec4 v) { vertices[i].uv1 = v.xy(); })
           && readAttribute(colour,
                            colour && colour->type == cgltf_type_vec3
                                ? cgltf_type_vec3
                                : cgltf_type_vec4,
                            [&](auto i, Vec4 v) { vertices[i].colour = v; })
           && readAttribute(joints,
                            cgltf_type_vec4,
                            [&](auto i, Vec4 v)
                            {
                                for (int j = 0; j < 4; ++j)
                                    vertices[i].joints[j] =
                                        static_cast<std::uint16_t>(v[j]);
                            })
           && readAttribute(find(cgltf_attribute_type_weights),
                            cgltf_type_vec4,
                            [&](auto i, Vec4 v) { vertices[i].weights = v; });
}

bool readTargets(const cgltf_primitive& source, Primitive& p)
{
    for (auto i = cgltf_size {}; i < source.targets_count; ++i)
    {
        auto& target = p.morphTargets.emplace_back();
        auto& input = source.targets[i];
        for (auto j = cgltf_size {}; j < input.attributes_count; ++j)
        {
            auto& a = input.attributes[j];
            auto* values =
                a.type == cgltf_attribute_type_position  ? &target.positions
                : a.type == cgltf_attribute_type_normal  ? &target.normals
                : a.type == cgltf_attribute_type_tangent ? &target.tangents
                                                         : nullptr;
            if (!values)
                continue;
            values->resize(p.vertices.size());
            if (!readAttribute(a.data,
                               cgltf_type_vec3,
                               [&](auto k, Vec4 v) { (*values)[k] = v.xyz(); }))
                return false;
        }
    }
    return true;
}

bool readIndices(const cgltf_primitive& source, Primitive& p)
{
    auto count = source.indices ? source.indices->count : p.vertices.getSize();
    if (!count || count > std::numeric_limits<int>::max() / 3)
        return false;
    auto in = Vector<std::uint32_t> {};
    in.resize(count);
    if (source.indices)
    {
        if (!readElements(*source.indices,
                          [&](auto& data, auto i, auto index)
                          {
                              auto value = cgltf_accessor_read_index(&data, i);
                              if (value >= p.vertices.getSize())
                                  return false;
                              in[index] = static_cast<std::uint32_t>(value);
                              return true;
                          }))
            return false;
    }
    else
    {
        for (int i = 0; i < in.size(); ++i)
            in[i] = i;
    }

    auto& out = p.indices;
    switch (source.type)
    {
        case cgltf_primitive_type_points:
            p.topology = Topology::Points;
            out = std::move(in);
            return true;
        case cgltf_primitive_type_lines:
            p.topology = Topology::Lines;
            out = std::move(in);
            return count % 2 == 0;
        case cgltf_primitive_type_line_loop:
        case cgltf_primitive_type_line_strip:
            p.topology = Topology::Lines;
            for (int i = 1; i < in.size(); ++i)
                out.add({in[i - 1], in[i]});
            if (source.type == cgltf_primitive_type_line_loop)
                out.add({in.back(), in.front()});
            return count >= 2;
        case cgltf_primitive_type_triangles:
            out = std::move(in);
            return count % 3 == 0;
        case cgltf_primitive_type_triangle_strip:
            for (int i = 2; i < in.size(); ++i)
            {
                auto flip = i % 2;
                out.add({in[i - 2 + flip], in[i - 1 - flip], in[i]});
            }
            return count >= 3;
        case cgltf_primitive_type_triangle_fan:
            for (int i = 2; i < in.size(); ++i)
                out.add({in[0], in[i - 1], in[i]});
            return count >= 3;
        default:
            return false;
    }
}

std::string readPrimitive(const cgltf_data& data,
                          const cgltf_primitive& source,
                          Primitive& p,
                          Model& model)
{
    if (!hasValidFormats(source))
        return "Invalid vertex attribute format";
    if (!readVertices(source, p) || !readTargets(source, p))
        return "Missing POSITION or invalid vertex attribute";
    if (!readIndices(source, p))
        return "Invalid primitive indices or topology";

    for (auto index: p.indices)
        p.bounds.include(p.vertices[index].position);
    if (source.material)
        p.materialIndex =
            static_cast<int>(cgltf_material_index(&data, source.material));
    if (p.topology != Topology::Triangles)
        return {};

    auto missingNormals =
        !cgltf_find_accessor(&source, cgltf_attribute_type_normal, 0);
    if (missingNormals)
        assignFlatNormals(p);
    if (p.materialIndex < 0
        || (!missingNormals
            && cgltf_find_accessor(&source, cgltf_attribute_type_tangent, 0)))
        return {};

    const auto& slot = tangentMapSlot(model.materials[p.materialIndex]);
    if (slot.textureIndex < 0)
        return {};
    if (slot.texCoord < 0 || slot.texCoord > 1
        || !cgltf_find_accessor(
            &source, cgltf_attribute_type_texcoord, slot.texCoord))
    {
        model.warnings.add("Cannot generate tangents without normal map UVs");
        return {};
    }
    auto tangents = Tangents {p, slot.texCoord, {}};
    if (!tangents.generate())
        return "MikkTSpace tangent generation failed";
    assignCorners(p, &Vertex::tangent, tangents.corners);
    return {};
}
} // namespace

std::string importMeshes(const cgltf_data& data, Model& model)
{
    if (usesQuantization(data) && !declares(data, "KHR_mesh_quantization"))
        model.warnings.add(
            "Quantized vertex attributes without KHR_mesh_quantization");

    for (auto i = cgltf_size {}; i < data.meshes_count; ++i)
    {
        auto& source = data.meshes[i];
        auto& mesh = model.meshes.emplace_back();
        if (source.name)
            mesh.name = source.name;
        mesh.extras = readExtras(data, source.extras);
        if (source.weights_count)
            mesh.weights.assign(source.weights,
                                source.weights + source.weights_count);
        for (auto j = cgltf_size {}; j < source.primitives_count; ++j)
        {
            auto& primitive = mesh.primitives.emplace_back();
            auto error = readPrimitive(data, source.primitives[j], primitive, model);
            if (!error.empty())
                return error;
            mesh.bounds.include(primitive.bounds);
        }
    }
    return {};
}
} // namespace EACPModels::Detail
