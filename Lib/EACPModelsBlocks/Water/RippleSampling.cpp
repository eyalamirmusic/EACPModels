#include "RippleSampling.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
// The four cells around a point and how far it lies between them.
struct RippleFootprint
{
    // The cell dx, dz from the first of the four, held inside the grid.
    UInt cellAt(int dx, int dz) const
    {
        auto x = clamp(first.x() + static_cast<float>(dx), 0.f, last.x());
        auto z = clamp(first.y() + static_cast<float>(dz), 0.f, last.y());
        return toUInt(z) * toUInt(columns) + toUInt(x);
    }

    auto between(const auto& v00,
                 const auto& v10,
                 const auto& v01,
                 const auto& v11) const
    {
        return mix(
            mix(v00, v10, fraction.x()), mix(v01, v11, fraction.x()), fraction.y());
    }

    Float columns;
    Float2 last;
    Float2 first;
    Float2 fraction;
};

RippleFootprint rippleFootprint(const RippleLookup& lookup, const Float2& world)
{
    auto last = lookup.grid.xy() - 1.f;
    auto cell = (world - lookup.placement.xy()) * lookup.placement.zw() - 0.5f;
    auto held = min(max(cell, 0.f), last);
    auto first = floor(held);
    return {lookup.grid.x(), last, first, held - first};
}

// Height and velocity at the time drawn, a lag before the last step's: the
// step moved the height by the velocity it left.
Float2 rippleStateAt(const RippleLookup& lookup, const UInt& cell)
{
    auto state = lookup.field.read2(cell);
    return float2(state.x() - state.y() * lookup.grid.z(), state.y());
}
} // namespace

Float3 RippleSample::normal(const Float& steepness) const
{
    return normalize(float3(-slope.x() * steepness, 1.f, -slope.y() * steepness));
}

Float3 RippleSample::normal() const
{
    return normalize(float3(-slope.x(), 1.f, -slope.y()));
}

Bool ripplesCover(const RippleLookup& lookup, const Float2& world)
{
    auto cell = (world - lookup.placement.xy()) * lookup.placement.zw();
    return lookup.grid.w() > 0.5f && cell.x() >= 0.f && cell.y() >= 0.f
           && cell.x() <= lookup.grid.x() && cell.y() <= lookup.grid.y();
}

Float sampleRippleHeight(const RippleLookup& lookup, const Float2& world)
{
    auto footprint = rippleFootprint(lookup, world);
    auto heightAt = [&](int dx, int dz)
    { return rippleStateAt(lookup, footprint.cellAt(dx, dz)).x(); };
    return footprint.between(
        heightAt(0, 0), heightAt(1, 0), heightAt(0, 1), heightAt(1, 1));
}

RippleSample sampleRipples(const RippleLookup& lookup, const Float2& world)
{
    auto footprint = rippleFootprint(lookup, world);
    auto stateAt = [&](int dx, int dz)
    { return rippleStateAt(lookup, footprint.cellAt(dx, dz)); };

    auto s00 = stateAt(0, 0);
    auto s10 = stateAt(1, 0);
    auto s01 = stateAt(0, 1);
    auto s11 = stateAt(1, 1);
    auto state = footprint.between(s00, s10, s01, s11);

    // Central differences at each of the four cells.
    auto riseX = footprint.between(s10.x() - stateAt(-1, 0).x(),
                                   stateAt(2, 0).x() - s00.x(),
                                   s11.x() - stateAt(-1, 1).x(),
                                   stateAt(2, 1).x() - s01.x());
    auto riseZ = footprint.between(s01.x() - stateAt(0, -1).x(),
                                   s11.x() - stateAt(1, -1).x(),
                                   stateAt(0, 2).x() - s00.x(),
                                   stateAt(1, 2).x() - s10.x());
    auto slope = float2(riseX, riseZ) * lookup.placement.zw() * 0.5f;
    return {state.x(), state.y(), slope};
}
} // namespace EACPModels::Blocks
