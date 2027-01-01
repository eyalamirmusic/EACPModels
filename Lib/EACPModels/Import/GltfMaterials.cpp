#include "GltfInternal.h"
#include "ImageDecode.h"

#include <EACPModels/Threads/Concurrently.h>
#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <cgltf.h>

#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

namespace EACPModels::Detail
{
namespace Files = eacp::Files;
namespace Base64 = eacp::Base64;
using eacp::Strings::format;

Vector<std::uint8_t> loadUri(const char* uri, const FilePath& directory)
{
    if (!uri || !*uri)
        return {};

    auto source = std::string(uri);
    auto bytes = std::string {};
    if (source.starts_with("data:"))
    {
        auto comma = source.find(',');
        if (comma == std::string::npos)
            return {};

        auto data = source.substr(comma + 1);
        data.resize(cgltf_decode_uri(data.data()));
        if (std::string_view(source).substr(0, comma).ends_with(";base64"))
        {
            auto decoded = Base64::decode(data);
            if (!decoded)
                return {};
            bytes = std::move(*decoded);
        }
        else
            bytes = std::move(data);
    }
    else
    {
        source.resize(cgltf_decode_uri(source.data()));
        if (source.find('\0') != std::string::npos
            || source.find_first_of(":\\") != std::string::npos)
            return {};

        auto path = FilePath(source);
        if (path.isAbsolute())
            return {};

        auto root = directory.empty() ? FilePath::currentDirectory() : directory;
        auto file = Files::canonical(root / path);
        if (!Files::isFile(file) || !Files::isWithin(file, root))
            return {};
        bytes = Files::readFile(file);
    }

    if (bytes.size() > std::numeric_limits<int>::max())
        return {};
    auto result = Vector<std::uint8_t> {};
    result.assign(bytes.begin(), bytes.end());
    return result;
}

namespace
{
Wrap wrap(cgltf_wrap_mode mode)
{
    if (mode == cgltf_wrap_mode_clamp_to_edge)
        return Wrap::ClampToEdge;
    if (mode == cgltf_wrap_mode_mirrored_repeat)
        return Wrap::MirroredRepeat;
    return Wrap::Repeat;
}

Sampler sampler(const cgltf_sampler& source)
{
    auto result = Sampler {};
    result.wrapS = wrap(source.wrap_s);
    result.wrapT = wrap(source.wrap_t);
    if (source.mag_filter == cgltf_filter_type_nearest)
        result.magFilter = Filter::Nearest;

    const auto filter = source.min_filter;
    if (filter == cgltf_filter_type_nearest
        || filter == cgltf_filter_type_nearest_mipmap_nearest
        || filter == cgltf_filter_type_nearest_mipmap_linear)
        result.minFilter = Filter::Nearest;

    if (filter == cgltf_filter_type_nearest || filter == cgltf_filter_type_linear)
        result.mipFilter = MipFilter::Disabled;
    if (filter == cgltf_filter_type_nearest_mipmap_nearest
        || filter == cgltf_filter_type_linear_mipmap_nearest)
        result.mipFilter = MipFilter::Nearest;
    return result;
}

TextureSlot
    slot(const cgltf_data& data, const cgltf_texture_view& view, bool srgb = false)
{
    auto result = TextureSlot {};
    result.srgb = srgb;
    if (view.texture)
        result.textureIndex =
            static_cast<int>(cgltf_texture_index(&data, view.texture));
    result.texCoord = view.texcoord;
    if (view.has_transform)
    {
        auto& transform = view.transform;
        result.transform.offset = {transform.offset[0], transform.offset[1]};
        result.transform.rotation = transform.rotation;
        result.transform.scale = {transform.scale[0], transform.scale[1]};
        if (transform.has_texcoord)
            result.texCoord = transform.texcoord;
    }
    return result;
}

Vec3 vec3Of(const cgltf_float* values)
{
    return {values[0], values[1], values[2]};
}

SpecularLayer specularOf(const cgltf_data& data, const cgltf_specular& source)
{
    auto result = SpecularLayer {};
    result.factor = source.specular_factor;
    result.texture = slot(data, source.specular_texture);
    result.colourFactor = vec3Of(source.specular_color_factor);
    result.colourTexture = slot(data, source.specular_color_texture, true);
    return result;
}

ClearcoatLayer clearcoatOf(const cgltf_data& data, const cgltf_clearcoat& source)
{
    auto result = ClearcoatLayer {};
    result.factor = source.clearcoat_factor;
    result.texture = slot(data, source.clearcoat_texture);
    result.roughnessFactor = source.clearcoat_roughness_factor;
    result.roughnessTexture = slot(data, source.clearcoat_roughness_texture);
    result.normalTexture = slot(data, source.clearcoat_normal_texture);
    if (source.clearcoat_normal_texture.texture)
        result.normalScale = source.clearcoat_normal_texture.scale;
    return result;
}

TransmissionLayer transmissionOf(const cgltf_data& data,
                                 const cgltf_transmission& source)
{
    auto result = TransmissionLayer {};
    result.factor = source.transmission_factor;
    result.texture = slot(data, source.transmission_texture);
    return result;
}

VolumeLayer volumeOf(const cgltf_data& data, const cgltf_volume& source)
{
    auto result = VolumeLayer {};
    result.thicknessFactor = source.thickness_factor;
    result.thicknessTexture = slot(data, source.thickness_texture);
    result.attenuationColour = vec3Of(source.attenuation_color);
    if (source.attenuation_distance > 0
        && source.attenuation_distance < std::numeric_limits<float>::max())
        result.attenuationDistance = source.attenuation_distance;
    return result;
}

SheenLayer sheenOf(const cgltf_data& data, const cgltf_sheen& source)
{
    auto result = SheenLayer {};
    result.colourFactor = vec3Of(source.sheen_color_factor);
    result.colourTexture = slot(data, source.sheen_color_texture, true);
    result.roughnessFactor = source.sheen_roughness_factor;
    result.roughnessTexture = slot(data, source.sheen_roughness_texture);
    return result;
}

AnisotropyLayer anisotropyOf(const cgltf_data& data, const cgltf_anisotropy& source)
{
    auto result = AnisotropyLayer {};
    result.strength = source.anisotropy_strength;
    result.rotation = source.anisotropy_rotation;
    result.texture = slot(data, source.anisotropy_texture);
    return result;
}

IridescenceLayer iridescenceOf(const cgltf_data& data,
                               const cgltf_iridescence& source)
{
    auto result = IridescenceLayer {};
    result.factor = source.iridescence_factor;
    result.texture = slot(data, source.iridescence_texture);
    result.ior = source.iridescence_ior;
    result.thicknessMin = source.iridescence_thickness_min;
    result.thicknessMax = source.iridescence_thickness_max;
    result.thicknessTexture = slot(data, source.iridescence_thickness_texture);
    return result;
}

DiffuseTransmissionLayer
    diffuseTransmissionOf(const cgltf_data& data,
                          const cgltf_diffuse_transmission& source)
{
    auto result = DiffuseTransmissionLayer {};
    result.factor = source.diffuse_transmission_factor;
    result.texture = slot(data, source.diffuse_transmission_texture);
    result.colourFactor = vec3Of(source.diffuse_transmission_color_factor);
    result.colourTexture =
        slot(data, source.diffuse_transmission_color_texture, true);
    return result;
}

std::optional<int> wholeNumber(const Extras& object, std::string_view key)
{
    auto number = object.getNumber(key);
    if (!number || *number < 0 || *number > std::numeric_limits<int>::max()
        || *number != std::floor(*number))
        return {};
    return static_cast<int>(*number);
}

// An extension cgltf does not know, which it keeps as JSON; empty when absent.
Extras unparsedExtension(const cgltf_material& source, std::string_view name)
{
    for (const auto& extension: Span(source.extensions, source.extensions_count))
        if (extension.name && name == extension.name)
            return parseExtras(extension.data ? extension.data : "");
    return {};
}

std::optional<TextureSlot> unparsedSlot(const cgltf_data& data,
                                        const Extras& extension,
                                        std::string_view key)
{
    auto* info = extension.find(key);
    if (!info || !info->isObject())
        return {};

    auto texture = Extras {*info};
    auto index = wholeNumber(texture, "index");
    if (!index || *index >= static_cast<int>(data.textures_count))
        return {};

    auto result = TextureSlot {};
    result.textureIndex = *index;
    result.texCoord = wholeNumber(texture, "texCoord").value_or(0);
    return result;
}

std::optional<HeightLayer> heightOf(const cgltf_data& data,
                                    const cgltf_material& source)
{
    auto extension = unparsedExtension(source, heightExtension);
    auto scale = extension.getNumber("heightScale");
    auto texture = unparsedSlot(data, extension, "heightTexture");
    if (!scale || !(*scale > 0) || !std::isfinite(*scale) || !texture)
        return {};

    return HeightLayer {.texture = *texture, .scale = static_cast<float>(*scale)};
}

std::optional<DetailLayer> detailOf(const cgltf_data& data,
                                    const cgltf_material& source)
{
    auto extension = unparsedExtension(source, detailExtension);
    auto texture = unparsedSlot(data, extension, "detailNormalTexture");
    if (!texture)
        return {};

    auto result = DetailLayer {.normalTexture = *texture};
    if (auto number = extension.getNumber("detailTiling"))
        if (auto tiling = static_cast<float>(*number);
            std::isfinite(tiling) && tiling > 0.f)
            result.tiling = tiling;
    if (auto number = extension.getNumber("detailStrength"))
        if (auto strength = static_cast<float>(*number);
            std::isfinite(strength) && strength >= 0.f)
            result.strength = strength;
    return result;
}

void importMaterialExtensions(const cgltf_data& data,
                              const cgltf_material& source,
                              Material& result)
{
    if (source.has_sheen)
        result.sheen = sheenOf(data, source.sheen);
    if (source.has_anisotropy)
        result.anisotropy = anisotropyOf(data, source.anisotropy);
    if (source.has_iridescence)
        result.iridescence = iridescenceOf(data, source.iridescence);
    if (source.has_diffuse_transmission)
        result.diffuseTransmission =
            diffuseTransmissionOf(data, source.diffuse_transmission);
    if (source.has_dispersion && source.dispersion.dispersion > 0)
        result.dispersion = source.dispersion.dispersion;
    result.flakes = flakeLayerFrom(result.extras);
    result.surface = surfaceSettingsFrom(result.extras);
    result.height = heightOf(data, source);
    result.detail = detailOf(data, source);

    if (source.has_ior && source.ior.ior >= 1)
        result.ior = source.ior.ior;
    if (source.has_specular)
        result.specular = specularOf(data, source.specular);
    if (source.has_clearcoat)
        result.clearcoat = clearcoatOf(data, source.clearcoat);
    if (source.has_transmission)
        result.transmission = transmissionOf(data, source.transmission);
    if (source.has_volume)
        result.volume = volumeOf(data, source.volume);
}

Material material(const cgltf_data& data, const cgltf_material& source)
{
    auto result = Material {};
    if (source.name)
        result.name = source.name;
    result.extras = readExtras(data, source.extras);

    const auto& pbr = source.pbr_metallic_roughness;
    const auto& colour = pbr.base_color_factor;
    result.baseColourFactor = {colour[0], colour[1], colour[2], colour[3]};
    result.baseColourTexture = slot(data, pbr.base_color_texture, true);
    result.metallicFactor = pbr.metallic_factor;
    result.roughnessFactor = pbr.roughness_factor;
    result.metallicRoughnessTexture = slot(data, pbr.metallic_roughness_texture);
    result.normalTexture = slot(data, source.normal_texture);
    if (source.normal_texture.texture)
        result.normalScale = source.normal_texture.scale;
    result.occlusionTexture = slot(data, source.occlusion_texture);
    if (source.occlusion_texture.texture)
        result.occlusionStrength = source.occlusion_texture.scale;
    result.emissiveTexture = slot(data, source.emissive_texture, true);
    const auto& emissive = source.emissive_factor;
    result.emissiveFactor = {emissive[0], emissive[1], emissive[2]};
    if (source.has_emissive_strength)
        result.emissiveStrength = source.emissive_strength.emissive_strength;

    if (source.alpha_mode == cgltf_alpha_mode_mask)
        result.alphaMode = AlphaMode::Mask;
    if (source.alpha_mode == cgltf_alpha_mode_blend)
        result.alphaMode = AlphaMode::Blend;
    result.alphaCutoff = source.alpha_cutoff;
    result.doubleSided = source.double_sided != 0;
    result.unlit = source.unlit != 0;
    importMaterialExtensions(data, source, result);
    return result;
}

std::optional<ImageData> decode(const cgltf_image& image, const FilePath& directory)
{
    if (auto* view = image.buffer_view)
    {
        if (image.uri || !view->buffer || view->offset > view->buffer->size
            || view->size > view->buffer->size - view->offset)
            return {};
        auto* bytes = cgltf_buffer_view_data(view);
        if (!bytes)
            return {};
        return decodeImage({bytes, view->size});
    }
    auto bytes = loadUri(image.uri, directory);
    return decodeImage({bytes.data(), bytes.getSize()});
}

int imageIndex(const cgltf_data& data, const cgltf_image* image)
{
    return image ? static_cast<int>(cgltf_image_index(&data, image)) : -1;
}

bool isDecoded(const Model& model, int image)
{
    return image >= 0 && model.images[image].width > 0;
}

// KHR_texture_basisu's KTX2 image where it decoded, and the texture's own
// source (the extension's optional PNG or JPEG fallback) otherwise.
int chosenImage(const cgltf_data& data,
                const cgltf_texture& texture,
                const Model& model)
{
    auto basisu = texture.has_basisu ? imageIndex(data, texture.basisu_image) : -1;
    return isDecoded(model, basisu) ? basisu : imageIndex(data, texture.image);
}

// An image that failed to decode is an error unless it is only some textures'
// KTX2 choice and each of them has a fallback to use instead.
bool isRequired(const cgltf_data& data, const Model& model, int image)
{
    auto referenced = false;

    for (const auto& texture: Span(data.textures, data.textures_count))
    {
        auto basisu =
            texture.has_basisu ? imageIndex(data, texture.basisu_image) : -1;
        auto source = imageIndex(data, texture.image);
        if (source == image)
            return true;
        if (basisu == image)
        {
            referenced = true;
            if (!isDecoded(model, source))
                return true;
        }
    }

    return !referenced;
}
} // namespace

std::string
    importMaterials(const cgltf_data& data, Model& model, const FilePath& directory)
{
    for (auto i = cgltf_size {}; i < data.samplers_count; ++i)
        model.samplers.add(sampler(data.samplers[i]));
    for (auto i = cgltf_size {}; i < data.textures_count; ++i)
    {
        const auto& source = data.textures[i];
        if (!source.image && !(source.has_basisu && source.basisu_image))
            return format("Texture {} has no supported image", i);
    }
    for (auto i = cgltf_size {}; i < data.materials_count; ++i)
        model.materials.add(material(data, data.materials[i]));

    // Fix the storage before submitting tasks. Each worker owns a distinct image.
    model.images.resize(static_cast<int>(data.images_count));
    forEachConcurrently(model.images.size(),
                        [&](int i)
                        {
                            auto& source = data.images[i];
                            if (auto image = decode(source, directory))
                            {
                                if (source.name)
                                    image->name = source.name;
                                model.images[i] = std::move(*image);
                            }
                        });

    for (int i = 0; i < model.images.size(); ++i)
        if (!isDecoded(model, i) && isRequired(data, model, i))
            return format("Could not read or decode image {}", i);

    for (const auto& source: Span(data.textures, data.textures_count))
    {
        auto texture = TextureRef {};
        texture.imageIndex = chosenImage(data, source, model);
        if (source.sampler)
            texture.samplerIndex =
                static_cast<int>(cgltf_sampler_index(&data, source.sampler));
        model.textures.add(texture);
    }

    return {};
}
} // namespace EACPModels::Detail
