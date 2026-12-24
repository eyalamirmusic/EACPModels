#include "CubePrefilter.h"
#include "IblPasses.h"

#include <algorithm>
#include <optional>

namespace EACPModels::Render
{
namespace
{
constexpr auto sourceFormat = GPU::TextureFormat::RGBA16Float;

bool isUsableSource(const GPU::Texture& source)
{
    return source.isValid() && source.kind() == GPU::TextureType::Cube
           && source.format() == sourceFormat && source.isRenderTarget();
}

bool haveSameChain(const GPU::Texture& first, const GPU::Texture& second)
{
    return first.width() == second.width()
           && first.mipLevels() == second.mipLevels();
}

void copyLargestLevel(GPU::Frame& frame,
                      const GPU::Texture& source,
                      const GPU::Texture& destination)
{
    auto everyFace = GPU::TextureCopyRegion::wholeLevel(0);
    everyFace.sliceCount = cubeFaceCount;
    frame.copy(source, destination, everyFace);
}

void drawDownsampledLevel(GPU::Frame& frame,
                          CubeDownsampleShader& shader,
                          const GPU::Texture& cube,
                          int level)
{
    shader.faceSize = static_cast<float>(GPU::mipExtent(cube.width(), level));
    shader.sourceLevel = static_cast<float>(level - 1);

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        IblPasses::setFace(shader, face);
        auto pass = IblPasses::beginFacePass(frame, cube, level, face);
        pass.draw(shader);
    }
}
} // namespace

struct CubePrefilter::State
{
    CubePrefilterSettings settings;
    std::optional<GPU::Texture> specular;
    GPU::Sampler cubeSampler;

    // Without GPU mip generation: a second cube with the source's chain, built
    // beside it, so each level is downsampled from a level of the other cube
    // rather than of the one it is drawn into.
    std::optional<GPU::Texture> mipPartner;

    // Kept with the textures: the GPU runs the passes after record() returns.
    OwningPointer<CubeDownsampleShader> downsampleFromPartner;
    OwningPointer<CubeDownsampleShader> downsampleFromSource;
    OwningPointer<PrefilterShader> prefilterShader;

    explicit State(const CubePrefilterSettings& settingsToUse)
        : settings(settingsToUse)
    {
        auto& device = GPU::Device::shared();

        if (!device.isValid())
            return;

        auto size = std::max(settings.size, 1);
        auto levels = std::clamp(settings.levels, 1, GPU::mipLevelCount(size, size));
        specular.emplace(
            device.makeTexture(IblPasses::cubeTarget(size, levels), nullptr));
        cubeSampler = device.makeSampler(
            IblPasses::linearClamped(GPU::SamplerMipFilter::Linear));
    }

    bool isValid() const { return specular.has_value() && specular->isValid(); }

    bool generatesMips() const
    {
        return settings.useGpuMipGeneration
               && GPU::Device::shared().supportsMipGeneration(sourceFormat);
    }

    int fillStepCount(const GPU::Texture& source) const
    {
        auto levelsToFill = source.mipLevels() - 1;
        return generatesMips() ? std::min(levelsToFill, 1) : levelsToFill;
    }

    // False when the partner cube could not be created.
    bool recordFillStep(GPU::Frame& frame, const GPU::Texture& source, int step)
    {
        if (generatesMips())
        {
            frame.generateMipmaps(source);
            return true;
        }

        prepareMipPartner(source);

        if (!mipPartner->isValid())
            return false;

        if (step == 0)
            copyLargestLevel(frame, source, *mipPartner);

        downsampleLevel(frame, source, step + 1);
        return true;
    }

    void prepareMipPartner(const GPU::Texture& source)
    {
        if (!mipPartner || !haveSameChain(*mipPartner, source))
            mipPartner.emplace(GPU::Device::shared().makeTexture(
                IblPasses::cubeTarget(source.width(), source.mipLevels()), nullptr));

        if (downsampleFromPartner)
            return;

        downsampleFromPartner =
            IblPasses::preparedFor<CubeDownsampleShader>(sourceFormat);
        downsampleFromSource =
            IblPasses::preparedFor<CubeDownsampleShader>(sourceFormat);
    }

    // Without GPU mip generation (the web) the two cubes build their chains
    // together, each level box-filtered from the other cube's level above,
    // since a pass cannot sample the texture it renders into. The result is
    // the chain generateMipmaps makes.
    void downsampleLevel(GPU::Frame& frame, const GPU::Texture& source, int level)
    {
        downsampleFromPartner->source = *mipPartner;
        downsampleFromPartner->sourceSampler = cubeSampler;
        downsampleFromSource->source = source;
        downsampleFromSource->sourceSampler = cubeSampler;

        drawDownsampledLevel(frame, *downsampleFromPartner, source, level);
        drawDownsampledLevel(frame, *downsampleFromSource, *mipPartner, level);
    }

    void drawSpecularLevel(GPU::Frame& frame, const GPU::Texture& source, int level)
    {
        if (!prefilterShader)
            prefilterShader =
                IblPasses::preparedFor<PrefilterShader>(specular->format());

        IblPasses::setPrefilterSource(*prefilterShader, source, cubeSampler);

        for (int face = 0; face < cubeFaceCount; ++face)
            IblPasses::drawPrefilteredFace(frame,
                                           *prefilterShader,
                                           *specular,
                                           level,
                                           face,
                                           settings.sampleCount);
    }
};

CubePrefilter::CubePrefilter(const CubePrefilterSettings& settings)
    : state(makeOwned<State>(settings))
{
}

CubePrefilter::CubePrefilter(CubePrefilter&&) noexcept = default;
CubePrefilter& CubePrefilter::operator=(CubePrefilter&&) noexcept = default;
CubePrefilter::~CubePrefilter() = default;

GPU::TextureDescriptor CubePrefilter::sourceDescriptor(int size)
{
    auto faceSize = std::max(size, 1);
    return IblPasses::cubeTarget(faceSize, GPU::mipLevelCount(faceSize, faceSize));
}

bool CubePrefilter::isValid() const
{
    return state && state->isValid();
}

bool CubePrefilter::record(GPU::Frame& frame, const GPU::Texture& source)
{
    if (!isValid() || !isUsableSource(source))
        return false;

    for (int step = 0; step < stepCount(source); ++step)
        if (!recordStep(frame, source, step))
            return false;

    return true;
}

int CubePrefilter::stepCount(const GPU::Texture& source) const
{
    if (!isValid() || !isUsableSource(source))
        return 0;

    return state->fillStepCount(source) + state->specular->mipLevels();
}

bool CubePrefilter::recordStep(GPU::Frame& frame,
                               const GPU::Texture& source,
                               int step)
{
    if (step < 0 || step >= stepCount(source))
        return false;

    auto fillSteps = state->fillStepCount(source);

    if (step < fillSteps)
        return state->recordFillStep(frame, source, step);

    state->drawSpecularLevel(frame, source, step - fillSteps);
    return true;
}

void CubePrefilter::releaseWorkingTextures()
{
    state->mipPartner.reset();
}

const GPU::Texture& CubePrefilter::specularCube() const
{
    return *state->specular;
}

float CubePrefilter::maxLevel() const
{
    return isValid() ? static_cast<float>(state->specular->mipLevels() - 1) : 0.f;
}
} // namespace EACPModels::Render
