#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using namespace TestHelpers;
using eacp::Maths::nearlyEqual;

namespace BlocksTests
{
namespace
{
struct Tint final
{
    Vec4 colour;
};

Mat4 cameraLookingDownMinusZ()
{
    auto view = Mat4::lookAt({0.f, 0.f, 0.f}, {0.f, 0.f, -1.f}, {0.f, 1.f, 0.f});
    return Mat4::perspective(1.f, 1.2f, 0.1f, 100.f) * view;
}

Vec3 projected(const Mat4& viewProjection, const Vec3& point)
{
    auto clip = viewProjection * Vec4 {point.x, point.y, point.z, 1.f};
    return clip.xyz() * (1.f / clip.w);
}

SceneCamera cameraLooking(const Vec3& eye, const Vec3& target)
{
    auto camera = SceneCamera {};
    camera.view = Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});
    camera.eye = eye;
    camera.verticalFov = 0.9f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.f;
    return camera;
}

Vec3 sunward()
{
    return normalize(Vec3 {0.5f, 0.9f, 0.35f});
}

// The corners of the view frustum's slice between two distances.
Array<Vec3, 8> frustumSliceCorners(const SceneCamera& camera,
                                   float aspect,
                                   float nearDistance,
                                   float farDistance)
{
    auto inverse = camera.view.inverted();
    auto tanHalf = std::tan(camera.verticalFov * 0.5f);
    auto corners = Array<Vec3, 8> {};

    for (int index = 0; index < 8; ++index)
    {
        auto distance = index & 4 ? farDistance : nearDistance;
        auto x = (index & 1 ? 1.f : -1.f) * distance * tanHalf * aspect;
        auto y = (index & 2 ? 1.f : -1.f) * distance * tanHalf;
        corners[index] = transformPoint(inverse, Vec3 {x, y, -distance});
    }

    return corners;
}

QualityGovernor::Settings quickGovernorSettings()
{
    auto settings = QualityGovernor::Settings {};
    settings.numLevels = 3;
    settings.startLevel = 0;
    settings.windowFrames = 4;
    settings.framesToSettle = 0;
    settings.climbingWindows = 2;
    settings.windowsToDecide = 2;
    return settings;
}

void addFrames(QualityGovernor& governor, int count, double milliseconds)
{
    for (int frame = 0; frame < count; ++frame)
        governor.addFrame(milliseconds);
}
} // namespace
} // namespace BlocksTests

using namespace BlocksTests;

auto tSphereInFront = test("BlocksFrustum/keepsASphereInFrontAndDropsOneBehind") = []
{
    auto frustum = Frustum::fromViewProjection(cameraLookingDownMinusZ());
    check(frustum.getNumPlanes() == 4);
    check(frustum.containsSphere({0.f, 0.f, -10.f}, 0.5f));
    check(!frustum.containsSphere({0.f, 0.f, 10.f}, 0.5f));
    check(!frustum.containsSphere({50.f, 0.f, -10.f}, 1.f));
    check(frustum.containsSphere({50.f, 0.f, -10.f}, 50.f), "a big enough sphere");
};

auto tNearAndFar = test("BlocksFrustum/nearAndFarPlanesOnlyWhenAsked") = []
{
    auto sides = Frustum::fromViewProjection(cameraLookingDownMinusZ());
    auto all = Frustum::fromViewProjection(cameraLookingDownMinusZ(),
                                           FrustumPlanes::SidesNearAndFar);
    check(all.getNumPlanes() == 6);
    check(sides.containsSphere({0.f, 0.f, -500.f}, 1.f));
    check(!all.containsSphere({0.f, 0.f, -500.f}, 1.f));
};

auto tBoxes = test("BlocksFrustum/testsBoxesConservatively") = []
{
    auto frustum = Frustum::fromViewProjection(cameraLookingDownMinusZ());

    auto inside = Bounds {};
    inside.include(Vec3 {-1.f, -1.f, -11.f});
    inside.include(Vec3 {1.f, 1.f, -9.f});
    check(frustum.containsBox(inside));

    auto behind = Bounds {};
    behind.include(Vec3 {-1.f, -1.f, 9.f});
    behind.include(Vec3 {1.f, 1.f, 11.f});
    check(!behind.empty());
    check(!frustum.containsBox(behind));
    check(!frustum.containsBox(Bounds {}), "an empty box is never visible");
};

auto tScreenRect = test("BlocksScreenFootprint/boxesProjectToTheirRectangle") = []
{
    auto viewProjection = cameraLookingDownMinusZ();

    auto ahead = Bounds {};
    ahead.include(Vec3 {-1.f, -1.f, -10.f});
    ahead.include(Vec3 {1.f, 1.f, -10.f});
    auto rect = screenRectOf(ahead, viewProjection);
    auto corner = projected(viewProjection, {1.f, 1.f, -10.f});
    check(nearlyEqual(rect.maximum.x, corner.x, 1e-4f));
    check(nearlyEqual(rect.maximum.y, corner.y, 1e-4f));
    check(nearlyEqual(rect.minimum.x, -corner.x, 1e-4f));

    auto behind = Bounds {};
    behind.include(Vec3 {-1.f, -1.f, 9.f});
    behind.include(Vec3 {1.f, 1.f, 11.f});
    check(screenRectOf(behind, viewProjection).empty());

    auto aroundTheEye = Bounds {};
    aroundTheEye.include(Vec3 {-1.f, -1.f, -1.f});
    aroundTheEye.include(Vec3 {1.f, 1.f, 1.f});
    check(screenRectOf(aroundTheEye, viewProjection) == ScreenRect::wholeScreen());

    auto offToTheSide = Bounds {};
    offToTheSide.include(Vec3 {50.f, -1.f, -10.f});
    offToTheSide.include(Vec3 {60.f, 1.f, -10.f});
    check(screenRectOf(offToTheSide, viewProjection).empty());
    check(screenRectOf(Bounds {}, viewProjection).empty());
};

auto tOverlapLayers = test("BlocksScreenFootprint/overlapsLayerBackToFront") = []
{
    auto left = ScreenRect {{-1.f, -0.5f}, {-0.2f, 0.5f}};
    auto right = ScreenRect {{0.2f, -0.5f}, {1.f, 0.5f}};
    auto middle = ScreenRect {{-0.5f, -0.5f}, {0.5f, 0.5f}};
    auto centre = ScreenRect {{-0.1f, -0.1f}, {0.1f, 0.1f}};

    check(!left.overlaps(right) && left.overlaps(middle));
    check(!ScreenRect {}.overlaps(ScreenRect::wholeScreen()));

    auto apart = Vector<ScreenRect> {left, right};
    check(overlapLayers(apart, 3) == Vector<int> {0, 0}, "side by side, one layer");
    check(layerCountOf(overlapLayers(apart, 3)) == 1);

    auto nested = Vector<ScreenRect> {left, right, middle};
    check(overlapLayers(nested, 3) == Vector<int> {0, 0, 1},
          "the nearest sees both behind it");

    auto stacked = Vector<ScreenRect> {middle, centre, middle, centre};
    check(overlapLayers(stacked, 4) == Vector<int> {0, 1, 2, 3});
    check(overlapLayers(stacked, 2) == Vector<int> {0, 1, 1, 1},
          "past the cap, all join the last layer");
    check(overlapLayers(stacked, 0) == Vector<int> {0, 0, 0, 0});

    check(overlapLayers({}, 3).empty() && layerCountOf({}) == 0);
};

auto tSpheres = test("BlocksFrustum/spheresGrowWithTheLargestScale") = []
{
    auto bounds = Bounds {};
    bounds.include(Vec3 {-1.f, -1.f, -1.f});
    bounds.include(Vec3 {1.f, 3.f, 1.f});

    auto sphere = boundingSphereOf(bounds);
    check(nearPerAxis(sphere.centre, {0.f, 1.f, 0.f}, 1e-4f));
    check(nearlyEqual(sphere.radius, std::sqrt(24.f) * 0.5f, 1e-4f));

    auto model =
        Mat4::translation({5.f, 0.f, 0.f}) * Mat4::scale(Vec3 {1.f, 4.f, 2.f});
    check(nearlyEqual(largestAxisScale(model), 4.f, 1e-5f));

    auto moved = transformedSphere(sphere, model);
    check(nearPerAxis(moved.centre, {5.f, 4.f, 0.f}, 1e-4f));
    check(nearlyEqual(moved.radius, sphere.radius * 4.f, 1e-4f));
};

auto tTransform = test("BlocksInstances/transformCarriesTheNormalMatrix") = []
{
    auto model =
        Mat4::translation({1.f, 2.f, 3.f}) * Mat4::scale(Vec3 {2.f, 1.f, 1.f});
    auto transform = InstanceTransform::from(model);

    check(nearPerAxis(transform.model3.xyz(), {1.f, 2.f, 3.f}, 1e-4f));
    check(nearlyEqual(transform.normal0.x, 0.5f, 1e-5f), "inverse transpose of x2");
    check(nearlyEqual(transform.normal1.y, 1.f, 1e-5f));
    check(nearlyEqual(largestAxisScaleOf(transform), 2.f, 1e-5f));

    auto back = transform.modelMatrix();

    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            check(nearlyEqual(back.at(column, row), model.at(column, row), 1e-6f));
};

auto tLists = test("BlocksInstances/listsKeepEachMeshsInstances") = []
{
    auto lists = InstanceLists<Tint> {3};
    lists.add(0, Mat4 {}, {{1.f, 0.f, 0.f, 1.f}});
    lists.add(2, Mat4::translation({1.f, 0.f, 0.f}), {{0.f, 1.f, 0.f, 1.f}});
    lists.add(2, Mat4::translation({2.f, 0.f, 0.f}), {{0.f, 0.f, 1.f, 1.f}});

    check(lists.getNumMeshes() == 3);
    check(lists.getNumInstances(0) == 1);
    check(lists.getNumInstances(1) == 0);
    check(lists.getNumInstances(2) == 2);
    check(lists.getTotalInstances() == 3);
    check(lists.instancesOf(2).attributes[1].colour.z == 1.f);

    lists.clear();
    check(lists.getTotalInstances() == 0);
    check(lists.getNumMeshes() == 3, "clearing keeps the meshes");

    auto plain = InstanceLists<> {1};
    plain.add(0, Mat4 {});
    check(plain.instancesOf(0).attributes.empty(), "no attributes, no storage");
};

auto tGatherAll = test("BlocksInstances/gatherPacksRunsMeshByMesh") = []
{
    auto lists = InstanceLists<Tint> {3};
    lists.add(2, Mat4::translation({0.f, 0.f, -5.f}), {{0.f, 0.f, 2.f, 1.f}});
    lists.add(0, Mat4::translation({0.f, 0.f, -5.f}), {{0.f, 0.f, 0.f, 1.f}});
    lists.add(2, Mat4::translation({1.f, 0.f, -5.f}), {{0.f, 0.f, 2.f, 1.f}});

    auto spheres = Vector<BoundingSphere> {{{}, 1.f}, {{}, 1.f}, {{}, 1.f}};
    auto gathered = GatheredInstances<Tint> {};
    gatherVisibleInstances(
        lists, spheres, nullptr, InstanceData::TransformsAndAttributes, gathered);

    check(gathered.runs.size() == 2, "no run for a mesh with nothing to draw");
    check(gathered.runs[0] == InstanceRun {0, 0, 1});
    check(gathered.runs[1] == InstanceRun {2, 1, 2});
    check(gathered.transforms.size() == 3);
    check(gathered.attributes.size() == 3);
    check(gathered.attributes[1].colour.z == 2.f);
    check(gathered.numCulled == 0);

    gatherVisibleInstances(
        lists, spheres, nullptr, InstanceData::TransformsOnly, gathered);
    check(gathered.transforms.size() == 3);
    check(gathered.attributes.empty(), "a shadow pass copies transforms alone");
};

auto tGatherCulled = test("BlocksInstances/gatherCullsAgainstTheFrustum") = []
{
    auto lists = InstanceLists<Tint> {2};
    lists.add(0, Mat4::translation({0.f, 0.f, -10.f}));
    lists.add(0, Mat4::translation({0.f, 0.f, 10.f}));
    lists.add(1, Mat4::translation({0.f, 0.f, 10.f}));
    lists.add(1, Mat4::translation({30.f, 0.f, -10.f}) * Mat4::scale(60.f));

    auto spheres = Vector<BoundingSphere> {{{}, 0.5f}, {{}, 0.5f}};
    auto frustum = Frustum::fromViewProjection(cameraLookingDownMinusZ());
    auto gathered = GatheredInstances<Tint> {};
    gatherVisibleInstances(
        lists, spheres, &frustum, InstanceData::TransformsAndAttributes, gathered);

    check(gathered.numCulled == 2);
    check(gathered.runs.size() == 2);
    check(gathered.runs[0] == InstanceRun {0, 0, 1});
    check(gathered.runs[1] == InstanceRun {1, 1, 1}, "scaled up into view");
    check(nearlyEqual(gathered.transforms[1].model3.x, 30.f, 1e-5f));
};

auto tOffCentreSphere =
    test("BlocksInstances/cullingMovesTheMeshSphereWithTheInstance") = []
{
    auto frustum = Frustum::fromViewProjection(cameraLookingDownMinusZ());
    auto offCentre = BoundingSphere {{0.f, 0.f, -20.f}, 1.f};
    auto atOrigin = InstanceTransform::from(Mat4 {});
    auto behind = InstanceTransform::from(Mat4::translation({0.f, 0.f, 30.f}));

    check(isInstanceInFrustum(frustum, offCentre, atOrigin, 1.f));
    check(!isInstanceInFrustum(frustum, offCentre, behind, 1.f));
};

auto tShadowFit = test("BlocksShadows/fitCentresTheFocusAndCoversTheSquare") = []
{
    auto towardLight = normalize(Vec3 {0.3f, 1.f, 0.2f});
    auto focus = Vec3 {3.f, 0.f, -2.f};
    auto fit = fitOrthographicShadow(towardLight, focus, 10.f, 40.f, 1024, false);

    auto centre = projected(fit.viewProjection, focus);
    check(nearlyEqual(centre.x, 0.f, 1e-4f) && nearlyEqual(centre.y, 0.f, 1e-4f));
    check(nearlyEqual(centre.z, 0.5f, 1e-4f), "the focus sits mid-depth");
    check(nearlyEqual(fit.texelWorldSize, 20.f / 1024.f, 1e-6f));

    auto nearer = projected(fit.viewProjection, focus + towardLight * 10.f);
    check(nearer.z < centre.z, "toward the light is nearer");

    auto inverse = fit.viewProjection.inverted();
    auto edge = transformPoint(inverse, {1.f, 0.f, 0.5f});
    check(nearlyEqual(length(edge - focus), 10.f, 1e-3f), "half the square");
};

auto tShadowSnap = test("BlocksShadows/snappingMovesTheMapInWholeTexels") = []
{
    auto towardLight = normalize(Vec3 {0.3f, 1.f, 0.2f});
    constexpr auto size = 512;
    constexpr auto half = 8.f;
    auto texel = 2.f * half / size;
    auto fixedPoint = Vec3 {1.f, 0.5f, 1.f};

    auto texelsOf = [&](const Vec3& focus)
    {
        auto fit = fitOrthographicShadow(towardLight, focus, half, 30.f, size, true);
        auto at = projected(fit.viewProjection, fixedPoint);
        return Vec2 {(at.x * 0.5f + 0.5f) * size, (at.y * 0.5f + 0.5f) * size};
    };

    auto before = texelsOf({0.f, 0.f, 0.f});

    for (int step = 1; step <= 6; ++step)
    {
        auto after = texelsOf({texel * 0.37f * static_cast<float>(step), 0.f, 0.f});
        auto moved = after - before;
        check(nearlyEqual(moved.x, std::round(moved.x), 2e-3f)
                  && nearlyEqual(moved.y, std::round(moved.y), 2e-3f),
              "a fixed point lands on the same texel grid");
    }
};

auto tShadowSettings = test("BlocksShadows/settingsChangesBumpTheGeneration") = []
{
    auto map = ShadowMap {};
    auto generation = map.getGeneration();
    auto settings = map.getSettings();

    settings.filter = ShadowFilter::Taps4;
    map.setSettings(settings);
    check(map.getGeneration() == generation,
          "the filter is the receivers' override");

    settings.size = 1024;
    map.setSettings(settings);
    check(map.getGeneration() == generation + 1, "a new size makes a new target");

    settings.depthBiasSlope = 4.f;
    map.setSettings(settings);
    check(map.getGeneration() == generation + 2,
          "a new bias, a new caster pipeline");

    settings.filter = ShadowFilter::Off;
    map.setSettings(settings);
    check(!map.isEnabled());
    check(map.getGeneration() == generation + 3);

    auto pipeline = map.makeCasterPipeline();
    check(pipeline.depth && pipeline.depthWrite);
    check(nearlyEqual(pipeline.depthBias.slopeScale, 4.f, 1e-6f));
};

auto tCascadeSplits = test("BlocksCascades/slicesFollowTheShadowMathsSplits") = []
{
    auto camera = cameraLooking({0.f, 3.f, 10.f}, {0.f, 0.f, -20.f});
    auto settings = CascadedShadowMapSettings {};
    settings.shadowDistance = 60.f;
    settings.blendBand = 0.2f;

    auto fits = fitShadowCascades(camera, 1.5f, sunward(), settings);
    auto splits = cascadeSplits(camera.nearPlane, 60.f, 4, settings.splitBlend);

    check(fits.size() == 4);

    for (int index = 0; index < fits.size(); ++index)
    {
        const auto& fit = fits[index];
        check(nearlyEqual(fit.nearDistance, splits[index], 1e-4f));
        check(nearlyEqual(fit.farDistance, splits[index + 1], 1e-4f));
        check(nearlyEqual(fit.blendStartDistance,
                          fit.farDistance
                              - 0.2f * (fit.farDistance - fit.nearDistance),
                          1e-4f),
              "the receivers fade over the slice's last fifth");
        check(index == 0 || fit.texelWorldSize > fits[index - 1].texelWorldSize,
              "farther cascades spread their texels wider");
    }

    settings.numCascades = 9;
    check(fitShadowCascades(camera, 1.5f, sunward(), settings).size() == maxCascades,
          "never more than the receiver reads");

    settings.numCascades = 2;
    settings.shadowDistance = 0.f;
    auto reachingFar = fitShadowCascades(camera, 1.5f, sunward(), settings);
    check(reachingFar.size() == 2);
    check(nearlyEqual(reachingFar[1].farDistance, camera.farPlane, 1e-3f),
          "no distance reaches the far plane");
};

auto tCascadeCoverage = test("BlocksCascades/eachCascadeHoldsItsWholeSlice") = []
{
    auto camera = cameraLooking({2.f, 4.f, 12.f}, {-3.f, 0.f, -30.f});
    auto aspect = 16.f / 9.f;
    auto settings = CascadedShadowMapSettings {};
    auto fits = fitShadowCascades(camera, aspect, sunward(), settings);

    for (const auto& fit: fits)
        for (const auto& corner:
             frustumSliceCorners(camera, aspect, fit.nearDistance, fit.farDistance))
        {
            auto clip = projected(fit.viewProjection, corner);
            check(std::abs(clip.x) <= 1.f + 1e-3f && std::abs(clip.y) <= 1.f + 1e-3f
                      && clip.z >= 0.f && clip.z <= 1.f,
                  "a corner of the slice is inside its cascade");

            auto casterAbove = corner + sunward() * (settings.casterReach * 0.9f);
            auto casterClip = projected(fit.viewProjection, casterAbove);
            check(casterClip.z >= 0.f,
                  "a caster within reach toward the light is in depth");
        }
};

auto tCascadeStability =
    test("BlocksCascades/cascadesHoldStillAsTheCameraMoves") = []
{
    auto settings = CascadedShadowMapSettings {};
    settings.size = 1024;
    auto fixedPoint = Vec3 {0.5f, 0.f, -6.f};
    auto aspect = 1.5f;

    auto start = fitShadowCascades(cameraLooking({0.f, 3.f, 8.f}, {0.f, 0.f, -10.f}),
                                   aspect,
                                   sunward(),
                                   settings);
    auto turned = fitShadowCascades(cameraLooking({0.f, 3.f, 8.f}, {9.f, 0.f, -6.f}),
                                    aspect,
                                    sunward(),
                                    settings);

    for (int index = 0; index < start.size(); ++index)
        check(nearlyEqual(
                  start[index].texelWorldSize, turned[index].texelWorldSize, 1e-5f),
              "turning keeps each cascade's size");

    auto texelsOf = [&](const ShadowCascadeFit& fit)
    {
        auto at = projected(fit.viewProjection, fixedPoint);
        auto size = static_cast<float>(settings.size);
        return Vec2 {(at.x * 0.5f + 0.5f) * size, (at.y * 0.5f + 0.5f) * size};
    };

    for (int step = 1; step <= 4; ++step)
    {
        auto offset = 0.013f * static_cast<float>(step);
        auto moved = fitShadowCascades(
            cameraLooking({offset, 3.f, 8.f}, {offset, 0.f, -10.f}),
            aspect,
            sunward(),
            settings);

        for (int index = 0; index < start.size(); ++index)
        {
            auto shift = texelsOf(moved[index]) - texelsOf(start[index]);
            check(nearlyEqual(shift.x, std::round(shift.x), 5e-3f)
                      && nearlyEqual(shift.y, std::round(shift.y), 5e-3f),
                  "a fixed point stays on the cascade's texel grid");
        }
    }
};

auto tCascadeSettings = test("BlocksCascades/settingsChangesBumpTheGeneration") = []
{
    auto map = CascadedShadowMap {};
    auto generation = map.getGeneration();
    auto settings = map.getSettings();

    settings.filter = ShadowFilter::Taps9;
    settings.shadowDistance = 120.f;
    settings.blendBand = 0.3f;
    map.setSettings(settings);
    check(map.getGeneration() == generation,
          "the filter, reach and blend are uniforms and overrides");

    settings.numCascades = 3;
    map.setSettings(settings);
    check(map.getGeneration() == generation + 1, "fewer cascades make a new target");

    settings.size = 1024;
    map.setSettings(settings);
    check(map.getGeneration() == generation + 2);

    settings.depthBiasConstant = 3.f;
    map.setSettings(settings);
    check(map.getGeneration() == generation + 3);

    settings.filter = ShadowFilter::Off;
    map.setSettings(settings);
    check(!map.isEnabled());
    check(map.getGeneration() == generation + 4);
};

auto tCascadeFit = test("BlocksCascades/fittingAroundACameraSetsTheViewAxis") = []
{
    auto camera = cameraLooking({0.f, 2.f, 5.f}, {0.f, 2.f, -5.f});
    auto map = CascadedShadowMap {};
    map.fitAround(camera, 1.f, sunward());

    check(map.getNumCascades() == maxCascades);

    const auto& axis = map.getViewDepthAxis();
    auto depthOf = [&](const Vec3& point)
    { return point.x * axis.x + point.y * axis.y + point.z * axis.z + axis.w; };

    check(nearlyEqual(depthOf({0.f, 2.f, -15.f}), 20.f, 1e-4f));
    check(nearlyEqual(depthOf({3.f, -1.f, 5.f}), 0.f, 1e-4f));

    auto frustum = map.getCasterFrustum(0);
    check(frustum.getNumPlanes() == 4, "the sides only");
    check(frustum.containsSphere(map.getCascade(0).slice));
    check(!frustum.containsSphere(map.getCascade(3).slice.centre, 0.1f),
          "the far slice lies outside the nearest cascade");
};

auto tCascadesSet = test("BlocksCascades/aRenderersOwnFitReplacesTheMapsFit") = []
{
    auto camera = cameraLooking({0.f, 2.f, 5.f}, {0.f, 2.f, -5.f});
    auto map = CascadedShadowMap {};
    map.fitAround(camera, 1.f, sunward());

    auto own = ShadowCascadeFit {};
    own.viewProjection = Mat4::orthographic(-2.f, 2.f, -2.f, 2.f, 0.f, 10.f);
    own.texelWorldSize = 0.5f;
    own.nearDistance = camera.nearPlane;
    own.farDistance = 12.f;
    own.blendStartDistance = 12.f;
    map.setCascades({own}, camera);

    check(map.getNumCascades() == 1);
    check(nearlyEqual(map.getCascade(0).farDistance, 12.f, 1e-6f));
    check(nearlyEqual(map.getCascade(0).texelWorldSize, 0.5f, 1e-6f));

    const auto& axis = map.getViewDepthAxis();
    check(nearlyEqual(axis.z, -1.f, 1e-5f) && nearlyEqual(axis.w, 5.f, 1e-4f),
          "the view axis still comes from the camera");
};

auto tSpotFit = test("BlocksShadows/aSpotsLayerIsTheShadowMathsProjection") = []
{
    auto spot = PunctualLight {};
    spot.type = LightType::Spot;
    spot.position = {0.f, 3.f, 0.f};
    spot.direction = normalize(Vec3 {0.2f, -1.f, 0.1f});
    auto range = ShadowDepthRange {0.1f, 8.f};

    auto maps = SpotShadowMaps {{.size = 512, .numSpots = 2}};
    check(maps.getNumSpots() == 2);

    maps.fitSpot(1, spot, range);
    auto expected = spotShadowViewProjection(spot, range);
    auto probe = spot.position + spot.direction * 2.f + Vec3 {0.3f, 0.f, 0.f};
    check(nearPerAxis(projected(maps.getSpot(1).viewProjection, probe),
                      projected(expected, probe),
                      1e-4f));

    auto halfAngle = spotShadowFieldOfView(spot) * 0.5f;
    check(nearlyEqual(maps.getSpot(1).texelWorldSizePerDistance,
                      2.f * std::tan(halfAngle) / 512.f,
                      1e-7f),
          "a texel's width per unit of distance");

    auto generation = maps.getGeneration();
    maps.setSettings({.size = 512, .numSpots = 3});
    check(maps.getGeneration() == generation + 1, "another spot, another layer");
    check(maps.getNumSpots() == 3);

    maps.setSettings({.size = 512, .numSpots = 3, .depthBiasSlope = 4.f});
    check(maps.getGeneration() == generation + 2, "a new bias, a new pipeline");
    check(nearlyEqual(maps.makeCasterPipeline().depthBias.slopeScale, 4.f, 1e-6f));
};

auto tPointFit = test("BlocksShadows/aPointMapsFacesAreTheShadowMathsFaces") = []
{
    auto map = PointShadowMap {{.size = 256}};
    auto position = Vec3 {1.f, 2.f, -1.f};
    auto range = ShadowDepthRange {0.05f, 6.f};
    map.fitAround(position, range);

    check(nearPerAxis(map.getLightPosition(), position, 1e-4f));
    check(nearlyEqual(map.getDepthRange().farPlane, 6.f, 1e-6f));

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto probe = position + Vec3 {0.4f, -0.3f, 0.2f};
        auto expected = pointShadowFaceViewProjection(position, face, range);
        auto clip =
            map.getFaceViewProjection(face) * Vec4 {probe.x, probe.y, probe.z, 1.f};
        auto expectedClip = expected * Vec4 {probe.x, probe.y, probe.z, 1.f};
        check(nearlyEqual(clip.x, expectedClip.x, 1e-5f)
              && nearlyEqual(clip.w, expectedClip.w, 1e-5f));
    }

    auto generation = map.getGeneration();
    map.setSettings({.size = 512});
    check(map.getGeneration() == generation + 1, "a new size makes a new cube");
    map.setSettings({.size = 512, .depthBiasConstant = 1.f});
    check(map.getGeneration() == generation + 2, "a new bias, a new pipeline");
};

auto tSpotCasters = test("BlocksShadows/aSpotMapCullsCastersToItsPyramid") = []
{
    auto spot = PunctualLight {};
    spot.type = LightType::Spot;
    spot.position = {0.f, 3.f, 0.f};
    spot.direction = {0.f, -1.f, 0.f};
    spot.outerConeAngle = 0.5f;

    auto maps = SpotShadowMaps {{.size = 512, .numSpots = 1}};
    maps.fitSpot(0, spot, {0.1f, 8.f});
    auto frustum = maps.getCasterFrustum(0);

    check(frustum.containsSphere({0.f, 1.f, 0.f}, 0.1f), "under the light");
    check(!frustum.containsSphere({4.f, 1.f, 0.f}, 0.1f), "beside the cone");
    check(frustum.containsSphere({4.f, 1.f, 0.f}, 3.5f), "reaching into it");
    check(!frustum.containsSphere({0.f, 5.f, 0.f}, 0.1f), "behind the light");
    check(!frustum.containsSphere({0.f, -6.f, 0.f}, 0.5f), "past the range");
};

auto tPointCasters = test("BlocksShadows/aPointMapsFacesShareOutItsCasters") = []
{
    auto map = PointShadowMap {{.size = 256}};
    auto position = Vec3 {1.f, 2.f, -1.f};
    map.fitAround(position, {0.05f, 6.f});

    auto facesHolding = [&](const Vec3& offset, float radius)
    {
        auto faces = 0;

        for (int face = 0; face < cubeFaceCount; ++face)
            if (map.getCasterFrustum(face).containsSphere(position + offset, radius))
                ++faces;

        return faces;
    };

    for (auto sign: {-1.f, 1.f})
    {
        check(facesHolding({3.f * sign, 0.f, 0.f}, 0.1f) == 1);
        check(facesHolding({0.f, 3.f * sign, 0.f}, 0.1f) == 1);
        check(facesHolding({0.f, 0.f, 3.f * sign}, 0.1f) == 1);
        check(facesHolding({3.f * sign, 3.f, 0.f}, 0.1f) == 2, "across an edge");
        check(facesHolding({9.f * sign, 0.f, 0.f}, 0.5f) == 0, "past the range");
    }

    check(facesHolding({0.f, 0.f, 0.f}, 0.5f) == cubeFaceCount, "around the light");
};

auto tGeometry = test("BlocksMeshes/extractedMeshesTakeAnyVertexLayout") = []
{
    auto options = MeshExtractionOptions {};
    options.grouping = MeshGrouping::OneForEverything;
    options.colours = VertexColours::FromMesh;
    auto meshes = extractMeshes(makeColouredCube(), options);
    check(!meshes.empty());

    if (meshes.empty())
        return;

    const auto& cube = meshes[0];
    auto compact = makeMeshGeometry<PositionNormalVertex>(cube);
    auto packed = makeMeshGeometry<PackedPositionNormalVertex>(cube);
    auto coloured = makeMeshGeometry<PositionNormalColourVertex>(cube);
    auto textured = makeMeshGeometry<PositionNormalUvVertex>(cube);

    check(compact.vertices.size() == cube.getNumVertices());
    check(compact.indices == cube.indices);
    check(nearPerAxis(compact.vertices[0].position, cube.positions[0], 1e-4f));
    check(nearPerAxis(compact.vertices[0].normal, cube.normals[0], 1e-4f));

    auto normal = cube.normals[0];
    auto packedZ = static_cast<float>(packed.vertices[0].normal.values[2]) / 32767.f;
    check(nearlyEqual(packedZ, normal.z, 1e-3f));

    auto red = static_cast<float>(coloured.vertices[0].colour.values[0]) / 255.f;
    check(nearlyEqual(red, cube.colours[0].x, 1.f / 255.f));

    check(textured.vertices[0].uv.x == 0.f, "no uv set reads as zero");

    auto bounds = boundsOf(compact);
    check(nearPerAxis(bounds.minimum, cube.bounds.minimum, 1e-4f));
    check(nearPerAxis(bounds.maximum, cube.bounds.maximum, 1e-4f));
};

auto tMissingNormals = test("BlocksMeshes/missingNormalsPointUp") = []
{
    auto mesh = ExtractedMesh {};
    mesh.positions = {{1.f, 2.f, 3.f}};
    mesh.numVertices = 1;

    auto geometry = makeMeshGeometry<PositionNormalVertex>(mesh);
    check(nearPerAxis(geometry.vertices[0].normal, {0.f, 1.f, 0.f}, 1e-4f));
};

auto tGovernorClimbs = test("BlocksQuality/governorClimbsWithHeadroom") = []
{
    auto governor = QualityGovernor {quickGovernorSettings()};
    addFrames(governor, 4, 4.0);
    check(governor.getLevel() == 1);
    addFrames(governor, 4, 4.0);
    check(governor.getLevel() == 2);
    addFrames(governor, 8, 4.0);
    check(governor.getLevel() == 2, "never past the top");
    check(governor.hasDecided());
};

auto tGovernorDrops = test("BlocksQuality/governorDropsAndNeverClimbsBack") = []
{
    auto settings = quickGovernorSettings();
    settings.startLevel = 2;
    auto governor = QualityGovernor {settings};

    addFrames(governor, 4, 30.0);
    check(governor.getLevel() == 1);
    addFrames(governor, 4, 2.0);
    check(governor.getLevel() == 1, "no see-saw");

    auto collapsing = QualityGovernor {settings};
    addFrames(collapsing, 4, 100.0);
    check(collapsing.getLevel() == 0, "far over budget goes straight down");

    check(!collapsing.addFrame(0.0), "missing timings are ignored");
};

auto tVariants = test("BlocksVariants/variantsAreTheProductOfTheKnobs") = []
{
    auto both = makeBlockVariants({ShadowFilter::Off, ShadowFilter::Taps16},
                                  listAllToneCurves());
    check(both.size() == 8);

    auto filtersOnly = makeBlockVariants(listAllShadowFilters(), {});
    check(filtersOnly.size() == 5);
    check(filtersOnly[0].entries().size() == 1, "no tone curve set");

    auto base = eacp::GPU::OverrideValues {};
    base.set("gameFlag", true);
    auto extended =
        makeBlockVariants({ShadowFilter::Taps4}, {ToneCurve::Aces}, base);
    check(extended.size() == 1);
    check(extended[0].entries().size() == 3);
};

auto tBloomChain = test("BlocksBloom/chainHalvesTheSceneEachLevel") = []
{
    auto sizes = getBloomChainSizes(1920, 1080, 6);
    check(sizes.size() == 6);
    check(sizes[0] == BloomLevelSize {960, 540});
    check(sizes[1] == BloomLevelSize {480, 270});
    check(sizes[2] == BloomLevelSize {240, 135});
    check(sizes[3] == BloomLevelSize {120, 67}, "odd sizes round down");
    check(sizes[5] == BloomLevelSize {30, 16});
};

auto tBloomSmall = test("BlocksBloom/chainStopsAtOnePixel") = []
{
    auto sizes = getBloomChainSizes(5, 3, 8);
    check(sizes.size() == 2);
    check(sizes[0] == BloomLevelSize {2, 1});
    check(sizes[1] == BloomLevelSize {1, 1}, "no level below 1 x 1");

    auto single = getBloomChainSizes(1, 1, 4);
    check(single.size() == 1);
    check(single[0] == BloomLevelSize {1, 1});

    auto tall = getBloomChainSizes(3, 40, 16);
    check(tall.size() == 5, "the longer side sets the depth");
    check(tall[0] == BloomLevelSize {1, 20});
    check(tall[4] == BloomLevelSize {1, 1});
};

auto tBloomClamps = test("BlocksBloom/mipCountIsClamped") = []
{
    check(getBloomChainSizes(1024, 1024, 0).size() == 1, "at least one level");
    check(getBloomChainSizes(1024, 1024, -3).size() == 1);
    check(getBloomChainSizes(1 << 20, 1 << 20, 99).size() == maxBloomMipCount);
    check(getBloomChainSizes(0, 512, 6).empty(), "an empty scene has none");
    check(getBloomChainSizes(512, -1, 6).empty());
};

auto tBloomThreshold = test("BlocksBloom/softKneeThreshold") = []
{
    check(getBloomThresholdCurve(0.f, 0.5f) == Vec4 {}, "0 turns it off");

    auto colour = Vec3 {0.2f, 0.1f, 0.05f};
    check(nearPerAxis(applyBloomThreshold(colour, 0.f, 0.5f), colour, 1e-4f));

    auto dim = applyBloomThreshold({0.2f, 0.2f, 0.2f}, 1.f, 0.5f);
    check(nearPerAxis(dim, Vec3 {}, 1e-4f), "below the knee nothing blooms");

    auto bright = applyBloomThreshold({4.f, 2.f, 1.f}, 1.f, 0.5f);
    check(nearPerAxis(bright, Vec3 {4.f, 2.f, 1.f} * 0.75f, 1e-4f),
          "above it, x - threshold");

    auto atThreshold = applyBloomThreshold({1.f, 1.f, 1.f}, 1.f, 0.5f);
    check(atThreshold.x > 0.f && atThreshold.x < 0.5f, "the knee is soft");

    auto hard = applyBloomThreshold({1.2f, 0.f, 0.f}, 1.f, 0.f);
    check(nearlyEqual(hard.x, 0.2f, 1e-3f), "no knee is a hard threshold");
};

auto tBloomOff = test("BlocksBloom/offByDefault") = []
{
    auto settings = BloomSettings {};
    check(!settings.enabled);
    check(settings.intensity > 0.f && settings.intensity <= 1.f);
    check(settings.threshold == 1.f, "only what is brighter than white glows");
    check(settings.softKnee > 0.f, "with a soft knee");

    auto curve = getBloomThresholdCurve(settings.threshold, settings.softKnee);
    check(curve != Vec4 {}, "the default threshold is on");
    check(nearPerAxis(applyBloomThreshold(
                          {0.4f, 0.3f, 0.2f}, settings.threshold, settings.softKnee),
                      Vec3 {},
                      1e-4f),
          "a dim colour adds nothing to the glow");
};

auto tShaftSpots = test("BlocksLightShafts/holdsSpotsUpToTheMarchsLimit") = []
{
    auto lights = LightShaftLights {};
    check(lights.empty(), "no light yet");

    for (int index = 0; index < maxLightShaftSpots; ++index)
        check(lights.addSpot(LightShaftSpot {}), "a spot within the limit");

    check(!lights.addSpot(LightShaftSpot {}), "one past the limit is left out");
    check(lights.numSpots == maxLightShaftSpots, "every spot within it is kept");
    check(!lights.empty(), "spots alone light the haze");
};

auto tParallaxLayers = test("BlocksParallax/moreLayersAsTheViewGrazes") = []
{
    check(Shading::parallaxLayerCount(1.f) == Shading::fewestParallaxLayers);
    check(Shading::parallaxLayerCount(0.f) == Shading::mostParallaxLayers);
    check(Shading::parallaxLayerCount(0.5f) == 16.f);
    check(Shading::parallaxLayerCount(-1.f) == Shading::mostParallaxLayers);
};

auto tParallaxSpan = test("BlocksParallax/spanRunsAwayFromTheEye") = []
{
    auto u = Vec3 {2.f, 0.f, 0.f};
    auto v = Vec3 {0.f, 0.f, 2.f};
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto diagonal = normalize(Vec3 {1.f, 1.f, 0.f});

    auto span = Shading::parallaxRaySpan(u, v, diagonal, up, 0.1f);
    check(nearlyEqual(span.x, -0.2f, 1e-5f), "45 degrees: a depth across");
    check(nearlyEqual(span.y, 0.f, 1e-6f));

    auto overhead = Shading::parallaxRaySpan(u, v, up, up, 0.1f);
    check(overhead == Vec2 {}, "straight down stays put");

    auto grazing = normalize(Vec3 {1.f, 0.01f, 0.f});
    auto far = Shading::parallaxRaySpan(u, v, grazing, up, 0.1f);
    auto limit = -0.2f / Shading::minimumParallaxCosine;
    check(nearlyEqual(far.x, limit, 1e-3f), "a grazing ray's reach is capped");
};

auto tParallaxMarch = test("BlocksParallax/marchFindsTheField") = []
{
    auto span = Vec2 {1.f, 0.f};
    auto constantDepth = [](float depth) { return [depth](Vec2) { return depth; }; };

    auto deepest = Shading::parallaxOcclusionOffset(constantDepth(1.f), span, 8.f);
    check(nearlyEqual(deepest.x, 1.f, 1e-4f), "an all-black field: the floor");

    auto surface = Shading::parallaxOcclusionOffset(constantDepth(0.f), span, 8.f);
    check(surface == Vec2 {}, "an all-white field: no offset");

    auto between = Shading::parallaxOcclusionOffset(constantDepth(0.3f), span, 8.f);
    check(nearlyEqual(between.x, 0.3f, 1e-4f), "refined between layers");

    auto slope = [](Vec2 offset) { return 0.6f - 0.5f * offset.x; };
    auto sloped = Shading::parallaxOcclusionOffset(slope, span, 8.f);
    check(nearlyEqual(sloped.x, 0.4f, 1e-4f), "a planar field is met exactly");
};

auto tUpscaleInputSize = test("BlocksUpscaling/theInputSizeFollowsTheScale") = []
{
    auto output = UpscaleSize {1920, 1080};
    check(getUpscaleInputSize(output, 0.5f) == UpscaleSize {960, 540});
    check(getUpscaleInputSize(output, 1.f) == output);
    check(getUpscaleInputSize(output, 2.f) == output, "clamped to 1");
    check(getUpscaleInputSize(output, 0.1f) == UpscaleSize {480, 270},
          "clamped to a quarter");
    check(getUpscaleInputSize(output, std::nanf("")) == output);
    check(getUpscaleInputSize({1001, 3}, 0.5f) == UpscaleSize {501, 2}, "rounded");
    check(getUpscaleInputSize({2, 1}, 0.25f) == UpscaleSize {1, 1}, "at least 1");
    check(getUpscaleInputSize({0, 1080}, 0.5f) == UpscaleSize {});
};

auto tUpscaleBudget = test("BlocksUpscaling/aPixelBudgetPicksTheScale") = []
{
    check(getRenderScaleForPixelBudget(1920, 1080, 4.0e6) == 1.f, "fits");
    check(getRenderScaleForPixelBudget(0, 0, 4.0e6) == 1.f);

    auto scale = getRenderScaleForPixelBudget(3456, 2234, 4.0e6);
    auto input = getUpscaleInputSize({3456, 2234}, scale);
    auto pixels = static_cast<double>(input.width) * input.height;
    check(scale < 1.f && scale > 0.25f);
    check(std::abs(pixels - 4.0e6) < 0.01 * 4.0e6, "about the budget");

    check(getRenderScaleForPixelBudget(4000, 4000, 1.0) == minimumRenderScale);
    check(getRenderScaleForPixelBudget(4000, 4000, -5.0) == minimumRenderScale);
};

auto tUpscaleDefaultBudget =
    test("BlocksUpscaling/theDefaultBudgetIsAbout1440p") = []
{
    check(getRenderScaleForPixelBudget(2560, 1440) == 1.f, "at the budget");
    check(getRenderScaleForPixelBudget(2560, 1600) < 1.f, "over it");

    auto fiveK = getRenderScaleForPixelBudget(5120, 2880);
    check(std::abs(fiveK - 0.5f) < 0.001f, "5K at half");
};

auto tUpscaleJitter = test("BlocksUpscaling/theJitterFollowsTheScalesSequence") = []
{
    auto settings = UpscalingSettings {};
    settings.enabled = true;

    auto upscaling = TemporalUpscaling {};
    auto input = UpscaleSize {960, 540};
    auto output = UpscaleSize {1920, 1080};
    auto phases = GPU::temporalJitterPhaseCount(960, 1920);
    check(phases == 32);

    auto first = upscaling.beginFrame(input, output, settings);
    check(upscaling.getPhaseCount() == phases);
    check(upscaling.getFrameIndex() == 0);
    check(first == GPU::temporalJitter(0, phases));

    for (int frame = 1; frame < phases + 3; ++frame)
    {
        auto jitter = upscaling.beginFrame(input, output, settings);
        check(jitter == GPU::temporalJitter(frame, phases));
        check(std::abs(jitter.x) < 0.5f && std::abs(jitter.y) < 0.5f);
    }

    check(upscaling.getJitter() == GPU::temporalJitter(phases + 2, phases));

    auto clip = getJitterInClipSpace(first, input.width, input.height);
    auto eacpClip = GPU::temporalJitterInClipSpace(first, input.width, input.height);
    check(clip == eacpClip, "the blocks' projection jitter is eacp's");

    upscaling.beginFrame({1280, 720}, output, settings);
    check(upscaling.getFrameIndex() == 0, "a new size starts again");
    check(upscaling.getPhaseCount() == GPU::temporalJitterPhaseCount(1280, 1920));

    upscaling.beginFrame({1280, 720}, output, settings);
    upscaling.resetHistory();
    check(upscaling.getFrameIndex() == 0);

    settings.enabled = false;
    check(upscaling.beginFrame(input, output, settings) == Vec2 {});
    check(upscaling.getInputSize() == UpscaleSize {});
    check(upscaling.getResult() == nullptr);
    check(!upscaling.isNative());
};

auto tBlurStreak = test("MotionBlur/theStreakIsTheShutteredMotionInPixels") = []
{
    auto size = Vec2 {200.f, 100.f};
    auto streak = motionBlurStreak({0.05f, -0.1f}, size, 0.5f, 100.f);
    check(nearlyEqual(streak.x, 5.f, 1e-4f) && nearlyEqual(streak.y, -5.f, 1e-4f));

    auto still = motionBlurStreak({}, size, 0.5f, 100.f);
    check(still == Vec2 {});

    auto clamped = motionBlurStreak({0.5f, 0.f}, size, 1.f, 32.f);
    check(nearlyEqual(clamped.x, 32.f, 1e-4f), "no longer than the longest");
    check(nearlyEqual(clamped.y, 0.f));

    auto diagonal = motionBlurStreak({1.f, 1.f}, {100.f, 100.f}, 1.f, 10.f);
    check(nearlyEqual(diagonal.x, diagonal.y), "clamping keeps the direction");
    check(nearlyEqual(
        std::sqrt(diagonal.x * diagonal.x + diagonal.y * diagonal.y), 10.f, 1e-4f));
};

auto tBlurTiles = test("MotionBlur/tilesCoverTheLongestStreak") = []
{
    auto settings = MotionBlurSettings {};
    check(!settings.enabled, "off by default");
    check(motionBlurTileSize(settings) == 16);
    check(motionBlurTileCount(100, 16) == 7);
    check(motionBlurTileCount(96, 16) == 6);
    check(motionBlurTileCount(0, 16) == 1);

    settings.maxLengthPixels = 500.f;
    check(motionBlurTileSize(settings) == motionBlurMaxTileSize);
    settings.maxLengthPixels = 0.f;
    check(motionBlurTileSize(settings) == 2);

    settings.samples = 0;
    check(motionBlurSampleCount(settings) == 1);
    settings.samples = 1000;
    check(motionBlurSampleCount(settings) == motionBlurMaxSamples);
};

auto tBlurDepth = test("MotionBlur/theNearerTapWins") = []
{
    check(nearlyEqual(motionBlurNearer(1.f, 2.f, 0.05f), 1.f));
    check(nearlyEqual(motionBlurNearer(2.f, 1.f, 0.05f), 0.f));
    check(nearlyEqual(motionBlurNearer(3.f, 3.f, 0.05f), 0.5f));

    check(nearlyEqual(motionBlurCone(0.f, 10.f), 1.f));
    check(nearlyEqual(motionBlurCone(5.f, 10.f), 0.5f));
    check(nearlyEqual(motionBlurCone(12.f, 10.f), 0.f));
    check(nearlyEqual(motionBlurCylinder(5.f, 10.f), 1.f));
    check(nearlyEqual(motionBlurCylinder(12.f, 10.f), 0.f));

    auto softness = 0.05f;
    auto stillBehindMovingFront =
        motionBlurTapWeight(2.f, 10.f, 0.f, 2.f, 8.f, softness);
    check(stillBehindMovingFront > 0.4f,
          "a moving foreground covers the background");

    auto pastTheStreak = motionBlurTapWeight(5.f, 10.f, 0.f, 2.f, 8.f, softness);
    check(nearlyEqual(pastTheStreak, 0.f), "a streak reaches half its length");

    auto stillFrontMovingBehind =
        motionBlurTapWeight(4.f, 2.f, 0.f, 10.f, 8.f, softness);
    check(nearlyEqual(stillFrontMovingBehind, 0.f),
          "a moving background stays behind a still foreground");

    auto bothStill = motionBlurTapWeight(4.f, 5.f, 0.f, 5.f, 0.f, softness);
    check(nearlyEqual(bothStill, 0.f), "nothing still smears");

    auto together = motionBlurTapWeight(2.f, 5.f, 8.f, 5.f, 8.f, softness);
    check(together > 2.f, "a surface moving together blurs into itself");
};

namespace HazeTests
{
namespace
{
Haze testHaze()
{
    auto haze = Haze {};
    haze.start = 5.f;
    haze.density = 0.04f;
    haze.heightFalloff = 0.1f;
    haze.baseHeight = 1.f;
    return haze;
}

float marchedDepth(const Haze& haze, const Vec3& eye, const Vec3& world)
{
    constexpr auto steps = 20000;
    auto distance = length(world - eye);
    auto direction = (world - eye) / distance;
    auto step = (distance - haze.start) / static_cast<float>(steps);
    auto depth = 0.f;

    for (int i = 0; i < steps; ++i)
    {
        auto along = haze.start + (static_cast<float>(i) + 0.5f) * step;
        auto height = std::max((eye + direction * along).y - haze.baseHeight, 0.f);
        depth += haze.density * std::exp(-haze.heightFalloff * height) * step;
    }

    return depth;
}
} // namespace
} // namespace HazeTests

auto tHazeStart = test("BlocksHaze/nothingWithinTheStart") = []
{
    auto haze = HazeTests::testHaze();
    check(hazeAmount(haze, {0.f, 2.f, 0.f}, {0.f, 2.f, -4.f}) == 0.f);
    check(hazeAmount(haze, {0.f, 2.f, 0.f}, {0.f, 2.f, -6.f}) > 0.f);
};

auto tHazeFlat = test("BlocksHaze/withoutFalloffItIsBeerLambert") = []
{
    auto haze = HazeTests::testHaze();
    haze.heightFalloff = 0.f;

    auto amount = hazeAmount(haze, {0.f, 3.f, 0.f}, {0.f, 40.f, -60.f});
    auto distance = length(Vec3 {0.f, 37.f, -60.f});
    auto expected = 1.f - std::exp(-haze.density * (distance - haze.start));
    check(nearlyEqual(amount, expected, 1e-4f));
};

auto tHazeIntegral = test("BlocksHaze/heightFalloffIsIntegratedAlongTheRay") = []
{
    auto haze = HazeTests::testHaze();

    for (auto world: {Vec3 {0.f, 30.f, -80.f},
                      Vec3 {10.f, 0.f, -50.f},
                      Vec3 {0.f, 2.f, -120.f},
                      Vec3 {-20.f, -3.f, -15.f}})
    {
        auto eye = Vec3 {0.f, 4.f, 0.f};
        auto depth = hazeOpticalDepth(haze, eye, world);
        auto marched = HazeTests::marchedDepth(haze, eye, world);
        check(std::abs(depth - marched) < 1e-3f * std::max(marched, 1.f));
    }
};

auto tHazeLow = test("BlocksHaze/belowTheBaseItIsAtFullDensity") = []
{
    auto haze = HazeTests::testHaze();
    auto amount = hazeAmount(haze, {0.f, -4.f, 0.f}, {0.f, -4.f, -30.f});
    auto expected = 1.f - std::exp(-haze.density * (30.f - haze.start));
    check(nearlyEqual(amount, expected, 1e-4f));
};

auto tHazeSky = test("BlocksHaze/theSkyFadesAtTheHorizonMoreThanOverhead") = []
{
    auto haze = HazeTests::testHaze();
    auto eye = Vec3 {0.f, 1.f, 0.f};

    auto horizon = hazeAmountToward(haze, eye, {1.f, 0.f, 0.f});
    auto zenith = hazeAmountToward(haze, eye, {0.f, 1.f, 0.f});
    auto aloft = haze.density * std::exp(-haze.heightFalloff * haze.start)
                 / haze.heightFalloff;

    check(horizon > 0.99f, "the horizon is all haze");
    check(nearlyEqual(zenith, 1.f - std::exp(-aloft), 1e-4f),
          "overhead the whole thinning column");
    check(zenith < horizon);
};

auto tHazeSun = test("BlocksHaze/itBrightensTowardTheSun") = []
{
    auto haze = Haze {};
    haze.towardSun = {0.f, 1.f, 1.f};
    haze.sunColour = {0.5f, 0.3f, 0.1f};

    auto sunward = normalize(haze.towardSun);
    check(nearlyEqual(
        hazeColourToward(haze, sunward), haze.colour + haze.sunColour, 1e-5f));
    check(nearlyEqual(hazeColourToward(haze, -sunward), haze.colour, 1e-5f));

    auto eye = Vec3 {};
    auto close = applyHaze(haze, {1.f, 0.f, 0.f}, eye, {0.f, 0.f, -1.f});
    check(nearlyEqual(close, Vec3 {1.f, 0.f, 0.f}, 1e-6f), "inside the start");
};

auto tRainOff = test("RainOnGlass/offLeavesGlassFlat") = []
{
    auto rain = RainOnGlass {};
    auto off = rainOnGlassValues(rain, 2.f, true);
    check(off.parameters.x == 0.f && off.shape.w == 0.f, "disabled by default");

    rain.enabled = true;
    auto elsewhere = rainOnGlassValues(rain, 2.f, false);
    check(elsewhere.parameters.x == 0.f && elsewhere.shape.w == 0.f,
          "nothing on surfaces it does not apply to");

    rain.coverage = 0.f;
    check(rainOnGlassValues(rain, 2.f, true).shape.w == 0.f, "no coverage, no tilt");
};

auto tRainOn = test("RainOnGlass/packsSizeSpeedTimeAndDown") = []
{
    auto rain = RainOnGlass {};
    rain.enabled = true;
    rain.coverage = 1.5f;
    rain.dropletSize = 0.02f;
    rain.runSpeed = 0.1f;
    rain.tilt = 0.5f;
    rain.down = {0.f, -2.f, 0.f};

    auto values = rainOnGlassValues(rain, 3.f, true);
    check(values.parameters.x == 1.f, "coverage clamped to 1");
    check(std::abs(values.parameters.y - 50.f) < 1e-3f, "cells per unit");
    check(std::abs(values.parameters.z - 5.f) < 1e-4f, "cells per second");
    check(values.parameters.w == 3.f, "the time");
    check(nearlyEqual(Vec3 {values.shape.x, values.shape.y, values.shape.z},
                      Vec3 {0.f, -1.f, 0.f},
                      1e-6f),
          "down normalised");
    check(values.shape.w == 0.5f);
};

namespace BlocksTests
{
namespace
{
WaterSettings stirredWater()
{
    auto water = WaterSettings {};
    water.enabled = true;
    water.areaMinimum = {-10.f, -10.f};
    water.areaMaximum = {10.f, 10.f};
    water.rings.add({.centre = {0.5f, 0.25f}, .height = 0.002f});
    return water;
}

WaterSettings onlyRings()
{
    auto water = stirredWater();
    water.waveHeight = 0.f;
    return water;
}

float tiltAlongRadius(const WaterSettings& water, float from, float to)
{
    auto steepest = 0.f;

    for (int step = 0; step < 40; ++step)
    {
        auto values = waterValues(water, 0.03f * static_cast<float>(step));

        for (auto radius = from; radius < to; radius += 0.004f)
        {
            auto sample = waterSurfaceAt(values, {0.5f + radius, 0.25f});
            steepest = std::max(steepest, std::abs(sample.slopeX));
        }
    }

    return steepest;
}
} // namespace
} // namespace BlocksTests

auto tWaterStill = test("BlocksWater/noWavesLeaveItFlatAndEvenlyLit") = []
{
    auto below = Vec3 {0.3f, -0.5f, 0.7f};
    auto up = Vec3 {0.f, 1.f, 0.f};

    auto calm = onlyRings();
    calm.rings.clear();
    auto values = waterValues(calm, 3.f);
    check(nearlyEqual(waterNormalAt(values, {0.3f, 0.7f}), up, 1e-7f));
    check(nearlyEqual(causticAt(values, below, up), 1.f, 1e-6f));

    auto disabled = stirredWater();
    disabled.enabled = false;
    values = waterValues(disabled, 3.f);
    check(nearlyEqual(waterNormalAt(values, {0.3f, 0.7f}), up, 1e-7f));
    check(causticAt(values, below, up) == 1.f);

    values = waterValues(stirredWater(), 3.f);
    check(causticAt(values, {0.3f, 0.5f, 0.7f}, up) == 1.f, "above the water");
    check(causticAt(values, {11.f, -0.5f, 0.7f}, up) == 1.f, "beside the pool");
    check(causticAt(values, below, up) != 1.f);
};

auto tWaterSlopes = test("BlocksWater/slopesAndCurvesFollowTheHeight") = []
{
    constexpr auto step = 0.002f;
    auto water = stirredWater();
    water.rings[0].reach = 1000.f;
    auto worstSlope = 0.f;
    auto worstCurve = 0.f;

    for (int i = 0; i < 200; ++i)
    {
        auto x = 0.8f + 0.013f * static_cast<float>(i);
        auto z = 0.6f - 0.007f * static_cast<float>(i);
        auto values = waterValues(water, 0.05f * static_cast<float>(i));
        auto here = waterSurfaceAt(values, {x, z});
        auto right = waterSurfaceAt(values, {x + step, z});
        auto left = waterSurfaceAt(values, {x - step, z});
        auto far = waterSurfaceAt(values, {x, z + step});
        auto near = waterSurfaceAt(values, {x, z - step});
        auto change = [](float after, float before)
        { return (after - before) / (2.f * step); };

        worstSlope =
            std::max({worstSlope,
                      std::abs(change(right.height, left.height) - here.slopeX),
                      std::abs(change(far.height, near.height) - here.slopeZ)});
        worstCurve =
            std::max({worstCurve,
                      std::abs(change(right.slopeX, left.slopeX) - here.curveXX),
                      std::abs(change(far.slopeZ, near.slopeZ) - here.curveZZ)});
    }

    check(worstSlope < 0.004f, "slopes, whose waves reach about 0.1");
    check(worstCurve < 0.6f, "curves, but for the warp's own, of about 4");
};

auto tWaterTime = test("BlocksWater/ringsRepeatEveryPeriodAndWavesMoveSmoothly") = []
{
    auto water = onlyRings();
    auto point = Vec2 {0.8f, 0.3f};
    auto heightAt = [&](const WaterSettings& settings, float seconds)
    { return waterSurfaceAt(waterValues(settings, seconds), point).height; };

    check(nearlyEqual(heightAt(water, 1.3f),
                      heightAt(water, 1.3f + water.rings[0].period),
                      1e-6f));
    check(std::abs(heightAt(water, 1.3f) - heightAt(water, 1.45f)) > 1e-5f);

    auto stirred = stirredWater();
    auto largestStep = 0.f;

    for (int i = 0; i < 2000; ++i)
    {
        auto seconds = 0.002f * static_cast<float>(i);
        auto moved =
            heightAt(stirred, seconds + 0.002f) - heightAt(stirred, seconds);
        largestStep = std::max(largestStep, std::abs(moved));
    }

    check(largestStep < 2e-4f, "no jump where a phase wraps");
};

auto tWaterRings = test("BlocksWater/ringsDieAwayAndLieFlatAtTheirCentre") = []
{
    auto water = onlyRings();
    auto near = tiltAlongRadius(water, 0.05f, 0.4f);
    auto far = tiltAlongRadius(water, 2.f, 2.4f);
    check(near > 0.03f);
    check(far < near * 0.12f);
    check(tiltAlongRadius(water, 0.f, 0.002f) < near * 0.1f);

    for (int i = 0; i < maxWaterRings + 4; ++i)
        water.rings.add(WaterRing {});

    auto unread = waterValues(water, 0.f);
    check(unread.ringPhases.at(1, 3) > 0.f, "the most it holds, and no more");
};

auto tWaterCaustics = test("BlocksWater/causticsMoveLightWithoutMakingAny") = []
{
    for (auto focus: {1.f, 3.f, 5.f})
    {
        auto water = stirredWater();
        water.causticStrength = 1.f;
        water.causticFadeDepth = 100.f;
        water.causticFocus = focus;
        water.rings[0].height = WaterRing {}.height;
        auto values = waterValues(water, 4.f);
        auto toLight = normalize(Vec3 {0.4f, 1.f, -0.2f});
        auto total = 0.f;
        auto brightest = 0.f;
        constexpr auto side = 240;

        for (int row = 0; row < side; ++row)
            for (int column = 0; column < side; ++column)
            {
                auto world = Vec3 {-4.f + 8.f * static_cast<float>(column) / side,
                                   -0.5f,
                                   -4.f + 8.f * static_cast<float>(row) / side};
                auto light = causticAt(values, world, toLight);
                total += light;
                brightest = std::max(brightest, light);
            }

        check(std::abs(total / (side * side) - 1.f) < 0.05f, "the mean is kept");
        check(brightest > 1.1f + 0.2f * focus, "sharper with more focus");
        check(brightest < 1.f / WaterField::focusSoftness + 0.1f, "and bounded");
    }

    auto deep = stirredWater();
    deep.causticFadeDepth = 0.2f;
    auto up = Vec3 {0.f, 1.f, 0.f};
    check(nearlyEqual(
              causticAt(waterValues(deep, 4.f), {0.f, -3.f, 0.f}, up), 1.f, 1e-3f),
          "faded out in the depths");
};

namespace BlocksTests
{
namespace
{
ParticleField wanderingField()
{
    auto field = ParticleField {};
    field.centre = {3.f, 1.f, -2.f};
    field.halfExtents = {2.f, 1.f, 0.5f};
    field.count = 400;
    field.drift = {0.4f, 0.1f, -0.2f};
    field.wanderAmplitude = 0.3f;
    field.wanderSpeed = 0.4f;
    field.lifetime = 5.f;
    return field;
}

bool holds(const Bounds& bounds, const Vec3& point)
{
    return min(bounds.minimum, point) == bounds.minimum
           && max(bounds.maximum, point) == bounds.maximum;
}

PunctualLight lampAt(const Vec3& position, float intensity)
{
    auto light = PunctualLight {};
    light.type = LightType::Point;
    light.position = position;
    light.intensity = intensity;
    return light;
}
} // namespace
} // namespace BlocksTests

auto tParticlesStay = test("BlocksParticles/staysInsideTheBoxAtAnyTime") = []
{
    auto field = wanderingField();
    auto bounds = getParticleBounds(field);
    auto inside = 0;
    auto spread = Bounds {};

    for (auto seconds: {0.f, 1.7f, 61.f, 3600.f})
        for (int index = 0; index < field.count; ++index)
        {
            auto state = getParticleAt(field, index, seconds);
            spread.include(state.position);
            inside += holds(bounds, state.position) && state.brightness >= 0.f
                              && state.brightness <= 1.f
                              && state.radius >= field.minSize * 0.5f
                              && state.radius <= field.maxSize * 0.5f
                          ? 1
                          : 0;
        }

    check(inside == field.count * 4, "in the box, the size and brightness ranges");
    auto reached = spread.maximum - spread.minimum;
    check(reached.x > 3.2f && reached.y > 1.6f && reached.z > 0.8f,
          "and they fill it");
};

auto tParticlesDefocus = test("BlocksParticles/defocusConservesTheirLight") = []
{
    using namespace ParticleDefocus;

    auto meanOf = [](auto&& falloff)
    {
        constexpr auto steps = 20000;
        auto total = 0.0;

        for (int i = 0; i < steps; ++i)
            total += falloff((static_cast<float>(i) + 0.5f) / steps);

        return static_cast<float>(total / steps);
    };

    auto emissive = meanOf([](float inside) { return emissiveFalloff(inside); });
    auto emissiveDisc =
        meanOf([](float inside) { return discFalloff(inside, emissiveMean); });
    auto lit = meanOf([](float inside) { return litFalloff(inside); });
    auto litDisc = meanOf([](float inside) { return discFalloff(inside, litMean); });
    check(nearlyEqual(emissive, emissiveDisc, 1e-4f), "an emissive one's disc");
    check(nearlyEqual(lit, litDisc, 1e-4f), "a lit one's disc");

    auto sharp = defocus(3.f, 0.f, 1.f / 3.f);
    check(sharp.radius == 3.f && sharp.dimming == 1.f && sharp.discShare == 0.f,
          "in focus it is as it was");

    auto previous = sharp;

    for (int step = 1; step <= 48; ++step)
    {
        auto sprite = defocus(3.f, step * 0.25f, 1.f / 3.f);
        check(
            nearlyEqual(sprite.dimming * sprite.radius * sprite.radius, 9.f, 1e-3f));
        check(sprite.radius > previous.radius);
        check(sprite.discShare >= previous.discShare);
        previous = sprite;
    }

    check(nearlyEqual(previous.radius, 13.f, 1e-4f), "its core and the blur");
    check(previous.discShare == 1.f);
};

namespace BlocksTests
{
namespace
{
constexpr auto lensWidth = 1600;
constexpr auto lensHeight = 900;

LensSettings strongLens()
{
    auto settings = LensSettings {};
    settings.enabled = true;
    settings.vignette = 0.5f;
    settings.chromaticAberration = 0.01f;
    settings.grain = 0.2f;
    return settings;
}
} // namespace
} // namespace BlocksTests

auto tLensVignette = test("BlocksLens/vignetteFallsFromOneAtTheCentre") = []
{
    for (auto roundness: {0.f, 0.5f, 1.f})
    {
        auto settings = strongLens();
        settings.vignetteRoundness = roundness;
        auto lens = packLens(settings, lensWidth, lensHeight, 0.f);
        auto previous = vignetteAt(lens, {0.5f, 0.5f});
        check(previous == 1.f);

        for (int step = 1; step <= 50; ++step)
        {
            auto along = 0.5f + 0.01f * static_cast<float>(step);
            auto falloff = vignetteAt(lens, {along, along});
            check(falloff < previous);
            previous = falloff;
        }

        check(nearlyEqual(previous, 0.64f, 1e-3f), "cos^4 at the corner");
    }

    auto round = packLens(strongLens(), lensWidth, lensHeight, 0.f);
    check(nearlyEqual(vignetteAt(round, {0.5f + 0.225f, 0.5f}),
                      vignetteAt(round, {0.5f, 0.5f + 0.4f}),
                      1e-4f),
          "a circle in pixels");

    auto off = packLens({}, lensWidth, lensHeight, 0.f);
    check(vignetteAt(off, {0.f, 0.f}) == 1.f);
};

auto tLensAberration = test("BlocksLens/aberrationGrowsFromNoneAtTheCentre") = []
{
    auto lens = packLens(strongLens(), lensWidth, lensHeight, 0.f);
    auto pixelsAt = [&](const Vec2& uv)
    {
        auto parting = aberrationAt(lens, uv);
        return std::hypot(parting.x * lensWidth, parting.y * lensHeight);
    };

    check(pixelsAt({0.5f, 0.5f}) == 0.f);
    check(nearlyEqual(pixelsAt({1.f, 1.f}), 9.f, 1e-2f), "a hundredth of 900");
    check(nearlyEqual(pixelsAt({0.75f, 0.75f}), 2.25f, 1e-2f), "a quarter half way");

    auto total = Vec3 {};

    for (int tap = 0; tap < LensMaths::aberrationTaps; ++tap)
        total = total + LensMaths::aberrationWeights(tap);

    check(nearPerAxis(total, {1.f, 1.f, 1.f}, 1e-4f), "no channel gains light");
};

auto tLensGrain = test("BlocksLens/grainKeepsTheMean") = []
{
    for (auto grey: {0.02f, 0.18f, 0.5f, 0.97f})
    {
        auto lens = packLens(strongLens(), lensWidth, lensHeight, 1.f);
        auto colour = Vec3 {grey, grey, grey};
        auto total = 0.0;
        auto furthest = 0.f;
        auto inRange = true;
        constexpr auto side = 300;

        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                auto value = grainedColour(lens, colour, x, y).x;
                total += value;
                furthest = std::max(furthest, std::abs(value - grey));
                inRange = inRange && value >= 0.f && value <= 1.f;
            }

        auto mean = static_cast<float>(total / (side * side));
        check(nearlyEqual(mean, grey, 1e-3f), "the mean stays");
        check(furthest > 0.005f && furthest <= 0.2f, "but it moves");
        check(inRange, "without clipping");
    }

    auto black =
        grainedColour(packLens(strongLens(), 64, 64, 0.f), {0.f, 0.f, 0.f}, 3, 4);
    check(black.x == 0.f, "black stays black");
};

auto tLensStreaks = test("BlocksLens/streaksShareOutTheirLight") = []
{
    auto total = 0.f;

    for (int tap = 0; tap < lensStreakTaps; ++tap)
        total += 2.f * lensStreakWeight(tap);

    check(nearlyEqual(total, 1.f, 1e-4f));
    check(lensStreakWeight(0) > lensStreakWeight(lensStreakTaps - 1) * 20.f);

    auto star = LensStreakSettings {};
    check(lensStreakLines(star) == 3);
    auto flat = lensStreakStep(star, 0, lensWidth, lensHeight);
    check(
        nearlyEqual(flat.x * lensWidth * lensStreakTaps, 0.12f * lensHeight, 1e-2f),
        "an arm's length");
    check(flat.y == 0.f);

    star.points = 2;
    check(lensStreakLines(star) == 1);
};

auto tParticlesFade = test("BlocksParticles/noParticleJumpsWhileItIsVisible") = []
{
    auto field = wanderingField();
    constexpr auto step = 1.f / 60.f;
    auto jumps = 0;

    for (int index = 0; index < 60; ++index)
        for (int frame = 0; frame < 900; ++frame)
        {
            auto before = getParticleAt(field, index, frame * step);
            auto after = getParticleAt(field, index, (frame + 1) * step);
            auto visible = std::max(before.brightness, after.brightness) > 0.05f;
            auto moved = length(after.position - before.position);
            jumps += visible && moved > 0.1f ? 1 : 0;
        }

    check(jumps == 0, "wrapping and respawning happen in the dark");
};

auto tParticlesSeeds = test("BlocksParticles/aSeedPicksItsOwnParticles") = []
{
    auto field = wanderingField();
    auto other = field;
    other.seed = 2;

    auto first = getParticleAt(field, 7, 2.f).position;
    check(first == getParticleAt(field, 7, 2.f).position, "the same every time");
    check(first != getParticleAt(other, 7, 2.f).position);
    check(first != getParticleAt(field, 8, 2.f).position);
};

auto tParticlesPacked = test("BlocksParticles/packsTheFieldForTheShader") = []
{
    auto field = wanderingField();
    field.wanderAmplitude = 0.7f;
    field.minSize = 0.04f;
    field.maxSize = 0.02f;
    field.flickerDepth = 3.f;
    field.colour = {1.f, 0.5f, 0.f};
    field.intensity = 4.f;

    auto packed = packParticleField(field, 9.f);
    check(packed.centre == Vec4 {3.f, 1.f, -2.f, 9.f}, "the centre and the time");
    check(nearPerAxis(packed.wander.xyz(), {0.7f, 0.7f, 0.5f}, 1e-4f),
          "the wander fits the box");
    check(nearPerAxis(packed.reach.xyz(), {1.3f, 0.3f, 0.f}, 1e-4f),
          "the path what is left");
    check(packed.drift.z == 0.f, "no drift along an axis without a path");
    check(nearlyEqual(packed.shape.x, 0.02f) && packed.shape.x == packed.shape.y,
          "radii in order");
    check(packed.shape.w == 1.f, "the flicker clamped");
    check(nearPerAxis(packed.colour.xyz(), {4.f, 2.f, 0.f}, 1e-4f));

    field.lifetime = 0.f;
    packed = packParticleField(field, 9.f);
    check(packed.drift.w == 0.f && packed.wander.w == 0.f, "no lives, no fade");
};

auto tParticlesCount = test("BlocksParticles/countsWhatCanBeSeen") = []
{
    auto field = wanderingField();
    check(getParticleCount(field) == 400);

    field.count = maxParticlesPerField * 2;
    check(getParticleCount(field) == maxParticlesPerField);

    field.intensity = 0.f;
    check(getParticleCount(field) == 0, "no light, no particles");
    check(!drawsAnyParticles({}), "none in an empty list");
};

auto tParticlesLights = test("BlocksParticles/takesTheLightsThatReachItMost") = []
{
    auto field = wanderingField();
    auto lights = Vector<PunctualLight> {};
    lights.add(PunctualLight {});
    lights.add(lampAt({3.f, 1.f, 40.f}, 50.f));
    lights.add(lampAt({3.f, 3.f, -2.f}, 5.f));

    auto outOfRange = lampAt({3.f, 30.f, -2.f}, 5000.f);
    outOfRange.range = 5.f;
    lights.add(outOfRange);

    auto pick = [&]
    {
        return pickParticleLights(
            Span<const PunctualLight>(lights.data(), lights.size()), field);
    };

    auto picked = pick();
    check(picked.size() == 2, "neither the sun nor a lamp out of range");
    check(picked[0] == 2 && picked[1] == 1, "the brightest there first");

    for (int index = 0; index < maxParticleLights + 3; ++index)
        lights.add(lampAt({3.f, 1.f, -2.f}, 100.f));

    check(pick().size() == maxParticleLights);
    check(pick()[0] == 4);
};
