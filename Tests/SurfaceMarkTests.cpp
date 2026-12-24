#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace SurfaceMarkTests
{
namespace
{
constexpr auto pictureSize = 64;
constexpr auto ground = 0.5f;

bool isNear(float a, float b, float tolerance = 1e-4f)
{
    return std::abs(a - b) < tolerance;
}

SurfaceMarkSettings cleanMarks()
{
    auto settings = SurfaceMarkSettings {};
    settings.darkness = 0.8f;
    settings.holdSeconds = 2.f;
    settings.lifeSeconds = 8.f;
    settings.grain = 0.f;
    return settings;
}

// Straight up the middle of clip space, laid from second 0 at the bottom to
// second 1 at the top.
SurfaceMarkMesh stripUpTheMiddle()
{
    auto mesh = SurfaceMarkMesh {};
    const SurfaceMarkPoint points[] = {
        {{0.f, -1.f, 0.5f}, {-0.5f, 0.f, 0.f}, 1.f, 0.f},
        {{0.f, 1.f, 0.5f}, {-0.5f, 0.f, 0.f}, 1.f, 1.f}};
    mesh.addStrip({points, 2});
    return mesh;
}

struct MarkView final : GPU::GPUView
{
    explicit MarkView(const SurfaceMarkSettings& settings)
        : marks(stripUpTheMiddle(), settings)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, pictureSize, pictureSize});
    }

    void render(GPU::Frame& frame) override
    {
        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        pipeline.sampleCount = 1;
        ready = marks.prepare(pipeline);
        auto pass = frame.beginPass(
            GPU::RenderPassDescriptor {Color {ground, ground, ground}});
        marks.draw(pass, Mat4 {}, {0.f, 0.f, -10.f});
    }

    // The share of the ground's light left at a place in clip space.
    float leftAt(double seconds, float x, float y)
    {
        marks.setTime(seconds);
        auto image = renderToImage(1.f);
        auto pixel = image.at(static_cast<int>((0.5f + 0.5f * x) * image.width()),
                              static_cast<int>((0.5f - 0.5f * y) * image.height()));
        return pixel.g / ground;
    }

    SurfaceMarks marks;
    bool ready = false;
};

auto tStrip = test("SurfaceMarks/aStripFollowsItsPoints") = []
{
    auto mesh = SurfaceMarkMesh {};
    const SurfaceMarkPoint points[] = {
        {{0.f, 0.f, 0.f}, {0.2f, 0.f, 0.f}, 0.f, 1.f},
        {{0.f, 0.f, 3.f}, {0.2f, 0.f, 0.f}, 1.f, 2.f},
        {{0.f, 4.f, 3.f}, {0.2f, 0.f, 0.f}, 0.f, 3.f}};
    mesh.addStrip({points, 3});
    check(mesh.vertices.size() == 6);
    check(mesh.indices.size() == 12);
    check(mesh.vertices[2].position == Vec3 {0.2f, 0.f, 3.f}, "the left edge");
    check(mesh.vertices[2].across == -1.f);
    check(mesh.vertices[3].position == Vec3 {-0.2f, 0.f, 3.f}, "the right edge");
    check(isNear(mesh.vertices[2].along, 3.f));
    check(isNear(mesh.vertices[5].along, 7.f));
    check(isNear(mesh.vertices[4].width, 0.4f));
    check(mesh.vertices[4].seconds == 3.f);
};

auto tStripsApart = test("SurfaceMarks/stripsDoNotJoin") = []
{
    auto mesh = SurfaceMarkMesh {};
    const SurfaceMarkPoint points[] = {{{0.f, 0.f, 0.f}, {0.2f, 0.f, 0.f}},
                                       {{0.f, 0.f, 3.f}, {0.2f, 0.f, 0.f}}};
    mesh.addStrip({points, 1});
    check(mesh.vertices.empty() && mesh.indices.empty(), "one point is none");
    mesh.addStrip({points, 2});
    mesh.addStrip({points, 2});
    check(mesh.indices.size() == 12);
    check(*std::min_element(mesh.indices.begin() + 6, mesh.indices.end()) == 4u);
};

auto tFade = test("SurfaceMarks/fadeWithAge") = []
{
    auto settings = cleanMarks();
    check(surfaceMarkFade(settings, 5.f, 4.9f) == 0.f, "not laid yet");
    check(surfaceMarkFade(settings, 5.f, 5.f) == 1.f);
    check(surfaceMarkFade(settings, 5.f, 7.f) == 1.f, "held");
    check(isNear(surfaceMarkFade(settings, 5.f, 10.f), 0.5f));
    check(surfaceMarkFade(settings, 5.f, 14.f) == 0.f, "gone");
};

auto tLoop = test("SurfaceMarks/aLoopHasNoSeam") = []
{
    auto settings = cleanMarks();
    settings.loopSeconds = 10.f;

    for (auto birth: {0.5f, 6.f, 9.9f, 11.f})
        check(isNear(surfaceMarkFade(settings, birth, 0.001f),
                     surfaceMarkFade(settings, birth, 9.999f),
                     5e-3f));

    check(isNear(surfaceMarkFade(settings, 9.f, 1.f), 1.f),
          "laid at the end of the loop before");
    check(surfaceMarkFade(settings, 1.f, 0.999f) == 0.f,
          "gone before it is laid again");
};

auto tDrawn = test("SurfaceMarks/areDrawnAsFarAsTheyAreLaid") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = MarkView {cleanMarks()};
    auto dark = view.leftAt(0.5, 0.25f, -0.5f);
    check(view.ready);
    check(dark < 0.35f && dark > 0.1f, "laid already");
    check(view.leftAt(0.5, 0.25f, 0.5f) > 0.98f, "not reached yet");
    check(view.leftAt(1.0, 0.25f, 0.5f) < 0.35f, "reached");
    check(view.leftAt(1.0, 0.75f, 0.f) > 0.98f, "beside it");
    auto edge = view.leftAt(1.0, 0.42f, 0.f);
    check(edge > dark + 0.1f && edge < 0.98f, "its edge is soft");
    auto fading = view.leftAt(5.5, 0.25f, 0.f);
    check(fading > dark + 0.1f && fading < 0.98f, "half faded");
    check(view.leftAt(20.0, 0.25f, 0.f) > 0.98f, "gone");
    check(view.marks.getNumPipelines() == 1);
};

auto tDrawnLoop = test("SurfaceMarks/areDrawnAsTheCpuSaysInALoop") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = cleanMarks();
    settings.loopSeconds = 10.f;
    auto view = MarkView {settings};
    auto darkest = 1.f - view.leftAt(1.0, 0.25f, 0.f);

    for (auto now: {0.25f, 3.f, 6.f, 9.5f})
    {
        auto expected = surfaceMarkFade(settings, 0.5f, now);
        auto drawn = (1.f - view.leftAt(now, 0.25f, 0.f)) / darkest;
        check(isNear(drawn, expected, 0.05f));
    }
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tMarksPrecompiled = test("SurfaceMarks/theProgramIsPrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    auto program = SurfaceMarkProgram {};
    program.prepare(pipeline);
    check(program.isPrecompiled());
};
#endif
} // namespace
} // namespace SurfaceMarkTests
