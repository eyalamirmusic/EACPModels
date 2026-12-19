#pragma once

#include <EACPModels/Model/Texture.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Blocks
{
namespace GPU = eacp::GPU;

// The anisotropy material textures sample with. Every backend clamps it to
// what the device offers, and it applies only where min, mag and mip filters
// are all linear.
constexpr int materialAnisotropy = 16;

// The descriptor with that anisotropy where its filters allow it, and
// unchanged otherwise.
GPU::SamplerDescriptor withAnisotropy(GPU::SamplerDescriptor descriptor,
                                      int anisotropy = materialAnisotropy);

// A linear, repeating, mipmapped sampler with anisotropy: what a material
// texture is sampled through when its file names no sampler.
GPU::SamplerDescriptor materialSamplerDescriptor();

GPU::TextureFormat textureFormatFor(BlockFormat format, bool srgb);

// Whether level 0 is whole blocks, which D3D12 and WebGPU require of a
// compressed texture.
bool isBlockAligned(int width, int height);

// Whether this device samples the image's blocks as they are: it has block
// compression and level 0 is whole blocks.
bool canSampleBlocks(const GPU::Device& device, const ImageData& image);

// The image as a sampled texture with a mip chain:
// - the blocks and their chain where canSampleBlocks;
// - a compressed image the device cannot sample, every level decoded to
//   RGBA8 on the CPU (the chain built from level 0 where it carries one);
// - a decoded picture as RGBA8 with the chain built from it.
// srgb picks the sRGB format, so colour slots decode to linear light. An
// image without pixels makes an invalid texture.
GPU::Texture
    makeImageTexture(GPU::Device& device, const ImageData& image, bool srgb);

// A texture's descriptor and the bytes it is made from. Blocks the device
// samples as they are point into the image (imageBytes), which must outlive
// it; anything converted on the CPU is held in ownedBytes.
struct PreparedImageTexture
{
    const void* bytes() const;

    GPU::TextureDescriptor descriptor;
    Vector<std::uint8_t> ownedBytes;
    const void* imageBytes = nullptr;
};

// What makeImageTexture uploads, worked out on the CPU alone (pixels
// converted, levels decoded or a mip chain built), so that a model's images
// can be prepared on worker threads and made into textures on one.
PreparedImageTexture prepareImageTexture(const GPU::Device& device,
                                         const ImageData& image,
                                         bool srgb);

// The prepared texture made on the device. An empty preparation makes an
// invalid texture.
GPU::Texture makeImageTexture(GPU::Device& device,
                              const PreparedImageTexture& prepared);
} // namespace EACPModels::Blocks
