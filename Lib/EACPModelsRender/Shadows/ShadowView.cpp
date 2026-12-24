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

template <typename T>
bool sameValues(const Vector<T>& kept, Span<const T> now)
{
    return std::equal(kept.begin(), kept.end(), now.begin(), now.end());
}

template <typename T>
void keepValues(Vector<T>& kept, Span<const T> now)
{
    kept.clear();

    for (const auto& value: now)
        kept.add(value);
}

bool samePose(const ShadowView::Caster& kept, const ShadowCaster& caster)
{
    auto isUnknown = caster.jointPalette.has_value() && caster.joints.empty();
    return !isUnknown && sameValues(kept.joints, caster.joints)
           && sameValues(kept.morphWeights, caster.morphWeights);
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
    drawn.level = 0;
    drawn.count = drawn.instances != nullptr ? drawn.instances->count() : 1;
}

// A cascade's texels are as large wherever a caster stands, so its instances
// share the level the largest of them needs.
int levelIn(const ShadowViewVolume& volume, const ShadowView::Caster& drawn)
{
    if (volume.detailError <= 0.f || drawn.primitive->coarserLevels.empty())
        return 0;

    auto scale = Blocks::largestAxisScale(drawn.worldMatrix);

    if (drawn.instances != nullptr)
    {
        const auto& scales =
            drawn.instances->placements.instancesOf(0).boundingScales;
        scale *= *std::max_element(scales.begin(), scales.end());
    }

    return scale > 0.f ? drawn.primitive->levelWithin(volume.detailError / scale)
                       : 0;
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

// The wind moves a caster in world units whatever its scale, so it is tested
// where it stands rather than in its own space.
void cullSwaying(const ShadowViewVolume& volume,
                 const Blocks::BoundingSphere& sphere,
                 float longestShift,
                 ShadowView::Caster& drawn)
{
    auto frustum = Blocks::Frustum::fromViewProjection(
        volume.viewProjection, Blocks::FrustumPlanes::SidesNearAndFar);
    auto isInView = [&](const Blocks::BoundingSphere& placed)
    {
        return placed.radius >= volume.smallestRadius
               && frustum.containsSphere(placed.centre,
                                         placed.radius + longestShift);
    };

    if (drawn.instances == nullptr)
    {
        if (!isInView(Blocks::transformedSphere(sphere, drawn.worldMatrix)))
        {
            drawn.count = 0;
            drawn.culled = 1;
        }

        return;
    }

    const auto& placements = drawn.instances->placements.instancesOf(0);

    for (const auto& transform: placements.transforms)
    {
        auto inNode = Blocks::transformedSphere(sphere, transform.modelMatrix());

        if (isInView(Blocks::transformedSphere(inNode, drawn.worldMatrix)))
            drawn.transforms.add(transform);
    }

    drawn.culled = drawn.count - drawn.transforms.size();
    drawn.count = drawn.transforms.size();

    if (drawn.culled == 0)
        drawn.transforms.clear();
}

// Whether two winds move a caster to the same place in a shadow map, which
// has no use for the last frame's moment.
bool sameWind(const Blocks::WindValues& a, const Blocks::WindValues& b)
{
    auto still = a.moments.x == 0.f && b.moments.x == 0.f;
    return still
           || (a.air == b.air && a.moments.x == b.moments.x
               && a.moments.y == b.moments.y);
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

    drawn.level = levelIn(volume, drawn);
    auto sphere = Blocks::boundingSphereOf(primitive.bounds);
    auto longestShift = Blocks::longestWindShift(drawn.wind);

    if (longestShift > 0.f)
        return cullSwaying(volume, sphere, longestShift, drawn);

    auto frustum = localFrustum(volume.viewProjection, drawn.worldMatrix);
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

bool ShadowView::isForMapOf(const ShadowViewVolume& volume) const
{
    return drawnVolume.has_value()
           && drawnVolume->mapGeneration == volume.mapGeneration
           && drawnVolume->modelUpload == volume.modelUpload
           && drawnVolume->cullCasters == volume.cullCasters;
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

        auto same = !testsAll && kept.primitive == caster.primitive
                    && kept.instances == caster.instances
                    && kept.worldMatrix == caster.worldMatrix
                    && sameCutout(kept.cutout, cutout)
                    && sameWind(kept.wind, caster.wind)
                    && (!deformed || samePose(kept, caster));

        if (same)
            continue;

        auto wasDrawn = kept.count > 0;
        kept.primitive = caster.primitive;
        kept.instances = caster.instances;
        kept.worldMatrix = caster.worldMatrix;
        kept.cutout = cutout;
        kept.wind = caster.wind;

        if (deformed)
        {
            keepValues(kept.joints, caster.joints);
            keepValues(kept.morphWeights, caster.morphWeights);
        }

        cullInto(volume, deformed, kept);
        changed = changed || wasDrawn || kept.count > 0;
    }

    return changed;
}
} // namespace EACPModels::Render
