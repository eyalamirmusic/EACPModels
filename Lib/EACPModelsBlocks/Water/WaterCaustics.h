#pragma once

#include "CausticKernels.h"
#include "CausticMaths.h"

#include <optional>

// The moving web of light water throws: the sun followed through the surface
// that is drawn, its ripples and its wind, once a frame in compute. getField
// is what the scene under and over the water reads it from through a
// CausticReceiver (CausticSampling.h).
namespace EACPModels::Blocks
{
class WaterCaustics final
{
public:
    WaterCaustics();

    // Keeps these float4 records at the start of the field's buffer, ahead of
    // its cells, for a program that reads them from a storage buffer already
    // and has none to spare for the caustics.
    explicit WaterCaustics(const Vector<float>& leadingRecordsToKeep);
    ~WaterCaustics();
    WaterCaustics(WaterCaustics&&) noexcept;
    WaterCaustics& operator=(WaterCaustics&&) noexcept;

    // Other records to lead with, keeping the kernels built. There is no
    // field until the next render.
    void setLeadingRecords(const Vector<float>& records);

    // Records the light of the water as it is into the pass, after the
    // ripples' own steps. False, and no field, without a device, when the
    // kernels did not build or when the sun is too low to reach the water.
    bool render(GPU::ComputePass& pass,
                const CausticSettings& settings,
                const RippleField& ripples,
                float timeSeconds);

    // No light, so the field is off until the next render.
    void clear() { field = {}; }

    // The latest light, valid to draw once the pass given to render ended.
    const CausticField& getField() const { return field; }

    // The bytes of its buffers, 0 before the first render.
    std::int64_t allocatedBytes() const;

private:
    bool prepare(int columns, int rows);

    OwningPointer<CausticClearKernel> clearKernel;
    OwningPointer<CausticPhotonKernel> photonKernel;
    OwningPointer<CausticResolveKernel> resolveKernel;
    std::optional<GPU::Buffer> photons;
    std::optional<GPU::Buffer> light;
    std::optional<GPU::Buffer> noRipples;
    Vector<float> leadingRecords;
    int preparedCells = 0;
    CausticField field;
};
} // namespace EACPModels::Blocks
