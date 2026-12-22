#include "Waterfall.h"

#include "../Program/VectorPacking.h"
#include "EffectPrograms.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr auto sheetColumns = 8;
constexpr auto sheetRows = 24;

// Above the still water, so that the foam is not level with its waves.
constexpr auto foamHeight = 0.012f;

Vector<EffectCornerVertex> gridCorners(int columns, int rows)
{
    auto corners = Vector<EffectCornerVertex> {};

    for (int row = 0; row <= rows; ++row)
        for (int column = 0; column <= columns; ++column)
            corners.add(
                {{2.f * static_cast<float>(column) / static_cast<float>(columns)
                      - 1.f,
                  static_cast<float>(row) / static_cast<float>(rows)}});

    return corners;
}

Vector<std::uint16_t> gridIndices(int columns, int rows)
{
    auto indices = Vector<std::uint16_t> {};

    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column)
        {
            auto first = row * (columns + 1) + column;
            auto below = first + columns + 1;

            for (auto index: {first, first + 1, below, below, first + 1, below + 1})
                indices.add(static_cast<std::uint16_t>(index));
        }

    return indices;
}

void setGrid(ComposedProgram& program, int columns, int rows)
{
    auto indices = gridIndices(columns, rows);
    program.setVertices(gridCorners(columns, rows));
    program.setIndices(indices.data(), indices.size());
}
} // namespace

float WaterfallSettings::airtime() const
{
    auto drop = std::max(source.y - landingLevel, 0.f);
    return std::sqrt(2.f * drop / std::max(gravity, 1e-3f));
}

Vec3 WaterfallSettings::landing() const
{
    auto place = source + direction * (speed * airtime() + bow);
    return {place.x, landingLevel, place.z};
}

Waterfall::Waterfall(const WaterfallSettings& settingsToUse)
    : settings(settingsToUse)
{
}

Waterfall::~Waterfall() = default;

bool Waterfall::prepare(const RenderPipelineDescriptor& pipeline)
{
    if (noise.get() == nullptr)
        return false;

    auto blended = effectPipeline(pipeline);
    auto sheetReady = sheet.prepare(blended,
                                    [](WaterfallSheetProgram& made)
                                    { setGrid(made, sheetColumns, sheetRows); });
    auto foamReady = foam.prepare(
        blended, [](WaterfallFoamProgram& made) { setGrid(made, 1, 1); });
    return sheetReady && foamReady;
}

void Waterfall::draw(RenderPass& pass, const SceneEffectView& view)
{
    if (flow <= 0.f || !sheet.isReady() || !foam.isReady())
        return;

    auto width = pass.targetWidth();
    auto height = pass.targetHeight();

    foam->effect.set(view, width, height, sunlight);
    foam->effect.noise = *noise.get();
    foam->landing =
        withW(settings.landing() + Vec3 {0.f, foamHeight, 0.f}, settings.foamReach);
    foam->look = Vec4 {flow, 0.5f * settings.width, settings.foamSpeed, 0.f};
    pass.draw(*foam);

    sheet->effect.set(view, width, height, sunlight);
    sheet->effect.noise = *noise.get();
    sheet->source =
        withW(settings.source, 0.5f * settings.width * (0.75f + 0.25f * flow));
    sheet->flowDirection = withW(settings.direction, settings.speed);
    sheet->shape =
        Vec4 {settings.airtime(), settings.gravity, settings.spread, settings.bow};
    sheet->look = Vec4 {flow, settings.refraction, settings.whiteness, 0.f};

    if (settings.mirror)
    {
        sheet->reflection.mirror =
            Vec4 {1.f, settings.mirror->level, settings.mirror->roughness, 0.f};
        pass.draw(*sheet);
    }

    sheet->reflection.mirror = Vec4 {};
    pass.draw(*sheet);
}
} // namespace EACPModels::Blocks
