#include "LargeShaderDevice.h"

#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace ParticleSystemRenderTests
{
namespace
{
constexpr auto fieldOfView = 50.f * eacp::Maths::pi / 180.f;
constexpr auto nearPlane = 0.1f;
constexpr auto farPlane = 80.f;

struct StageVertex
{
    Vec3 position;
    Vec3 normal;
    Vec3 albedo;
};

struct StageProgram final : ComposedProgram
{
    StageProgram() { compile(); }

    EACP_SHADER(viewProjection, sunTravel, sunRadiance, ambient, fire, fireRadiance)

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&StageVertex::position);
        setPosition(viewProjection * float4(position, 1.f));

        auto world = varying(position);
        auto normal = normalize(varying(vertexInput(&StageVertex::normal)));
        auto albedo = varying(vertexInput(&StageVertex::albedo));
        auto toFire = fire - world;
        auto squared = max(dot(toFire, toFire), 0.05f);
        auto light =
            ambient * (0.7f + 0.3f * normal.y())
            + sunRadiance * max(dot(normal, sunTravel) * -1.f, 0.f)
            + fireRadiance
                  * (max(dot(normal, toFire), 0.f) / (squared * sqrt(squared)));
        setFragment(float4(albedo * light, 1.f));
    }

    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float3> sunTravel;
    GPU::Uniform<GPU::Float3> sunRadiance;
    GPU::Uniform<GPU::Float3> ambient;
    GPU::Uniform<GPU::Float3> fire;
    GPU::Uniform<GPU::Float3> fireRadiance;
};

void addBox(Vector<StageVertex>& vertices,
            const Vec3& low,
            const Vec3& high,
            const Vec3& albedo)
{
    auto centre = (low + high) * 0.5f;
    auto half = (high - low) * 0.5f;
    const Vec3 axes[] = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};

    for (int axis = 0; axis < 3; ++axis)
        for (auto sign: {-1.f, 1.f})
        {
            auto normal = axes[axis] * sign;
            auto u = axes[(axis + 1) % 3];
            auto v = axes[(axis + 2) % 3];
            auto corner = [&](float across, float along)
            {
                auto unit = normal + u * across + v * along;
                auto position =
                    centre
                    + Vec3 {unit.x * half.x, unit.y * half.y, unit.z * half.z};
                vertices.add({position, normal, albedo});
            };

            corner(-1.f, -1.f);
            corner(1.f, -1.f);
            corner(1.f, 1.f);
            corner(-1.f, -1.f);
            corner(1.f, 1.f);
            corner(-1.f, 1.f);
        }
}

// A dark court: a floor, a pool in it, two rows of columns and a wall.
Vector<StageVertex> courtyard()
{
    auto vertices = Vector<StageVertex> {};
    auto stone = Vec3 {0.2f, 0.19f, 0.17f};
    addBox(vertices, {-14.f, -0.2f, -14.f}, {14.f, 0.f, 8.f}, stone * 0.7f);
    addBox(
        vertices, {-3.f, -0.1f, -7.f}, {3.f, 0.02f, 1.f}, {0.015f, 0.03f, 0.035f});
    addBox(vertices, {-14.f, 0.f, -12.f}, {14.f, 5.f, -11.f}, stone * 0.8f);

    for (int i = 0; i < 4; ++i)
        for (auto side: {-1.f, 1.f})
        {
            auto z = -8.5f + static_cast<float>(i) * 3.f;
            auto x = side * 4.2f;
            addBox(vertices,
                   {x - 0.35f, 0.f, z - 0.35f},
                   {x + 0.35f, 4.f, z + 0.35f},
                   stone);
            addBox(vertices,
                   {x - 0.5f, 4.f, z - 0.5f},
                   {x + 0.5f, 4.3f, z + 0.5f},
                   stone);
            addBox(vertices,
                   {x - 0.5f, 0.f, z - 0.5f},
                   {x + 0.5f, 0.3f, z + 0.5f},
                   stone);
        }

    return vertices;
}

struct Shot
{
    Vector<StageVertex> geometry = courtyard();
    Vector<ParticleSettings> emitters;
    // For the emitters with suppliedBirths.
    Vector<ParticleBirth> births;
    float intensity = 1.f;
    float seconds = 6.f;

    Vec3 eye {0.f, 1.6f, 5.5f};
    Vec3 target {0.f, 1.3f, -4.f};
    Vec3 sky {0.03f, 0.04f, 0.055f};
    Vec3 sunTravel {0.4f, -0.5f, 0.75f};
    Vec3 sunRadiance;
    Vec3 ambient {0.25f, 0.3f, 0.36f};
    ParticleLight fire {{0.f, -50.f, 0.f}, {}, 1.f};
    float exposure = 1.f;

    // Hides or shows by a constant view depth rather than the scene's.
    std::optional<float> viewDepth;
    bool hasDepthTest = true;
    // Hands the particles the sun's cascades, with the geometry in them.
    bool hasSunShadow = false;
};

struct StageView final : GPU::GPUView
{
    explicit StageView(const Shot& shotToUse, int width, int height)
        : shot(shotToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});

        for (const auto& settings: shot.emitters)
        {
            auto& emitter = particles.add(settings);
            emitter.setIntensity(shot.intensity);
            emitter.prewarm(shot.seconds);
            emitter.bear(shot.births);
        }

        stage.setVertices(shot.geometry);
        depthStage.setVertices(shot.geometry);
        casters.setVertices(shot.geometry);
    }

    void drawSunShadow(GPU::Frame& frame, float aspect)
    {
        auto camera = SceneCamera {};
        camera.view = Mat4::lookAt(shot.eye, shot.target, {0.f, 1.f, 0.f});
        camera.eye = shot.eye;
        camera.verticalFov = fieldOfView;
        camera.nearPlane = nearPlane;
        camera.farPlane = farPlane;
        sunShadow.fitAround(camera, aspect, normalize(shot.sunTravel) * -1.f);
        casters.prepare(sunShadow.makeCasterPipeline());

        for (int cascade = 0; cascade < sunShadow.getNumCascades(); ++cascade)
        {
            auto pass = sunShadow.beginCasterPass(frame, cascade);
            drawStage(pass, casters, sunShadow.getCascade(cascade).viewProjection);
        }
    }

    static GPU::Texture makeTarget(int width, int height)
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = GPU::TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        descriptor.sampleableDepth = true;
        return Device::shared().makeTexture(descriptor, nullptr);
    }

    void prepare(int width, int height)
    {
        if (hdr.has_value())
            return;

        hdr.emplace(makeTarget(width, height));
        depth.emplace(makeTarget(width, height));

        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
        pipeline.depth = true;
        stage.prepare(pipeline);
        depthStage.prepare(pipeline);

        if (!shot.hasDepthTest)
            pipeline.depthCompare = GPU::DepthCompare::Always;

        check(particles.prepare(pipeline));

        if (shot.viewDepth.has_value())
        {
            auto descriptor = GPU::TextureDescriptor {};
            descriptor.width = 2;
            descriptor.height = 2;
            descriptor.format = GPU::TextureFormat::RGBA32Float;
            auto texels = Vector<Vec4> {};
            texels.resize(4);

            for (auto& texel: texels)
                texel = {-1.f, -1.f, *shot.viewDepth, 1.f};

            constantDepth.emplace(
                Device::shared().makeTexture(descriptor, texels.data()));
        }
    }

    void drawStage(GPU::RenderPass& pass, StageProgram& program, const Mat4& matrix)
    {
        program.viewProjection = matrix;
        program.sunTravel = normalize(shot.sunTravel);
        program.sunRadiance = shot.sunRadiance;
        program.ambient = shot.ambient;
        program.fire = shot.fire.position;
        program.fireRadiance = shot.fire.radiance;
        pass.draw(program);
    }

    void render(GPU::Frame& frame) override
    {
        auto width = static_cast<int>(getLocalBounds().w);
        auto height = static_cast<int>(getLocalBounds().h);
        auto aspect = getLocalBounds().w / getLocalBounds().h;
        prepare(width, height);

        auto up = Vec3 {0.f, 1.f, 0.f};
        auto view = ParticleSystemView {};
        view.viewProjection =
            Mat4::perspective(aspect, fieldOfView, nearPlane, farPlane)
            * Mat4::lookAt(shot.eye, shot.target, up);
        view.camera =
            TraceCamera::lookAt(shot.eye, shot.target, up, fieldOfView, aspect);
        view.sunTravel = shot.sunTravel;
        view.sunRadiance = shot.sunRadiance;
        view.ambient = shot.ambient;
        view.lights = {shot.fire};
        view.sceneDepth =
            constantDepth.has_value()
                ? ParticleSceneDepth::fromMotion(*constantDepth)
                : ParticleSceneDepth::fromDepthBuffer(*depth, nearPlane, farPlane);

        {
            auto pass = frame.beginCompute("Particle steps");
            check(particles.simulate(pass, frameSeconds));
        }

        if (shot.hasSunShadow)
        {
            drawSunShadow(frame, aspect);
            view.sunShadow = &sunShadow;
        }

        {
            auto descriptor = GPU::RenderPassDescriptor {};
            descriptor.depthAction = GPU::DepthAction::Keep;
            auto pass = frame.beginPass(*depth, descriptor);
            drawStage(pass, depthStage, view.viewProjection);
        }

        auto sky = Color {shot.sky.x, shot.sky.y, shot.sky.z};

        {
            auto descriptor = GPU::RenderPassDescriptor {sky};
            descriptor.label = "Stage";
            descriptor.depthAction = GPU::DepthAction::Keep;
            auto pass = frame.beginPass(*hdr, descriptor);
            drawStage(pass, stage, view.viewProjection);
        }

        {
            auto descriptor = GPU::RenderPassDescriptor {};
            descriptor.clear = false;
            descriptor.label = "Particle drawing";
            descriptor.depthAction = GPU::DepthAction::Resume;
            auto pass = frame.beginPass(*hdr, descriptor);
            particles.draw(pass, view);
        }

        auto settings = BloomSettings {};
        settings.enabled = true;
        bloom.render(frame, *hdr, settings);

        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        auto values = GPU::OverrideValues {};
        setToneCurve(values, ToneCurve::Aces);
        present.prepare(pipeline, values);
        present.sceneImage = *hdr;
        present.exposure = shot.exposure;
        bloom.setComposite(present.bloom, settings.intensity);
        auto pass = frame.beginPass({Color::black()});
        present.draw(pass);
    }

    Image photograph() { return renderToImage(1.f); }

    Shot shot;
    float frameSeconds = 0.f;
    ParticleSystem particles;
    StageProgram stage;
    StageProgram depthStage;
    StageProgram casters;
    CascadedShadowMap sunShadow;
    Bloom bloom;
    BloomCompositeProgram present;
    std::optional<GPU::Texture> hdr;
    std::optional<GPU::Texture> depth;
    std::optional<GPU::Texture> constantDepth;
};

Image photograph(const Shot& shot, int width = 320, int height = 180)
{
    auto view = StageView {shot, width, height};
    return view.photograph();
}

void savePicture(const Shot& shot, const std::string& name)
{
    auto size = pictureSize();
    auto image = photograph(shot, size.width, size.height);
    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    image.save(directory / eacp::Strings::format("Particles{}.png", name));
}

float differenceBetween(const Image& a, const Image& b)
{
    auto sum = 0.f;

    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
        {
            auto left = a.at(x, y);
            auto right = b.at(x, y);
            sum += std::abs(left.r - right.r) + std::abs(left.g - right.g)
                   + std::abs(left.b - right.b);
        }

    return sum / static_cast<float>(a.width() * a.height());
}

struct Particle
{
    Vec3 position;
    float age = 0.f;
    Vec3 velocity;
    float lifetime = 0.f;
};

// The particles alive after so many frames, in order of birth.
Vector<Particle> fly(const ParticleSettings& settings,
                     float prewarm,
                     int frames,
                     float frameSeconds)
{
    auto system = ParticleSystem {};
    auto& emitter = system.add(settings);
    emitter.prewarm(prewarm);

    auto commands = Device::shared().makeCommandBuffer();

    for (int i = 0; i < std::max(frames, 1); ++i)
    {
        auto pass = commands.beginCompute();
        check(system.simulate(pass, frames > 0 ? frameSeconds : 0.f));
    }

    commands.commit();

    auto clock = ParticleClock {};
    clock.advance(settings, prewarm, 1.f);

    for (int i = 0; i < frames; ++i)
        clock.advance(settings, frameSeconds, 1.f);

    check(clock.getNumAlive() == emitter.getNumAlive());

    auto all = Vector<Particle> {};
    all.resize(settings.capacity);
    commands.read(*emitter.getRecords(),
                  all.data(),
                  static_cast<std::int64_t>(all.size() * sizeof(Particle)));

    auto alive = Vector<Particle> {};

    for (int i = 0; i < emitter.getNumAlive(); ++i)
    {
        auto serial = clock.getFirstAlive() + static_cast<std::uint32_t>(i);
        auto slot = serial % static_cast<std::uint32_t>(settings.capacity);
        alive.add(all[static_cast<int>(slot)]);
    }

    return alive;
}

ParticleArea poolArea()
{
    return {{0.f, 0.03f, -3.f}, {3.f, 0.f, 4.f}};
}

Shot stormShot(float intensity = 1.f)
{
    auto shot = Shot {};
    auto court = ParticleArea {{0.f, 0.005f, -1.5f}, {8.f, 0.f, 6.f}};
    shot.emitters = {splashParticles({poolArea(), court}),
                     rainParticles({.wind = {1.6f, 0.f, 0.4f}})};
    shot.intensity = intensity;
    shot.ambient = {0.42f, 0.48f, 0.56f};
    shot.sky = {0.1f, 0.115f, 0.135f};
    shot.exposure = 1.3f;
    return shot;
}

Shot nightShot()
{
    auto shot = Shot {};
    shot.sky = {0.006f, 0.01f, 0.022f};
    shot.ambient = {0.035f, 0.05f, 0.085f};
    return shot;
}

Shot mistShot()
{
    auto shot = Shot {};
    auto pool = poolArea();
    pool.centre.y = 0.35f;
    pool.halfExtent = {4.5f, 0.25f, 5.f};
    shot.emitters = {mistParticles(pool, {0.12f, 0.f, 0.f})};
    shot.seconds = 40.f;
    shot.sunTravel = {0.25f, -0.18f, 1.f};
    shot.sunRadiance = {1.1f, 0.66f, 0.36f};
    shot.ambient = {0.2f, 0.24f, 0.32f};
    shot.sky = {0.36f, 0.27f, 0.23f};
    return shot;
}

Shot fireflyShot()
{
    auto shot = nightShot();
    shot.emitters = {fireflyParticles({{0.f, 1.2f, -2.f}, {5.f, 1.f, 5.f}}, 70)};
    shot.seconds = 30.f;
    return shot;
}

Shot leafShot()
{
    auto shot = Shot {};
    shot.emitters = {leafParticles(
        {{0.f, 5.5f, -1.f}, {5.f, 0.5f, 4.f}}, 0.03f, 160, {0.35f, 0.f, 0.1f})};
    shot.seconds = 40.f;
    shot.sunTravel = {0.5f, -0.8f, -0.35f};
    shot.sunRadiance = {1.9f, 1.6f, 1.25f};
    shot.ambient = {0.4f, 0.46f, 0.55f};
    shot.eye = {0.f, 1.4f, 3.6f};
    return shot;
}

Shot emberShot()
{
    auto shot = nightShot();
    auto coals = ParticleArea {{0.f, 1.02f, 0.f}, {0.28f, 0.02f, 0.28f}, true};
    addBox(shot.geometry,
           {-0.12f, 0.f, -0.12f},
           {0.12f, 0.8f, 0.12f},
           {0.1f, 0.09f, 0.08f});
    addBox(shot.geometry,
           {-0.34f, 0.8f, -0.34f},
           {0.34f, 1.f, 0.34f},
           {0.1f, 0.08f, 0.06f});
    shot.emitters = {emberParticles({coals})};
    shot.fire = {{0.f, 1.35f, 0.f}, {5.f, 2.1f, 0.6f}, 9.f};
    shot.eye = {0.f, 1.7f, 3.4f};
    shot.target = {0.f, 1.75f, 0.f};
    return shot;
}

Shot waterfallShot()
{
    auto shot = Shot {};
    auto foot = ParticleArea {{0.f, 0.08f, -5.6f}, {1.3f, 0.04f, 0.12f}};
    addBox(
        shot.geometry, {-1.8f, 0.f, -7.f}, {1.8f, 3.2f, -6.f}, {0.1f, 0.1f, 0.09f});
    addBox(
        shot.geometry, {-1.2f, 0.f, -6.f}, {1.2f, 3.1f, -5.8f}, {0.4f, 0.5f, 0.55f});
    shot.emitters = {waterfallMistParticles(foot), waterfallDropletParticles(foot)};
    shot.sunRadiance = {0.7f, 0.62f, 0.5f};
    shot.sunTravel = {0.7f, -0.6f, 0.3f};
    shot.ambient = {0.3f, 0.35f, 0.42f};
    shot.eye = {0.6f, 1.3f, -0.9f};
    shot.target = {0.f, 1.1f, -5.6f};
    return shot;
}

// Rain and fire together: the drops near a brazier light up.
Shot wetNightShot()
{
    auto shot = emberShot();
    auto court = ParticleArea {{0.f, 0.005f, -1.5f}, {8.f, 0.f, 6.f}};
    shot.emitters.add(splashParticles({court}));
    shot.emitters.add(rainParticles({.wind = {1.2f, 0.f, 0.f}}));
    shot.emitters.add(fireflyParticles({{0.f, 1.2f, -4.f}, {5.f, 1.f, 4.f}}, 40));
    shot.ambient = {0.07f, 0.09f, 0.13f};
    shot.eye = {0.8f, 1.7f, 4.6f};
    return shot;
}

float mostBrightness(const Image& image)
{
    auto most = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            most = std::max({most, pixel.r, pixel.g, pixel.b});
        }

    return most;
}
} // namespace

auto tSeed = test("ParticleSystemRender/theSeedDecidesThePicture") = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = stormShot();
    auto first = photograph(shot);
    check(differenceBetween(first, photograph(shot)) == 0.f, "the same twice");

    for (auto& settings: shot.emitters)
        settings.seed = 77;

    check(differenceBetween(first, photograph(shot)) > 0.005f, "another seed");
};

auto tFrameLength = test("ParticleSystemRender/frameLengthDoesNotMoveParticles") = []
{
    if (!Device::shared().isValid())
        return;

    for (const auto& settings:
         {emberParticles({{{0.f, 1.f, 0.f}, {0.3f, 0.f, 0.3f}, true}}),
          leafParticles({{0.f, 4.f, 0.f}, {2.f, 0.2f, 2.f}}, 0.f)})
    {
        auto atOnce = fly(settings, 3.f, 0, 0.f);
        auto slowly = fly(settings, 0.f, 90, 1.f / 30.f);
        auto quickly = fly(settings, 1.5f, 216, 1.f / 144.f);
        check(!atOnce.empty() && atOnce.size() == slowly.size()
              && atOnce.size() == quickly.size());
        auto worst = 0.f;

        for (int i = 0; i < std::min(slowly.size(), quickly.size()); ++i)
        {
            worst = std::max(worst, length(atOnce[i].position - slowly[i].position));
            worst =
                std::max(worst, length(atOnce[i].position - quickly[i].position));
        }

        check(worst < 1e-4f, eacp::Strings::format("{} apart", worst));
    }
};

auto tBirths = test("ParticleSystemRender/theKernelBearsThemWhereTheCpuSays") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = ParticleSettings {};
    settings.seed = 12;
    settings.areas = {ParticleArea {{1.f, 2.f, 3.f}, {2.f, 0.5f, 1.f}, false, 2.f},
                      ParticleArea {{-5.f, 0.f, 0.f}, {1.f, 0.f, 1.f}, true, 1.f},
                      ParticleArea {{0.f, 9.f, 0.f}, {3.f, 1.f, 0.f}}};
    settings.rate = 400.f;

    auto particles = fly(settings, 1.f, 0, 0.f);
    check(particles.size() > 390);
    auto worst = 0.f;

    for (int i = 0; i < particles.size(); ++i)
        worst = std::max(
            worst,
            length(particles[i].position
                   - particleBirthPlace(settings, static_cast<std::uint32_t>(i))));

    check(worst < 1e-3f, eacp::Strings::format("{} apart", worst));
};

// A source crossing the scene at 70 a second, throwing particles that fall.
Vector<ParticleBirth> birthsAlongAPath(int count)
{
    auto births = Vector<ParticleBirth> {};

    for (int i = 0; i < count; ++i)
    {
        auto seconds = (i + 0.5) / count;
        auto along = static_cast<float>(70.0 * seconds);
        births.add({.seconds = seconds,
                    .position = {along, 1.f, 0.f},
                    .velocity = {20.f, 0.f, 0.f},
                    .lifetime = 2.f,
                    .seed = static_cast<std::uint32_t>(i)});
    }

    return births;
}

Vector<Particle> flySupplied(const ParticleSettings& settings,
                             const Vector<ParticleBirth>& births,
                             int frames,
                             float frameSeconds)
{
    struct SuppliedParticle
    {
        Particle particle;
        Vec4 look;
        Vec4 plane;
    };

    auto system = ParticleSystem {};
    auto& emitter = system.add(settings);
    emitter.bear(births);
    auto commands = Device::shared().makeCommandBuffer();

    for (int i = 0; i < frames; ++i)
    {
        auto pass = commands.beginCompute();
        check(system.simulate(pass, frameSeconds));
    }

    commands.commit();

    auto all = Vector<SuppliedParticle> {};
    all.resize(settings.capacity);
    commands.read(*emitter.getRecords(),
                  all.data(),
                  static_cast<std::int64_t>(all.size() * sizeof(SuppliedParticle)));

    auto alive = Vector<Particle> {};

    for (int i = 0; i < emitter.getNumAlive(); ++i)
        alive.add(all[i].particle);

    return alive;
}

auto tSupplied =
    test("ParticleSystemRender/suppliedBirthsKeepTheirPlaceAndSpeed") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = ParticleSettings {};
    settings.capacity = 256;
    settings.lifetime = 2.f;
    settings.suppliedBirths = true;
    auto births = birthsAlongAPath(200);

    for (auto [frames, frameSeconds]: {std::pair {1, 1.f},
                                       std::pair {30, 1.f / 30.f},
                                       std::pair {144, 1.f / 144.f}})
    {
        auto particles = flySupplied(settings, births, frames, frameSeconds);
        check(particles.size() == births.size());
        auto worst = 0.f;

        for (int i = 0; i < std::min(particles.size(), births.size()); ++i)
        {
            auto age = static_cast<float>(1.0 - births[i].seconds);
            auto due = births[i].position + births[i].velocity * age;
            worst = std::max(worst, length(particles[i].position - due));
            worst = std::max(worst, std::abs(particles[i].age - age));
        }

        check(worst < 1e-2f, eacp::Strings::format("{} apart", worst));
    }
};

auto tSuppliedGround =
    test("ParticleSystemRender/suppliedParticlesLandAndBounce") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = ParticleSettings {};
    settings.capacity = 256;
    settings.lifetime = 2.f;
    settings.gravity = {0.f, -9.8f, 0.f};
    settings.suppliedBirths = true;
    auto slope = ParticleGround {{0.f, 0.f, 0.f}, normalize(Vec3 {-0.1f, 1.f, 0.f})};
    auto births = Vector<ParticleBirth> {};

    for (int i = 0; i < 20; ++i)
        births.add(
            {.position = {static_cast<float>(i), slope.heightAt({i * 1.f}) + 1.f},
             .lifetime = 2.f,
             .ground = slope});

    auto riseAfter = [&](float bounce, float seconds)
    {
        settings.bounce = bounce;
        auto lowest = 100.f;
        auto highest = -100.f;

        for (const auto& particle: flySupplied(settings, births, 1, seconds))
        {
            auto above = particle.position.y - slope.heightAt(particle.position);
            lowest = std::min(lowest, above);
            highest = std::max(highest, above);
        }

        return std::pair {lowest, highest};
    };

    auto resting = riseAfter(0.f, 0.7f);
    check(std::abs(resting.first) < 1e-3f && std::abs(resting.second) < 1e-3f);

    auto bounced = riseAfter(0.6f, 0.7f);
    check(bounced.first > 0.1f && bounced.second < 0.5f);
};

struct Spot
{
    float peak = 0.f;
    float radius = 0.f;
};

// The brightest value between two columns, and the radius of the disc that is
// more than half as bright.
Spot spotBetween(const Vector<float>& values, int width, int first, int end)
{
    auto height = values.size() / width;
    auto spot = Spot {};

    for (int y = 0; y < height; ++y)
        for (int x = first; x < end; ++x)
            spot.peak = std::max(spot.peak, values[y * width + x]);

    auto covered = 0;

    for (int y = 0; y < height; ++y)
        for (int x = first; x < end; ++x)
            covered += values[y * width + x] > spot.peak * 0.5f ? 1 : 0;

    spot.radius = std::sqrt(static_cast<float>(covered) / eacp::Maths::pi);
    return spot;
}

auto tSuppliedLook =
    test("ParticleSystemRender/suppliedBirthsAreDrawnAtTheirSizeAndLight") = []
{
    if (!Device::shared().isValid())
        return;

    constexpr auto width = 320;
    constexpr auto height = 180;
    constexpr auto distance = 5.f;
    constexpr auto radius = 0.3f;

    auto settings = ParticleSettings {};
    settings.capacity = 8;
    settings.suppliedBirths = true;
    settings.sizeAtBirth = radius;
    settings.sizeAtDeath = radius;
    settings.sizeVariation = 0.f;
    settings.emission = 1.f;
    settings.lighting = 0.f;
    settings.additive = 1.f;

    auto shot = Shot {};
    shot.emitters = {settings};
    shot.seconds = 0.f;
    shot.sky = {};
    shot.ambient = {};
    shot.eye = {0.f, 1.6f, 5.5f};
    shot.target = {0.f, 1.6f, -4.f};

    // Each differs from the other, and from itself with two fields swapped.
    auto depth = shot.eye.z - distance;
    auto wide = ParticleBirth {.position = {-1.f, 1.6f, depth},
                               .lifetime = 2.f,
                               .size = 2.f,
                               .opacity = 0.5f,
                               .brightness = 0.75f,
                               .seed = 3};
    auto bright = ParticleBirth {.position = {1.f, 1.6f, depth},
                                 .lifetime = 2.f,
                                 .size = 1.f,
                                 .opacity = 0.8f,
                                 .brightness = 3.f,
                                 .seed = 9};

    shot.births = {wide, bright};

    auto view = StageView {shot, width, height};
    view.frameSeconds = 1.f;
    view.photograph();

    auto halves = Vector<std::uint16_t> {};
    halves.resize(width * height * 4);
    view.hdr->read(halves.data());
    auto values = Vector<float> {};

    for (int i = 0; i < halves.size(); i += 4)
        values.add(GPU::halfToFloat(halves[i]));

    auto pixelsPerUnit = height * 0.5f / (distance * std::tan(fieldOfView * 0.5f));

    auto checkSpot = [&](const Spot& spot, const ParticleBirth& birth)
    {
        // A soft disc is half as bright halfway out.
        auto dueRadius = birth.size * radius * 0.5f * pixelsPerUnit;
        auto duePeak = birth.opacity * birth.brightness;
        auto measured =
            eacp::Strings::format("peak {:.3f} for {:.3f}, radius {:.2f} for {:.2f}",
                                  spot.peak,
                                  duePeak,
                                  spot.radius,
                                  dueRadius);
        check(std::abs(spot.peak - duePeak) < duePeak * 0.05f, measured);
        check(std::abs(spot.radius - dueRadius) < dueRadius * 0.08f, measured);
    };

    checkSpot(spotBetween(values, width, 0, width / 2), wide);
    checkSpot(spotBetween(values, width, width / 2, width), bright);
};

auto tBounds = test("ParticleSystemRender/particlesStayFiniteAndNearTheirAreas") = []
{
    if (!Device::shared().isValid())
        return;

    auto area = ParticleArea {{0.f, 1.f, 0.f}, {2.f, 0.1f, 2.f}};
    struct Kind
    {
        ParticleSettings settings;
        float reach = 0.f;
    };

    for (const auto& kind: {Kind {rainParticles(), 24.f},
                            Kind {splashParticles({area}), 3.f},
                            Kind {mistParticles(area), 6.f},
                            Kind {fireflyParticles(area), 7.f},
                            Kind {leafParticles(area, 0.f), 9.f},
                            Kind {emberParticles({area}), 9.f},
                            Kind {waterfallMistParticles(area), 6.f},
                            Kind {waterfallDropletParticles(area), 6.f}})
    {
        auto particles = fly(kind.settings, 25.f, 0, 0.f);
        check(!particles.empty());
        auto farthest = 0.f;
        auto lowest = 1e9f;

        for (const auto& particle: particles)
        {
            check(std::isfinite(length(particle.position))
                  && std::isfinite(length(particle.velocity)));
            farthest = std::max(farthest, length(particle.position));
            lowest = std::min(lowest, particle.position.y);
            check(particle.lifetime > 0.f
                  && particle.lifetime <= kind.settings.lifetime + 1e-4f);
        }

        check(farthest < kind.reach, eacp::Strings::format("{} away", farthest));

        if (kind.settings.floor.has_value())
            check(lowest >= *kind.settings.floor);
    }
};

auto tNothing = test("ParticleSystemRender/noIntensityDrawsNothing") = []
{
    if (!Device::shared().isValid())
        return;

    auto empty = stormShot();
    empty.emitters.clear();
    auto still = photograph(empty);
    check(differenceBetween(still, photograph(stormShot(0.f))) == 0.f);

    auto light = differenceBetween(still, photograph(stormShot(0.25f)));
    auto heavy = differenceBetween(still, photograph(stormShot(1.f)));
    check(light > 0.f && heavy > light * 1.8f,
          eacp::Strings::format("light rain {:.4f}, heavy {:.4f}", light, heavy));
};

auto tDepth = test("ParticleSystemRender/sceneDepthHidesWhatIsBehindIt") = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = fireflyShot();
    shot.hasDepthTest = false;
    auto empty = shot;
    empty.emitters.clear();
    auto still = photograph(empty);

    shot.viewDepth = 60.f;
    check(differenceBetween(still, photograph(shot)) > 0.002f, "in front");
    shot.viewDepth = 0.05f;
    check(differenceBetween(still, photograph(shot)) == 0.f, "behind");

    // A wall across the view, told apart only by the depth buffer.
    shot.viewDepth.reset();
    addBox(shot.geometry, {-9.f, -1.f, 4.f}, {9.f, 9.f, 4.2f}, {0.f, 0.f, 0.f});
    empty.geometry = shot.geometry;
    check(differenceBetween(photograph(empty), photograph(shot)) < 1e-4f,
          "behind a wall");
};

auto tSoft = test("ParticleSystemRender/puffsFadeIntoGeometry") = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = mistShot();
    shot.hasDepthTest = false;
    auto empty = shot;
    empty.emitters.clear();
    auto still = photograph(empty);

    auto far = [&](float depth)
    {
        shot.viewDepth = depth;
        return differenceBetween(still, photograph(shot));
    };

    auto open = far(50.f);
    auto halfway = far(8.f);
    auto nearer = far(5.f);
    check(open > halfway && halfway > nearer,
          eacp::Strings::format("{:.4f}, {:.4f}, {:.4f}", open, halfway, nearer));
};

auto tShadow =
    test("ParticleSystemRender/shadowKeepsTheSunOffThoseThatAskForIt") = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = mistShot();
    shot.sunTravel = {0.f, -1.f, 0.1f};
    shot.sunRadiance = {4.f, 4.f, 4.f};
    shot.ambient = {0.02f, 0.02f, 0.02f};
    auto inTheSun = photograph(shot);

    shot.emitters[0].shadowing = 1.f;
    check(differenceBetween(inTheSun, photograph(shot)) == 0.f, "with no map");

    // Over the pool and out of the picture.
    addBox(shot.geometry, {-14.f, 14.f, -20.f}, {14.f, 14.2f, 8.f}, {});
    shot.hasSunShadow = true;
    auto shaded = photograph(shot);
    shot.emitters[0].shadowing = 0.f;
    check(differenceBetween(inTheSun, photograph(shot)) == 0.f, "not asked for");
    auto empty = shot;
    empty.emitters.clear();
    auto still = photograph(empty);
    auto lit = differenceBetween(still, inTheSun);
    auto dim = differenceBetween(still, shaded);
    check(dim < lit * 0.6f, eacp::Strings::format("{:.4f} of {:.4f}", dim, lit));

    // The same map with nothing over the pool.
    shot.geometry = courtyard();
    shot.emitters[0].shadowing = 1.f;
    check(differenceBetween(inTheSun, photograph(shot)) < lit * 0.1f, "no roof");
};

// The width of what a particle flying to the right covers over its height.
float widthOverHeight(const ParticleSettings& settings)
{
    auto shot = Shot {};
    shot.geometry = {{}, {}, {}};
    shot.sky = {};
    shot.emitters = {settings};
    shot.seconds = 1.5f;
    auto image = photograph(shot);
    auto low = Vec2 {1e9f, 1e9f};
    auto high = Vec2 {-1e9f, -1e9f};

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.at(x, y).r > 0.4f)
            {
                auto place = Vec2 {static_cast<float>(x), static_cast<float>(y)};
                low = {std::min(low.x, place.x), std::min(low.y, place.y)};
                high = {std::max(high.x, place.x), std::max(high.y, place.y)};
            }

    return (high.x - low.x + 1.f) / (high.y - low.y + 1.f);
}

auto tStretch = test("ParticleSystemRender/stretchDrawsThemOutAlongTheirWay") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = ParticleSettings {};
    settings.areas = {ParticleArea {{-1.f, 1.5f, 0.f}, {}}};
    settings.rate = 1.f;
    settings.lifetime = 10.f;
    settings.velocity = {1.f, 0.f, 0.f};
    settings.sizeAtBirth = 0.4f;
    settings.sizeAtDeath = 0.4f;
    settings.fadeIn = 0.f;
    settings.emission = 2.f;

    auto round = widthOverHeight(settings);
    settings.stretchSeconds = 0.4f;
    auto drawnOut = widthOverHeight(settings);
    check(round > 0.8f && round < 1.25f, eacp::Strings::format("{:.2f}", round));
    check(drawnOut > round * 1.6f, eacp::Strings::format("{:.2f}", drawnOut));
};

auto tRagged = test("ParticleSystemRender/raggedPuffsAreNotSoftDiscs") = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = mistShot();
    auto empty = shot;
    empty.emitters.clear();
    auto still = photograph(empty);
    auto soft = photograph(shot);
    shot.emitters[0].raggedness = 1.f;
    auto ragged = photograph(shot);
    check(differenceBetween(ragged, photograph(shot)) == 0.f, "the same again");
    check(differenceBetween(still, ragged) > 0.01f, "still there");
    check(differenceBetween(soft, ragged) > 0.01f, "of another shape");
};

auto tPictures = test("ParticleSystemRender/savesAPictureOfEachPreset") = []
{
    if (!Device::shared().isValid())
        return;

    savePicture(stormShot(0.3f), "RainLight");
    savePicture(stormShot(), "RainHeavy");
    savePicture(mistShot(), "Mist");
    savePicture(fireflyShot(), "Fireflies");
    savePicture(leafShot(), "Leaves");
    savePicture(emberShot(), "Embers");
    savePicture(waterfallShot(), "Waterfall");
    savePicture(wetNightShot(), "WetNight");

    auto closeUp = stormShot();
    closeUp.eye = {0.f, 0.45f, 1.6f};
    closeUp.target = {0.f, 0.f, -0.2f};
    savePicture(closeUp, "Splashes");

    check(mostBrightness(photograph(fireflyShot())) > 0.75f,
          "a firefly is bright enough to bloom");
};

auto tCost = test("ParticleSystemRender/printsWhatTheyCost", Tags::nightly()) = []
{
    if (!Device::shared().isValid())
        return;

    auto shot = wetNightShot();
    auto pool = poolArea();
    pool.centre.y = 0.3f;
    auto foot = ParticleArea {{0.f, 0.08f, -5.6f}, {1.3f, 0.04f, 0.12f}};
    shot.emitters.add(mistParticles(pool));
    shot.emitters.add(leafParticles({{0.f, 5.f, 0.f}, {5.f, 0.5f, 5.f}}, 0.f));
    shot.emitters.add(waterfallMistParticles(foot));
    shot.emitters.add(waterfallDropletParticles(foot));

    const auto size = drawsOnTheCpu() ? pictureSize() : PictureSize {1920, 1080};
    const auto warmUp = fewerOnTheCpu(10, 2);
    const auto frames = fewerOnTheCpu(40, 5);

    auto measure = [&](const Shot& measured)
    {
        auto view = StageView {measured, size.width, size.height};
        auto steps = 0.0;
        auto drawing = 0.0;
        auto timed = 0;

        for (int i = 0; i < frames; ++i)
        {
            view.photograph();
            view.frameSeconds = 1.f / 60.f;

            if (i < warmUp)
                continue;

            ++timed;

            for (const auto& pass: Device::shared().lastFrameTimings().passes)
            {
                steps += pass.label == "Particle steps" ? pass.milliseconds : 0.0;
                drawing +=
                    pass.label == "Particle drawing" ? pass.milliseconds : 0.0;
            }
        }

        return Vec2 {static_cast<float>(steps / timed),
                     static_cast<float>(drawing / timed)};
    };

    auto report = [&](const std::string& name, const Shot& measured)
    {
        auto cost = measure(measured);
        eacp::Console::print(
            eacp::Strings::format("{} at {}p: steps {:.3f} ms, drawing {:.3f} ms",
                                  name,
                                  size.height,
                                  cost.x,
                                  cost.y));
    };

    auto only = [&](const ParticleSettings& settings)
    {
        auto alone = shot;
        alone.emitters = {settings};
        return alone;
    };

    auto none = shot;
    none.emitters.clear();
    report("nothing", none);
    report("20,000 streaks", only(rainParticles()));
    report("mist", only(mistParticles(pool)));
    report("waterfall mist", only(waterfallMistParticles(foot)));
    report("everything", shot);
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tPrecompiled = test("ParticleSystemRender/theProgramsArePrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto kernel = ParticleKernel {};
    kernel.prepare();
    check(kernel.isPrecompiled() && kernel.isValid());

    auto program = ParticleProgram {};
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    program.prepare(pipeline);
    check(program.isPrecompiled() && program.pipeline().isValid());
};
#endif
} // namespace ParticleSystemRenderTests
