#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <numbers>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto halfPi = std::numbers::pi_v<float> * 0.5f;

bool nearVec2(const Vec2& a, const Vec2& b)
{
    return near(a.x, b.x) && near(a.y, b.y);
}

Model modelWithOneScene()
{
    auto model = Model {};
    model.scenes.add(Scene {});
    model.defaultScene = 0;
    return model;
}
} // namespace

auto tUvIdentity = test("UvTransform/identityByDefault") = []
{
    auto transform = uvTransformOf(TextureTransform {});
    check(nearVec2(transform.apply({0.3f, 0.7f}), {0.3f, 0.7f}));
};

auto tUvOffsetScale = test("UvTransform/offsetAndScale") = []
{
    auto source = TextureTransform {};
    source.offset = {0.5f, 0.25f};
    source.scale = {2.f, 3.f};
    auto transform = uvTransformOf(source);

    check(nearVec2(transform.apply({0.f, 0.f}), {0.5f, 0.25f}));
    check(nearVec2(transform.apply({1.f, 1.f}), {2.5f, 3.25f}));
};

auto tUvRotation = test("UvTransform/rotationMatchesSampleRenderer") = []
{
    auto source = TextureTransform {};
    source.rotation = halfPi;
    auto transform = uvTransformOf(source);

    check(nearVec2(transform.apply({1.f, 0.f}), {0.f, -1.f}));
    check(nearVec2(transform.apply({0.f, 1.f}), {1.f, 0.f}));
};

auto tUvOrder = test("UvTransform/scaleThenRotateThenTranslate") = []
{
    auto source = TextureTransform {};
    source.scale = {2.f, 1.f};
    source.rotation = halfPi;
    source.offset = {1.f, 0.f};
    auto transform = uvTransformOf(source);

    check(nearVec2(transform.apply({1.f, 0.f}), {1.f, -2.f}));
};

auto tLightsWorld = test("Lights/gatherAppliesWorldTransform") = []
{
    auto model = modelWithOneScene();

    auto spot = Light {};
    spot.type = LightType::Spot;
    spot.colour = {1.f, 0.5f, 0.25f};
    spot.intensity = 40.f;
    spot.range = 5.f;
    spot.innerConeAngle = 0.2f;
    spot.outerConeAngle = 0.5f;

    auto parent = Node {};
    parent.local.translation = {0.f, 2.f, 0.f};
    model.nodes.add(parent);

    auto turned = TRS {};
    turned.translation = {1.f, 0.f, 0.f};
    turned.rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, halfPi);
    auto child = addLightNode(model, spot, turned);
    model.nodes[child].parent = 0;
    model.nodes[0].children.add(child);
    model.scenes[0].roots.add(0);

    auto lights = gatherSceneLights(model);
    check(lights.size() == 1);
    if (lights.size() != 1)
        return;

    const auto& light = lights[0];
    check(light.type == LightType::Spot);
    check(near(light.position, {1.f, 2.f, 0.f}));
    check(near(light.direction, {-1.f, 0.f, 0.f}));
    check(near(light.colour, {1.f, 0.5f, 0.25f}));
    check(near(light.intensity, 40.f));
    check(near(light.range, 5.f));
    check(near(light.innerConeAngle, 0.2f));
    check(near(light.outerConeAngle, 0.5f));
};

auto tLightsUntransformed = test("Lights/defaultDirectionIsMinusZ") = []
{
    auto model = modelWithOneScene();
    auto sun = Light {};
    sun.type = LightType::Directional;
    model.scenes[0].roots.add(addLightNode(model, sun, TRS {}));

    auto lights = gatherSceneLights(model);
    check(lights.size() == 1);
    if (lights.size() == 1)
    {
        check(near(lights[0].direction, {0.f, 0.f, -1.f}));
        check(near(lights[0].range, 0.f));
    }
};

auto tLightsOutsideScene = test("Lights/nodesOutsideTheSceneAreSkipped") = []
{
    auto model = modelWithOneScene();
    model.scenes[0].roots.add(addLightNode(model, Light {}, TRS {}));
    addLightNode(model, Light {}, TRS {});

    check(gatherSceneLights(model).size() == 1);
};

auto tDefaultRig = test("Lights/defaultRigWhenTheFileHasNone") = []
{
    auto empty = Model {};
    auto rig = sceneLightsOrDefaultRig(empty);
    check(rig.size() == 3);

    auto brightest = 0.f;
    for (const auto& light: rig)
    {
        check(light.type == LightType::Directional);
        check(near(length(light.direction), 1.f));
        check(light.direction.y < 0.f);
        check(light.intensity > 0.f);
        brightest = std::fmax(brightest, light.intensity);
    }

    if (!rig.empty())
        check(near(rig[0].intensity, brightest));

    auto lit = modelWithOneScene();
    auto point = Light {};
    point.type = LightType::Point;
    lit.scenes[0].roots.add(addLightNode(lit, point, TRS {}));
    auto fromFile = sceneLightsOrDefaultRig(lit);
    check(fromFile.size() == 1);
    if (fromFile.size() == 1)
        check(fromFile[0].type == LightType::Point);
};

auto tSpotCone = test("Lights/spotConeFactors") = []
{
    auto spot = PunctualLight {};
    spot.type = LightType::Spot;
    spot.innerConeAngle = 0.2f;
    spot.outerConeAngle = 0.5f;

    auto cone = spotConeFactors(spot);
    check(near(std::cos(0.5f) * cone.scale + cone.offset, 0.f, 1e-4f));
    check(near(std::cos(0.2f) * cone.scale + cone.offset, 1.f, 1e-4f));

    auto point = PunctualLight {};
    point.type = LightType::Point;
    auto flat = spotConeFactors(point);
    check(near(flat.scale, 0.f) && near(flat.offset, 1.f));

    auto inverted = spot;
    inverted.innerConeAngle = 0.8f;
    auto clamped = spotConeFactors(inverted);
    check(std::isfinite(clamped.scale) && std::isfinite(clamped.offset));
    check(std::cos(0.6f) * clamped.scale + clamped.offset < 0.f);
};
