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

// What dims the signal at p to the brightest of its neighbours on a surface
// when it is brighter than all of them: a lone sample, not a highlight several
// pixels share. 1 for any other.
Float fireflyScale(const auto& signal,
                   const auto& guide,
                   const auto& guideStride,
                   const auto& p,
                   const UInt& width,
                   const UInt& height,
                   const Float3& read)
{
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

    auto luminance = luminanceOf(read);
    auto isFirefly = brightestNeighbour >= 0.f && luminance > brightestNeighbour;
    return select(isFirefly, brightestNeighbour / max(luminance, 1e-6f), 1.f);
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
    auto read = signal.read4(index);
    auto dimming = var(constant(1.f));
    ifThen(suppressFireflies > 0.5f && read.w() > 0.f,
           [&]
           {
               dimming = fireflyScale(
                   signal, guide, guideStride, p, width, height, read.xyz());
           });
    auto current = float4(read.xyz() * dimming.get(), read.w());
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
    auto hasSamples = current.w() > 0.f;

    write(history,
          index,
          select(hasSamples, float4(mean, count), float4(current.xyz(), 0.f)));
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
    auto read = source.read4(index);
    auto dimming = var(constant(1.f));
    ifThen(stops.w() > 0.5f,
           [&]
           {
               dimming = fireflyScale(
                   source, guide, guideStride, p, width, height, read.xyz());
           });
    auto centre = float4(read.xyz() * dimming.get(), read.w());
    auto kept = var(centre.xyz());

    auto filter = [&]
    {
        auto centreLuminance = luminanceOf(centre.xyz());
        auto perLuminance = 1.f / (stops.z() / sqrt(max(centre.w(), 1.f)) + 1e-4f);
        auto depthSigma = stops.y() * abs(surface.w()) * toFloat(step);

        auto sum = float3(constant(0.f), 0.f, 0.f);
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

                // The product of the three edge stops, as one exponent.
                auto normalStop =
                    stops.x()
                    * log(max(dot(surface.xyz(), neighbourSurface.xyz()), 1e-4f));
                auto depthStop = abs(surface.w() - neighbourSurface.w())
                                 / (depthSigma * distance + 1e-4f);
                auto luminanceStop =
                    abs(luminanceOf(neighbour.xyz()) - centreLuminance)
                    * perLuminance;
                auto weight =
                    select(neighbourSurface.w() >= 0.f,
                           exp(normalStop - depthStop - luminanceStop) * tap,
                           0.f);

                sum = sum + neighbour.xyz() * weight;
                weights = weights + weight;
            }

        kept = sum / max(weights, 1e-6f);
    };

    // Visibility is the same all around most pixels, wholly lit or wholly
    // dark, and an average of equals changes nothing.
    auto isFlat = var(constant(0.f));
    ifThen(leavesFlat > 0.5f,
           [&]
           {
               auto furthest = constant(0.f);

               for (int dy = -2; dy <= 2; dy += 2)
                   for (int dx = -2; dx <= 2; dx += 2)
                       if (dx != 0 || dy != 0)
                       {
                           auto apart = abs(source.read4(indexAt(dx, dy)).xyz()
                                            - centre.xyz());
                           furthest = max(furthest,
                                          max(apart.x(), max(apart.y(), apart.z())));
                       }

               isFlat = select(furthest < 1e-4f, constant(1.f), 0.f);
           });

    ifThen(surface.w() >= 0.f && centre.w() > 0.f && isFlat.get() < 0.5f, filter);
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

bool TraceDenoiser::resize(int width, int height, TraceDenoiserOutput output)
{
    if (!Device::shared().isValid() || width <= 0 || height <= 0
        || !prepareKernels())
        return false;

    auto withTexture = output == TraceDenoiserOutput::BufferAndTexture;

    if (width == currentWidth && height == currentHeight && !histories.empty()
        && texture.has_value() == withTexture)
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
    historyStarted = false;

    texture.reset();

    if (withTexture)
    {
        auto descriptor = TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = TextureFormat::RGBA16Float;
        descriptor.computeWrite = true;
        texture = Device::shared().makeTexture(descriptor);
    }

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
           && (!withTexture || texture->isValid()) && stillMotion->isValid();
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

    historyStarted = false;
}

void TraceDenoiser::accumulate(ComputePass& pass,
                               const Buffer& signal,
                               const Buffer& guide,
                               int guideStride,
                               const TraceDenoiserSettings& settings,
                               const Texture* motion)
{
    if (!allValid(histories) || !allValid(historyGuides) || !prepareKernels())
        return;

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
    temporal->guideStride = static_cast<std::uint32_t>(guideStride);
    temporal->limits = Vec4 {settings.maxHistory,
                             settings.historyNormal,
                             settings.historyDepth,
                             reprojects ? 1.f : 0.f};
    temporal->suppressFireflies = settings.suppressFireflies ? 1.f : 0.f;
    pass.dispatch(*temporal, currentWidth, currentHeight);
    latestHistory = next;
    historyStarted = true;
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
    const auto* edges = &guide;

    if (settings.temporal)
    {
        accumulate(pass, signal, guide, guideStride, settings, motion);
        current = &histories[latestHistory];

        // The same guide, packed one record a pixel.
        edges = &historyGuides[latestHistory];
        stride = 1u;
    }

    for (int i = 0; i < settings.iterations; ++i)
    {
        auto& target = scratch[i % 2];
        atrous->source = *current;
        atrous->guide = *edges;
        atrous->target = target;
        atrous->guideStride = stride;
        atrous->step = 1 << i;
        atrous->leavesFlat = settings.leavesFlat ? 1.f : 0.f;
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

    if (result() == nullptr)
        return;

    toTexture->source = *current;
    toTexture->target = *texture;
    pass.dispatch(*toTexture, currentWidth, currentHeight);
}

std::int64_t traceDenoiserBytes(int width, int height, TraceDenoiserOutput output)
{
    auto pixels =
        static_cast<std::int64_t>(std::max(width, 0)) * std::max(height, 0);

    if (pixels == 0)
        return 0;

    auto records = pixels * recordBytes * buffersOfEachKind * bufferKinds;
    auto textures = output == TraceDenoiserOutput::BufferAndTexture ? pixels + 1 : 1;
    return records + textures * resultTexelBytes;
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
