#include "EnvironmentLighting.h"
#include "CubePrefilter.h"
#include "IblPasses.h"

#include <EACPModels/Lighting/NeutralEnvironment.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace EACPModels::Render
{
namespace
{
constexpr auto largestHalf = 65504.f;

Vector<std::uint16_t> halfRgba(const HdrImage& image)
{
    auto pixels = Vector<std::uint16_t> {};
    pixels.resize(image.width * image.height * 4);

    auto toHalf = [](float value)
    { return GPU::halfFromFloat(std::clamp(value, 0.f, largestHalf)); };

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto texel = image.at(x, y);
            auto index = (y * image.width + x) * 4;
            pixels[index] = toHalf(texel.x);
            pixels[index + 1] = toHalf(texel.y);
            pixels[index + 2] = toHalf(texel.z);
            pixels[index + 3] = GPU::halfFromFloat(1.f);
        }

    return pixels;
}

} // namespace

struct EnvironmentLighting::State
{
    EnvironmentSettings settings;
    RadianceSH radiance;
    IrradianceSH irradiance;

    std::optional<GPU::Texture> equirect;
    std::optional<GPU::Texture> environment;
    std::optional<CubePrefilter> prefilter;
    std::optional<GPU::Texture> lut;

    GPU::Sampler equirectSampler;
    GPU::Sampler cubeSampler;
    GPU::Sampler lutSampler;

    // Kept with the textures: the GPU runs the bake after bake() returns.
    OwningPointer<EquirectToCubeShader> cubeShader;
    OwningPointer<BrdfLutShader> lutShader;

    float equirectLevel = 0.f;
    bool baked = false;

    bool isValid() const
    {
        auto valid = [](const std::optional<GPU::Texture>& texture)
        { return texture.has_value() && texture->isValid(); };

        return valid(equirect) && valid(environment) && valid(lut)
               && prefilter.has_value() && prefilter->isValid();
    }

    void upload(const HdrImage& image)
    {
        auto& device = GPU::Device::shared();

        if (!device.isValid() || !image.isValid())
            return;

        auto cubeSize = std::max(settings.cubeSize, 1);
        auto lutSize = std::max(settings.brdfLutSize, 1);

        auto source = GPU::TextureDescriptor {};
        source.width = image.width;
        source.height = image.height;
        source.format = GPU::TextureFormat::RGBA16Float;
        source.mipmapped = true;
        auto pixels = halfRgba(image);
        equirect.emplace(device.makeTexture(source, pixels.data()));

        auto texelsPerRadianRatio =
            static_cast<float>(image.width) / (4.f * static_cast<float>(cubeSize));
        equirectLevel = std::max(std::log2(texelsPerRadianRatio), 0.f);

        environment.emplace(
            device.makeTexture(CubePrefilter::sourceDescriptor(cubeSize), nullptr));
        prefilter.emplace(CubePrefilterSettings {
            .size = settings.specularSize,
            .levels = settings.specularLevels,
            .sampleCount = settings.specularSampleCount,
            .useGpuMipGeneration = settings.useGpuMipGeneration});

        lut.emplace(
            device.makeTexture(IblPasses::brdfTableTarget(lutSize), nullptr));

        auto wrapAround = IblPasses::linearClamped(GPU::SamplerMipFilter::Linear);
        wrapAround.addressU = GPU::SamplerAddressMode::Repeat;
        equirectSampler = device.makeSampler(wrapAround);
        cubeSampler = device.makeSampler(
            IblPasses::linearClamped(GPU::SamplerMipFilter::Linear));
        lutSampler = device.makeSampler(
            IblPasses::linearClamped(GPU::SamplerMipFilter::None));
    }

    void convertToCube(GPU::Frame& frame)
    {
        cubeShader =
            IblPasses::preparedFor<EquirectToCubeShader>(environment->format());
        auto& shader = *cubeShader;
        shader.equirect = *equirect;
        shader.equirectSampler = equirectSampler;
        shader.faceSize = static_cast<float>(environment->width());
        shader.sourceLevel = equirectLevel;

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            IblPasses::setFace(shader, face);
            auto pass = IblPasses::beginFacePass(frame, *environment, 0, face);
            pass.draw(shader);
        }
    }

    void integrateBrdf(GPU::Frame& frame)
    {
        lutShader = IblPasses::preparedFor<BrdfLutShader>(lut->format());
        IblPasses::drawBrdfTable(
            frame, *lutShader, *lut, settings.brdfLutSampleCount);
    }
};

EnvironmentLighting::EnvironmentLighting(OwningPointer<State> stateToUse)
    : state(std::move(stateToUse))
{
}

EnvironmentLighting::EnvironmentLighting(EnvironmentLighting&&) noexcept = default;
EnvironmentLighting&
    EnvironmentLighting::operator=(EnvironmentLighting&&) noexcept = default;
EnvironmentLighting::~EnvironmentLighting() = default;

EnvironmentLighting EnvironmentLighting::fromHdr(const HdrImage& equirect,
                                                 const EnvironmentSettings& settings)
{
    auto state = makeOwned<State>();
    state->settings = settings;
    state->radiance = projectEquirect(equirect);
    state->irradiance = IrradianceSH::fromRadiance(state->radiance);
    state->upload(equirect);
    return EnvironmentLighting {std::move(state)};
}

EnvironmentLighting EnvironmentLighting::neutral(const EnvironmentSettings& settings)
{
    return fromHdr(makeNeutralEnvironment(), settings);
}

bool EnvironmentLighting::isValid() const
{
    return state && state->isValid();
}

void EnvironmentLighting::bake(GPU::Frame& frame)
{
    if (!isValid() || state->baked)
        return;

    state->convertToCube(frame);
    state->prefilter->record(frame, *state->environment);
    state->integrateBrdf(frame);
    state->baked = true;
}

bool EnvironmentLighting::isBaked() const
{
    return state && state->baked;
}

const GPU::Texture& EnvironmentLighting::environmentCube() const
{
    return *state->environment;
}

const GPU::Texture& EnvironmentLighting::specularCube() const
{
    return state->prefilter->specularCube();
}

const GPU::Texture& EnvironmentLighting::brdfLut() const
{
    return *state->lut;
}

const GPU::Sampler& EnvironmentLighting::cubeSampler() const
{
    return state->cubeSampler;
}

const GPU::Sampler& EnvironmentLighting::lutSampler() const
{
    return state->lutSampler;
}

const IrradianceSH& EnvironmentLighting::irradiance() const
{
    return state->irradiance;
}

const RadianceSH& EnvironmentLighting::radiance() const
{
    return state->radiance;
}

float EnvironmentLighting::specularMaxLevel() const
{
    return isValid() ? state->prefilter->maxLevel() : 0.f;
}

float EnvironmentLighting::environmentMaxLevel() const
{
    return isValid() ? static_cast<float>(state->environment->mipLevels() - 1) : 0.f;
}
} // namespace EACPModels::Render
