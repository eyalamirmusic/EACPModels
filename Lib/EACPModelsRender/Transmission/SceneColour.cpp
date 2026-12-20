#include "SceneColour.h"

#include "SceneColourKernels.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace EACPModels::Render
{
namespace
{
int halvedUp(int extent)
{
    return std::max((extent + 1) / 2, 1);
}

int baseFactorFor(int width, int height)
{
    auto factor = 1;
    auto largest = std::max(width, height);

    while (factor < SceneColourBaseKernel::maxFactor
           && largest > SceneColourLayout::maxBaseSize * factor)
        factor *= 2;

    return factor;
}

int extentAt(int extent, int factor)
{
    return std::max((extent + factor - 1) / factor, 1);
}
} // namespace

SceneColourLayout SceneColourLayout::forTarget(int width, int height)
{
    auto layout = SceneColourLayout {};

    if (width <= 0 || height <= 0)
        return layout;

    layout.targetWidth = width;
    layout.targetHeight = height;
    layout.factor = baseFactorFor(width, height);

    auto levelWidth = extentAt(width, layout.factor);
    auto levelHeight = extentAt(height, layout.factor);

    while (true)
    {
        layout.levels.add({0, levelWidth, levelHeight});

        if (levelWidth == 1 && levelHeight == 1)
            break;

        levelWidth = halvedUp(levelWidth);
        levelHeight = halvedUp(levelHeight);
    }

    auto record = layout.levels.size() * tableRecordsPerLevel;

    for (auto& level: layout.levels)
    {
        level.firstRecord = record;
        record += level.width * level.height;
    }

    layout.recordCount = record;
    return layout;
}

std::int64_t SceneColourLayout::bytes() const
{
    return static_cast<std::int64_t>(recordCount) * recordBytes;
}

Vector<float> SceneColourLayout::table() const
{
    auto values = Vector<float> {};

    for (const auto& level: levels)
    {
        values.add(static_cast<float>(level.firstRecord));
        values.add(static_cast<float>(level.width));
        values.add(static_cast<float>(level.height));
        values.add(0.f);
    }

    return values;
}

SceneColourPyramid::SceneColourPyramid() = default;
SceneColourPyramid::~SceneColourPyramid() = default;
SceneColourPyramid::SceneColourPyramid(SceneColourPyramid&&) noexcept = default;
SceneColourPyramid&
    SceneColourPyramid::operator=(SceneColourPyramid&&) noexcept = default;

const SceneColourLayout& SceneColourPyramid::layout() const
{
    return currentLayout;
}

const GPU::Buffer* SceneColourPyramid::buffer() const
{
    return pyramid.has_value() && pyramid->isValid() ? &*pyramid : nullptr;
}

int SceneColourPyramid::levelCount() const
{
    return buffer() != nullptr ? currentLayout.levels.size() : 0;
}

float SceneColourPyramid::baseWidthLog2() const
{
    if (currentLayout.empty())
        return 0.f;

    return std::log2(static_cast<float>(currentLayout.levels[0].width));
}

bool SceneColourPyramid::prepare(int width, int height)
{
    if (!baseKernel)
    {
        baseKernel = makeOwned<SceneColourBaseKernel>();
        baseKernel->prepare();
        reduceKernel = makeOwned<SceneColourReduceKernel>();
        reduceKernel->prepare();
    }

    if (!baseKernel->pipeline().isValid() || !reduceKernel->pipeline().isValid())
        return false;

    if (buffer() != nullptr && currentLayout.targetWidth == width
        && currentLayout.targetHeight == height)
        return true;

    currentLayout = SceneColourLayout::forTarget(width, height);
    pyramid.reset();

    if (currentLayout.empty())
        return false;

    auto contents = Vector<std::uint8_t> {};
    contents.resize(static_cast<int>(currentLayout.bytes()), 0);
    auto table = currentLayout.table();
    std::copy_n(reinterpret_cast<const std::uint8_t*>(table.data()),
                table.size() * sizeof(float),
                contents.data());

    pyramid = GPU::Device::shared().makeBuffer(
        contents.data(), currentLayout.bytes(), GPU::BufferUsage::Storage);
    return buffer() != nullptr;
}

bool SceneColourPyramid::build(GPU::Frame& frame, const GPU::Texture& target)
{
    if (!target.isValid() || !prepare(target.width(), target.height()))
        return false;

    const auto& levels = currentLayout.levels;
    auto unsignedOf = [](int value) { return static_cast<std::uint32_t>(value); };

    auto pass = frame.beginCompute("Scene colour");

    auto& base = *baseKernel;
    base.source = target;
    base.pyramid = *pyramid;
    base.sourceWidth = unsignedOf(target.width());
    base.sourceHeight = unsignedOf(target.height());
    base.factor = unsignedOf(currentLayout.factor);
    base.levelWidth = unsignedOf(levels[0].width);
    base.firstRecord = unsignedOf(levels[0].firstRecord);
    pass.dispatch(base, levels[0].width, levels[0].height);

    auto& reduce = *reduceKernel;
    reduce.pyramid = *pyramid;

    for (int i = 1; i < levels.size(); ++i)
    {
        const auto& above = levels[i - 1];
        const auto& level = levels[i];
        reduce.sourceRecord = unsignedOf(above.firstRecord);
        reduce.sourceWidth = unsignedOf(above.width);
        reduce.sourceHeight = unsignedOf(above.height);
        reduce.targetRecord = unsignedOf(level.firstRecord);
        reduce.targetWidth = unsignedOf(level.width);
        pass.dispatch(reduce, level.width, level.height);
    }

    return true;
}
} // namespace EACPModels::Render
