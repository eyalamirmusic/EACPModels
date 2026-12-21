#pragma once

#include <EACPModels/Common.h>
#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <optional>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

struct SceneColourBaseKernel;
struct SceneColourReduceKernel;

// One level of a SceneColourPyramid: where its texels start, in 8-byte
// records, and its size. Rows run top to bottom, as in the target.
struct SceneColourLevel
{
    int firstRecord = 0;
    int width = 0;
    int height = 0;

    bool operator==(const SceneColourLevel&) const = default;
};

// How a target of a given size is laid out in the pyramid's buffer: the level
// table first, one 16-byte entry (first record, width, height, 0 as floats)
// per level, then every level's texels as four halves each, level 0 first.
// Level 0 is the target scaled down by the smallest factor of 1, 2 or 4 that
// keeps its width and height within maxBaseSize, and each level after it half
// the one above, rounded up, down to 1 x 1.
struct SceneColourLayout
{
    static constexpr int maxBaseSize = 4096;
    static constexpr int recordBytes = 8;
    static constexpr int tableRecordsPerLevel = 2;

    int targetWidth = 0;
    int targetHeight = 0;
    int factor = 1;
    Vector<SceneColourLevel> levels;
    int recordCount = 0;

    static SceneColourLayout forTarget(int width, int height);

    bool empty() const { return levels.empty(); }
    std::int64_t bytes() const;

    // The level table as the buffer starts with it.
    Vector<float> table() const;

    bool operator==(const SceneColourLayout&) const = default;
};

// A copy of the opaque scene, mip-filtered, for transmissive surfaces to read
// what lies behind them (KHR_materials_transmission, as glTF-Sample-Viewer
// renders it from its opaque framebuffer). It is a storage buffer rather than
// a texture because PbrShader has no texture slot left; the shader filters it
// itself (SceneColourSampling.h).
//
// Each frame, with no pass open: build(frame, target) after the pass that drew
// the opaque scene into target (an RGBA16Float render target, read resolved),
// then bind buffer() into the draws that sample it.
class SceneColourPyramid
{
public:
    SceneColourPyramid();
    ~SceneColourPyramid();
    SceneColourPyramid(SceneColourPyramid&&) noexcept;
    SceneColourPyramid& operator=(SceneColourPyramid&&) noexcept;

    // Records the copy and the level reductions; false when the target is
    // empty or the buffer or kernels could not be made.
    bool build(GPU::Frame& frame, const GPU::Texture& target);

    const SceneColourLayout& layout() const;
    const GPU::Buffer* buffer() const;
    int levelCount() const;

    // log2 of level 0's width: the level count down to one texel across.
    float baseWidthLog2() const;

private:
    bool prepare(int width, int height);

    SceneColourLayout currentLayout;
    std::optional<GPU::Buffer> pyramid;
    OwningPointer<SceneColourBaseKernel> baseKernel;
    OwningPointer<SceneColourReduceKernel> reduceKernel;
};
} // namespace EACPModels::Render
