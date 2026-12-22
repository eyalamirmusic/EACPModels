#include "TraceDenoiser.h"

#include "../Program/ShaderHelpers.h"

#include <algorithm>
#include <cstdlib>

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

constexpr float splineTaps[] = {3.f / 8.f, 1.f / 4.f, 1.f / 16.f};

constexpr auto buffersOfEachKind = 2;
constexpr auto bufferKinds = 3;
constexpr auto recordBytes = static_cast<std::int64_t>(sizeof(Vec4));
constexpr auto resultTexelBytes = std::int64_t {8};

std::int64_t textureBytes(const std::optional<Texture>& texture)
{
    if (!texture.has_value())
        return 0;

    return static_cast<std::int64_t>(texture->width()) * texture->height()
           * resultTexelBytes;
}

std::int64_t bufferBytes(const Vector<Buffer>& buffers)
{
    auto bytes = std::int64_t {0};

    for (const auto& buffer: buffers)
        bytes += buffer.size();

    return bytes;
}

Buffer zeroedRecords(int count)
{
    auto records = Vector<Vec4>(count);
    return Device::shared().makeBuffer(records, BufferUsage::Storage);
}

bool allValid(const Vector<Buffer>& buffers)
{
    return buffers.size() == buffersOfEachKind
           && std::all_of(buffers.begin(),
                          buffers.end(),
                          [](const Buffer& buffer) { return buffer.isValid(); });
}

UInt clampedIndex(const auto& p,
                  const UInt& width,
                  const UInt& height,
                  const auto& dx,
                  const auto& dy)
{
    auto x = max(min(toInt(p.x) + dx, toInt(width) - 1), 0);
    auto y = max(min(toInt(p.y) + dy, toInt(height) - 1), 0);
    return toUInt(y) * width + toUInt(x);
}

// The signal at p, dimmed where enabled to the brightest of its neighbours on
// a surface when it is brighter than all of them: a lone sample, not a
// highlight several pixels share.
Float4 dimFirefly(const auto& signal,
                  const auto& guide,
                  const auto& guideStride,
                  const auto& p,
                  const UInt& width,
                  const UInt& height,
                  const Bool& enabled)
{
    auto read = signal.read4(p.y * width + p.x);
    auto neighbourLuminance = [&](int dx, int dy)
    {
        auto index = clampedIndex(p, width, height, dx, dy);
        auto onSurface = guide.read4(index * guideStride).w() >= 0.f;
        return select(onSurface, luminanceOf(signal.read4(index).xyz()), -1.f);
    };

    auto brightestNeighbour = neighbourLuminance(-1, -1);

    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            if ((dx != 0 || dy != 0) && (dx != -1 || dy != -1))
                brightestNeighbour =
                    max(brightestNeighbour, neighbourLuminance(dx, dy));

    auto luminance = luminanceOf(read.xyz());
    auto isFirefly =
        enabled && brightestNeighbour >= 0.f && luminance > brightestNeighbour;
    auto scale = select(isFirefly, brightestNeighbour / max(luminance, 1e-6f), 1.f);
    return float4(read.xyz() * scale, read.w());
}
} // namespace

TemporalAccumulationKernel::TemporalAccumulationKernel()
{
    motion.sampling =
        TextureSampling {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
}

void TemporalAccumulationKernel::define()
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto height = gridHeight();
    auto index = p.y * width + p.x;
    auto current = dimFirefly(
        signal, guide, guideStride, p, width, height, suppressFireflies > 0.5f);
    auto surface = guide.read4(index * guideStride);

    auto size = float2(toFloat(width), toFloat(height));
    auto uv = (float2(toFloat(p.x), toFloat(p.y)) + 0.5f) / size;
    auto moved = sampleLevel(motion, uv, 0.f).xy() * limits.w();
    auto previousUv = uv - moved;
    auto onScreen = previousUv.x() >= 0.f && previousUv.x() < 1.f
                    && previousUv.y() >= 0.f && previousUv.y() < 1.f;
    auto previousPixel = min(max(floor(previousUv * size), 0.f), size - 1.f);
    auto previousIndex =
        toUInt(previousPixel.y()) * width + toUInt(previousPixel.x());
    auto previous = previousGuide.read4(previousIndex);
    auto past = previousHistory.read4(previousIndex);

    auto sameSurface =
        onScreen && surface.w() >= 0.f && previous.w() >= 0.f
        && dot(surface.xyz(), previous.xyz()) > limits.y()
        && abs(surface.w() - previous.w()) <= limits.z() * surface.w();
    auto count = select(sameSurface, min(past.w() + 1.f, limits.x()), 1.f);
    auto mean = past.xyz() + (current.xyz() - past.xyz()) / count;

    write(history, index, float4(mean, count));
    write(historyGuide, index, surface);
}

void AtrousKernel::define()
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto height = gridHeight();
    auto index = p.y * width + p.x;
    auto indexAt = [&](int dx, int dy)
    { return clampedIndex(p, width, height, step * dx, step * dy); };

    auto surface = guide.read4(index * guideStride);
    auto centre =
        dimFirefly(source, guide, guideStride, p, width, height, stops.w() > 0.5f);
    auto kept = var(centre.xyz());

    auto filter = [&]
    {
        auto centreLuminance = luminanceOf(centre.xyz());
        auto luminanceSigma = stops.z() / sqrt(max(centre.w(), 1.f)) + 1e-4f;

        auto sum = float4(constant(0.f), 0.f, 0.f, 0.f);
        auto weights = constant(0.f);

        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
            {
                auto tap = splineTaps[std::abs(dx)] * splineTaps[std::abs(dy)];
                auto distance = static_cast<float>(std::abs(dx) + std::abs(dy));
                auto neighbourIndex = indexAt(dx, dy);
                auto neighbour =
                    dx == 0 && dy == 0 ? centre : source.read4(neighbourIndex);
                auto neighbourSurface = guide.read4(neighbourIndex * guideStride);

                auto normalWeight =
                    pow(max(dot(surface.xyz(), neighbourSurface.xyz()), 1e-4f),
                        stops.x());
                auto depthScale =
                    stops.y() * abs(surface.w()) * toFloat(step) * distance + 1e-4f;
                auto depthWeight =
                    exp(-abs(surface.w() - neighbourSurface.w()) / depthScale);
                auto luminanceWeight =
                    exp(-abs(luminanceOf(neighbour.xyz()) - centreLuminance)
                        / luminanceSigma);
                auto weight =
                    select(neighbourSurface.w() >= 0.f,
                           normalWeight * depthWeight * luminanceWeight * tap,
                           0.f);

                sum = sum + neighbour * weight;
                weights = weights + weight;
            }

        kept = sum.xyz() / max(weights, 1e-6f);
    };

    ifThen(surface.w() >= 0.f, filter);
    write(target, index, float4(kept.get(), centre.w()));
}

void SignalToTextureKernel::define()
{
    auto p = threadId2();
    auto index = p.y() * gridWidth() + p.x();
    write(target, p, source.read4(index));
}

TraceDenoiser::TraceDenoiser() = default;
TraceDenoiser::~TraceDenoiser() = default;
TraceDenoiser::TraceDenoiser(TraceDenoiser&&) noexcept = default;
TraceDenoiser& TraceDenoiser::operator=(TraceDenoiser&&) noexcept = default;

bool TraceDenoiser::prepareKernels()
{
    if (!temporal)
    {
        temporal = makeOwned<TemporalAccumulationKernel>();
        temporal->prepare();
        atrous = makeOwned<AtrousKernel>();
        atrous->prepare();
        toTexture = makeOwned<SignalToTextureKernel>();
        toTexture->prepare();
    }

    return temporal->isValid() && atrous->isValid() && toTexture->isValid();
}

bool TraceDenoiser::resize(int width, int height)
{
    if (!Device::shared().isValid() || width <= 0 || height <= 0
        || !prepareKernels())
        return false;

    if (width == currentWidth && height == currentHeight && texture.has_value())
        return true;

    currentWidth = width;
    currentHeight = height;
    lastResult = nullptr;

    auto pixels = width * height;

    histories.clear();
    historyGuides.clear();
    scratch.clear();

    for (int i = 0; i < buffersOfEachKind; ++i)
    {
        histories.add(zeroedRecords(pixels));
        historyGuides.add(zeroedRecords(pixels));
        scratch.add(zeroedRecords(pixels));
    }

    latestHistory = 0;

    auto descriptor = TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.computeWrite = true;
    texture = Device::shared().makeTexture(descriptor);

    if (!stillMotion.has_value())
    {
        auto still = TextureDescriptor {};
        still.width = 1;
        still.height = 1;
        still.format = TextureFormat::RGBA16Float;
        auto zero = Array<std::uint16_t, 4> {};
        stillMotion = Device::shared().makeTexture(still, zero.data());
    }

    return allValid(histories) && allValid(historyGuides) && allValid(scratch)
           && texture->isValid() && stillMotion->isValid();
}

void TraceDenoiser::reset()
{
    if (!allValid(histories) || !allValid(historyGuides))
        return;

    auto zeroes = Vector<Vec4>(currentWidth * currentHeight);
    auto bytes = static_cast<std::int64_t>(zeroes.size() * sizeof(Vec4));

    for (int i = 0; i < 2; ++i)
    {
        histories[i].update(zeroes.data(), bytes);
        historyGuides[i].update(zeroes.data(), bytes);
    }
}

void TraceDenoiser::denoise(ComputePass& pass,
                            const Buffer& signal,
                            const Buffer& guide,
                            int guideStride,
                            const TraceDenoiserSettings& settings,
                            const Texture* motion)
{
    if (!allValid(histories) || !allValid(scratch) || !prepareKernels())
        return;

    auto stride = static_cast<std::uint32_t>(guideStride);
    const auto* current = &signal;

    if (settings.temporal)
    {
        auto previous = latestHistory;
        auto next = 1 - previous;
        auto reprojects = motion != nullptr && motion->isValid();
        temporal->signal = signal;
        temporal->guide = guide;
        temporal->previousHistory = histories[previous];
        temporal->previousGuide = historyGuides[previous];
        temporal->history = histories[next];
        temporal->historyGuide = historyGuides[next];
        temporal->motion = reprojects ? *motion : *stillMotion;
        temporal->guideStride = stride;
        temporal->limits = Vec4 {settings.maxHistory,
                                 settings.historyNormal,
                                 settings.historyDepth,
                                 reprojects ? 1.f : 0.f};
        temporal->suppressFireflies = settings.suppressFireflies ? 1.f : 0.f;
        pass.dispatch(*temporal, currentWidth, currentHeight);
        current = &histories[next];
        latestHistory = next;
    }

    for (int i = 0; i < settings.iterations; ++i)
    {
        auto& target = scratch[i % 2];
        atrous->source = *current;
        atrous->guide = guide;
        atrous->target = target;
        atrous->guideStride = stride;
        atrous->step = 1 << i;
        auto clampsFireflies =
            i == 0 && settings.suppressFireflies && !settings.temporal;
        atrous->stops = Vec4 {settings.normalPower,
                              settings.depthSigma,
                              settings.luminanceSigma,
                              clampsFireflies ? 1.f : 0.f};
        pass.dispatch(*atrous, currentWidth, currentHeight);
        current = &target;
    }

    lastResult = current;
    toTexture->source = *current;
    toTexture->target = *texture;
    pass.dispatch(*toTexture, currentWidth, currentHeight);
}

std::int64_t traceDenoiserBytes(int width, int height)
{
    auto pixels =
        static_cast<std::int64_t>(std::max(width, 0)) * std::max(height, 0);

    if (pixels == 0)
        return 0;

    auto records = pixels * recordBytes * buffersOfEachKind * bufferKinds;
    return records + pixels * resultTexelBytes + resultTexelBytes;
}

std::int64_t TraceDenoiser::allocatedBytes() const
{
    return bufferBytes(histories) + bufferBytes(historyGuides) + bufferBytes(scratch)
           + textureBytes(texture) + textureBytes(stillMotion);
}

const Texture* TraceDenoiser::result() const
{
    return texture.has_value() && texture->isValid() ? &*texture : nullptr;
}

const Buffer* TraceDenoiser::resultBuffer() const
{
    return lastResult;
}
} // namespace EACPModels::Blocks
