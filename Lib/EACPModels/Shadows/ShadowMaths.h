#pragma once

#include "../Maths/Bounds.h"
#include "../Scene/PunctualLights.h"
#include "../Scene/SceneCamera.h"

namespace EACPModels
{
inline constexpr auto maxShadowCascades = 4;
inline constexpr auto maxSpotShadows = 4;
inline constexpr auto maxPointShadows = 1;

// Which shadow map, if any, a light reads: the directional cascades, a layer
// of the spot array, or the point cube.
enum class ShadowKind
{
    None,
    Directional,
    Spot,
    Point
};

struct ShadowSlot
{
    ShadowKind kind = ShadowKind::None;
    int layer = 0;

    bool operator==(const ShadowSlot&) const = default;
};

// One slot per light: the first shadow-casting directional light gets the
// cascades, the first maxSpotShadows spot lights a layer each in light order,
// the first point light the cube. Every other light is unshadowed.
Vector<ShadowSlot> assignShadowSlots(const Vector<PunctualLight>& lights);

// cascadeCount + 1 view distances from nearPlane to farPlane: the "practical"
// split scheme, a blend of logarithmic (blend 1) and uniform (blend 0) steps.
Vector<float>
    cascadeSplits(float nearPlane, float farPlane, int cascadeCount, float blend);

// The cascade whose slice holds a view depth, given cascadeSplits()'s result:
// 0 up to splits[1], and so on; splits.size() - 1 (one past the last cascade)
// beyond the far end.
int cascadeIndexFor(float viewDepth, Span<const float> splits);

// How far from the eye the cascades reach: maxDistance when positive, else
// the distance to the scene bounds' farthest corner, which does not change as
// the camera turns. Never past the camera's far plane.
float shadowDistanceFor(const SceneCamera& camera,
                        const Bounds& sceneBounds,
                        float maxDistance);

struct CascadeSettings
{
    int cascadeCount = maxShadowCascades;
    int mapSize = 2048;
    float maxDistance = 0.f;
    float splitBlend = 0.75f;

    // How much wider than its slice's sphere each cascade from
    // firstPaddedCascade on is fitted, as a share of the sphere's radius: room
    // for the view to move before the cascade has to be fitted again
    // (cascadeCovers).
    float padding = 0.f;
    int firstPaddedCascade = 2;
};

struct CascadeSliceSphere
{
    Vec3 centre;
    float radius = 0.f;
};

struct ShadowCascade
{
    Mat4 viewProjection;
    // Where the cascade's slice ends, as a distance along the view.
    float farDistance = 0.f;
    // The width of one shadow-map texel in world units.
    float texelWorldSize = 0.f;
    // The sphere around the slice, without the settings' padding.
    CascadeSliceSphere slice;
};

// The smallest sphere around the slice [nearDistance, farDistance] of the
// camera's frustum: its centre on the view axis, equidistant from a near and
// a far corner unless that would put it past the far plane. Built from the
// lens alone, so its radius is the same however the camera is turned.
CascadeSliceSphere cascadeSliceSphere(const SceneCamera& camera,
                                      float aspectRatio,
                                      float nearDistance,
                                      float farDistance);

// Whether a cascade fitted earlier still holds all of a slice's sphere, so
// its map can shade that slice without being drawn again.
bool cascadeCovers(const ShadowCascade& cascade, const CascadeSliceSphere& slice);

// Whether a cascade fitted earlier serves as well as one fitted now: it covers
// the new one's slice, with texels no more than 5% wider.
bool cascadeStillFits(const ShadowCascade& earlier, const ShadowCascade& fitted);

// The light's view for a directional light travelling along `direction`,
// rooted at the world origin so the cascades can snap to its texel grid.
Mat4 directionalLightView(const Vec3& direction);

// Stable cascades: each is an orthographic box around the bounding sphere of
// its slice of the view frustum, so its size does not change as the camera
// turns, with the sphere's centre snapped to whole shadow-map texels in the
// light's view so it does not shimmer as the camera moves. Its depth range
// covers the scene's bounds, so casters between the light and the slice
// still cast.
Vector<ShadowCascade> fitDirectionalCascades(const SceneCamera& camera,
                                             float aspectRatio,
                                             const Vec3& lightDirection,
                                             const Bounds& sceneBounds,
                                             const CascadeSettings& settings);

struct ShadowDepthRange
{
    float nearPlane = 0.05f;
    float farPlane = 10.f;
};

// The depth range of a spot or point light's shadow projection: its range
// when it has one, else out to the farthest corner of the scene's bounds.
ShadowDepthRange localShadowRange(const PunctualLight& light,
                                  const Bounds& sceneBounds);

// The full angle of the square frustum a spot light's shadow map covers: its
// outer cone with a little margin.
float spotShadowFieldOfView(const PunctualLight& light);

Mat4 spotShadowViewProjection(const PunctualLight& light,
                              const ShadowDepthRange& range);

// The view-projection rendering one face of a point light's cube shadow map,
// faces in eacp's cube order (see cubeFaceBasis): a 90 degree perspective
// whose pixel (u, v) looks along cubeFaceDirection(face, (u, v)), so the
// cube samples back what the face pass drew.
Mat4 pointShadowFaceViewProjection(const Vec3& lightPosition,
                                   int face,
                                   const ShadowDepthRange& range);

// The depth a face pass writes for a point whose largest absolute coordinate,
// relative to the light, is majorAxisDistance: what a cube lookup compares
// against.
float pointShadowDepth(float majorAxisDistance, const ShadowDepthRange& range);

// The distance along the light's axis a spot or point map's stored depth
// stands for: pointShadowDepth's inverse.
float shadowDepthDistance(float depth, const ShadowDepthRange& range);

// Percentage-closer soft shadows (Fernando, 2005): how wide the penumbra
// an emitter lightSize across casts is where a receiver at receiverDistance
// from it sees blockers at blockerDistance, in world units at the receiver.
float softShadowPenumbra(float receiverDistance,
                         float blockerDistance,
                         float lightSize);

// The same in shadow-map uv: a width at a distance d from a spot light spans
// width / (d * 2 tan(fov / 2)) of its map, texelWorldSizePerDistance * size
// being 2 tan(fov / 2).
float softShadowPenumbraUv(float receiverDistance,
                           float blockerDistance,
                           float lightSize,
                           float texelWorldSizePerDistance,
                           float mapSize);
} // namespace EACPModels
