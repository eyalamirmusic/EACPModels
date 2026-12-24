#pragma once

#include "../GpuModel.h"

#include <EACPModelsBlocks/Wind/Wind.h>
#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <optional>

namespace EACPModels::Render
{
// One primitive drawn into the shadow maps: where it is this frame and how it
// deforms. Blended materials cast no shadow, and the renderer leaves them out.
struct ShadowCaster
{
    const GpuPrimitive* primitive = nullptr;
    const GpuMaterial* material = nullptr;
    Mat4 worldMatrix;
    std::optional<GPU::BufferRange> jointPalette;
    Span<const float> morphWeights;

    // What jointPalette holds; a skinned caster without it counts as moving.
    Span<const Mat4> joints;

    // An instanced node's batch, drawn at worldMatrix by one instanced draw;
    // null for a single draw.
    const InstanceBatch* instances = nullptr;

    // RenderOptions::wind, where the material sways; still otherwise.
    Blocks::WindValues wind;
};

// What one shadow map is drawn from, apart from its casters: a map drawn from
// an equal one, with casters that did not change, is the same map.
struct ShadowViewVolume
{
    bool operator==(const ShadowViewVolume&) const = default;

    Mat4 viewProjection;

    // Casters with a smaller bounding radius, in world units, are left out.
    float smallestRadius = 0.f;

    // How far, in world units, a caster's level of detail may stray from its
    // finest.
    float detailError = 0.f;
    bool cullCasters = true;

    // The map's Blocks generation and the model's GpuModel::uploadId.
    int mapGeneration = 0;
    std::uint64_t modelUpload = 0;
};

// The casters one shadow map (a cascade, a spot light's layer or a cube face)
// draws, kept between frames to tell when the map has to be drawn again.
class ShadowView
{
public:
    struct Caster
    {
        // The instances left after culling: transforms holds them when some
        // were culled, otherwise the draw reads its batch's own buffer.
        int count = 0;
        int culled = 0;
        Vector<Blocks::InstanceTransform> transforms;

        // The level of detail all of them are drawn at.
        int level = 0;

        const GpuPrimitive* primitive = nullptr;
        const InstanceBatch* instances = nullptr;
        Mat4 worldMatrix;
        Vector<float> cutout;
        Vector<Mat4> joints;
        Vector<float> morphWeights;
        Blocks::WindValues wind;
    };

    // Works out what each caster draws into the volume, testing again only
    // the casters that changed since the last call. True when the map would
    // not come out as it did then.
    bool update(const ShadowViewVolume& volume, Span<const ShadowCaster> casters);

    // Whether the last update was for this very volume.
    bool isFor(const ShadowViewVolume& volume) const;

    // Whether it was for the same map and model, seen from anywhere.
    bool isForMapOf(const ShadowViewVolume& volume) const;

    // Makes the next update return true.
    void forget() { drawnVolume.reset(); }

    // One per caster of the last update, in their order.
    const Vector<Caster>& getCasters() const { return drawn; }

private:
    std::optional<ShadowViewVolume> drawnVolume;
    Vector<Caster> drawn;
};
} // namespace EACPModels::Render
