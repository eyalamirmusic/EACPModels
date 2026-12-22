#include "Particles.h"

#include "../Program/VectorPacking.h"
#include "../Shadows/ShadowTargets.h"
#include "../Textures/TargetSizes.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto sceneFormat = GPU::TextureFormat::RGBA16Float;

GPU::Texture makeSceneCopy(int width, int height)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = sceneFormat;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

GPU::RenderPipelineDescriptor pipelineFor(const Particles::Target& target)
{
    auto blend = GPU::BlendState {};
    blend.enabled = true;
    blend.sourceColor = GPU::BlendFactor::One;
    blend.destinationColor = GPU::BlendFactor::One;
    blend.sourceAlpha = GPU::BlendFactor::Zero;
    blend.destinationAlpha = GPU::BlendFactor::One;

    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = target.colourFormat;
    descriptor.sampleCount = target.sampleCount;
    descriptor.blend = blend;
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = target.depth;
    descriptor.depthCompare = GPU::DepthCompare::LessEqual;
    descriptor.depthWrite = false;
    return descriptor;
}

template <typename Program>
Program& prepared(OwningPointer<Program>& program, const Particles::Target& target)
{
    if (!program)
    {
        program = makeOwned<Program>();
        program->prepare(pipelineFor(target));
    }

    return *program;
}

void setView(ParticleViewUniforms& uniforms,
             const ParticleView& view,
             const GPU::Texture& standInDepth,
             int width,
             int height)
{
    auto pixelsHigh = static_cast<float>(std::max(height, 1));
    auto lensHeight = std::max(std::abs(view.projection.at(1, 1)), 1e-6f);
    auto readsDepth = view.sceneDepth != nullptr && view.sceneDepth->isValid();

    uniforms.view = view.view;
    uniforms.projection = view.projection;
    uniforms.sceneDepth = readsDepth ? *view.sceneDepth : standInDepth;
    uniforms.target = Vec4 {1.f / static_cast<float>(std::max(width, 1)),
                            1.f / pixelsHigh,
                            2.f / (lensHeight * pixelsHigh),
                            readsDepth ? 1.f : 0.f};
    uniforms.lens = view.lens.enabled
                        ? Vec4 {circleOfConfusionScale(view.lens, height),
                                view.lens.focusDistance,
                                std::max(view.lens.maxRadiusPixels, 0.f),
                                0.f}
                        : Vec4 {};
}

const PunctualLight* findSun(Span<const PunctualLight> lights)
{
    for (const auto& light: lights)
        if (light.type == LightType::Directional)
            return &light;

    return nullptr;
}

Mat4 packLight(const PunctualLight& light)
{
    auto cone = light.type == LightType::Spot   ? spotConeFactors(light)
                : light.type == LightType::Rect ? SpotConeFactors {1.f, 0.f}
                                                : SpotConeFactors {0.f, 1.f};
    auto radiance = light.colour * light.intensity;

    auto packed = Mat4 {};
    packed.setColumn(0, withW(light.position, light.range));
    packed.setColumn(1, withW(radiance, 0.f));
    packed.setColumn(2, withW(light.direction, 0.f));
    packed.setColumn(3, {cone.scale, cone.offset, 0.f, 0.f});
    return packed;
}

PunctualLight unlitLight()
{
    auto light = PunctualLight {};
    light.type = LightType::Point;
    light.intensity = 0.f;
    return light;
}

void setSun(LitParticleProgram& program,
            const ParticleLighting& lighting,
            const GPU::Texture& standInMaps)
{
    const auto* sun = findSun(lighting.lights);
    auto shadowed = sun != nullptr && lighting.sunShadow != nullptr;

    if (shadowed)
        program.sunShadow.set(*lighting.sunShadow);
    else
        program.sunShadow.setUnshadowed(standInMaps);

    auto light = sun != nullptr ? *sun : unlitLight();
    program.sunLight = withW(light.direction, shadowed ? 1.f : 0.f);
    program.sunRadiance = withW(light.colour * light.intensity, 0.f);
}

void setLocalLights(LitParticleProgram& program,
                    Span<const PunctualLight> lights,
                    const ParticleField& field)
{
    auto picked = pickParticleLights(lights, field);

    for (int index = 0; index < maxParticleLights; ++index)
        program.lights[index] = index < static_cast<int>(picked.size())
                                    ? packLight(lights[picked[index]])
                                    : packLight(unlitLight());
}
} // namespace

ParticleView
    ParticleView::from(const Mat4& view, const Mat4& projection, float seconds)
{
    auto result = ParticleView {};
    result.view = view;
    result.projection = projection;
    result.seconds = seconds;
    return result;
}

bool drawsAnyParticles(Span<const ParticleField> fields)
{
    return std::any_of(fields.begin(),
                       fields.end(),
                       [](const ParticleField& field)
                       { return getParticleCount(field) > 0; });
}

Particles::Particles() = default;
Particles::~Particles() = default;
Particles::Particles(Particles&&) noexcept = default;
Particles& Particles::operator=(Particles&&) noexcept = default;

Particles::Programs& Particles::programsFor(const Target& target)
{
    for (auto& entry: programs)
        if (entry.target == target)
            return entry;

    auto& entry = programs.emplace_back();
    entry.target = target;
    return entry;
}

bool Particles::prepareStandIns()
{
    if (!standInDepth.has_value())
        standInDepth = makeSceneCopy(1, 1);

    if (!standInMaps.has_value())
        standInMaps = makeShadowTarget(
            {.size = 1, .kind = GPU::TextureType::TwoDArray, .layers = 1});

    return standInDepth->isValid() && standInMaps->isValid();
}

void Particles::draw(GPU::RenderPass& pass,
                     const Target& target,
                     Span<const ParticleField> fields,
                     const ParticleView& view,
                     const ParticleLighting& lighting)
{
    if (!drawsAnyParticles(fields) || !prepareStandIns())
        return;

    auto& entry = programsFor(target);

    auto drawField = [&](auto& program, const ParticleField& field)
    {
        if (!program.pipeline().isValid())
            return;

        program.field.set(packParticleField(field, view.seconds));
        setView(program.view,
                view,
                *standInDepth,
                pass.targetWidth(),
                pass.targetHeight());
        pass.drawInstanced(program, getParticleCount(field));
    };

    for (const auto& field: fields)
    {
        if (getParticleCount(field) == 0)
            continue;

        if (field.style == ParticleStyle::Emissive)
        {
            drawField(prepared(entry.emissive, target), field);
            continue;
        }

        auto& program = prepared(entry.lit, target);
        auto eye = transformPoint(view.view.inverted(), {});
        program.eye = withW(eye, 0.f);
        program.ambient = withW(lighting.ambient, 0.f);
        setSun(program, lighting, *standInMaps);
        setLocalLights(program, lighting.lights, field);
        drawField(program, field);
    }
}

bool Particles::drawOver(GPU::Frame& frame,
                         const GPU::Texture& scene,
                         Span<const ParticleField> fields,
                         const ParticleView& view,
                         const ParticleLighting& lighting)
{
    hasResult = false;

    if (!drawsAnyParticles(fields) || !scene.isValid() || !prepareStandIns())
        return false;

    if (!hasSize(result, scene.width(), scene.height()))
        result = makeSceneCopy(scene.width(), scene.height());

    if (!result->isValid())
        return false;

    frame.copy(scene, *result);

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.clear = false;
    descriptor.label = "Particles";
    auto pass = frame.beginPass(*result, descriptor);
    auto target = Target {};
    target.colourFormat = GPU::pixelFormatFor(sceneFormat);
    target.depth = false;
    draw(pass, target, fields, view, lighting);

    hasResult = true;
    return true;
}

const GPU::Texture* Particles::getResult() const
{
    return hasResult && result.has_value() ? &*result : nullptr;
}
} // namespace EACPModels::Blocks
