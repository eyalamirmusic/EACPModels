#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <numbers>

using namespace nano;
using namespace EACPModels;

namespace
{
bool roughlyNear(float a, float b, float tolerance = 1e-4f)
{
    return std::abs(a - b) <= tolerance;
}

SceneCamera lookingAt(const Vec3& eye, const Vec3& target)
{
    auto camera = SceneCamera {};
    camera.view = Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});
    camera.eye = eye;
    camera.verticalFov = 0.9f;
    camera.nearPlane = 0.05f;
    camera.farPlane = 50.f;
    return camera;
}

Bounds roomBounds()
{
    auto bounds = Bounds {};
    bounds.include(Vec3 {-4.f, -0.1f, -4.1f});
    bounds.include(Vec3 {4.f, 3.f, 4.f});
    return bounds;
}

// The corners of the view frustum's slice between two distances.
Array<Vec3, 8> sliceCorners(const SceneCamera& camera,
                            float aspect,
                            float nearDistance,
                            float farDistance)
{
    auto inverse = camera.view.inverted();
    auto tanHalf = std::tan(camera.verticalFov * 0.5f);
    auto corners = Array<Vec3, 8> {};

    for (int i = 0; i < 8; ++i)
    {
        auto distance = i & 4 ? farDistance : nearDistance;
        auto x = (i & 1 ? 1.f : -1.f) * distance * tanHalf * aspect;
        auto y = (i & 2 ? 1.f : -1.f) * distance * tanHalf;
        corners[i] = transformPoint(inverse, Vec3 {x, y, -distance});
    }

    return corners;
}

bool insideClipBox(const Vec3& clip, float slack = 1e-3f)
{
    return clip.x >= -1.f - slack && clip.x <= 1.f + slack && clip.y >= -1.f - slack
           && clip.y <= 1.f + slack && clip.z >= -slack && clip.z <= 1.f + slack;
}

PunctualLight spotAt(const Vec3& position, const Vec3& direction)
{
    auto light = PunctualLight {};
    light.type = LightType::Spot;
    light.position = position;
    light.direction = normalize(direction);
    light.outerConeAngle = 0.5f;
    return light;
}
} // namespace

auto tSplits = test("Shadows/cascadeSplitsRunFromNearToFar") = []
{
    auto splits = cascadeSplits(0.1f, 100.f, 4, 0.75f);
    check(splits.size() == 5);
    check(roughlyNear(splits.front(), 0.1f) && roughlyNear(splits.back(), 100.f));

    for (int i = 1; i < splits.size(); ++i)
        check(splits[i] > splits[i - 1]);

    auto uniform = cascadeSplits(0.f + 1.f, 9.f, 4, 0.f);
    check(roughlyNear(uniform[1], 3.f) && roughlyNear(uniform[2], 5.f)
          && roughlyNear(uniform[3], 7.f));

    auto logarithmic = cascadeSplits(1.f, 16.f, 4, 1.f);
    check(roughlyNear(logarithmic[1], 2.f) && roughlyNear(logarithmic[2], 4.f)
          && roughlyNear(logarithmic[3], 8.f));

    check(cascadeSplits(1.f, 10.f, 9, 0.5f).size() == maxShadowCascades + 1);
};

auto tCascadeIndex = test("Shadows/cascadeIndexPicksTheSliceHoldingTheDepth") = []
{
    auto splits = Vector<float> {1.f, 2.f, 4.f, 8.f, 16.f};
    auto span = Span<const float>(splits.data(), splits.size());

    check(cascadeIndexFor(0.5f, span) == 0);
    check(cascadeIndexFor(1.5f, span) == 0);
    check(cascadeIndexFor(2.f, span) == 0);
    check(cascadeIndexFor(2.5f, span) == 1);
    check(cascadeIndexFor(7.f, span) == 2);
    check(cascadeIndexFor(15.f, span) == 3);
    check(cascadeIndexFor(20.f, span) == 4);
};

auto tShadowDistance = test("Shadows/cascadesReachTheFarEndOfTheScene") = []
{
    auto camera = lookingAt({0.f, 1.5f, 6.f}, {0.f, 1.5f, 0.f});
    auto farthestCorner = length(Vec3 {4.f, -0.1f, -4.1f} - camera.eye);
    check(roughlyNear(
        shadowDistanceFor(camera, roomBounds(), 0.f), farthestCorner, 1e-3f));

    auto turned = lookingAt(camera.eye, {-3.f, 0.f, 6.f});
    check(roughlyNear(
        shadowDistanceFor(turned, roomBounds(), 0.f), farthestCorner, 1e-3f));
    check(roughlyNear(shadowDistanceFor(camera, roomBounds(), 4.f), 4.f));

    camera.farPlane = 3.f;
    check(roughlyNear(shadowDistanceFor(camera, roomBounds(), 0.f), 3.f));
};

auto tCoverage = test("Shadows/cascadesCoverTheirFrustumSlices") = []
{
    auto camera = lookingAt({3.2f, 1.8f, 4.2f}, {0.f, 0.9f, -1.5f});
    auto aspect = 4.f / 3.f;
    auto sun = Vec3 {-0.45f, -0.75f, -0.5f};
    auto settings = CascadeSettings {};
    auto cascades =
        fitDirectionalCascades(camera, aspect, sun, roomBounds(), settings);
    check(cascades.size() == 4);

    auto reach = shadowDistanceFor(camera, roomBounds(), 0.f);
    auto splits = cascadeSplits(camera.nearPlane, reach, 4, settings.splitBlend);

    for (int i = 0; i < cascades.size(); ++i)
    {
        check(roughlyNear(cascades[i].farDistance, splits[i + 1]));

        for (const auto& corner:
             sliceCorners(camera, aspect, splits[i], splits[i + 1]))
            check(insideClipBox(transformPoint(cascades[i].viewProjection, corner)),
                  "slice corner inside its cascade");

        if (i > 0)
            check(cascades[i].texelWorldSize > cascades[i - 1].texelWorldSize);
    }

    // A caster at the top of the room, between the sun and the floor, lands
    // inside the depth range of the cascade the floor below it uses.
    auto floorPoint = Vec3 {0.f, 0.f, -1.f};
    auto caster = floorPoint - normalize(sun) * 2.5f;
    auto depth = dot(floorPoint - camera.eye, camera.forward());
    auto index =
        cascadeIndexFor(depth, Span<const float>(splits.data(), splits.size()));
    check(index < 4);
    auto casterClip = transformPoint(cascades[index].viewProjection, caster);
    auto floorClip = transformPoint(cascades[index].viewProjection, floorPoint);
    check(casterClip.z >= 0.f && casterClip.z < floorClip.z);
};

auto tSnapping = test("Shadows/cascadesSnapToWholeTexels") = []
{
    auto aspect = 1.5f;
    auto sun = Vec3 {-0.3f, -0.8f, -0.4f};
    auto settings = CascadeSettings {};
    settings.mapSize = 1024;

    auto texelPhase = [&](const Vec3& eye)
    {
        auto camera = lookingAt(eye, eye + Vec3 {0.f, -0.3f, -1.f});
        auto cascades =
            fitDirectionalCascades(camera, aspect, sun, roomBounds(), settings);
        auto origin = transformPoint(cascades[0].viewProjection, Vec3 {});
        auto texels =
            (origin.x * 0.5f + 0.5f) * static_cast<float>(settings.mapSize);
        return texels - std::floor(texels);
    };

    auto first = texelPhase({0.f, 1.5f, 3.f});

    for (auto step: {0.0137f, 0.05f, 0.31f})
    {
        auto moved = texelPhase({step, 1.5f, 3.f + step * 0.5f});
        auto difference = std::abs(moved - first);
        check(std::min(difference, 1.f - difference) < 0.02f,
              "a world point keeps its place within a texel as the camera moves");
    }
};

auto tRotation = test("Shadows/cascadeSizeIgnoresWhereTheCameraLooks") = []
{
    auto sun = Vec3 {-0.3f, -0.8f, -0.4f};
    auto settings = CascadeSettings {};
    auto eye = Vec3 {0.f, 1.5f, 2.f};

    auto first = fitDirectionalCascades(
        lookingAt(eye, {0.f, 1.f, -3.f}), 1.5f, sun, roomBounds(), settings);
    auto turned = fitDirectionalCascades(
        lookingAt(eye, {-3.f, 0.5f, 0.f}), 1.5f, sun, roomBounds(), settings);

    for (int i = 0; i < first.size(); ++i)
        check(roughlyNear(first[i].texelWorldSize, turned[i].texelWorldSize, 1e-6f));
};

auto tPaddedCascades = test("Shadows/paddedCascadesCoverTheViewAsItMoves") = []
{
    auto sun = Vec3 {-0.3f, -0.8f, -0.4f};
    auto settings = CascadeSettings {};
    settings.padding = 0.05f;
    auto fitAt = [&](const Vec3& eye)
    {
        return fitDirectionalCascades(lookingAt(eye, eye + Vec3 {0.f, 0.f, -3.f}),
                                      1.5f,
                                      sun,
                                      roomBounds(),
                                      settings);
    };

    auto first = fitAt({0.f, 1.5f, 2.f});
    auto nudged = fitAt({0.01f, 1.5f, 2.01f});
    auto moved = fitAt({3.f, 1.5f, -1.f});

    for (int i = settings.firstPaddedCascade; i < first.size(); ++i)
    {
        check(cascadeCovers(first[i], first[i].slice));
        check(cascadeCovers(first[i], nudged[i].slice), "a small step");
        check(!cascadeCovers(first[i], moved[i].slice), "across the room");
    }

    check(cascadeStillFits(first[3], nudged[3]));
    check(!cascadeStillFits(first[3], moved[3]));

    auto shrunk = nudged[3];
    shrunk.slice.radius *= 0.5f;
    shrunk.texelWorldSize *= 0.5f;
    check(cascadeCovers(first[3], shrunk.slice)
              && !cascadeStillFits(first[3], shrunk),
          "too coarse for a slice half the size");

    settings.padding = 0.f;
    auto tight = fitAt({0.f, 1.5f, 2.f});
    check(roughlyNear(tight[0].texelWorldSize, first[0].texelWorldSize, 1e-7f),
          "the near cascades keep their texels");
    check(roughlyNear(
        tight[3].texelWorldSize * 1.05f, first[3].texelWorldSize, 1e-6f));
};

auto tPointFaces = test("Shadows/pointShadowFacesDrawWhatTheCubeSamples") = []
{
    auto light = Vec3 {1.f, 2.f, -0.5f};
    auto range = ShadowDepthRange {0.05f, 12.f};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto matrix = pointShadowFaceViewProjection(light, face, range);

        for (auto uv: {Vec2 {0.5f, 0.5f}, Vec2 {0.2f, 0.7f}, Vec2 {0.9f, 0.1f}})
        {
            auto direction = cubeFaceDirection(face, uv);
            auto point = light + direction * 2.f;
            auto clip = transformPoint(matrix, point);
            auto u = clip.x * 0.5f + 0.5f;
            auto v = 0.5f - clip.y * 0.5f;
            check(roughlyNear(u, uv.x, 1e-4f) && roughlyNear(v, uv.y, 1e-4f),
                  "face pixel");

            auto offset = point - light;
            auto major = std::max(std::abs(offset.x),
                                  std::max(std::abs(offset.y), std::abs(offset.z)));
            check(roughlyNear(clip.z, pointShadowDepth(major, range), 1e-5f),
                  "face depth");
        }
    }

    check(roughlyNear(pointShadowDepth(range.nearPlane, range), 0.f, 1e-6f));
    check(roughlyNear(pointShadowDepth(range.farPlane, range), 1.f, 1e-6f));
};

auto tSpot = test("Shadows/spotShadowCoversTheCone") = []
{
    auto light = spotAt({0.f, 3.f, 0.f}, {0.2f, -1.f, 0.1f});
    auto range = localShadowRange(light, roomBounds());
    check(range.nearPlane > 0.f && range.farPlane > range.nearPlane);
    check(range.farPlane >= length(Vec3 {-4.f, -0.1f, -4.1f} - light.position));

    auto matrix = spotShadowViewProjection(light, range);
    auto along = transformPoint(matrix, light.position + light.direction * 2.f);
    check(roughlyNear(along.x, 0.f, 1e-4f) && roughlyNear(along.y, 0.f, 1e-4f));

    // A point on the edge of the outer cone still lands inside the map.
    auto side = normalize(cross(light.direction, Vec3 {1.f, 0.f, 0.f}));
    auto edge = light.direction * std::cos(light.outerConeAngle)
                + side * std::sin(light.outerConeAngle);
    check(insideClipBox(transformPoint(matrix, light.position + edge * 3.f)));

    light.range = 5.f;
    check(roughlyNear(localShadowRange(light, roomBounds()).farPlane, 5.f));
};

auto tSlots = test("Shadows/slotsFollowTheBudget") = []
{
    auto lights = Vector<PunctualLight> {};
    auto add = [&](LightType type, bool casts = true)
    {
        auto light = PunctualLight {};
        light.type = type;
        light.castsShadows = casts;
        lights.add(light);
    };

    add(LightType::Directional);
    add(LightType::Directional);
    add(LightType::Point, false);
    add(LightType::Point);
    add(LightType::Point);

    for (int i = 0; i < maxSpotShadows + 1; ++i)
        add(LightType::Spot);

    auto slots = assignShadowSlots(lights);
    check(slots.size() == lights.size());
    check(slots[0] == ShadowSlot {ShadowKind::Directional, 0});
    check(slots[1].kind == ShadowKind::None);
    check(slots[2].kind == ShadowKind::None);
    check(slots[3] == ShadowSlot {ShadowKind::Point, 0});
    check(slots[4].kind == ShadowKind::None);

    for (int i = 0; i < maxSpotShadows; ++i)
        check(slots[5 + i] == ShadowSlot {ShadowKind::Spot, i});

    check(slots.back().kind == ShadowKind::None);

    auto rig = defaultLightRig();
    auto rigSlots = assignShadowSlots(rig);
    check(rigSlots[0].kind == ShadowKind::Directional);
    check(rigSlots[1].kind == ShadowKind::None
          && rigSlots[2].kind == ShadowKind::None);
};

auto tCameraFromNode = test("SceneCamera/aGltfCameraLooksDownItsNodesNegativeZ") = []
{
    auto lens = Camera {};
    lens.projection = Perspective {0.9f, std::nullopt, 0.05f, 50.f};

    auto turn =
        Quat::fromAxisAngle({0.f, 1.f, 0.f}, std::numbers::pi_v<float> * 0.5f);
    auto world = Mat4::fromTRS({1.f, 2.f, 3.f}, turn, {2.f, 2.f, 2.f});
    auto camera = cameraFromNode(lens, world);

    check(roughlyNear(camera.verticalFov, 0.9f)
          && roughlyNear(camera.nearPlane, 0.05f)
          && roughlyNear(camera.farPlane, 50.f));
    check(length(camera.eye - Vec3 {1.f, 2.f, 3.f}) < 1e-5f);
    check(length(camera.forward() - Vec3 {-1.f, 0.f, 0.f}) < 1e-5f);

    auto ahead = transformPoint(camera.view, Vec3 {0.f, 2.f, 3.f});
    check(roughlyNear(ahead.z, -1.f, 1e-5f), "the node's scale is ignored");

    auto infinite = Camera {};
    infinite.projection = Perspective {0.7f, std::nullopt, 0.1f, std::nullopt};
    check(cameraFromNode(infinite, Mat4 {}).farPlane == 1000.f);
};
