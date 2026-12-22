#pragma once

#include "Atmosphere.h"

#include <array>
#include <cstdint>
#include <optional>

namespace EACPModels::Blocks
{
// An Atmosphere's tables on the GPU: one small RGBA16Float texture (70 KB)
// and the clouds' noise, both filterable on every device eacp runs on. Call
// update() after the atmosphere changed and before drawing with it; frames
// still in flight keep the tables they were recorded with.
class AtmosphereTextures
{
public:
    void update(const Atmosphere& atmosphere);

    // False until updated with a working device.
    bool isValid() const;

    const GPU::Texture& getScattering() const;
    const GPU::Texture& getCloudNoise() const;

private:
    static constexpr int numInFlight = 4;

    std::array<std::optional<GPU::Texture>, numInFlight> scattering;
    std::optional<GPU::Texture> cloudNoise;
    Vector<std::uint16_t> halves;
    int latest = 0;
};

// Where the four tables sit side by side in the scattering texture.
enum class ScatteringPanel
{
    SunScattered = 0,
    SunMie = 1,
    MoonScattered = 2,
    MoonMie = 3
};

inline constexpr auto numScatteringPanels = 4;
} // namespace EACPModels::Blocks
