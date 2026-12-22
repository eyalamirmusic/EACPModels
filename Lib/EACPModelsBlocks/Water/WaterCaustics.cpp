#include "WaterCaustics.h"

namespace EACPModels::Blocks
{
namespace
{
constexpr auto floatsPerRecord = 4;

// `numbers` zeroes after what leads them.
GPU::Buffer makeCells(int numbers, const Vector<float>& leading = {})
{
    auto contents = leading;
    contents.resize(leading.size() + numbers, 0.f);
    return GPU::Device::shared().makeBuffer(contents, GPU::BufferUsage::Storage);
}
} // namespace

WaterCaustics::WaterCaustics() = default;
WaterCaustics::WaterCaustics(const Vector<float>& leadingRecordsToKeep)
    : leadingRecords(leadingRecordsToKeep)
{
}

WaterCaustics::~WaterCaustics() = default;
WaterCaustics::WaterCaustics(WaterCaustics&&) noexcept = default;
WaterCaustics& WaterCaustics::operator=(WaterCaustics&&) noexcept = default;

void WaterCaustics::setLeadingRecords(const Vector<float>& records)
{
    clear();
    leadingRecords = records;
    light.reset();
    preparedCells = 0;
}

bool WaterCaustics::prepare(int columns, int rows)
{
    if (!GPU::Device::shared().isValid())
        return false;

    if (!resolveKernel)
    {
        clearKernel = makeOwned<CausticClearKernel>();
        clearKernel->prepare();
        photonKernel = makeOwned<CausticPhotonKernel>();
        photonKernel->prepare();
        resolveKernel = makeOwned<CausticResolveKernel>();
        resolveKernel->prepare();
        noRipples = makeCells(4);
    }

    if (!clearKernel->isValid() || !photonKernel->isValid()
        || !resolveKernel->isValid())
        return false;

    auto cells = columns * rows;

    if (preparedCells != cells)
    {
        photons = makeCells(cells * causticLayers);
        light = makeCells(cells * causticLayers, leadingRecords);
        preparedCells = cells;
    }

    return photons->isValid() && light->isValid() && noRipples->isValid();
}

bool WaterCaustics::render(GPU::ComputePass& pass,
                           const CausticSettings& settingsToUse,
                           const RippleField& ripples,
                           float timeSeconds)
{
    clear();
    auto settings = sanitizeCausticSettings(settingsToUse);

    if (!reachesWater(settings.sunTravel)
        || !prepare(settings.columns, settings.rows))
        return false;

    auto start = leadingRecords.size() / floatsPerRecord;
    auto lit = makeCausticField(settings, &*light, start);
    const auto& travel = settings.sunTravel;

    clearKernel->photons = *photons;
    pass.dispatch(*clearKernel, settings.columns, settings.rows);

    photonKernel->ripples.field = *noRipples;
    photonKernel->ripples.set(ripples);
    photonKernel->wind.set(settings.wind, timeSeconds);
    photonKernel->photons = *photons;
    photonKernel->placement = Vec4 {lit.placement.x,
                                    lit.placement.y,
                                    1.f / lit.placement.z,
                                    1.f / lit.placement.w};
    photonKernel->grid = lit.grid;
    photonKernel->sun =
        Vec4 {travel.x, travel.y, travel.z, settings.rippleSteepness};
    photonKernel->drift = lit.drift;
    photonKernel->layers = lit.layers;
    pass.dispatch(*photonKernel,
                  settings.columns * causticPhotonsPerSide,
                  settings.rows * causticPhotonsPerSide);

    resolveKernel->photons = *photons;
    resolveKernel->light = *light;
    resolveKernel->start = static_cast<std::uint32_t>(start);
    pass.dispatch(*resolveKernel, settings.columns, settings.rows);

    field = lit;
    return true;
}

std::int64_t WaterCaustics::allocatedBytes() const
{
    auto bytes = std::int64_t {0};

    for (const auto* buffer: {&photons, &light, &noRipples})
        bytes += buffer->has_value() ? (*buffer)->size() : 0;

    return bytes;
}
} // namespace EACPModels::Blocks
