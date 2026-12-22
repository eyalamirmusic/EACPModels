#include "ShelterMap.h"

#include <EACPModels/Extraction/MeshExtraction.h>
#include <EACPModels/Model/Model.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto margin = 0.25f;

// How far under a surface a point still counts as on it.
constexpr auto surfaceTolerance = 0.02f;

std::uint64_t nextRevision()
{
    static auto last = std::atomic<std::uint64_t> {0};
    return ++last;
}

int cellsAlong(float length, float cellSize, int maxCells)
{
    auto cells = std::ceil(length / std::max(cellSize, 1e-3f));
    return static_cast<int>(
        std::clamp(cells, 1.f, static_cast<float>(std::max(maxCells, 1))));
}

struct CellSpan
{
    int first = 0;
    int last = -1;
};

// The cells whose centres lie between two coordinates.
CellSpan centresWithin(float low, float high, float origin, float cell, int count)
{
    auto toCells = [&](float at) { return (at - origin) / cell - 0.5f; };
    auto limit = static_cast<float>(count);
    return {
        static_cast<int>(std::ceil(std::clamp(toCells(low), 0.f, limit))),
        static_cast<int>(std::floor(std::clamp(toCells(high), -1.f, limit - 1.f)))};
}
} // namespace

ShelterGrid ShelterGrid::over(const Bounds& bounds, float cellSize, int maxCells)
{
    auto grid = ShelterGrid {};
    grid.origin = {bounds.minimum.x - margin, bounds.minimum.z - margin};
    grid.size = {bounds.maximum.x + margin - grid.origin.x,
                 bounds.maximum.z + margin - grid.origin.y};
    grid.columns = cellsAlong(grid.size.x, cellSize, maxCells);
    grid.rows = cellsAlong(grid.size.y, cellSize, maxCells);
    return grid;
}

ShelterMap::ShelterMap(const ShelterGrid& gridToUse)
    : grid(gridToUse)
{
    grid.columns = std::max(grid.columns, 1);
    grid.rows = std::max(grid.rows, 1);
    grid.size = {std::max(grid.size.x, 1e-3f), std::max(grid.size.y, 1e-3f)};
    heights.resize(grid.columns * grid.rows, openSky);
    markChanged();
}

ShelterMap ShelterMap::fromModel(const Model& model)
{
    auto bounds = Bounds {};

    for (const auto& mesh: extractMeshes(model))
        if (mesh.getNumVertices() > 0)
        {
            bounds.include(mesh.bounds.minimum);
            bounds.include(mesh.bounds.maximum);
        }

    return fromModel(model, ShelterGrid::over(bounds));
}

ShelterMap
    ShelterMap::fromModel(const Model& model,
                          const ShelterGrid& grid,
                          std::initializer_list<std::string_view> openMaterials)
{
    auto map = ShelterMap {grid};
    auto isOpen = [&](std::string_view material)
    {
        return std::find(openMaterials.begin(), openMaterials.end(), material)
               != openMaterials.end();
    };

    for (const auto& mesh: extractMeshes(model))
    {
        if (isOpen(mesh.materialName))
            continue;

        for (int corner = 0; corner + 2 < mesh.indices.size(); corner += 3)
        {
            auto at = [&](int offset) -> const Vec3&
            {
                return mesh
                    .positions[static_cast<int>(mesh.indices[corner + offset])];
            };
            map.addTriangle(at(0), at(1), at(2));
        }
    }

    return map;
}

void ShelterMap::markChanged()
{
    revision = nextRevision();
    buffer.reset();
}

void ShelterMap::addTriangle(const Vec3& a, const Vec3& b, const Vec3& c)
{
    auto area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);

    if (!(std::abs(area) > 1e-12f))
        return;

    auto cellX = grid.size.x / static_cast<float>(grid.columns);
    auto cellZ = grid.size.y / static_cast<float>(grid.rows);
    auto across = centresWithin(std::min({a.x, b.x, c.x}),
                                std::max({a.x, b.x, c.x}),
                                grid.origin.x,
                                cellX,
                                grid.columns);
    auto along = centresWithin(std::min({a.z, b.z, c.z}),
                               std::max({a.z, b.z, c.z}),
                               grid.origin.y,
                               cellZ,
                               grid.rows);

    // Neighbours both take the centres on the edge they share.
    constexpr auto edge = -1e-4f;

    for (int row = along.first; row <= along.last; ++row)
        for (int column = across.first; column <= across.last; ++column)
        {
            auto x = grid.origin.x + (static_cast<float>(column) + 0.5f) * cellX;
            auto z = grid.origin.y + (static_cast<float>(row) + 0.5f) * cellZ;
            auto shareB = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
            auto shareC = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / area;

            if (shareB < edge || shareC < edge || shareB + shareC > 1.f - edge)
                continue;

            auto& height = heights[row * grid.columns + column];
            height =
                std::max(height, a.y + (b.y - a.y) * shareB + (c.y - a.y) * shareC);
        }

    markChanged();
}

void ShelterMap::addRectangle(const Vec2& origin, const Vec2& size, float height)
{
    auto corner = Vec3 {origin.x, height, origin.y};
    auto across = corner + Vec3 {size.x, 0.f, 0.f};
    auto along = corner + Vec3 {0.f, 0.f, size.y};
    addTriangle(corner, across, along);
    addTriangle(along, across, across + Vec3 {0.f, 0.f, size.y});
}

float ShelterMap::heightAt(const Vec2& plan) const
{
    auto cellsPerX = static_cast<float>(grid.columns) / grid.size.x;
    auto cellsPerZ = static_cast<float>(grid.rows) / grid.size.y;
    auto column = std::floor((plan.x - grid.origin.x) * cellsPerX);
    auto row = std::floor((plan.y - grid.origin.y) * cellsPerZ);

    if (!(column >= 0.f && row >= 0.f && column < static_cast<float>(grid.columns)
          && row < static_cast<float>(grid.rows)))
        return openSky;

    return heights[static_cast<int>(row) * grid.columns + static_cast<int>(column)];
}

bool ShelterMap::isSheltered(const Vec3& place) const
{
    return heightAt({place.x, place.z}) > place.y + surfaceTolerance;
}

const GPU::Buffer* ShelterMap::getBuffer() const
{
    if (!buffer.has_value() && GPU::Device::shared().isValid())
    {
        auto records = heights;
        records.resize((heights.size() + 3) / 4 * 4, openSky);
        buffer.emplace(
            GPU::Device::shared().makeBuffer(records, GPU::BufferUsage::Storage));
    }

    return buffer.has_value() && buffer->isValid() ? &*buffer : nullptr;
}
} // namespace EACPModels::Blocks
