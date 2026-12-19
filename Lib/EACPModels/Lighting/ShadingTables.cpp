#include "ShadingTables.h"

#include "SheenBrdf.h"

#include <EACPModels/Threads/Concurrently.h>

namespace EACPModels
{
namespace
{
void fillRecordRow(Vector<float>& records, int row)
{
    auto last = static_cast<float>(ltcTableSize - 1);

    for (int column = 0; column < ltcTableSize; ++column)
    {
        auto texel = row * ltcTableSize + column;
        auto* inverse =
            records.data() + (ShadingTables::inverseMatrices + texel) * 4;
        for (int i = 0; i < 4; ++i)
            inverse[i] = ltcInverseMatrices[texel * 4 + i];

        auto roughness = static_cast<float>(column) / last;
        auto sinParameter = static_cast<float>(row) / last;
        auto nDotV = 1.f - sinParameter * sinParameter;

        auto* magnitude = records.data() + (ShadingTables::magnitudes + texel) * 4;
        magnitude[0] = ltcMagnitudes[texel * 2];
        magnitude[1] = ltcMagnitudes[texel * 2 + 1];
        magnitude[2] = sheenDirectionalAlbedo(nDotV, roughness, 256);
    }
}

Vector<float> makeRecords()
{
    auto records = Vector<float> {};
    records.resize(ShadingTables::recordCount * 4, 0.f);

    forEachConcurrently(ltcTableSize,
                        [&records](int row) { fillRecordRow(records, row); });
    return records;
}
} // namespace

const Vector<float>& shadingTableRecords()
{
    static const auto records = makeRecords();
    return records;
}
} // namespace EACPModels
