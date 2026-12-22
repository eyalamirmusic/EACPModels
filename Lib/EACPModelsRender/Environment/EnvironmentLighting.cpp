#include "EnvironmentLighting.h"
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
    std::optional<GPU::Texture> specular;
    std::optional<GPU::Texture> lut;

    // Without GPU mip generation: a second cube with the environment's chain,
    // built beside it, so each level is downsampled from a level of the other
    // cube rather than of the one it is drawn into.
    std::optional<GPU::Texture> mipPartner;

    GPU::Sampler equirectSampler;
    GPU::Sampler cubeSampler;
    GPU::Sampler lutSampler;

    // Kept with the textures: the GPU runs the bake after bake() returns.
    OwningPointer<EquirectToCubeShader> cubeShader;
    OwningPointer<CubeDownsampleShader> downsampleFromPartner;
    OwningPointer<CubeDownsampleShader> downsampleFromEnvironment;
    OwningPointer<PrefilterShader> prefilterShader;
    OwningPointer<BrdfLutShader> lutShader;

    float equirectLevel = 0.f;
    bool generatesEnvironmentMips = false;
    bool baked = false;

    bool isValid() const
    {
        auto valid = [](const std::optional<GPU::Texture>& texture)
        { return texture.has_value() && texture->isValid(); };

        return valid(equirect) && valid(environment) && valid(specular)
               && valid(lut);
    }

    void upload(const HdrImage& image)
    {
        auto& device = GPU::Device::shared();

        if (!device.isValid() || !image.isValid())
            return;

        auto cubeSize = std::max(settings.cubeSize, 1);
        auto specularSize = std::max(settings.specularSize, 1);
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

        generatesEnvironmentMips =
            settings.useGpuMipGeneration
            && device.supportsMipGeneration(GPU::TextureFormat::RGBA16Float);
        auto environmentTarget =
            IblPasses::cubeTarget(cubeSize, GPU::mipLevelCount(cubeSize, cubeSize));
        environment.emplace(device.makeTexture(environmentTarget, nullptr));

        if (!generatesEnvironmentMips && environment->mipLevels() > 1)
            mipPartner.emplace(device.makeTexture(environmentTarget, nullptr));

        auto specularLevels =
            std::clamp(settings.specularLevels,
                       1,
                       GPU::mipLevelCount(specularSize, specularSize));
        specular.emplace(device.makeTexture(
            IblPasses::cubeTarget(specularSize, specularLevels), nullptr));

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

        drawEveryFace(frame, shader, *environment, 0);

        if (generatesEnvironmentMips && environment->mipLevels() > 1)
            frame.generateMipmaps(*environment);

        if (mipPartner)
        {
            drawEveryFace(frame, shader, *mipPartner, 0);
            downsampleLevels(frame);
        }
    }

    template <typename Shader>
    static void drawEveryFace(GPU::Frame& frame,
                              Shader& shader,
                              const GPU::Texture& cube,
                              int level)
    {
        for (int face = 0; face < cubeFaceCount; ++face)
        {
            IblPasses::setFace(shader, face);
            auto pass = IblPasses::beginFacePass(frame, cube, level, face);
            pass.draw(shader);
        }
    }

    // Without GPU mip generation (the web) the two cubes build their chains
    // together, each level box-filtered from the other cube's level above,
    // since a pass cannot sample the texture it renders into. The result is
    // the chain generateMipmaps makes.
    void downsampleLevels(GPU::Frame& frame)
    {
        auto prepared = [&](const GPU::Texture& source)
        {
            auto shader =
                IblPasses::preparedFor<CubeDownsampleShader>(environment->format());
            shader->source = source;
            shader->sourceSampler = cubeSampler;
            return shader;
        };

        downsampleFromPartner = prepared(*mipPartner);
        downsampleFromEnvironment = prepared(*environment);

        for (int level = 1; level < environment->mipLevels(); ++level)
        {
            auto drawLevel =
                [&](CubeDownsampleShader& shader, const GPU::Texture& cube)
            {
                shader.faceSize =
                    static_cast<float>(GPU::mipExtent(environment->width(), level));
                shader.sourceLevel = static_cast<float>(level - 1);
                drawEveryFace(frame, shader, cube, level);
            };

            drawLevel(*downsampleFromPartner, *environment);
            drawLevel(*downsampleFromEnvironment, *mipPartner);
        }
    }

    void prefilterSpecular(GPU::Frame& frame)
    {
        prefilterShader =
            IblPasses::preparedFor<PrefilterShader>(specular->format());
        IblPasses::setPrefilterSource(*prefilterShader, *environment, cubeSampler);

        for (int level = 0; level < specular->mipLevels(); ++level)
            for (int face = 0; face < cubeFaceCount; ++face)
                IblPasses::drawPrefilteredFace(frame,
                                               *prefilterShader,
                                               *specular,
                                               level,
                                               face,
                                               settings.specularSampleCount);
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
    state->prefilterSpecular(frame);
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
    return *state->specular;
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
    return isValid() ? static_cast<float>(state->specular->mipLevels() - 1) : 0.f;
}

float EnvironmentLighting::environmentMaxLevel() const
{
    return isValid() ? static_cast<float>(state->environment->mipLevels() - 1) : 0.f;
}
} // namespace EACPModels::Render
