#include "ShadingTables.h"

#include "BurleyDiffusion.h"
#include "SheenBrdf.h"

#include <EACPModels/Threads/Concurrently.h>

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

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

constexpr auto skinWrapTableSamples = 128;

struct SkinWrapRing final
{
    float cosine = 1.f;
    float sine = 0.f;
    float share = 0.f;
};

// Rings about a point of the unit sphere, at chords spread as the profile's
// wider exponential, each with its share of the light that reaches the point.
Vector<SkinWrapRing> skinWrapRings(float scaledCurvature, int sampleCount)
{
    auto rings = Vector<SkinWrapRing> {};
    auto spread = scaledCurvature * 3.f;
    auto covered = 1.f - std::exp(-2.f / spread);
    auto total = 0.f;

    for (int sample = 0; sample < sampleCount; ++sample)
    {
        auto along =
            (static_cast<float>(sample) + 0.5f) / static_cast<float>(sampleCount);
        auto left = 1.f - along * covered;
        auto chord = std::min(-spread * std::log(left), 2.f);
        auto share = burleyDiffusion(chord, scaledCurvature) * chord / left;
        auto halfChord = chord * 0.5f;

        rings.add({1.f - chord * halfChord,
                   chord * std::sqrt(std::max(1.f - halfChord * halfChord, 0.f)),
                   share});
        total += share;
    }

    for (auto& ring: rings)
        ring.share /= total;

    return rings;
}

// The mean of max(n . l, 0) around a ring: with n . l = a + b cos(angle), the
// integral of the part above 0.
float skinWrapRingLight(float nDotL, float sine, const SkinWrapRing& ring)
{
    auto a = nDotL * ring.cosine;
    auto b = sine * ring.sine;

    if (a >= b)
        return a;

    if (a <= -b)
        return 0.f;

    auto lit = std::acos(-a / b);
    return std::max((a * lit + b * std::sin(lit)) / eacp::Maths::pi, 0.f);
}

float skinWrapLightFrom(const Vector<SkinWrapRing>& rings, float nDotL)
{
    auto sine = std::sqrt(std::max(1.f - nDotL * nDotL, 0.f));
    auto light = 0.f;

    for (const auto& ring: rings)
        light += skinWrapRingLight(nDotL, sine, ring) * ring.share;

    return light;
}

using SkinWrapNodes = Array<float, ShadingTables::skinWrapColumns + 1>;

SkinWrapNodes makeSkinWrapNodes(int row)
{
    auto height =
        static_cast<float>(row) / static_cast<float>(ShadingTables::skinWrapRows);
    auto rings = row > 0 ? skinWrapRings(height * height, skinWrapTableSamples)
                         : Vector<SkinWrapRing> {{1.f, 0.f, 1.f}};
    auto nodes = SkinWrapNodes {};

    for (int column = 0; column <= ShadingTables::skinWrapColumns; ++column)
    {
        auto along = static_cast<float>(column)
                     / static_cast<float>(ShadingTables::skinWrapColumns);
        nodes[column] = skinWrapLightFrom(rings, along * 2.f - 1.f);
    }

    return nodes;
}

void fillSkinWrapRow(Vector<float>& records, int row)
{
    auto low = makeSkinWrapNodes(row);
    auto high = makeSkinWrapNodes(row + 1);

    for (int column = 0; column < ShadingTables::skinWrapColumns; ++column)
    {
        auto cell = row * ShadingTables::skinWrapColumns + column;
        auto* corners = records.data() + (ShadingTables::skinWrap + cell) * 4;
        corners[0] = low[column];
        corners[1] = low[column + 1];
        corners[2] = high[column];
        corners[3] = high[column + 1];
    }
}

Vector<float> makeRecords()
{
    auto records = Vector<float> {};
    records.resize(ShadingTables::recordCount * 4, 0.f);

    forEachConcurrently(ltcTableSize,
                        [&records](int row) { fillRecordRow(records, row); });
    forEachConcurrently(ShadingTables::skinWrapRows,
                        [&records](int row) { fillSkinWrapRow(records, row); });
    return records;
}
} // namespace

float skinWrappedLight(float nDotL, float scaledCurvature, int sampleCount)
{
    auto cosine = std::clamp(nDotL, -1.f, 1.f);

    if (scaledCurvature <= burleyShortestShape)
        return std::max(cosine, 0.f);

    return skinWrapLightFrom(
        skinWrapRings(scaledCurvature, std::max(sampleCount, 1)), cosine);
}

float skinWrapAt(float nDotL, float scaledCurvature)
{
    constexpr auto columns = ShadingTables::skinWrapColumns;
    constexpr auto rows = ShadingTables::skinWrapRows;

    auto u = (std::clamp(nDotL, -1.f, 1.f) * 0.5f + 0.5f) * columns;
    auto v = std::sqrt(std::clamp(scaledCurvature, 0.f, 1.f)) * rows;
    auto column = std::min(static_cast<int>(u), columns - 1);
    auto row = std::min(static_cast<int>(v), rows - 1);
    auto x = u - static_cast<float>(column);
    auto y = v - static_cast<float>(row);

    const auto* corners = shadingTableRecords().data()
                          + (ShadingTables::skinWrap + row * columns + column) * 4;
    auto low = std::lerp(corners[0], corners[1], x);
    auto high = std::lerp(corners[2], corners[3], x);
    return std::lerp(low, high, y);
}

const Vector<float>& shadingTableRecords()
{
    static const auto records = makeRecords();
    return records;
}
} // namespace EACPModels
