#include "AtmosphereTextures.h"
#include "CloudNoise.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto largestHalf = 65504.f;
constexpr auto panelledWidth = ScatteringTable::columns * numScatteringPanels;

void writePanel(Vector<std::uint16_t>& halves,
                ScatteringPanel panel,
                const ScatteringTable& table,
                Vec3 ScatteringTable::Sample::* channel)
{
    auto toHalf = [](float value)
    { return GPU::halfFromFloat(std::clamp(value, 0.f, largestHalf)); };
    auto left = static_cast<int>(panel) * ScatteringTable::columns;

    for (int row = 0; row < ScatteringTable::rows; ++row)
        for (int column = 0; column < ScatteringTable::columns; ++column)
        {
            const auto& value = table.texel(column, row).*channel;
            auto index = (row * panelledWidth + left + column) * 4;
            halves[index] = toHalf(value.x);
            halves[index + 1] = toHalf(value.y);
            halves[index + 2] = toHalf(value.z);
            halves[index + 3] = GPU::halfFromFloat(1.f);
        }
}
} // namespace

void AtmosphereTextures::update(const Atmosphere& atmosphere)
{
    using Sample = ScatteringTable::Sample;

    auto& device = GPU::Device::shared();

    if (!device.isValid())
        return;

    if (!cloudNoise)
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = CloudNoise::size;
        descriptor.height = CloudNoise::size;
        descriptor.format = GPU::TextureFormat::RG16Float;
        descriptor.mipmapped = true;
        auto texels = CloudNoise::shared().halfTexels();
        cloudNoise.emplace(device.makeTexture(descriptor, texels.data()));
    }

    halves.resize(panelledWidth * ScatteringTable::rows * 4);
    writePanel(halves,
               ScatteringPanel::SunScattered,
               atmosphere.getSunScattering(),
               &Sample::scattered);
    writePanel(halves,
               ScatteringPanel::SunMie,
               atmosphere.getSunScattering(),
               &Sample::mie);
    writePanel(halves,
               ScatteringPanel::MoonScattered,
               atmosphere.getMoonScattering(),
               &Sample::scattered);
    writePanel(halves,
               ScatteringPanel::MoonMie,
               atmosphere.getMoonScattering(),
               &Sample::mie);

    latest = (latest + 1) % numInFlight;
    auto& target = scattering[latest];

    if (target)
    {
        target->update(halves.data());
        return;
    }

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = panelledWidth;
    descriptor.height = ScatteringTable::rows;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    target.emplace(device.makeTexture(descriptor, halves.data()));
}

bool AtmosphereTextures::isValid() const
{
    const auto& current = scattering[latest];
    return current && current->isValid() && cloudNoise && cloudNoise->isValid();
}

const GPU::Texture& AtmosphereTextures::getScattering() const
{
    return *scattering[latest];
}

const GPU::Texture& AtmosphereTextures::getCloudNoise() const
{
    return *cloudNoise;
}
} // namespace EACPModels::Blocks
