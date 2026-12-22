#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <optional>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace EffectTests
{
namespace
{
constexpr auto pictureSize = 96;
constexpr auto fieldOfView = 0.9f;
constexpr auto farAway = 1.0e4f;

GPU::Texture flatTexture(const Vec4& value)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = 2;
    descriptor.height = 2;
    descriptor.format = GPU::TextureFormat::RGBA32Float;
    auto texels = Vector<Vec4> {};
    texels.resize(4, value);
    return Device::shared().makeTexture(descriptor, texels.data());
}

// An effect alone over black, five metres in front of the eye, before a scene
// that stands everywhere at one view depth.
struct EffectView final : GPU::GPUView
{
    EffectView(SceneEffect& effectToUse, float sceneDepth)
        : effect(effectToUse)
        , scene(flatTexture({0.f, 0.f, 0.f, 1.f}))
        , motion(flatTexture({0.f, 0.f, sceneDepth, 1.f}))
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, pictureSize, pictureSize});
    }

    void render(GPU::Frame& frame) override
    {
        auto eye = Vec3 {0.f, 1.f, 5.f};
        auto target = Vec3 {0.f, 1.f, 0.f};
        auto up = Vec3 {0.f, 1.f, 0.f};
        auto view = SceneEffectView {};
        view.lighting.viewProjection =
            Mat4::perspective(1.f, fieldOfView, 0.1f, 1000.f)
            * Mat4::lookAt(eye, target, up);
        view.lighting.camera =
            TraceCamera::lookAt(eye, target, up, fieldOfView, 1.f);
        view.lighting.sceneDepth = ParticleSceneDepth::fromMotion(motion);
        view.scene = &scene;
        view.timeSeconds = seconds;

        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        pipeline.depth = false;
        prepared = effect.prepare(pipeline);

        auto pass = frame.beginPass({Color::black()});
        effect.draw(pass, view);
    }

    SceneEffect& effect;
    GPU::Texture scene;
    GPU::Texture motion;
    float seconds = 3.f;
    bool prepared = false;
};

float lightIn(const Image& image)
{
    auto sum = 0.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto colour = image.at(x, y);
            sum += colour.r + colour.g + colour.b;
        }

    return sum / static_cast<float>(image.width() * image.height());
}

float lightOf(SceneEffect& effect, float sceneDepth)
{
    auto view = EffectView {effect, sceneDepth};
    auto image = view.renderToImage(1.f);
    check(view.prepared);
    return lightIn(image);
}

// It shows before a scene behind it, and is hidden by one in front of it.
void checkDrawnAndHidden(SceneEffect& effect, float inFrontOfIt)
{
    check(lightOf(effect, farAway) > 0.005f);
    check(lightOf(effect, inFrontOfIt) < 1e-4f);
}

auto tLanding = test("Effects/waterfallLandsWhereItFalls") = []
{
    auto settings = WaterfallSettings {};
    settings.source = {1.f, 4.9f, 2.f};
    settings.landingLevel = 0.f;
    settings.gravity = 9.8f;
    settings.speed = 0.5f;
    settings.bow = 0.f;
    settings.direction = {0.f, 0.f, 1.f};

    check(std::abs(settings.airtime() - 1.f) < 1e-4f);
    auto landing = settings.landing();
    check(std::abs(landing.x - 1.f) < 1e-4f);
    check(std::abs(landing.y) < 1e-4f);
    check(std::abs(landing.z - 2.5f) < 1e-4f);
};

auto tFlicker = test("Effects/flameFlickersAroundOne") = []
{
    auto sum = 0.f;
    constexpr auto samples = 2000;

    for (int i = 0; i < samples; ++i)
    {
        auto flicker = flameFlicker(static_cast<float>(i) * 0.05f, 0.4f);
        check(flicker > 0.7f && flicker < 1.3f);
        sum += flicker;
    }

    check(std::abs(sum / samples - 1.f) < 0.02f);
};

auto tFlames = test("Effects/flamesAreHiddenByWhatIsInFront") = []
{
    if (!Device::shared().isValid())
        return;

    auto flames = Flames {};
    auto fire = Flame {};
    fire.halfWidth = 0.8f;
    fire.height = 2.f;
    flames.fires = {fire};
    checkDrawnAndHidden(flames, 2.f);

    flames.fires[0].strength = 0.f;
    check(lightOf(flames, farAway) < 1e-4f);
};

auto tWaterfall = test("Effects/waterfallIsHiddenByWhatIsInFront") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = WaterfallSettings {};
    settings.width = 1.2f;
    auto waterfall = Waterfall {settings};
    checkDrawnAndHidden(waterfall, 2.f);

    waterfall.setFlow(0.f);
    check(lightOf(waterfall, farAway) < 1e-4f);
};

auto tLightning = test("Effects/lightningShowsInTheOpenSkyAlone") = []
{
    if (!Device::shared().isValid())
        return;

    auto bolt = LightningBolt {};
    bolt.brightness = 1.f;
    checkDrawnAndHidden(bolt, 20.f);

    bolt.brightness = 0.f;
    check(lightOf(bolt, farAway) < 1e-4f);
};

// Every effect and two emitters over one scene, told its pass's format each
// frame, as the renderer does.
struct EverythingView final : GPU::GPUView
{
    EverythingView()
        : scene(flatTexture({0.f, 0.f, 0.f, 1.f}))
        , motion(flatTexture({0.f, 0.f, farAway, 1.f}))
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, pictureSize, pictureSize});
        flames.fires = {Flame {}};
        bolt.brightness = 1.f;
        particles.add(rainParticles());
        particles.add(fireflyParticles({}));
        particles.prewarm(1.f);
    }

    bool prepareAll(GPU::PixelFormat format)
    {
        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = format;
        auto ready = particles.prepare(pipeline);

        for (auto* effect: effects)
            ready = effect->prepare(pipeline) && ready;

        return ready;
    }

    int getNumPipelines() const
    {
        return particles.getNumPipelines() + waterfall.getNumPipelines()
               + flames.getNumPipelines() + bolt.getNumPipelines();
    }

    void render(GPU::Frame& frame) override
    {
        auto eye = Vec3 {0.f, 1.f, 5.f};
        auto target = Vec3 {0.f, 1.f, 0.f};
        auto up = Vec3 {0.f, 1.f, 0.f};
        auto view = SceneEffectView {};
        view.lighting.viewProjection =
            Mat4::perspective(1.f, fieldOfView, 0.1f, 1000.f)
            * Mat4::lookAt(eye, target, up);
        view.lighting.camera =
            TraceCamera::lookAt(eye, target, up, fieldOfView, 1.f);
        view.lighting.sceneDepth = ParticleSceneDepth::fromMotion(motion);
        view.scene = &scene;
        view.timeSeconds = 3.f;

        {
            auto compute = frame.beginCompute("Particles");
            check(particles.simulate(compute, 0.f));
        }

        check(prepareAll(GPU::pixelFormatFor(frame.drawableFormat())));
        auto pass = frame.beginPass({Color::black()});

        for (auto* effect: effects)
            effect->draw(pass, view);

        particles.draw(pass, view.lighting);
    }

    GPU::Texture scene;
    GPU::Texture motion;
    ParticleSystem particles;
    Waterfall waterfall;
    Flames flames;
    LightningBolt bolt;
    Array<SceneEffect*, 3> effects {&waterfall, &flames, &bolt};
};

auto tPipelines = test("Effects/pipelinesAreBuiltOncePerFormat") = []
{
    if (!Device::shared().isValid())
        return;

    constexpr auto numPrograms = 5;
    auto view = EverythingView {};
    auto light = lightIn(view.renderToImage(1.f));
    check(light > 0.005f);
    check(view.getNumPipelines() == numPrograms);

    for (int frame = 0; frame < 4; ++frame)
    {
        check(std::abs(lightIn(view.renderToImage(1.f)) - light) < 1e-6f);
        check(view.getNumPipelines() == numPrograms);
    }

    for (int frame = 0; frame < 3; ++frame)
    {
        check(view.prepareAll(GPU::PixelFormat::RGBA16Float));
        check(std::abs(lightIn(view.renderToImage(1.f)) - light) < 1e-6f);
        check(view.getNumPipelines() == 2 * numPrograms);
    }
};

auto tSamePipeline = test("Effects/anyChangeToAPipelineIsAnother") = []
{
    auto plain = GPU::RenderPipelineDescriptor {};
    auto differs = [&](auto&& change)
    {
        auto changed = plain;
        change(changed);
        return !describeSamePipeline(plain, changed)
               && describeSamePipeline(changed, changed);
    };

    check(describeSamePipeline(plain, plain));
    check(differs([](auto& p) { p.colorFormat = GPU::PixelFormat::RGBA16Float; }));
    check(differs([](auto& p) { p.sampleCount = 4; }));
    check(differs([](auto& p) { p.depth = true; }));
    check(differs([](auto& p) { p.depthWrite = false; }));
    check(differs([](auto& p) { p.cullMode = GPU::CullMode::Back; }));
    check(differs([](auto& p) { p.depthBias.constant = 1.f; }));
    check(differs([](auto& p) { p.stencilFront.pass = GPU::StencilOp::Replace; }));
    check(differs([](auto& p) { p.colorWriteMask.alpha = false; }));
    check(differs([](auto& p) { p.extraColorTargets.resize(1); }));
    check(differs([](auto& p) { p = effectPipeline(p); }));
    check(differs(
        [](auto& p)
        {
            p.blend = GPU::BlendState {};
            p.blend->enabled = true;
            p.blend->destinationColor = GPU::BlendFactor::One;
        }));
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
template <typename Program>
void checkPrecompiled()
{
    auto program = Program {};
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    program.prepare(effectPipeline(pipeline));
    check(program.isPrecompiled() && program.pipeline().isValid());
}

auto tPrecompiled = test("Effects/theProgramsArePrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    checkPrecompiled<WaterfallSheetProgram>();
    checkPrecompiled<WaterfallFoamProgram>();
    checkPrecompiled<FlameProgram>();
    checkPrecompiled<LightningBoltProgram>();
};
#endif
} // namespace
} // namespace EffectTests
