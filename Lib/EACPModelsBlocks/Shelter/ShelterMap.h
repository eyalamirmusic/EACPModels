#pragma once

#include "../Common.h"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace EACPModels
{
struct Model;
}

namespace EACPModels::Blocks
{
// The rectangle of ground a ShelterMap covers, corner first, as x and z, and
// the cells across it.
struct ShelterGrid
{
    // A little past the bounds, with cells about this big unless that takes
    // more than maxCells along a side.
    static ShelterGrid
        over(const Bounds& bounds, float cellSize = 0.06f, int maxCells = 512);

    Vec2 origin {-8.f, -8.f};
    Vec2 size {16.f, 16.f};
    int columns = 256;
    int rows = 256;
};

// How high the highest surface stands over each point of the ground, seen
// from straight above: what is lower than that is out of the rain. Made once
// from geometry that stands still, on the CPU, so that a RainHits agrees with
// the emitter drawn beside it:
//
//   auto shelter = ShelterMap::fromModel(model);
//   auto rain = rainParticles();
//   rain.shelter = &shelter;
//
// The rain is taken to fall straight down, however the wind slants it.
class ShelterMap final
{
public:
    // The height over ground that nothing covers.
    static constexpr auto openSky = -1.0e6f;

    explicit ShelterMap(const ShelterGrid& gridToUse);

    // The default scene's triangles, in their rest pose. Rain falls through
    // the materials of the names given, such as leaves, whose cards would
    // each be a roof.
    static ShelterMap fromModel(const Model& model);
    static ShelterMap
        fromModel(const Model& model,
                  const ShelterGrid& grid,
                  std::initializer_list<std::string_view> openMaterials = {});

    void addTriangle(const Vec3& a, const Vec3& b, const Vec3& c);

    // A level surface the model has not got, such as a pool's water: without
    // it the pool's floor takes the rain.
    void addRectangle(const Vec2& origin, const Vec2& size, float height);

    // openSky off the grid too.
    float heightAt(const Vec2& plan) const;
    bool isSheltered(const Vec3& place) const;

    const ShelterGrid& getGrid() const { return grid; }

    // Row by row along x.
    const Vector<float>& getHeights() const { return heights; }

    // Different for every map and after every change to one.
    std::uint64_t getRevision() const { return revision; }

    // The heights, four to a float4, uploaded at the first call after a
    // change. Null without a device.
    const GPU::Buffer* getBuffer() const;

private:
    void markChanged();

    ShelterGrid grid;
    Vector<float> heights;
    std::uint64_t revision = 0;
    mutable std::optional<GPU::Buffer> buffer;
};
} // namespace EACPModels::Blocks
