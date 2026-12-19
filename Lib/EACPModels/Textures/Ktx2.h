#pragma once

#include "../Model/Texture.h"

#include <cstdint>
#include <optional>

namespace EACPModels
{
// Whether the bytes start with the KTX2 identifier.
bool isKtx2(Span<const std::uint8_t> bytes);

// A 2D KTX2 texture (no layers, faces or depth), the form glTF's
// KHR_texture_basisu references:
// - BC1 to BC7 levels, uncompressed or supercompressed with Zstandard or
//   zlib, keep their blocks and their chain (ImageData::compressed);
// - Basis Universal payloads (ETC1S/BasisLZ and UASTC) are transcoded by the
//   channels their data format descriptor names: UASTC RRRG (a normal map's
//   x in colour and y in alpha) to BC5, UASTC RRR to BC4, anything else to
//   BC7, and UASTC HDR to BC6H;
// - RGBA8 keeps level 0 as rgba, the renderer building the chain.
// Anything else, or a file that does not hold what its header says, is
// nullopt.
std::optional<ImageData> readKtx2(Span<const std::uint8_t> bytes);
} // namespace EACPModels
