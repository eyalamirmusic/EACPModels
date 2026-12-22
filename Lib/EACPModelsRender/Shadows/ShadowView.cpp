#include "ShadowView.h"

#include "../DrawCulling.h"

#include <algorithm>

namespace EACPModels::Render
{
namespace
{
bool isDeformed(const ShadowCaster& caster)
{
    return caster.jointPalette.has_value() || caster.primitive->hasMorphTargets();
}

// What of a masked material cuts holes in its shadow; empty for the rest.
void writeCutout(const GpuMaterial& material, Vector<float>& cutout)
{
    cutout.clear();

    if (material.alphaMode != AlphaMode::Mask)
        return;

    const auto& slot = material.baseColour;
    const auto& uv = slot.uvTransform;

    for (auto value: {material.alphaCutoff,
                      material.baseColourFactor.w,
                      static_cast<float>(slot.texture),
                      static_cast<float>(slot.sampler),
                      static_cast<float>(slot.texCoord),
                      uv.row0.x,
                      uv.row0.y,
                      uv.row0.z,
                      uv.row1.x,
                      uv.row1.y,
                      uv.row1.z})
        cutout.add(value);
}

bool sameCutout(const Vector<float>& a, const Vector<float>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

void keepAll(ShadowView::Caster& drawn)
{
    drawn.transforms.clear();
    drawn.culled = 0;
    drawn.count = drawn.instances != nullptr ? drawn.instances->count() : 1;
}

void cullSingle(const ShadowViewVolume& volume,
                const Blocks::Frustum& frustum,
                const Blocks::BoundingSphere& sphere,
                float scale,
                ShadowView::Caster& drawn)
{
    if (sphere.radius * scale < volume.smallestRadius
        || !frustum.containsBox(drawn.primitive->bounds))
    {
        drawn.count = 0;
        drawn.culled = 1;
    }
}

void cullInstances(const ShadowViewVolume& volume,
                   const Blocks::Frustum& frustum,
                   const Blocks::BoundingSphere& sphere,
                   float scale,
                   ShadowView::Caster& drawn)
{
    const auto& placements = drawn.instances->placements.instancesOf(0);

    for (int i = 0; i < placements.transforms.size(); ++i)
    {
        auto instanceScale = placements.boundingScales[i];
        const auto& transform = placements.transforms[i];

        if (sphere.radius * instanceScale * scale >= volume.smallestRadius
            && Blocks::isInstanceInFrustum(
                frustum, sphere, transform, instanceScale))
            drawn.transforms.add(transform);
    }

    drawn.culled = drawn.count - drawn.transforms.size();
    drawn.count = drawn.transforms.size();

    if (drawn.culled == 0)
        drawn.transforms.clear();
}

void cullInto(const ShadowViewVolume& volume,
              bool deformed,
              ShadowView::Caster& drawn)
{
    keepAll(drawn);

    const auto& primitive = *drawn.primitive;

    if (isVanished(primitive, deformed, drawn.worldMatrix, drawn.instances))
    {
        drawn.culled = drawn.count;
        drawn.count = 0;
        return;
    }

    if (!volume.cullCasters || !staysInsideBounds(primitive, deformed))
        return;

    auto frustum = localFrustum(volume.viewProjection, drawn.worldMatrix);
    auto sphere = Blocks::boundingSphereOf(primitive.bounds);
    auto scale = Blocks::largestAxisScale(drawn.worldMatrix);

    if (drawn.instances != nullptr)
        cullInstances(volume, frustum, sphere, scale, drawn);
    else
        cullSingle(volume, frustum, sphere, scale, drawn);
}
} // namespace

bool ShadowView::isFor(const ShadowViewVolume& volume) const
{
    return drawnVolume == volume;
}

bool ShadowView::update(const ShadowViewVolume& volume,
                        Span<const ShadowCaster> casters)
{
    auto count = static_cast<int>(casters.size());
    auto testsAll = !isFor(volume) || drawn.size() != count;
    auto changed = testsAll;
    auto cutout = Vector<float> {};

    drawnVolume = volume;
    drawn.resize(count);

    for (int i = 0; i < count; ++i)
    {
        const auto& caster = casters[i];
        auto& kept = drawn[i];
        auto deformed = isDeformed(caster);
        writeCutout(*caster.material, cutout);

        auto same = !testsAll && !deformed && kept.primitive == caster.primitive
                    && kept.instances == caster.instances
                    && kept.worldMatrix == caster.worldMatrix
                    && sameCutout(kept.cutout, cutout);

        if (same)
            continue;

        auto wasDrawn = kept.count > 0;
        kept.primitive = caster.primitive;
        kept.instances = caster.instances;
        kept.worldMatrix = caster.worldMatrix;
        kept.cutout = cutout;
        cullInto(volume, deformed, kept);
        changed = changed || wasDrawn || kept.count > 0;
    }

    return changed;
}
} // namespace EACPModels::Render
