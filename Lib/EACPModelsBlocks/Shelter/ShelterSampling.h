#pragma once

#include "ShelterMap.h"

// Reading a ShelterMap from a shader of any stage: a storage buffer, which
// may hold other records ahead of the heights, and two float4s.
namespace EACPModels::Blocks
{
struct ShelterUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksShelterPlacement", placement);
        visitor("blocksShelterGrid", grid);
    }

    // Null for open sky everywhere. firstRecord is where the heights start in
    // the buffer read, in float4s.
    void set(const ShelterMap* map, int firstRecord = 0)
    {
        if (map == nullptr)
        {
            placement = Vec4 {0.f, 0.f, 1.f, 1.f};
            grid = Vec4 {1.f, 1.f, 0.f, 0.f};
            return;
        }

        const auto& shape = map->getGrid();
        auto columns = static_cast<float>(shape.columns);
        auto rows = static_cast<float>(shape.rows);
        placement = Vec4 {shape.origin.x,
                          shape.origin.y,
                          columns / shape.size.x,
                          rows / shape.size.y};
        grid = Vec4 {columns, rows, static_cast<float>(firstRecord), 1.f};
    }

    GPU::Bool isOn() const { return grid.w() > 0.5f; }

    // ShelterMap::heightAt.
    GPU::Float heightAt(const GPU::InputBuffer& map, const GPU::Float2& plan) const;

    // How open to the sky a point of a surface is, from 0 under a roof to 1,
    // softened over a cell. The surface's unit normal keeps a wall's face
    // from counting as under the wall.
    GPU::Float opennessAt(const GPU::InputBuffer& map,
                          const GPU::Float3& world,
                          const GPU::Float3& normal) const;

    GPU::Uniform<GPU::Float4> placement;
    GPU::Uniform<GPU::Float4> grid;

private:
    GPU::Float heightOfCell(const GPU::InputBuffer& map,
                            const GPU::Float2& cell) const;
};
} // namespace EACPModels::Blocks
