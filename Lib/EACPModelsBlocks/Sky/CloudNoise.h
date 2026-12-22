#pragma once

#include "../Common.h"

#include <cstdint>

namespace EACPModels::Blocks
{
// Two tiling noises the clouds are cut from, both averaging a half: broad
// billows in x, finer wisps in y. Made once, the same on every machine.
class CloudNoise
{
public:
    static constexpr int size = 256;

    static const CloudNoise& shared();

    // One tile per unit of uv, filtered as a repeating linear sampler does.
    Vec2 at(const Vec2& uv) const;

    // Interleaved, size by size, for an RG16Float texture.
    Vector<std::uint16_t> halfTexels() const;

private:
    CloudNoise();

    Vector<Vec2> texels;
};
} // namespace EACPModels::Blocks
