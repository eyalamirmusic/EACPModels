#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModels/Procedural/Quads.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Constants.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>

// The renderer lit by a live Blocks::Atmosphere: its light, its shadows, its
// reflections and its sky, and how they follow it from frame to frame.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace LiveSkyRenderTests
{
namespace
{
constexpr auto degree = eacp::Maths::pi / 180.f;
constexpr auto testSize = 128;

// The sky's frame and one for each face of the cube.
constexpr auto framesToFollow = 7;

enum GardenMaterial
{
    Stone,
    Plaster,
    Mirror,
    Bronze
};

Vec3 heading(float azimuth, float elevation)
{
    auto flat = std::cos(elevation * degree);
    return {flat * std::cos(azimuth * degree),
            std::sin(elevation * degree),
            flat * std::sin(azimuth * degree)};
}

Blocks::Atmosphere skyWithSunAt(float azimuth, float elevation)
{
    auto settings = Blocks::AtmosphereSettings {};
    settings.towardSun = heading(azimuth, elevation);
    settings.towardMoon = -settings.towardSun;
    return Blocks::Atmosphere {settings};
}

Material plainMaterial(const Vec3& colour, float metallic, float roughness)
{
    auto material = Material {};
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.metallicFactor = metallic;
    material.roughnessFactor = roughness;
    return material;
}

void addNode(Model& model, const Primitive& primitive, const Vec3& position = {})
{
    auto mesh = Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);
    model.bounds.include(mesh.bounds.minimum + position);
    model.bounds.include(mesh.bounds.maximum + position);

    auto node = Node {};
    node.meshIndex = model.meshes.size() - 1;
    node.local.translation = position;
    model.nodes.add(node);
}

Primitive box(const Vec3& size, int material)
{
    auto primitive = Primitive {};
    primitive.materialIndex = material;
    auto half = size.x * 0.5f;
    auto deep = size.z * 0.5f;
    auto x = Vec3 {size.x, 0.f, 0.f};
    auto y = Vec3 {0.f, size.y, 0.f};
    auto z = Vec3 {0.f, 0.f, size.z};
    appendParallelogram(primitive, {-half, 0.f, deep}, x, y);
    appendParallelogram(primitive, {half, 0.f, -deep}, -x, y);
    appendParallelogram(primitive, {half, 0.f, deep}, -z, y);
    appendParallelogram(primitive, {-half, 0.f, -deep}, z, y);
    appendParallelogram(primitive, {-half, size.y, deep}, x, -z);
    return primitive;
}

Primitive ball(float radius, int material)
{
    return makeUvSphere({.radius = radius, .materialIndex = material});
}

Model emptyModel()
{
    auto model = Model {};
    model.materials.add(plainMaterial({0.62f, 0.58f, 0.52f}, 0.f, 0.85f));
    model.materials.add(plainMaterial({0.8f, 0.8f, 0.8f}, 0.f, 0.9f));
    model.materials.add(plainMaterial({0.95f, 0.95f, 0.95f}, 1.f, 0.05f));
    model.materials.add(plainMaterial({0.85f, 0.55f, 0.28f}, 1.f, 0.32f));
    return model;
}

void addGround(Model& model, float size, int material = Plaster)
{
    auto primitive = Primitive {};
    primitive.materialIndex = material;
    appendParallelogram(primitive,
                        {-size * 0.5f, 0.f, size * 0.5f},
                        {size, 0.f, 0.f},
                        {0.f, 0.f, -size});
    addNode(model, primitive);
}

// Ground with one post standing at its middle.
Model postOnGround()
{
    auto model = emptyModel();
    addGround(model, 12.f);
    addNode(model, box({0.5f, 2.f, 0.5f}, Plaster));
    return model;
}

// A mirror ball with nothing but the sky around it.
Model mirrorBall()
{
    auto model = emptyModel();
    addNode(model, ball(1.f, Mirror));
    return model;
}

// A ruin's worth of shapes: columns under a lintel, steps, a mirror ball and
// a bronze one.
Model garden()
{
    auto model = emptyModel();
    addGround(model, 60.f, Stone);

    for (int i = 0; i < 4; ++i)
        addNode(model,
                box({0.7f, 4.f, 0.7f}, Plaster),
                {-4.5f + 3.f * static_cast<float>(i), 0.6f, -4.f});

    addNode(model, box({11.f, 0.6f, 1.2f}, Plaster), {0.f, 4.6f, -4.f});
    addNode(model, box({12.f, 0.3f, 4.f}, Stone), {0.f, 0.f, -4.f});
    addNode(model, box({11.f, 0.6f, 3.f}, Stone), {0.f, 0.f, -4.f});
    addNode(model, ball(0.8f, Mirror), {-1.8f, 0.8f, 0.2f});
    addNode(model, ball(0.8f, Bronze), {1.2f, 0.8f, 0.4f});
    addNode(model, box({0.8f, 1.6f, 0.8f}, Plaster), {3.8f, 0.f, -0.4f});
    return model;
}

SceneCamera
    lookingFrom(const Vec3& eye, const Vec3& target, float fieldOfView = 45.f)
{
    auto camera = SceneCamera {};
    camera.view = Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});
    camera.eye = eye;
    camera.verticalFov = fieldOfView * degree;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.f;
    return camera;
}

SceneCamera fromAbove()
{
    return lookingFrom({0.f, 9.f, 4.f}, {0.f, 0.f, 0.f});
}

RenderOptions measuredOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.showSky = true;
    options.exposure = 0.25f;
    options.shadows.enabled = true;
    options.shadows.directionalMapSize = 1024;
    return options;
}

struct SkyLitView
{
    SkyLitView(const Model& model,
               const SceneCamera& camera,
               const RenderOptions& options = measuredOptions())
        : view(GpuModel::upload(model), camera, options)
    {
        replaceLights(view.gpuModel, {});
    }

    void follow(const Blocks::Atmosphere& atmosphere)
    {
        sun.apply(view.gpuModel, atmosphere.getKeyLight());
        view.renderer.setAtmosphere(atmosphere);
    }

    void jumpTo(const Blocks::Atmosphere& atmosphere)
    {
        sun.apply(view.gpuModel, atmosphere.getKeyLight());
        view.renderer.setAtmosphereNow(atmosphere);
        view.renderer.resetTemporalHistory();
    }

    Image draw(int width = testSize, int height = testSize)
    {
        return view.renderImage(width, height);
    }

    const AtmosphereLighting& lighting() const
    {
        return *view.renderer.atmosphereLighting();
    }

    Color at(const Image& image, const Vec3& point) const
    {
        auto aspect =
            static_cast<float>(image.width()) / static_cast<float>(image.height());
        return pixelAt(image, view.camera.viewProjection(aspect), point);
    }

    ModelImageView view;
    KeyLight sun;
};

float largestDifference(const Image& a, const Image& b)
{
    auto largest = 0.f;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            largest = std::max(largest, rgbDistance(a.at(x, y), b.at(x, y)));

    return largest;
}

float averageBrightness(const Image& image)
{
    auto sum = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            sum += brightness(image.at(x, y));

    return sum / static_cast<float>(image.width() * image.height());
}

float meanLuminance(const GPU::Texture& texture)
{
    auto halves = Vector<std::uint16_t> {};
    halves.resize(texture.width() * texture.height() * 4, 0);
    texture.read(halves.data());
    auto sum = 0.f;

    for (int i = 0; i < halves.size(); i += 4)
        sum += GPU::halfToFloat(halves[i]) * 0.2126f
               + GPU::halfToFloat(halves[i + 1]) * 0.7152f
               + GPU::halfToFloat(halves[i + 2]) * 0.0722f;

    return sum * 4.f / static_cast<float>(halves.size());
}

// The largest change of pace between neighbouring frames, as a share.
float largestStep(const Vector<float>& levels)
{
    auto largest = 0.f;

    for (int i = 2; i < levels.size(); ++i)
    {
        auto jerk = levels[i] - 2.f * levels[i - 1] + levels[i - 2];
        largest = std::max(largest, std::abs(jerk) / levels[i]);
    }

    return largest;
}

float redness(const Color& colour)
{
    return srgbToLinear(colour.r) / std::max(srgbToLinear(colour.b), 1e-4f);
}

struct Hour
{
    std::string_view name;
    Blocks::AtmosphereSettings sky;
};

Vector<Hour> hoursToPhotograph()
{
    auto sunrise = Hour {"Sunrise", {}};
    sunrise.sky.towardSun = heading(-145.f, 4.f);
    sunrise.sky.towardMoon = heading(35.f, -10.f);
    sunrise.sky.overcast = 0.22f;
    sunrise.sky.turbidity = 3.f;

    auto noon = Hour {"Noon", {}};
    noon.sky.towardSun = heading(50.f, 58.f);
    noon.sky.towardMoon = heading(-130.f, -50.f);
    noon.sky.overcast = 0.38f;

    auto storm = Hour {"Storm", {}};
    storm.sky.towardSun = heading(20.f, 35.f);
    storm.sky.towardMoon = heading(-160.f, -30.f);
    storm.sky.overcast = 1.f;

    auto night = Hour {"Night", {}};
    night.sky.towardSun = heading(80.f, -40.f);
    night.sky.towardMoon = heading(-60.f, 28.f);
    night.sky.overcast = 0.2f;

    return {sunrise, noon, storm, night};
}

RenderOptions photographOptions()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.showSky = true;
    options.shadows.enabled = true;
    options.shadows.maxDistance = 40.f;
    options.temporalAntialiasing.enabled = true;
    options.autoExposure.enabled = true;
    options.autoExposure.key = 0.2f;
    // Below this a night stays a night.
    options.autoExposure.minLuminance = 0.022f;
    options.bloom.enabled = true;
    return options;
}

float millisecondsSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now()
                                                    - start)
        .count();
}
} // namespace
} // namespace LiveSkyRenderTests

using namespace LiveSkyRenderTests;

auto tNoAtmosphere = test("LiveSky/aClearedAtmosphereLeavesNoTrace") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = measuredOptions();
    options.gBuffer = true;

    auto untouched =
        ModelImageView {GpuModel::upload(postOnGround()), fromAbove(), options};
    untouched.renderer.setEnvironment(EnvironmentLighting::neutral());
    auto expected = untouched.renderImage(testSize, testSize);

    auto cleared =
        ModelImageView {GpuModel::upload(postOnGround()), fromAbove(), options};
    cleared.renderer.setEnvironment(EnvironmentLighting::neutral());
    check(cleared.renderer.atmosphereLighting() == nullptr);
    cleared.renderer.setAtmosphere(skyWithSunAt(0.f, 40.f));
    auto skyLit = cleared.renderImage(testSize, testSize);
    cleared.renderer.clearAtmosphere();
    cleared.renderer.resetTemporalHistory();
    auto after = cleared.renderImage(testSize, testSize);

    check(largestDifference(expected, skyLit) > 0.05f, "the atmosphere shows");
    check(largestDifference(expected, after) == 0.f, "and then it does not");
};

auto tSameSky = test("LiveSky/followingAnUnchangedAtmosphereChangesNothing") = []
{
    if (!drawsLargeShaders())
        return;

    auto sky = skyWithSunAt(30.f, 35.f);
    auto scene =
        SkyLitView {garden(), lookingFrom({0.f, 2.f, 9.f}, {0.f, 1.5f, 0.f})};
    scene.follow(sky);
    auto first = scene.draw();
    check(scene.lighting().isSettled(), "the first bake is a whole one");

    auto before = scene.lighting().irradiance();
    const auto* cube = &scene.lighting().specularCube();
    scene.follow(sky);
    auto second = scene.draw();

    check(scene.lighting().isSettled(), "nothing to follow");
    check(cube == &scene.lighting().specularCube());
    check(scene.lighting().specularMatch() == 1.f);
    check(before.coefficients[0] == scene.lighting().irradiance().coefficients[0]);
    check(largestDifference(first, second) == 0.f);
};

auto tNoonAndSunset =
    test("LiveSky/noonLightsTheGroundBrighterAndLessRedThanSunset") = []
{
    if (!drawsLargeShaders())
        return;

    auto scene = SkyLitView {postOnGround(), fromAbove()};
    auto open = Vec3 {0.f, 0.f, 1.8f};

    scene.jumpTo(skyWithSunAt(0.f, 60.f));
    auto noon = scene.at(scene.draw(), open);
    scene.jumpTo(skyWithSunAt(0.f, 3.f));
    auto sunset = scene.at(scene.draw(), open);

    eacp::Console::print(
        eacp::Strings::format("ground at noon {:.3f} (red/blue {:.2f}), at sunset "
                              "{:.3f} (red/blue {:.2f})",
                              brightness(noon),
                              redness(noon),
                              brightness(sunset),
                              redness(sunset)));
    check(brightness(noon) > brightness(sunset) * 1.5f);
    check(redness(sunset) > redness(noon) * 1.1f);
};

auto tShadowFollows = test("LiveSky/theShadowFallsAwayFromTheMovedSun") = []
{
    if (!drawsLargeShaders())
        return;

    auto scene = SkyLitView {postOnGround(), fromAbove()};
    auto east = Vec3 {1.2f, 0.f, 0.f};
    auto west = Vec3 {-1.2f, 0.f, 0.f};

    scene.jumpTo(skyWithSunAt(0.f, 45.f));
    auto sunInTheEast = scene.draw();
    check(brightness(scene.at(sunInTheEast, east))
          > brightness(scene.at(sunInTheEast, west)) + 0.2f);

    scene.jumpTo(skyWithSunAt(180.f, 45.f));
    auto sunInTheWest = scene.draw();
    check(brightness(scene.at(sunInTheWest, west))
          > brightness(scene.at(sunInTheWest, east)) + 0.2f);
};

auto tConverges = test("LiveSky/spreadUpdatesArriveWhereAnImmediateOneDoes") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = lookingFrom({0.f, 2.f, 9.f}, {0.f, 1.5f, 0.f});
    auto dusk = skyWithSunAt(-60.f, 6.f);

    auto spread = SkyLitView {garden(), camera};
    spread.jumpTo(skyWithSunAt(30.f, 60.f));
    spread.draw();
    spread.follow(dusk);

    auto frames = 0;
    auto image = Image {};

    while (frames < 20)
    {
        image = spread.draw();
        ++frames;

        if (spread.lighting().isSettled())
            break;
    }

    auto immediate = SkyLitView {garden(), camera};
    immediate.jumpTo(dusk);
    auto expected = immediate.draw();

    check(frames == framesToFollow,
          eacp::Strings::format("settled after {} frames", frames));
    check(largestDifference(image, expected) < 2.f / 255.f,
          eacp::Strings::format("differs by {:.4f}",
                                largestDifference(image, expected)));
};

// Seconds of the demo's sunset, at sixty frames a second: a mirror shows the
// cube alone, so an exchange of cubes would be a step in it.
auto tNoSteps = test("LiveSky/aSunsetDarkensAMirrorWithoutSteps") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = measuredOptions();
    options.showSky = false;
    options.clearColor = Color::black();
    auto scene = SkyLitView {
        mirrorBall(), lookingFrom({0.f, 0.f, 4.f}, {0.f, 0.f, 0.f}, 24.f), options};
    constexpr auto frames = 90;
    constexpr auto degreesPerFrame = 0.1f;
    auto matched = Vector<float> {};
    auto unmatched = Vector<float> {};

    for (int i = 0; i < frames; ++i)
    {
        auto elevation = 4.f - degreesPerFrame * static_cast<float>(i);
        scene.follow(skyWithSunAt(-90.f, elevation));
        scene.draw(64, 64);
        matched.add(meanLuminance(*scene.view.renderer.hdrTarget()));
        unmatched.add(matched.back() / scene.lighting().specularMatch());
    }

    auto step = largestStep(matched);
    eacp::Console::print(eacp::Strings::format(
        "a mirror from {:.3f} to {:.3f}, largest step {:.2f}% of its radiance "
        "({:.2f}% were the cube not matched)",
        matched.front(),
        matched.back(),
        step * 100.f,
        largestStep(unmatched) * 100.f));
    check(matched.back() < matched.front() * 0.8f, "the sunset darkens it");
    check(step < 0.03f);
    check(step < largestStep(unmatched) * 0.2f);
};

auto tHeldSun = test("LiveSky/theKeyLightHoldsStillUntilTheSunHasMoved") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = GpuModel::upload(postOnGround());
    replaceLights(model, {makePointLight({0.f, 3.f, 0.f})});
    auto light = Blocks::AtmosphereLight::from(heading(0.f, 45.f), {2.f, 1.f, 1.f});

    auto sun = KeyLight {};
    sun.apply(model, light);
    check(model.lights.size() == 2, "a model without a sun gets one");
    check(model.lights[0].type == LightType::Point, "and keeps its own lights");

    auto held = model.lights[1].direction;
    check(length(held + light.toward) < 1e-5f);
    check(model.lights[1].intensity == light.intensity);

    light.toward = heading(0.f, 45.03f);
    light.intensity *= 0.5f;
    sun.apply(model, light);
    check(model.lights[1].direction == held, "a creeping sun leaves the shadows");
    check(model.lights[1].intensity == light.intensity, "but not the light");

    light.toward = heading(0.f, 45.06f);
    sun.apply(model, light);
    check(length(model.lights[1].direction + light.toward) < 1e-5f,
          "then the light catches up exactly");
    check(model.lights.size() == 2);
};

auto tSkyMotion = test("LiveSky/theSkyMovesWithTheTurningCamera") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = measuredOptions();
    options.temporalAntialiasing.enabled = true;
    auto eye = Vec3 {0.f, 1.f, 5.f};
    auto scene =
        SkyLitView {postOnGround(), lookingFrom(eye, {0.f, 4.f, 0.f}), options};
    scene.jumpTo(skyWithSunAt(0.f, 40.f));
    scene.draw();
    auto previous = scene.view.camera.viewProjection(1.f);
    scene.view.camera = lookingFrom(eye + Vec3 {0.5f, 0.f, 0.f}, {0.4f, 4.f, 0.f});
    scene.draw();
    auto current = scene.view.camera.viewProjection(1.f);

    const auto& motion = *scene.view.renderer.gBuffer().getMotion();
    auto halves = Vector<std::uint16_t> {};
    halves.resize(testSize * testSize * 4, 0);
    motion.read(halves.data());

    auto column = testSize / 2;
    auto row = testSize / 8;
    auto texel = (row * testSize + column) * 4;
    auto valueAt = [&](int i) { return GPU::halfToFloat(halves[texel + i]); };

    auto clip = Vec4 {(static_cast<float>(column) + 0.5f) / testSize * 2.f - 1.f,
                      1.f - (static_cast<float>(row) + 0.5f) / testSize * 2.f,
                      0.5f,
                      1.f};
    auto rotated = scene.view.camera.view;
    rotated.setColumn(3, {0.f, 0.f, 0.f, 1.f});
    auto ray = (scene.view.camera.projection(1.f) * rotated).inverted() * clip;
    auto far = Vec4 {ray.x / ray.w, ray.y / ray.w, ray.z / ray.w, 0.f};
    auto expected = Blocks::getMotionInUv(current * far, previous * far);

    check(std::abs(expected.x) > 0.005f, "the camera turned");
    check(std::abs(valueAt(0) - expected.x) < 1e-3f
              && std::abs(valueAt(1) - expected.y) < 1e-3f,
          eacp::Strings::format("motion ({:.4f}, {:.4f}) for ({:.4f}, {:.4f})",
                                valueAt(0),
                                valueAt(1),
                                expected.x,
                                expected.y));
    check(valueAt(3) == 0.f, "the sky covers nothing");
    check(valueAt(2) > 50000.f, "and lies behind everything");
};

auto tTracedMiss = test("LiveSky/tracedReflectionsThatMissSeeTheLiveSky") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = measuredOptions();
    options.temporalAntialiasing.enabled = true;
    options.rtReflections = true;
    auto camera = lookingFrom({0.f, 0.f, 4.f}, {0.f, 0.f, 0.f}, 24.f);
    auto traced = SkyLitView {mirrorBall(), camera, options};
    options.rtReflections = false;
    auto plain = SkyLitView {mirrorBall(), camera, options};

    auto levelsAt = [&](float elevation)
    {
        auto sky = skyWithSunAt(-60.f, elevation);
        traced.jumpTo(sky);
        plain.jumpTo(sky);

        auto images = Array<Image, 2> {};

        for (int i = 0; i < 6; ++i)
        {
            images[0] = traced.draw();
            images[1] = plain.draw();
        }

        return Vec2 {averageBrightness(images[0]), averageBrightness(images[1])};
    };

    auto day = levelsAt(50.f);

    if (traced.view.renderer.tracedLighting().result() == nullptr)
    {
        eacp::Console::print("no ray tracing here, compared nothing");
        return;
    }

    auto dusk = levelsAt(-3.f);
    eacp::Console::print(eacp::Strings::format(
        "a traced mirror by day {:.3f} (the cube's {:.3f}), at dusk {:.3f} ({:.3f})",
        day.x,
        day.y,
        dusk.x,
        dusk.y));
    check(std::abs(day.x - day.y) < 0.03f);
    check(std::abs(dusk.x - dusk.y) < 0.03f);
    check(day.x > dusk.x * 1.5f);
};

struct BakingView final : GPU::GPUView
{
    explicit BakingView(bool useGpuMipGeneration)
        : lighting({.cubeSize = 64,
                    .specularSize = 32,
                    .specularLevels = 5,
                    .useGpuMipGeneration = useGpuMipGeneration})
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, 8.f, 8.f});
    }

    void render(GPU::Frame& frame) override
    {
        lighting.bake(frame);
        auto pass = frame.beginPass({Color::black()});
    }

    Vector<float> readLevel(int level) const
    {
        const auto& cube = lighting.specularCube();
        auto size = GPU::mipExtent(cube.width(), level);
        auto values = Vector<float> {};

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            auto halves = Vector<std::uint16_t> {};
            halves.resize(size * size * 4, 0);
            cube.readSubresource(GPU::TextureRegion::wholeLevel(level, face),
                                 halves.data());

            for (int i = 0; i < halves.size(); ++i)
                if (i % 4 != 3)
                    values.add(GPU::halfToFloat(halves[i]));
        }

        return values;
    }

    AtmosphereLighting lighting;
};

auto tMipPaths = test("LiveSky/drawnMipsLightAsGeneratedOnesDo") = []
{
    if (!Device::shared().isValid())
        return;

    auto sky = skyWithSunAt(40.f, 25.f);
    auto generated = BakingView {true};
    auto drawn = BakingView {false};
    generated.lighting.update(sky);
    drawn.lighting.update(sky);
    generated.renderToImage(1.f);
    drawn.renderToImage(1.f);
    check(generated.lighting.isSettled() && drawn.lighting.isSettled());

    if (!generated.lighting.isSettled() || !drawn.lighting.isSettled())
        return;

    for (int level = 0; level < 5; ++level)
    {
        auto expected = generated.readLevel(level);
        auto actual = drawn.readLevel(level);
        auto difference = 0.f;
        auto total = 0.f;

        for (int i = 0; i < expected.size(); ++i)
        {
            difference += std::abs(expected[i] - actual[i]);
            total += expected[i];
        }

        check(total > 0.f);
        check(difference < total * 0.03f,
              eacp::Strings::format(
                  "level {} differs by {:.2f}%", level, difference / total * 100.f));
    }
};

auto tPhotographs = test("LiveSky/aGardenAndTheLitRoomThroughTheDay") = []
{
    if (!drawsLargeShaders())
        return;

    auto photograph = [](SkyLitView& scene, const Hour& hour, std::string_view place)
    {
        scene.jumpTo(Blocks::Atmosphere {hour.sky});
        auto image = Image {};

        for (int i = 0; i < 8; ++i)
            image = scene.draw(960, 540);

        auto name = eacp::Strings::format("LiveSky{}{}", place, hour.name);
        GoldenImages::saveRender(image, name);
        check(image.isValid());
        check(averageBrightness(image) > 0.05f, name);
        check(averageBrightness(image) < 0.9f, name);
    };

    auto outside =
        SkyLitView {garden(),
                    lookingFrom({3.6f, 1.7f, 9.f}, {-0.6f, 2.3f, -2.f}, 52.f),
                    photographOptions()};

    for (const auto& hour: hoursToPhotograph())
        photograph(outside, hour, "Garden");

    auto file = FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "LitRoom.glb";
    auto loaded = importGltf(file);
    check(loaded.model.has_value());

    if (!loaded.model)
        return;

    auto nodes = cameraNodes(*loaded.model);
    auto worlds = worldMatrices(*loaded.model);
    auto camera = *cameraAtNode(*loaded.model, nodes[0], worlds);
    auto room = SkyLitView {*loaded.model, camera, photographOptions()};

    for (const auto& hour: hoursToPhotograph())
        photograph(room, hour, "Room");
};

void printCost(const AtmosphereLightingSettings& lightingSettings)
{
    auto scene =
        SkyLitView {garden(),
                    lookingFrom({3.6f, 1.7f, 9.f}, {-0.6f, 2.3f, -2.f}, 52.f),
                    photographOptions()};
    scene.view.renderer.setAtmosphereSettings(lightingSettings);
    auto atmosphere = Blocks::Atmosphere {};
    auto frames = 0;
    auto rebuilding = 0.f;
    auto following = 0.f;
    auto bakingSum = 0.0;
    auto bakingMost = 0.0;
    auto sceneSum = 0.0;
    auto timed = 0;

    for (int i = 0; i < 60; ++i)
    {
        auto settings = Blocks::AtmosphereSettings {};
        settings.towardSun = heading(30.f, 50.f - 0.1f * static_cast<float>(i));
        settings.overcast = 0.3f;

        auto start = std::chrono::steady_clock::now();
        atmosphere.set(settings);
        rebuilding += millisecondsSince(start);
        start = std::chrono::steady_clock::now();
        scene.follow(atmosphere);
        following += millisecondsSince(start);
        scene.draw(1920, 1080);
        ++frames;

        if (i < 10)
            continue;

        auto baking = 0.0;
        auto drawing = 0.0;

        for (const auto& pass: Device::shared().lastFrameTimings().passes)
        {
            if (pass.label.find("Atmosphere lighting") != std::string::npos)
                baking += pass.milliseconds;

            if (pass.label == "Scene")
                drawing += pass.milliseconds;
        }

        bakingSum += baking;
        bakingMost = std::max(bakingMost, baking);
        sceneSum += drawing;
        ++timed;
    }

    eacp::Console::print(eacp::Strings::format(
        "a {} cube: CPU: atmosphere {:.3f} ms, follow {:.3f} ms; GPU: baking "
        "{:.3f} ms on average, {:.3f} ms at most; the 1080p scene pass {:.3f} ms",
        lightingSettings.specularSize,
        rebuilding / static_cast<float>(frames),
        following / static_cast<float>(frames),
        bakingSum / timed,
        bakingMost,
        sceneSum / timed));
}

auto tCost = test("LiveSkyCost/costOfFollowingTheSky") = []
{
    if (!drawsLargeShaders())
        return;

    printCost({});
    printCost({.cubeSize = 128, .specularSize = 128, .specularSampleCount = 16});
};
