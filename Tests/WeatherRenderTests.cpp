#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/Particles/ParticlePresets.h>
#include <EACPModelsBlocks/Particles/RainHits.h>
#include <EACPModelsBlocks/Water/RippleSimulation.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>

// RenderOptions::particles and RenderOptions::wetness over a paved court with
// a pool and a roof on four posts, against a wall. The pictures named
// Weather... are written to the build's GoldenOutput for a person to look at.
using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Frame;
using eacp::Graphics::Image;

namespace WeatherRenderTests
{
namespace
{
constexpr auto poolOrigin = Vec2 {1.f, -3.2f};
constexpr auto poolSize = Vec2 {3.6f, 4.f};
constexpr auto waterLevel = -0.04f;
constexpr auto poolDepth = 1.1f;
constexpr auto roofUnderside = 2.6f;
constexpr auto testWidth = 320;
constexpr auto testHeight = 180;

Material stone(const Vec3& colour, float roughness = 0.8f)
{
    auto material = Material {};
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.metallicFactor = 0.f;
    material.roughnessFactor = roughness;
    return material;
}

struct CourtBuilder
{
    int addMaterial(const Material& material)
    {
        model.materials.add(material);
        return model.materials.size() - 1;
    }

    void addBox(int material, const Vec3& low, const Vec3& high)
    {
        auto box = Primitive {};
        box.materialIndex = material;
        auto x = Vec3 {high.x - low.x, 0.f, 0.f};
        auto y = Vec3 {0.f, high.y - low.y, 0.f};
        auto z = Vec3 {0.f, 0.f, high.z - low.z};
        appendParallelogram(box, low, y, x);
        appendParallelogram(box, low + z, x, y);
        appendParallelogram(box, low, z, y);
        appendParallelogram(box, low + x, y, z);
        appendParallelogram(box, low, x, z);
        appendParallelogram(box, low + y, z, x);

        auto mesh = Mesh {};
        mesh.bounds = box.bounds;
        mesh.primitives.add(box);
        model.meshes.add(mesh);
        model.bounds.include(box.bounds.minimum);
        model.bounds.include(box.bounds.maximum);
        auto node = Node {};
        node.meshIndex = model.meshes.size() - 1;
        model.nodes.add(node);
    }

    // Slabs with thin joints between them, over a darker bed.
    void addPaving(const Vec3& low, const Vec3& high)
    {
        constexpr auto slab = 0.9f;
        constexpr auto joint = 0.012f;

        // The bed runs in under what it meets, so no pixel sees between them.
        constexpr auto lap = 0.05f;
        addBox(slabs[0],
               {low.x - lap, low.y, low.z - lap},
               {high.x + lap, high.y - 0.02f, high.z + lap});
        auto count = 0;

        for (auto z = low.z; z < high.z - 0.01f; z += slab)
            for (auto x = low.x; x < high.x - 0.01f; x += slab)
            {
                auto endX = std::min(x + slab, high.x) - joint;
                auto endZ = std::min(z + slab, high.z) - joint;
                addBox(slabs[(count * 7 + count / 5) % slabs.size()],
                       {x + joint, high.y - 0.03f, z + joint},
                       {endX, high.y, endZ});
                ++count;
            }
    }

    Vector<int> slabs;
    Model model;
};

Model makeCourt()
{
    auto court = CourtBuilder {};

    for (auto shade: {0.86f, 1.f, 0.93f, 1.08f})
        court.slabs.add(court.addMaterial(
            stone(Vec3 {0.44f, 0.39f, 0.32f} * shade, 0.78f + shade * 0.05f)));

    auto pale = court.addMaterial(stone({0.55f, 0.50f, 0.42f}, 0.7f));
    auto wall = court.addMaterial(stone({0.42f, 0.36f, 0.30f}, 0.9f));
    auto tile = court.addMaterial(stone({0.20f, 0.36f, 0.36f}, 0.6f));

    auto x0 = poolOrigin.x;
    auto z0 = poolOrigin.y;
    auto x1 = x0 + poolSize.x;
    auto z1 = z0 + poolSize.y;
    court.addPaving({-7.f, -0.3f, -5.f}, {x0 - 0.3f, 0.f, 7.f});
    court.addPaving({x1 + 0.3f, -0.3f, -5.f}, {8.f, 0.f, 7.f});
    court.addPaving({x0 - 0.3f, -0.3f, z1 + 0.3f}, {x1 + 0.3f, 0.f, 7.f});
    court.addPaving({x0 - 0.3f, -0.3f, -5.f}, {x1 + 0.3f, 0.f, z0 - 0.3f});

    // The pool, with a kerb around it.
    auto bed = -poolDepth;
    court.addBox(tile, {x0, bed - 0.1f, z0}, {x1, bed, z1});
    court.addBox(pale, {x0 - 0.3f, bed, z0 - 0.3f}, {x0, 0.12f, z1 + 0.3f});
    court.addBox(pale, {x1, bed, z0 - 0.3f}, {x1 + 0.3f, 0.12f, z1 + 0.3f});
    court.addBox(pale, {x0, bed, z0 - 0.3f}, {x1, 0.12f, z0});
    court.addBox(pale, {x0, bed, z1}, {x1, 0.12f, z1 + 0.3f});

    court.addBox(wall, {-7.f, 0.f, -5.4f}, {8.f, 3.6f, -5.f});

    // The roof, over the court and the corner of the pool.
    auto top = roofUnderside + 0.25f;
    court.addBox(pale, {-4.6f, roofUnderside, -5.1f}, {1.9f, top, 0.8f});

    for (auto x: {-4.3f, -1.4f, 0.2f})
        court.addBox(pale, {x, 0.f, 0.2f}, {x + 0.32f, roofUnderside, 0.52f});

    auto scene = Scene {};

    for (int i = 0; i < court.model.nodes.size(); ++i)
        scene.roots.add(i);

    court.model.scenes.add(scene);
    court.model.defaultScene = 0;
    return court.model;
}

EnvironmentLighting skyOf(const Vec3& zenith, const Vec3& horizon)
{
    auto image = HdrImage::filled(128, 64, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto elevation = 1.f
                             - 2.f * (static_cast<float>(y) + 0.5f)
                                   / static_cast<float>(image.height);
            auto turn =
                static_cast<float>(x) / static_cast<float>(image.width) * 6.2831853f;
            auto cloud = 1.f
                         + 0.35f * std::sin(turn * 3.f + elevation * 7.f)
                               * std::sin(turn * 5.f - elevation * 13.f);
            auto haze = std::exp(-std::max(elevation, 0.f) * 3.f);
            auto sky = (zenith * (1.f - haze) + horizon * haze) * cloud;
            image.set(x, y, elevation > 0.f ? sky : horizon * 0.25f);
        }

    return EnvironmentLighting::fromHdr(image);
}

SceneCamera cameraAt(const Vec3& eye, const Vec3& target)
{
    auto camera = SceneCamera {};
    camera.eye = eye;
    camera.view = Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});
    camera.verticalFov = 0.95f;
    camera.nearPlane = 0.03f;
    camera.farPlane = 200.f;
    return camera;
}

SceneCamera courtCamera()
{
    return cameraAt({0.9f, 1.65f, 5.9f}, {-0.35f, 0.75f, -1.5f});
}

PunctualLight sunlight(const Vec3& travel, const Vec3& colour, float intensity)
{
    auto sun = PunctualLight {};
    sun.type = LightType::Directional;
    sun.direction = normalize(travel);
    sun.colour = colour;
    sun.intensity = intensity;
    return sun;
}

PunctualLight fire(const Vec3& place, float intensity)
{
    auto light = PunctualLight {};
    light.type = LightType::Point;
    light.position = place;
    light.colour = {1.f, 0.55f, 0.22f};
    light.intensity = intensity;
    light.range = 9.f;
    return light;
}

struct WeatherView final : GPU::GPUView
{
    explicit WeatherView(const SceneCamera& cameraToUse,
                         const Model& modelToUse = makeCourt())
        : model(modelToUse)
        , gpuModel(GpuModel::upload(model))
        , shelter(ShelterMap::fromModel(model))
        , camera(cameraToUse)
    {
        shelter.addRectangle(poolOrigin, poolSize, waterLevel);
        setSampleCount(1);
        options.sampleCount = 1;
        renderer.setEnvironment(skyOf({0.34f, 0.38f, 0.44f}, {0.62f, 0.64f, 0.66f}));
        setLights({sunlight({0.3f, -1.f, -0.4f}, {1.f, 0.95f, 0.9f}, 1.2f)});
    }

    void setLights(const Vector<PunctualLight>& lights)
    {
        replaceLights(gpuModel, lights);
    }

    void addWater()
    {
        auto& water = options.waterSurface;
        water.enabled = true;
        water.origin = poolOrigin;
        water.size = poolSize;
        water.level = waterLevel;
        water.depth = poolDepth;
        water.causticsQuality = testedCausticsQuality();
        ripples.setSettings(Blocks::makeRippleSettings(
            poolOrigin, poolSize, Blocks::RippleQuality::Medium));
    }

    Blocks::ParticleArea poolArea() const
    {
        return {{poolOrigin.x + poolSize.x * 0.5f,
                 waterLevel,
                 poolOrigin.y + poolSize.y * 0.5f},
                {poolSize.x * 0.5f, 0.f, poolSize.y * 0.5f}};
    }

    void addRain(bool sheltered = true)
    {
        auto rain = Blocks::rainParticles({.wind = {1.1f, 0.f, 0.3f}});
        auto splashes = Blocks::splashParticles(
            {Blocks::ParticleArea {{0.5f, waterLevel, 1.f}, {7.5f, 0.f, 6.f}}}, 9.f);
        auto intoThePool = Blocks::splashParticles({poolArea()}, 9.f);
        rain.shelter = sheltered ? &shelter : nullptr;
        splashes.shelter = rain.shelter;
        intoThePool.shelter = rain.shelter;
        particles.add(splashes);
        particles.add(rain);
        hits.emplace(intoThePool);
        startParticles(2.f);
    }

    void startParticles(float prewarmSeconds)
    {
        particles.prewarm(prewarmSeconds);
        options.particleSystem = &particles;
    }

    void soak(float wetness, float puddles, float rain)
    {
        options.wetness.wetness = wetness;
        options.wetness.puddles = puddles;
        options.wetness.rain = rain;
        options.wetness.shelter = &shelter;
    }

    void render(Frame& frame) override
    {
        if (options.particleSystem != nullptr)
        {
            auto pass = frame.beginCompute("Particles");
            particles.simulate(pass, frameSeconds);
        }

        if (options.waterSurface.enabled)
        {
            if (hits.has_value())
                for (const auto& hit: hits->advance(frameSeconds))
                    ripples.addDrop(
                        hit.getCentre(), hit.radius, hit.strength * 0.02f);

            auto pass = frame.beginCompute("Ripples");
            ripples.advance(pass, frameSeconds);
        }

        if (options.waterSurface.enabled)
            options.waterSurface.ripples = ripples.getField();

        renderer.render(frame, gpuModel, camera, options);
        options.timeSeconds += frameSeconds;
    }

    Image renderFrames(int count, int width = testWidth, int height = testHeight)
    {
        setBounds({0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
        auto image = Image {};

        for (int i = 0; i < count; ++i)
            image = renderToImage(1.f);

        return image;
    }

    Image renderPicture(int count)
    {
        auto size = pictureSize();
        return renderFrames(count, size.width, size.height);
    }

    using ShelterMap = Blocks::ShelterMap;

    float frameSeconds = 1.f / 60.f;
    Model model;
    GpuModel gpuModel;
    ShelterMap shelter;
    SceneCamera camera;
    RenderOptions options;
    Renderer renderer;
    Blocks::ParticleSystem particles;
    Blocks::RippleSimulation ripples;
    std::optional<Blocks::RainHits> hits;
};

using Region = std::function<bool(int, int)>;

int changedPixels(
    const Image& a,
    const Image& b,
    float tolerance = 0.006f,
    const Region& within = [](int, int) { return true; })
{
    auto count = 0;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto p = a.at(x, y);
            auto q = b.at(x, y);
            auto apart = std::max(
                {std::abs(p.r - q.r), std::abs(p.g - q.g), std::abs(p.b - q.b)});
            count += within(x, y) && apart > tolerance ? 1 : 0;
        }

    return count;
}

Vec2 pixelOf(const SceneCamera& camera, const Vec3& world)
{
    auto width = static_cast<float>(testWidth);
    auto height = static_cast<float>(testHeight);
    auto clip = camera.viewProjection(width / height)
                * Vec4 {world.x, world.y, world.z, 1.f};
    return {(clip.x / clip.w * 0.5f + 0.5f) * width,
            (0.5f - clip.y / clip.w * 0.5f) * height};
}

Region around(const Vec2& pixel, int radius)
{
    return [=](int x, int y)
    {
        return std::abs(x - static_cast<int>(pixel.x)) <= radius
               && std::abs(y - static_cast<int>(pixel.y)) <= radius;
    };
}

// A thick, bright, slow swarm in a box.
Blocks::ParticleSettings swarm(const Vec3& centre, const Vec3& halfExtent)
{
    auto settings = Blocks::fireflyParticles({centre, halfExtent}, 60);
    settings.sizeAtBirth = 0.06f;
    settings.sizeAtDeath = 0.06f;
    settings.blinkRate = 0.f;
    settings.velocitySpread = {};
    settings.turbulence = 0.f;
    return settings;
}

// One big slab, and the sun mirrored off it towards the camera.
Model makeSlab()
{
    auto court = CourtBuilder {};
    auto material = court.addMaterial(stone({0.5f, 0.45f, 0.4f}, 0.7f));
    court.addBox(material, {-10.f, -0.2f, -10.f}, {10.f, 0.f, 10.f});
    auto scene = Scene {};
    scene.roots.add(0);
    court.model.scenes.add(scene);
    court.model.defaultScene = 0;
    return court.model;
}
} // namespace

auto tWeatherOff = test("Weather/nothingSetDrawsTheSamePicture") = []
{
    if (!drawsLargeShaders())
        return;

    auto render = [](const std::function<void(WeatherView&)>& change)
    {
        auto view = WeatherView {courtCamera()};
        view.addWater();
        view.options.temporalAntialiasing.enabled = true;
        change(view);
        return view.renderFrames(3);
    };

    auto plain = render([](WeatherView&) {});
    auto dry = render([](WeatherView& view) { view.soak(0.f, 0.f, 1.f); });
    auto noParticles = render([](WeatherView& view) { view.startParticles(0.f); });
    check(changedPixels(plain, dry, 0.f) == 0);
    check(changedPixels(plain, noParticles, 0.004f) == 0,
          "a system without particles only copies the scene");
};

auto tRainShelter = test("Weather/rainStaysOutOfTheRoofedCourt") = []
{
    if (!drawsLargeShaders())
        return;

    // Under the roof, looking at the wall under it.
    auto inside = cameraAt({-1.4f, 1.5f, -1.2f}, {-1.4f, 1.1f, -5.f});
    inside.verticalFov = 0.7f;
    auto changed = [](const SceneCamera& camera, bool sheltered)
    {
        auto dry = WeatherView {camera};
        auto rained = WeatherView {camera};
        rained.addRain(sheltered);
        return changedPixels(dry.renderFrames(2), rained.renderFrames(2));
    };

    auto under = changed(inside, true);
    auto leaking = changed(inside, false);
    auto beside = changed(cameraAt({4.f, 1.5f, 4.f}, {5.5f, 1.1f, -5.f}), true);
    check(under == 0, eacp::Strings::format("{} pixels under the roof", under));
    check(leaking > 300, eacp::Strings::format("{} without the map", leaking));
    check(beside > 300, eacp::Strings::format("{} in the open", beside));
};

auto tParticlesAndWater = test("Weather/theWaterHidesWhatIsPastIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto x = poolOrigin.x + poolSize.x * 0.6f;
    auto z = poolOrigin.y + poolSize.y * 0.5f;
    auto below = Vec3 {x, -0.55f, z};
    auto above = Vec3 {x, 0.5f, z};
    auto extent = Vec3 {0.6f, 0.12f, 0.6f};

    auto changed = [&](const SceneCamera& camera, const Vec3& place)
    {
        auto empty = WeatherView {camera};
        empty.addWater();
        auto full = WeatherView {camera};
        full.addWater();
        full.particles.add(swarm(place, extent));
        full.startParticles(5.f);
        return changedPixels(empty.renderFrames(2), full.renderFrames(2));
    };

    auto dryCamera = cameraAt({x, 1.7f, z + 3.f}, {x, 0.f, z});
    auto wetCamera = cameraAt({x, -0.7f, z + 1.6f}, {x, -0.3f, z});
    check(changed(dryCamera, below) == 0);
    check(changed(dryCamera, above) > 100);
    check(changed(wetCamera, below) > 100);
    check(changed(wetCamera, above) == 0);
};

auto tNoSmear = test("Weather/movingParticlesLeaveNoTrail") = []
{
    if (!drawsLargeShaders())
        return;

    // How many pixels fast sparks and rain cover, the camera moving, by the
    // twelfth frame.
    auto covered = [](bool temporal, float scale)
    {
        auto draw = [&](bool withParticles)
        {
            auto view = WeatherView {courtCamera()};
            view.options.temporalAntialiasing.enabled = temporal;
            view.options.renderScale = scale;
            view.addRain();

            auto sparks = swarm({0.f, 1.2f, 2.5f}, {2.f, 0.6f, 0.5f});
            sparks.velocity = {4.f, 0.f, 0.f};
            view.particles.add(sparks).prewarm(0.4f);
            view.options.particleSystem = withParticles ? &view.particles : nullptr;
            view.options.gBuffer = true;
            auto image = Image {};

            for (int i = 0; i < 12; ++i)
            {
                view.camera =
                    cameraAt({0.9f + 0.02f * static_cast<float>(i), 1.65f, 5.9f},
                             {-0.35f, 0.75f, -1.5f});
                image = view.renderFrames(1);
            }

            return image;
        };

        return changedPixels(draw(false), draw(true), 0.03f);
    };

    auto plain = covered(false, 1.f);
    auto resolved = covered(true, 1.f);
    auto upscaled = covered(false, 0.67f);
    check(plain > 500, eacp::Strings::format("{} pixels", plain));

    for (auto count: {resolved, upscaled})
        check(std::abs(count - plain) < plain / 10,
              eacp::Strings::format("{} against {}", count, plain));
};

auto tWetStone = test("Weather/wetStoneIsDarkerWithSharperHighlights") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = cameraAt({0.f, 2.f, 4.f}, {0.f, 0.f, 0.f});
    auto render = [&](float wetness)
    {
        auto view = WeatherView {camera, makeSlab()};
        view.options.environmentIntensity = 0.15f;
        view.setLights({sunlight({0.f, -2.f, 4.f}, {1.f, 1.f, 1.f}, 2.f)});
        view.options.wetness.wetness = wetness;
        return view.renderFrames(1);
    };

    auto dry = render(0.f);
    auto wet = render(1.f);
    auto brightnessAt = [](const Image& image, const Vec3& place, const auto& eye)
    {
        auto pixel = pixelOf(eye, place);
        return brightness(
            image.at(static_cast<int>(pixel.x), static_cast<int>(pixel.y)));
    };
    auto glint = Vec3 {0.f, 0.f, 0.f};
    auto aside = Vec3 {-1.6f, 0.f, 0.8f};
    auto dryGlint = brightnessAt(dry, glint, camera);
    auto wetGlint = brightnessAt(wet, glint, camera);
    auto dryAside = brightnessAt(dry, aside, camera);
    auto wetAside = brightnessAt(wet, aside, camera);
    check(wetAside < dryAside * 0.9f,
          eacp::Strings::format("{} against {}", wetAside, dryAside));
    check(wetGlint > dryGlint * 1.15f,
          eacp::Strings::format("{} against {}", wetGlint, dryGlint));
};

auto tPuddlesLieLevel = test("Weather/puddlesLieOnlyOnLevelOpenGround") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = courtCamera();
    auto dry = WeatherView {camera};
    auto flooded = WeatherView {camera};
    flooded.soak(0.f, 1.f, 0.f);
    auto before = dry.renderFrames(1);
    auto after = flooded.renderFrames(1);
    auto changedAt = [&](const Vec3& place, int radius)
    {
        return changedPixels(
            before, after, 0.012f, around(pixelOf(camera, place), radius));
    };

    check(changedAt({0.f, 0.f, 3.4f}, 6) > 80, "open paving");
    check(changedAt({-2.5f, 0.f, -2.5f}, 3) == 0, "paving under the roof");
    check(changedAt({4.f, 2.6f, -5.f}, 6) == 0, "the wall in the open");
};

auto tLeavesHoldNoPuddles = test("Weather/leavesGetWetButHoldNoPuddles") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = cameraAt({0.f, 2.f, 4.f}, {0.f, 0.f, 0.f});
    auto render = [&](float wetness, float puddles)
    {
        auto view = WeatherView {camera, makeSlab()};
        view.soak(wetness, puddles, 0.f);

        for (auto& material: view.gpuModel.materials)
            material.sways = true;

        return view.renderFrames(1);
    };

    auto dry = render(0.f, 0.f);
    check(changedPixels(dry, render(0.f, 1.f)) == 0, "puddles");
    check(changedPixels(dry, render(1.f, 0.f)) > 1000, "wet leaves");
};

auto tWeatherPictures = test("WeatherPictures/pictures") = []
{
    if (!drawsLargeShaders())
        return;

    auto draw = [](const char* name, const std::function<void(WeatherView&)>& change)
    {
        auto view = WeatherView {courtCamera()};
        view.addWater();
        auto& options = view.options;
        options.showSky = true;
        options.temporalAntialiasing.enabled = true;
        options.shadows.enabled = true;
        options.bloom.enabled = true;
        options.rtReflections = true;
        options.rtAo = true;
        change(view);
        auto image = view.renderPicture(40);
        check(image.isValid());
        GoldenImages::saveRender(image, name);
    };

    auto storm = [](WeatherView& view)
    {
        view.renderer.setEnvironment(
            skyOf({0.10f, 0.12f, 0.15f}, {0.24f, 0.27f, 0.30f}));
        view.setLights({sunlight({0.3f, -1.f, -0.4f}, {0.8f, 0.9f, 1.f}, 0.25f),
                        fire({-2.9f, 1.f, -2.4f}, 5.f)});
        view.options.exposure = 1.7f;
        view.options.waterSurface.wind.strength = 0.03f;
    };

    draw("WeatherDry", [](WeatherView&) {});
    draw("WeatherWet", [](WeatherView& view) { view.soak(1.f, 0.55f, 0.f); });
    draw("WeatherStorm",
         [&](WeatherView& view)
         {
             storm(view);
             view.soak(1.f, 0.7f, 1.f);
             view.addRain();
         });
    draw("WeatherStormFromTheRoof",
         [&](WeatherView& view)
         {
             storm(view);
             view.camera = cameraAt({-3.4f, 1.5f, -3.6f}, {1.2f, 0.75f, 2.2f});
             view.soak(1.f, 0.7f, 1.f);
             view.addRain();
         });
    draw("WeatherFireflies",
         [](WeatherView& view)
         {
             view.renderer.setEnvironment(
                 skyOf({0.004f, 0.007f, 0.016f}, {0.010f, 0.015f, 0.028f}));
             view.setLights(
                 {sunlight({-0.5f, -1.f, -0.5f}, {0.55f, 0.7f, 1.f}, 0.06f),
                  fire({-2.9f, 1.f, -2.4f}, 0.8f)});
             view.options.exposure = 2.6f;
             view.soak(0.6f, 0.5f, 0.f);
             view.particles.add(Blocks::fireflyParticles(
                 {{1.8f, 0.9f, -0.2f}, {4.5f, 0.7f, 3.5f}}, 90));
             view.startParticles(20.f);
         });
};

auto tWeatherCost = test("Weather/printsWhatItCosts") = []
{
    if (!drawsLargeShaders())
        return;

    auto measure =
        [](const char* name, const std::function<void(WeatherView&)>& change)
    {
        auto view = WeatherView {courtCamera()};
        view.options.gBuffer = true;
        change(view);
        view.renderPicture(4);
        auto start = std::chrono::steady_clock::now();
        view.renderPicture(20);
        auto took = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - start)
                        .count();
        eacp::LOG(eacp::Strings::format("{}: {:.2f} ms a frame", name, took / 20.0));
    };

    measure("dry", [](WeatherView&) {});
    measure("wet", [](WeatherView& view) { view.soak(1.f, 0.6f, 1.f); });
    measure("raining", [](WeatherView& view) { view.addRain(); });
};
} // namespace WeatherRenderTests
