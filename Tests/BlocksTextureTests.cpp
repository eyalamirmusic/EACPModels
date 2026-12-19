#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>

#include <cstdint>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;

namespace BlocksTextureTests
{
namespace
{
using Bytes = Vector<std::uint8_t>;

constexpr std::uint16_t red565 = 0xF800;
constexpr std::uint16_t green565 = 0x07E0;
constexpr std::uint16_t blue565 = 0x001F;

void appendBlock(Bytes& bytes, std::uint16_t colour)
{
    for (int i = 0; i < 2; ++i)
    {
        bytes.add(static_cast<std::uint8_t>(colour & 0xFF));
        bytes.add(static_cast<std::uint8_t>(colour >> 8));
    }

    for (int i = 0; i < 4; ++i)
        bytes.add(0);
}

// A solid BC1 picture with its whole chain down to 1x1.
ImageData solidBc1(std::uint16_t colour, int size = 8)
{
    auto image = ImageData {};
    image.width = size;
    image.height = size;
    auto compressed = CompressedImage {};
    compressed.format = BlockFormat::BC1;

    for (auto extent = size;; extent /= 2)
    {
        for (int i = 0; i < blocksAcross(extent) * blocksAcross(extent); ++i)
            appendBlock(compressed.blocks, colour);

        if (extent == 1)
            break;
        ++compressed.levelCount;
    }

    image.compressed = std::move(compressed);
    return image;
}

ImageData solidRgba(int width, int height, Array<std::uint8_t, 4> colour)
{
    auto image = ImageData {};
    image.width = width;
    image.height = height;

    for (int i = 0; i < width * height; ++i)
        for (auto channel: colour)
            image.rgba.add(channel);

    return image;
}

// Draws one layer of a Texture2DArray over the whole drawable, sampled
// through a per-bind sampler.
struct LayerProgram final : ComposedProgram
{
    LayerProgram()
    {
        compile();
        setVertices(bloomCorners);
    }

    EACP_SHADER(layerSampler, layers, layer)

    void define() override
    {
        using namespace eacp::GPU;

        auto corner = vertexInput(&BloomCornerVertex::position);
        setPosition(float4(corner, 0.f, 1.f));
        auto centre = float2(constant(0.5f), 0.5f);
        setFragment(sampleLevel(layers, layerSampler, centre, layer, 0.f));
    }

    GPU::Uniform<GPU::SamplerBinding> layerSampler;
    GPU::Uniform<GPU::Texture2DArray> layers;
    GPU::Uniform<GPU::UInt> layer;
};

struct LayerView final : GPU::GPUView
{
    explicit LayerView(const GPU::Texture& arrayToShow)
        : array(arrayToShow)
    {
        setSampleCount(1);
    }

    void render(GPU::Frame& frame) override
    {
        if (!isPrepared)
        {
            auto descriptor = GPU::RenderPipelineDescriptor {};
            descriptor.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
            descriptor.depth = false;
            program.prepare(descriptor);
            isPrepared = true;
        }

        program.layerSampler =
            Device::shared().makeSampler(materialSamplerDescriptor());
        program.layers = array;
        program.layer = shownLayer;
        auto pass = frame.beginPass();
        pass.draw(program);
    }

    Color colourOfLayer(int layerToShow)
    {
        shownLayer = static_cast<std::uint32_t>(layerToShow);
        setBounds({0.f, 0.f, 8.f, 8.f});
        auto image = renderToImage(1.f);
        return image.isValid() ? image.at(4, 4) : Color {};
    }

    const GPU::Texture& array;
    LayerProgram program;
    std::uint32_t shownLayer = 0;
    bool isPrepared = false;
};

bool near(const Color& colour, float r, float g, float b)
{
    auto close = [](float value, float expected)
    { return value > expected - 0.05f && value < expected + 0.05f; };
    return close(colour.r, r) && close(colour.g, g) && close(colour.b, b);
}

Vector<const ImageData*> pointersTo(const Vector<ImageData>& images)
{
    auto pointers = Vector<const ImageData*> {};

    for (const auto& image: images)
        pointers.add(&image);

    return pointers;
}
} // namespace

auto tAnisotropy = test("BlocksTextures/anisotropyOnlyWhereLinear") = []
{
    check(materialSamplerDescriptor().maxAnisotropy == materialAnisotropy);
    check(materialSamplerDescriptor().isFullyLinear());

    auto nearest = GPU::SamplerDescriptor {};
    check(withAnisotropy(nearest).maxAnisotropy == 1, "a nearest filter keeps 1");

    auto linear = materialSamplerDescriptor();
    linear.maxAnisotropy = 1;
    check(withAnisotropy(linear, 4).maxAnisotropy == 4);
};

auto tFormats = test("BlocksTextures/blockFormatsAndSrgbTwins") = []
{
    check(textureFormatFor(BlockFormat::BC7, false) == GPU::TextureFormat::BC7RGBA);
    check(textureFormatFor(BlockFormat::BC7, true)
          == GPU::TextureFormat::BC7RGBASrgb);
    check(textureFormatFor(BlockFormat::BC1, true)
          == GPU::TextureFormat::BC1RGBASrgb);
    check(textureFormatFor(BlockFormat::BC5, true) == GPU::TextureFormat::BC5RGUnorm,
          "no sRGB twin");
    check(isBlockAligned(8, 4));
    check(!isBlockAligned(6, 8));
};

auto tPlanKeepsBlocks = test("BlocksTextures/arrayKeepsMatchingBlocks") = []
{
    auto images =
        Vector<ImageData> {solidBc1(red565), solidBc1(green565), solidBc1(blue565)};
    auto pointers = pointersTo(images);

    auto plan = planTextureArray(pointers, true);
    check(plan.layerCount == 3);
    check(plan.isCompressed());
    check(plan.width == 8 && plan.height == 8);
    check(plan.levelCount == 4);

    auto bytes = textureArrayBytes(pointers, plan);
    check(bytes.getSize() == 3 * images[0].compressed->blocks.getSize(),
          "every layer's chain, layer by layer");

    auto decoded = planTextureArray(pointers, false);
    check(!decoded.isCompressed(), "a device without block compression");
    check(textureArrayBytes(pointers, decoded).getSize() == 3 * 8 * 8 * 4);
};

auto tPlanDecodesMixed = test("BlocksTextures/arrayDecodesMixedImages") = []
{
    auto images = Vector<ImageData> {solidBc1(red565, 8),
                                     solidRgba(16, 4, {0, 0, 255, 255}),
                                     solidBc1(green565, 4)};
    auto pointers = pointersTo(images);

    auto plan = planTextureArray(pointers, true);
    check(!plan.isCompressed());
    check(plan.width == 16 && plan.height == 8, "the largest of each side");

    auto capped = planTextureArray(pointers, true, 8);
    check(capped.width == 8 && capped.height == 8);

    auto layers = resizedLayers(pointers, 2, 2);
    check(layers.getSize() == 3 * 2 * 2 * 4);
    if (layers.getSize() == 3 * 2 * 2 * 4)
    {
        check(layers[0] == 255 && layers[1] == 0, "layer 0 red");
        check(layers[16 + 2] == 255, "layer 1 blue");
        check(layers[32 + 1] == 255 && layers[32] == 0, "layer 2 green");
    }

    auto missing = ImageData {};
    auto withMissing = Vector<const ImageData*> {&images[0], &missing};
    check(planTextureArray(withMissing, true).empty());
};

auto tImageTexture = test("BlocksTextures/imageTextureKeepsItsChain") = []
{
    auto& device = Device::shared();
    if (!device.isValid())
        return;

    auto image = solidBc1(red565);
    auto texture = makeImageTexture(device, image, true);
    check(texture.isValid());
    check(texture.mipLevels() == 4);

    auto expected = device.supportsBlockCompression()
                        ? GPU::TextureFormat::BC1RGBASrgb
                        : GPU::TextureFormat::RGBA8UnormSrgb;
    check(texture.format() == expected);

    auto unaligned = solidBc1(red565, 2);
    auto decoded = makeImageTexture(device, unaligned, false);
    check(decoded.isValid());
    check(decoded.format() == GPU::TextureFormat::RGBA8Unorm,
          "level 0 not whole blocks: decoded on the CPU");

    check(!makeImageTexture(device, ImageData {}, false).isValid());
};

auto tArraySamples = test("BlocksTextures/arrayLayersSampleTheirImages") = []
{
    auto& device = Device::shared();
    if (!device.isValid())
        return;

    auto images =
        Vector<ImageData> {solidBc1(red565), solidBc1(green565), solidBc1(blue565)};
    auto pointers = pointersTo(images);
    auto array = makeTextureArray(device, pointers, false);
    check(array.isValid());
    if (!array.isValid())
        return;

    check(array.kind() == GPU::TextureType::TwoDArray);
    check(array.arrayLength() == 3);

    auto view = LayerView {array};
    check(near(view.colourOfLayer(0), 1.f, 0.f, 0.f), "layer 0 red");
    check(near(view.colourOfLayer(1), 0.f, 1.f, 0.f), "layer 1 green");
    check(near(view.colourOfLayer(2), 0.f, 0.f, 1.f), "layer 2 blue");
};
} // namespace BlocksTextureTests
