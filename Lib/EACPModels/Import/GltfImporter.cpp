#include "GltfInternal.h"
#include "OwnedResource.h"

#include "../Scene/CollisionVolumes.h"
#include "../Scene/SceneBuilding.h"

#include <eacp/Core/Utils/MemoryMappedFile.h>

#include <limits>
#include <string_view>

namespace EACPModels
{
using eacp::MemoryMappedFile;

namespace
{
bool isMaterialExtension(std::string_view extension)
{
    return extension == "KHR_materials_unlit"
           || extension == "KHR_materials_emissive_strength"
           || extension == "KHR_materials_ior"
           || extension == "KHR_materials_specular"
           || extension == "KHR_materials_clearcoat"
           || extension == "KHR_materials_transmission"
           || extension == "KHR_materials_volume"
           || extension == "KHR_materials_sheen"
           || extension == "KHR_materials_anisotropy"
           || extension == "KHR_materials_iridescence"
           || extension == "KHR_materials_dispersion"
           || extension == "KHR_materials_diffuse_transmission"
           || extension == heightExtension || extension == detailExtension;
}

// Metadata with nothing to draw, so nothing to warn about.
bool isMetadataExtension(std::string_view extension)
{
    return extension == "KHR_xmp" || extension == "KHR_xmp_json_ld";
}

bool supported(std::string_view extension)
{
    return extension == "KHR_lights_punctual" || extension == "KHR_texture_transform"
           || isMaterialExtension(extension) || isMetadataExtension(extension)
           || extension == "KHR_mesh_quantization"
           || extension == "EXT_meshopt_compression"
           || extension == "KHR_meshopt_compression"
           || extension == "EXT_mesh_gpu_instancing" || extension == "MSFT_lod"
           || extension == "KHR_texture_basisu";
}

// Compressions the importer leaves out until there is demand for them.
std::string_view unsupportedHint(std::string_view extension)
{
    if (extension == "KHR_draco_mesh_compression")
        return " (Draco meshes are not supported: export without Draco)";
    if (extension == "EXT_texture_webp")
        return " (WebP textures are not supported: export PNG or JPEG)";
    return {};
}

std::string unsupportedRequired(std::string_view extension)
{
    return std::string("Unsupported required extension: ") + std::string(extension)
           + std::string(unsupportedHint(extension));
}

// cgltf_validate reads index buffers. Check ranges without overflowing before
// letting it inspect any binary data.
bool fits(const cgltf_buffer_view* view,
          size_t offset,
          size_t count,
          size_t stride,
          size_t width,
          size_t alignment)
{
    return view && alignment && count && stride >= width
           && (view->offset + offset) % alignment == 0 && stride % alignment == 0
           && offset <= view->size && width <= view->size - offset
           && count - 1 <= (view->size - offset - width) / stride;
}

bool validLayout(const cgltf_data& data)
{
    for (const auto& view: Span(data.buffer_views, data.buffer_views_count))
    {
        if (!view.buffer || view.offset > view.buffer->size
            || view.size > view.buffer->size - view.offset)
            return false;
    }
    for (const auto& a: Span(data.accessors, data.accessors_count))
    {
        auto width = cgltf_calc_size(a.type, a.component_type);
        auto alignment = cgltf_component_size(a.component_type);
        if (!width || !a.count || a.count > 0x7fffffff / width)
            return false;
        if (a.buffer_view
            && !fits(a.buffer_view, a.offset, a.count, a.stride, width, alignment))
            return false;
        if (a.is_sparse)
        {
            const auto& s = a.sparse;
            auto index = cgltf_component_size(s.indices_component_type);
            if (s.count > a.count
                || !fits(s.indices_buffer_view,
                         s.indices_byte_offset,
                         s.count,
                         index,
                         index,
                         index)
                || !fits(s.values_buffer_view,
                         s.values_byte_offset,
                         s.count,
                         width,
                         width,
                         alignment))
                return false;
        }
    }
    return true;
}

ImportResult failure(std::string error)
{
    return {std::nullopt, std::move(error)};
}
} // namespace

ImportResult importGltf(const FilePath& file, const MeshProcessing& processing)
{
    auto input = MemoryMappedFile(file);
    if (!input.isValid())
        return failure("Cannot open glTF file");
    return importGltf(input.bytes(), file.parentDirectory(), processing);
}

ImportResult importGltf(Span<const std::uint8_t> bytes,
                        const FilePath& directory,
                        const MeshProcessing& processing)
{
    auto options = cgltf_options {};
    auto owner = makeOwned<Detail::OwnedResource<cgltf_data, cgltf_free>>();
    if (bytes.empty()
        || cgltf_parse(&options, bytes.data(), bytes.getSize(), &owner->value)
               != cgltf_result_success)
        return failure("Invalid or truncated glTF/GLB");
    auto& data = *owner->value;
    if (!data.asset.version || std::string_view(data.asset.version) != "2.0")
        return failure("Expected glTF 2.0");

    auto model = Model {};
    model.extras = Detail::readExtras(data, data.asset.extras);
    for (auto name: Span(data.extensions_required, data.extensions_required_count))
        if (!supported(name))
            return failure(unsupportedRequired(name));
    for (auto name: Span(data.extensions_used, data.extensions_used_count))
        if (!supported(name))
            model.warnings.add(std::string("Ignored extension: ") + name);

    auto buffers = Vector<Vector<std::uint8_t>> {};
    for (auto& buffer: Span(data.buffers, data.buffers_count))
    {
        if (Detail::isMeshoptFallback(buffer))
        {
            if (buffer.size
                > static_cast<cgltf_size>(std::numeric_limits<int>::max()))
                return failure("Meshopt fallback buffer is too large");
            auto& decoded = buffers.emplace_back();
            decoded.resize(static_cast<int>(buffer.size), 0);
            buffer.data = decoded.data();
            continue;
        }
        if (!buffer.uri)
        {
            if (&buffer != data.buffers || !data.bin || data.bin_size < buffer.size)
                return failure("Missing or truncated GLB buffer");
            buffer.data = const_cast<void*>(data.bin);
            continue;
        }
        auto& content = buffers.emplace_back(Detail::loadUri(buffer.uri, directory));
        if (content.empty() || content.getSize() < buffer.size)
            return failure("Missing or truncated glTF buffer");
        buffer.data = content.data();
    }
    if (auto error = Detail::decodeMeshopt(data); !error.empty())
        return failure(error);
    if (!validLayout(data) || cgltf_validate(&data) != cgltf_result_success)
        return failure("Invalid glTF layout or references");
    if (auto error = Detail::importMaterials(data, model, directory); !error.empty())
        return failure(error);
    if (auto error = Detail::importMeshes(data, model); !error.empty())
        return failure(error);
    if (auto error = Detail::importScene(data, model); !error.empty())
        return failure(error);
    if (auto error = Detail::importAnimations(data, model); !error.empty())
        return failure(error);
    Detail::foldDequantizingNodes(model);
    if (auto error = Detail::importLevelsOfDetail(data, model); !error.empty())
        return failure(error);
    separateCollisionVolumes(model);
    model.bounds = sceneBounds(model);
    processMeshes(model, processing);
    return {std::move(model), {}};
}
} // namespace EACPModels
