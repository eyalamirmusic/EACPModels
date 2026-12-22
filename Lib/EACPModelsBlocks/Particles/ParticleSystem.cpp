#include "ParticleSystem.h"

#include "../Program/VectorPacking.h"
#include "../Shadows/ShadowTargets.h"
#include "../Sky/CloudNoise.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr auto bytesPerParticle =
    static_cast<std::int64_t>(recordsPerParticle * sizeof(Vec4));

constexpr ParticleSystemCorner quadCorners[] = {
    {{-1.f, -1.f}}, {{1.f, -1.f}}, {{1.f, 1.f}}, {{-1.f, 1.f}}};
constexpr std::uint16_t quadIndices[] = {0, 1, 2, 0, 2, 3};

BlendState premultipliedBlend()
{
    auto blend = BlendState {};
    blend.enabled = true;
    blend.sourceColor = BlendFactor::One;
    blend.destinationColor = BlendFactor::OneMinusSourceAlpha;
    blend.sourceAlpha = BlendFactor::One;
    blend.destinationAlpha = BlendFactor::OneMinusSourceAlpha;
    return blend;
}

bool isUsable(const Texture* texture)
{
    return texture != nullptr && texture->isValid();
}

const Buffer& shelterHeightsOf(const ParticleSettings& settings,
                               const Buffer& openSky)
{
    const auto* heights =
        settings.shelter != nullptr ? settings.shelter->getBuffer() : nullptr;
    return heights != nullptr ? *heights : openSky;
}
} // namespace

ParticleSceneDepth ParticleSceneDepth::fromMotion(const Texture& motion)
{
    auto depth = ParticleSceneDepth {};
    depth.viewDepth = &motion;
    depth.channel = 2;
    return depth;
}

ParticleSceneDepth ParticleSceneDepth::fromViewDepth(const Texture& viewDepth)
{
    auto depth = ParticleSceneDepth {};
    depth.viewDepth = &viewDepth;
    return depth;
}

ParticleSceneDepth ParticleSceneDepth::fromDepthBuffer(const Texture& target,
                                                       float nearPlane,
                                                       float farPlane)
{
    auto depth = ParticleSceneDepth {};
    depth.depthBuffer = &target;
    depth.nearPlane = nearPlane;
    depth.farPlane = farPlane;
    return depth;
}

ParticleEmitter::ParticleEmitter(const ParticleSettings& settingsToUse)
    : currentSettings(settingsToUse)
    , capacity(std::max(settingsToUse.capacity, 1))
{
}

void ParticleEmitter::prewarm(float seconds)
{
    clock.restart();
    waiting = seconds;
}

int ParticleEmitter::getNumAlive() const
{
    return std::min(clock.getNumAlive(), capacity);
}

const Buffer* ParticleEmitter::getRecords() const
{
    return records.has_value() && records->isValid() ? &*records : nullptr;
}

void ParticleEmitter::simulate(ComputePass& pass,
                               ParticleKernel& kernel,
                               const Buffer& openSky,
                               float seconds)
{
    if (!records.has_value())
        records.emplace(Device::shared().makeBuffer(capacity * bytesPerParticle,
                                                    BufferUsage::Storage));

    if (!records->isValid())
        return;

    currentSettings.capacity = capacity;
    kernel.setSettings(currentSettings, capacity);
    kernel.records = *records;
    kernel.shelterHeights = shelterHeightsOf(currentSettings, openSky);

    for (const auto& step:
         clock.advance(currentSettings, seconds + waiting, intensity))
        if (auto count = kernel.prepareStep(step, capacity); count > 0)
            pass.dispatch(kernel, count);

    waiting = 0.f;
}

ParticleSystem::ParticleSystem() = default;
ParticleSystem::~ParticleSystem() = default;
ParticleSystem::ParticleSystem(ParticleSystem&&) noexcept = default;
ParticleSystem& ParticleSystem::operator=(ParticleSystem&&) noexcept = default;

ParticleEmitter& ParticleSystem::add(const ParticleSettings& settings)
{
    return emitters.createNew(settings);
}

void ParticleSystem::clear()
{
    emitters.clear();
}

void ParticleSystem::prewarm(float seconds)
{
    for (auto& emitter: emitters)
        emitter->prewarm(seconds);
}

bool ParticleSystem::simulate(ComputePass& pass, float seconds)
{
    if (!Device::shared().isValid())
        return false;

    if (!kernel)
    {
        kernel = makeOwned<ParticleKernel>();
        kernel->prepare();
    }

    if (!kernel->isValid())
        return false;

    for (auto& emitter: emitters)
        emitter->simulate(pass, *kernel, openSkyHeights(), seconds);

    return true;
}

const Buffer& ParticleSystem::openSkyHeights()
{
    if (!standInShelter.has_value())
    {
        auto heights = Vector<float> {};
        heights.resize(4, ShelterMap::openSky);
        standInShelter.emplace(
            Device::shared().makeBuffer(heights, BufferUsage::Storage));
    }

    return *standInShelter;
}

bool ParticleSystem::prepareTextures()
{
    if (!noise.has_value())
    {
        auto descriptor = TextureDescriptor {};
        descriptor.width = CloudNoise::size;
        descriptor.height = CloudNoise::size;
        descriptor.format = TextureFormat::RG16Float;
        auto texels = CloudNoise::shared().halfTexels();
        noise.emplace(Device::shared().makeTexture(descriptor, texels.data()));
    }

    if (!standInDepth.has_value())
        standInDepth.emplace(makeShadowTarget({}));

    return noise->isValid() && standInDepth->isValid();
}

bool ParticleSystem::prepare(RenderPipelineDescriptor pipeline)
{
    if (!Device::shared().isValid() || !prepareTextures())
        return false;

    pipeline.blend = premultipliedBlend();
    pipeline.depthWrite = false;
    pipeline.cullMode = CullMode::None;
    pipeline.topology = PrimitiveTopology::Triangles;
    return program.prepare(pipeline,
                           [](ParticleProgram& made)
                           {
                               made.setVertices(quadCorners);
                               made.setIndices(quadIndices);
                           });
}

void ParticleSystem::setView(const RenderPass& pass, const ParticleSystemView& view)
{
    auto& shader = *program;
    const auto& camera = view.camera;
    auto halfHeight = length(camera.up);
    auto width = static_cast<float>(std::max(pass.targetWidth(), 1));
    auto height = static_cast<float>(std::max(pass.targetHeight(), 1));

    shader.viewProjection = view.viewProjection;
    shader.forward = withW(normalize(camera.forward), 2.f * halfHeight / height);
    shader.right = withW(normalize(camera.right), 1.f / width);
    shader.up = withW(normalize(camera.up), 1.f / height);
    shader.sunTravel = withW(normalize(view.sunTravel), 0.f);
    shader.sunRadiance = withW(view.sunRadiance, 0.f);
    shader.ambient = withW(view.ambient, 0.f);

    for (int index = 0; index < maxParticleSystemLights; ++index)
    {
        auto light = index < view.lights.size() ? view.lights[index]
                                                : ParticleLight {{}, {}, 1.f};
        shader.lightPlaces[index] = withW(light.position, light.range);
        shader.lightRadiances[index] = withW(light.radiance, 0.f);
    }

    const auto& depth = view.sceneDepth;
    auto readsView = isUsable(depth.viewDepth);
    auto readsBuffer = !readsView && isUsable(depth.depthBuffer);
    shader.noise = *noise;
    shader.viewDepth = readsView ? *depth.viewDepth : *noise;
    shader.depthBuffer = readsBuffer ? *depth.depthBuffer : *standInDepth;
    shader.viewDepthChannel = Vec4 {depth.channel == 0 ? 1.f : 0.f,
                                    depth.channel == 1 ? 1.f : 0.f,
                                    depth.channel == 2 ? 1.f : 0.f,
                                    depth.channel == 3 ? 1.f : 0.f};
    auto span = std::min(depth.nearPlane - depth.farPlane, -1e-6f);
    shader.depthSource = Vec4 {readsView ? 1.f : (readsBuffer ? 2.f : 0.f),
                               depth.farPlane / span,
                               depth.nearPlane * depth.farPlane / span,
                               0.f};
}

void ParticleSystem::drawEmitter(RenderPass& pass,
                                 const ParticleEmitter& emitter,
                                 const Vec3& eye)
{
    const auto* records = emitter.getRecords();
    auto count = emitter.getNumAlive();

    if (records == nullptr || count <= 0)
        return;

    const auto& settings = emitter.currentSettings;
    auto& shader = *program;
    shader.setSettings(settings, emitter.capacity);
    shader.records = *records;
    shader.shelterHeights = shelterHeightsOf(settings, openSkyHeights());
    shader.firstSerial =
        emitter.clock.getFirstAlive()
        + static_cast<std::uint32_t>(emitter.clock.getNumAlive() - count);
    shader.eye = withW(eye, emitter.clock.getRemainder());

    auto offset = settings.areas.empty() ? Vec3 {} : settings.areas[0].centre;
    shader.followCentre = withW(eye + offset, 0.f);
    pass.drawInstanced(shader, count);
}

void ParticleSystem::draw(RenderPass& pass, const ParticleSystemView& view)
{
    if (!program.isReady())
        return;

    setView(pass, view);

    for (const auto& emitter: emitters)
        drawEmitter(pass, *emitter, view.camera.eye);
}

void ParticleSystem::draw(RenderPass& pass,
                          const ParticleEmitter& emitter,
                          const ParticleSystemView& view)
{
    if (!program.isReady())
        return;

    setView(pass, view);
    drawEmitter(pass, emitter, view.camera.eye);
}
} // namespace EACPModels::Blocks
