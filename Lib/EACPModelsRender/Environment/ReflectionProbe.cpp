#include "ReflectionProbe.h"
#include "IblPasses.h"
#include "ProbeFaceShader.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <optional>
#include <utility>

namespace EACPModels::Render
{
namespace
{
constexpr auto pictureFormat = GPU::TextureFormat::RGBA16Float;

GPU::Texture
    makePicture(int size, int sampleCount, const Graphics::Color& clearColour)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size;
    descriptor.height = size;
    descriptor.format = pictureFormat;
    descriptor.renderTarget = true;
    descriptor.depth = true;
    descriptor.sampleCount = sampleCount;
    descriptor.clearColor = clearColour;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

bool hasPendingPipelines()
{
    return GPU::AsyncPipelines::stats(GPU::Device::shared()).pending() > 0;
}
} // namespace

struct ReflectionProbe::State
{
    struct CaptureTargets
    {
        CaptureTargets(int size, int sampleCount, const Graphics::Color& clearColour)
            : picture(makePicture(size, sampleCount, clearColour))
            , source(GPU::Device::shared().makeTexture(
                  CubePrefilter::sourceDescriptor(size), nullptr))
        {
            if (!picture.isValid() && sampleCount > 1)
                picture = makePicture(size, 1, clearColour);
        }

        bool isValid() const { return picture.isValid() && source.isValid(); }

        GPU::Texture picture;
        GPU::Texture source;
    };

    // What a capture was drawn from and with: when either is another, what the
    // cube holds is out of date or gone.
    struct CaptureOrigin
    {
        std::uint64_t modelUpload = 0;
        std::uint64_t deviceGeneration = 0;

        bool operator==(const CaptureOrigin&) const = default;
    };

    static CaptureOrigin originOf(std::uint64_t modelUpload)
    {
        return {modelUpload, GPU::Device::shared().backendGeneration()};
    }

    ReflectionProbeSettings settings;
    std::optional<CaptureOrigin> origin;
    std::optional<CubePrefilter> prefilter;
    OwningPointer<CaptureTargets> targets;
    OwningPointer<ProbeFaceShader> faceShader;
    // The step a capture by steps takes next: the faces, then the prefilter's.
    std::optional<int> nextStep;
    bool requested = true;
    bool missedPipelines = false;
    bool ready = false;
    int captures = 0;

    void beginCapture(const CaptureOrigin& from)
    {
        if (origin.has_value() && origin->deviceGeneration != from.deviceGeneration)
        {
            prefilter.reset();
            faceShader.reset();
        }

        origin = from;
        nextStep.reset();
        requested = false;
        missedPipelines = false;
        ready = false;
        ++captures;
    }

    bool prepare(int sampleCount, const Graphics::Color& clearColour)
    {
        if (!prefilter)
            prefilter.emplace(CubePrefilterSettings {.size = settings.size,
                                                     .levels = settings.levels});

        if (!faceShader)
            faceShader = IblPasses::preparedFor<ProbeFaceShader>(pictureFormat);

        targets.reset();
        targets = makeOwned<CaptureTargets>(
            std::max(settings.size, 1), sampleCount, clearColour);
        return prefilter->isValid() && targets->isValid();
    }

    bool isUnderWay(std::uint64_t modelUpload) const
    {
        return nextStep.has_value() && origin == originOf(modelUpload);
    }

    // What drawScene returned.
    bool drawFace(GPU::Frame& frame,
                  int face,
                  const Graphics::Color& clearColour,
                  const DrawScenePart& drawScene)
    {
        const auto& picture = targets->picture;
        auto drawnWhole = false;

        {
            auto descriptor = GPU::RenderPassDescriptor {};
            descriptor.clearColor = clearColour;
            descriptor.label = "Reflection probe";
            auto pass = frame.beginPass(picture, descriptor);
            drawnWhole = drawScene(
                pass, probeFaceCamera(settings, face), picture.sampleCount());
        }

        faceShader->picture = picture;
        faceShader->faceSize = static_cast<float>(picture.width());
        faceShader->radianceLimit = settings.radianceClamp > 0.f
                                        ? settings.radianceClamp
                                        : ProbeFaceShader::brightestStored;
        auto pass = IblPasses::beginFacePass(
            frame, targets->source, 0, face, "Reflection probe face");
        pass.draw(*faceShader);
        return drawnWhole;
    }

    void takeStep(GPU::Frame& frame,
                  const Graphics::Color& clearColour,
                  const DrawScenePart& drawScene)
    {
        auto step = *nextStep;

        if (step < cubeFaceCount)
        {
            if (drawFace(frame, step, clearColour, drawScene)
                && !hasPendingPipelines())
                ++*nextStep;

            return;
        }

        auto prefilterStep = step - cubeFaceCount;

        if (!prefilter->recordStep(frame, targets->source, prefilterStep))
        {
            nextStep.reset();
            return;
        }

        if (hasPendingPipelines())
            return;

        ++*nextStep;

        if (prefilterStep + 1 == prefilter->stepCount(targets->source))
        {
            nextStep.reset();
            ready = true;
        }
    }
};

ReflectionProbe::ReflectionProbe(const ReflectionProbeSettings& settings)
    : state(makeOwned<State>())
{
    state->settings = settings;
}

ReflectionProbe::ReflectionProbe(ReflectionProbe&&) noexcept = default;
ReflectionProbe& ReflectionProbe::operator=(ReflectionProbe&&) noexcept = default;
ReflectionProbe::~ReflectionProbe() = default;

const ReflectionProbeSettings& ReflectionProbe::getSettings() const
{
    return state->settings;
}

void ReflectionProbe::requestCapture()
{
    state->requested = true;
}

bool ReflectionProbe::needsCapture(std::uint64_t modelUpload) const
{
    if (!GPU::Device::shared().isValid())
        return false;

    if (state->isUnderWay(modelUpload))
        return true;

    if (state->origin != State::originOf(modelUpload) || state->requested)
        return !state->missedPipelines || !hasPendingPipelines();

    return false;
}

void ReflectionProbe::capture(GPU::Frame& frame,
                              std::uint64_t modelUpload,
                              int sampleCount,
                              const Graphics::Color& clearColour,
                              const DrawScene& drawScene)
{
    state->beginCapture(State::originOf(modelUpload));

    if (!state->prepare(sampleCount, clearColour))
    {
        state->targets.reset();
        return;
    }

    auto drawWhole =
        [&](GPU::RenderPass& pass, const SceneCamera& camera, int samples)
    {
        drawScene(pass, camera, samples);
        return true;
    };

    for (int face = 0; face < cubeFaceCount; ++face)
        state->drawFace(frame, face, clearColour, drawWhole);

    auto recorded = state->prefilter->record(frame, state->targets->source);
    state->missedPipelines = hasPendingPipelines();
    state->requested = state->missedPipelines;
    state->ready = recorded && !state->missedPipelines;
}

void ReflectionProbe::captureStep(GPU::Frame& frame,
                                  std::uint64_t modelUpload,
                                  int sampleCount,
                                  const Graphics::Color& clearColour,
                                  const DrawScenePart& drawScene)
{
    if (hasPendingPipelines())
        return;

    if (!state->isUnderWay(modelUpload))
    {
        state->beginCapture(State::originOf(modelUpload));

        if (!state->prepare(sampleCount, clearColour))
            return;

        state->nextStep = 0;
    }

    state->takeStep(frame, clearColour, drawScene);
}

bool ReflectionProbe::nextStepDrawsScene(std::uint64_t modelUpload) const
{
    return !state->isUnderWay(modelUpload) || *state->nextStep < cubeFaceCount;
}

void ReflectionProbe::releaseCaptureTargets()
{
    if (state->nextStep.has_value())
    {
        state->nextStep.reset();
        state->requested = true;
    }

    if (!state->targets)
        return;

    state->targets.reset();
    state->prefilter->releaseWorkingTextures();
}

bool ReflectionProbe::holdsCaptureTargets() const
{
    return state->targets != nullptr;
}

bool ReflectionProbe::isReady() const
{
    return state->ready;
}

const GPU::Texture& ReflectionProbe::specularCube() const
{
    return state->prefilter->specularCube();
}

float ReflectionProbe::maxLevel() const
{
    return state->prefilter ? state->prefilter->maxLevel() : 0.f;
}

int ReflectionProbe::captureCount() const
{
    return state->captures;
}

SceneCamera probeFaceCamera(const ReflectionProbeSettings& settings, int face)
{
    auto basis = cubeFaceBasis(face);
    auto eye = settings.position;
    return {.view = Mat4::lookAt(eye, eye + basis.forward, basis.down * -1.f),
            .eye = eye,
            .verticalFov = eacp::Maths::pi * 0.5f,
            .nearPlane = settings.nearPlane,
            .farPlane = settings.farPlane};
}
} // namespace EACPModels::Render
