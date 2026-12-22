#include "ShelterSampling.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

Float ShelterUniforms::heightOfCell(const InputBuffer& map, const Float2& cell) const
{
    auto held = min(max(cell, 0.f), max(grid.xy() - 1.f, 0.f));
    auto index = toUInt(held.y()) * toUInt(grid.x()) + toUInt(held.x());
    auto four = map.read4(toUInt(grid.z()) + (index >> 2u));
    auto lane = index % 4u;
    auto height = select(lane < 2u,
                         select(lane == 0u, four.x(), four.y()),
                         select(lane == 2u, four.z(), four.w()));
    auto isInside = isOn() && cell.x() >= 0.f && cell.y() >= 0.f
                    && cell.x() < grid.x() && cell.y() < grid.y();
    return select(isInside, height, ShelterMap::openSky);
}

Float ShelterUniforms::heightAt(const InputBuffer& map, const Float2& plan) const
{
    return heightOfCell(map, floor((plan - placement.xy()) * placement.zw()));
}

Float ShelterUniforms::opennessAt(const InputBuffer& map,
                                  const Float3& world,
                                  const Float3& normal) const
{
    auto cellSize = 1.f / min(placement.z(), placement.w());
    auto place = world + normal * (cellSize * 1.5f);
    auto cell =
        (float2(place.x(), place.z()) - placement.xy()) * placement.zw() - 0.5f;
    auto first = floor(cell);
    auto share = cell - first;

    // As high as a slope climbs across the cells read.
    auto limit = place.y() + 0.04f + cellSize * 0.5f;
    auto openAt = [&](float x, float z)
    {
        auto height = heightOfCell(map, float2(first.x() + x, first.y() + z));
        return select(height > limit, 0.f, 1.f);
    };
    return mix(mix(openAt(0.f, 0.f), openAt(1.f, 0.f), share.x()),
               mix(openAt(0.f, 1.f), openAt(1.f, 1.f), share.x()),
               share.y());
}
} // namespace EACPModels::Blocks
