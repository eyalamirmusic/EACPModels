#include "AtmosphereLighting.h"
#include "IblPasses.h"

#include <EACPModelsBlocks/Program/ShaderHelpers.h>

#include <algorithm>

namespace EACPModels::Render
{
namespace
{
constexpr auto largestSpecularMatch = 8.f;
constexpr auto passLabel = "Atmosphere lighting";

float meanLuminanceOf(const IrradianceSH& irradiance)
{
    const auto& mean = irradiance.coefficients[0];
    return mean.x * 0.2126f + mean.y * 0.7152f + mean.z * 0.0722f;
}

bool isUsable(const std::optional<GPU::Texture>& texture)
{
    return texture.has_value() && texture->isValid();
}
} // namespace

AtmosphereLighting::AtmosphereLighting(
    const AtmosphereLightingSettings& settingsToUse)
    : settings(settingsToUse)
{
}

AtmosphereLighting::~AtmosphereLighting() = default;
AtmosphereLighting::AtmosphereLighting(AtmosphereLighting&&) noexcept = default;
AtmosphereLighting&
    AtmosphereLighting::operator=(AtmosphereLighting&&) noexcept = default;

void AtmosphereLighting::update(const Blocks::Atmosphere& atmosphereToFollow)
{
    if (version > 0 && atmosphereToFollow.getSettings() == followed.getSettings())
        return;

    followed = atmosphereToFollow;
    irradianceSh = followed.getIrradiance();
    textures.update(followed);
    ++version;
}

void AtmosphereLighting::updateNow(const Blocks::Atmosphere& atmosphereToFollow)
{
    update(atmosphereToFollow);
    finishesNow = true;
}

void AtmosphereLighting::makeTextures()
{
    auto& device = GPU::Device::shared();

    if (skyCube.has_value() || !device.isValid())
        return;

    auto cubeSize = std::max(settings.cubeSize, 1);
    auto specularSize = std::max(settings.specularSize, 1);
    auto specularLevels = std::clamp(
        settings.specularLevels, 1, GPU::mipLevelCount(specularSize, specularSize));

    auto skyTarget =
        IblPasses::cubeTarget(cubeSize, GPU::mipLevelCount(cubeSize, cubeSize));
    skyCube.emplace(device.makeTexture(skyTarget, nullptr));

    auto generatesMips =
        settings.useGpuMipGeneration
        && device.supportsMipGeneration(GPU::TextureFormat::RGBA16Float);

    if (!generatesMips && skyCube->mipLevels() > 1)
        mipPartner.emplace(device.makeTexture(skyTarget, nullptr));

    lut.emplace(device.makeTexture(
        IblPasses::brdfTableTarget(std::max(settings.brdfLutSize, 1)), nullptr));

    for (auto& set: sets)
        set.cube.emplace(device.makeTexture(
            IblPasses::cubeTarget(specularSize, specularLevels), nullptr));

    cubeSampler =
        device.makeSampler(IblPasses::linearClamped(GPU::SamplerMipFilter::Linear));
}

void AtmosphereLighting::preparePrograms()
{
    if (skyProgram)
        return;

    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(skyCube->format());
    auto linearOutput = GPU::OverrideValues {};
    Blocks::setToneCurve(linearOutput, Blocks::ToneCurve::None);

    skyProgram = makeOwned<Blocks::AtmosphereSkyProgram>();
    skyProgram->prepare(descriptor, linearOutput);
    skyProgram->setPurpose(Blocks::AtmospherePurpose::Lighting);

    prefilterShader =
        IblPasses::preparedFor<PrefilterShader>(sets[0].cube->format());
    IblPasses::setPrefilterSource(*prefilterShader, *skyCube, cubeSampler);
    lutShader = IblPasses::preparedFor<BrdfLutShader>(lut->format());

    if (!mipPartner)
        return;

    auto downsamplerFrom = [&](const GPU::Texture& source)
    {
        auto shader =
            IblPasses::preparedFor<CubeDownsampleShader>(skyCube->format());
        shader->source = source;
        shader->sourceSampler = cubeSampler;
        return shader;
    };

    downsampleFromPartner = downsamplerFrom(*mipPartner);
    downsampleFromSky = downsamplerFrom(*skyCube);
}

AtmosphereLighting::SpecularSet& AtmosphereLighting::baking()
{
    return sets[1 - shown];
}

int AtmosphereLighting::downsampleSteps() const
{
    return mipPartner.has_value() ? skyCube->mipLevels() - 1 : 0;
}

int AtmosphereLighting::stepCount() const
{
    return 1 + downsampleSteps() + cubeFaceCount;
}

void AtmosphereLighting::runStep(GPU::Frame& frame, int step)
{
    auto firstFaceStep = 1 + downsampleSteps();

    if (step == 0)
        drawSkyCube(frame);
    else if (step < firstFaceStep)
        downsampleSky(frame, step);
    else
        prefilterFace(frame, step - firstFaceStep);
}

void AtmosphereLighting::drawSkyCube(GPU::Frame& frame)
{
    skyProgram->atmosphere.set(followed, textures);

    for (const auto* cube: {&skyCube, &mipPartner})
        for (int face = 0; cube->has_value() && face < cubeFaceCount; ++face)
        {
            skyProgram->setCubeFace(face);
            auto pass = IblPasses::beginFacePass(frame, **cube, 0, face, passLabel);
            pass.draw(*skyProgram);
        }

    if (!mipPartner && skyCube->mipLevels() > 1)
        frame.generateMipmaps(*skyCube);

    baking().meanLuminance = meanLuminanceOf(irradianceSh);
    baking().version = version;
}

// As EnvironmentLighting builds its chain: each cube's level from the level
// above in the other, since a pass cannot sample the texture it renders into.
void AtmosphereLighting::downsampleSky(GPU::Frame& frame, int level)
{
    auto drawLevel = [&](CubeDownsampleShader& shader, const GPU::Texture& cube)
    {
        shader.faceSize = static_cast<float>(GPU::mipExtent(cube.width(), level));
        shader.sourceLevel = static_cast<float>(level - 1);

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            IblPasses::setFace(shader, face);
            auto pass =
                IblPasses::beginFacePass(frame, cube, level, face, passLabel);
            pass.draw(shader);
        }
    };

    drawLevel(*downsampleFromPartner, *skyCube);
    drawLevel(*downsampleFromSky, *mipPartner);
}

void AtmosphereLighting::prefilterFace(GPU::Frame& frame, int face)
{
    const auto& specular = *baking().cube;

    for (int level = 0; level < specular.mipLevels(); ++level)
        IblPasses::drawPrefilteredFace(frame,
                                       *prefilterShader,
                                       specular,
                                       level,
                                       face,
                                       settings.specularSampleCount,
                                       passLabel);
}

void AtmosphereLighting::showFinishedSet()
{
    shown = 1 - shown;
    nextStep = 0;
    baked = true;
}

void AtmosphereLighting::bake(GPU::Frame& frame)
{
    if (version == 0)
        return;

    makeTextures();

    if (!isValid())
        return;

    preparePrograms();

    if (!baked)
        IblPasses::drawBrdfTable(
            frame, *lutShader, *lut, settings.brdfLutSampleCount);

    if (!baked || finishesNow)
    {
        finishesNow = false;

        if (isSettled())
            return;

        for (int step = 0; step < stepCount(); ++step)
            runStep(frame, step);

        showFinishedSet();
        return;
    }

    if (nextStep == 0 && isSettled())
        return;

    runStep(frame, nextStep);
    ++nextStep;

    if (nextStep == stepCount())
        showFinishedSet();
}

bool AtmosphereLighting::isValid() const
{
    return version > 0 && textures.isValid() && isUsable(skyCube) && isUsable(lut)
           && isUsable(sets[0].cube) && isUsable(sets[1].cube)
           && (!mipPartner.has_value() || mipPartner->isValid());
}

bool AtmosphereLighting::isBaked() const
{
    return baked;
}

bool AtmosphereLighting::isSettled() const
{
    return baked && sets[shown].version == version;
}

const Blocks::Atmosphere& AtmosphereLighting::atmosphere() const
{
    return followed;
}

const Blocks::AtmosphereTextures& AtmosphereLighting::atmosphereTextures() const
{
    return textures;
}

const IrradianceSH& AtmosphereLighting::irradiance() const
{
    return irradianceSh;
}

const GPU::Texture& AtmosphereLighting::specularCube() const
{
    return *sets[shown].cube;
}

const GPU::Texture& AtmosphereLighting::brdfLut() const
{
    return *lut;
}

float AtmosphereLighting::specularMaxLevel() const
{
    return isValid() ? static_cast<float>(sets[shown].cube->mipLevels() - 1) : 0.f;
}

float AtmosphereLighting::specularMatch() const
{
    if (isSettled())
        return 1.f;

    auto ratio =
        meanLuminanceOf(irradianceSh) / std::max(sets[shown].meanLuminance, 1e-6f);
    return std::clamp(ratio, 1.f / largestSpecularMatch, largestSpecularMatch);
}
} // namespace EACPModels::Render
