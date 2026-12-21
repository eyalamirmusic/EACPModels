#include "GoldenImages.h"
#include "LargeShaderDevice.h"
#include "TraceScenes.h"
#include "TracedOverlayScene.h"

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/Codegen/PackedScalars.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Ray-traced ambient occlusion of a small scene, start to finish with the
// blocks' tracer and kernels: camera rays, closest hits made
// surface records, hemisphere rays from each (OcclusionRayKernel), any-hit
// visibility, its resolve, the denoiser over a few frames, and the composite onto
// a lambert-shaded picture of the same hits. Compared with
// Goldens/<family>/TraceAmbientOcclusion.png where this backend has one.
using namespace nano;
using namespace TraceScenes;
using namespace eacp::GPU;

namespace TraceRenderTests
{
namespace
{
constexpr auto imageWidth = 240;
constexpr auto imageHeight = 160;
constexpr auto samplesPerPixel = 4;
constexpr auto frames = 4;
constexpr auto occlusionRadius = 1.5f;

// The hit's normal turned toward the ray that found it.
Float3 facingNormal(const Float3& normal, const Float3& direction)
{
    return select(dot(normal, direction) > 0.f, -normal, normal);
}

// The hits shaded by one light, grey with a sky behind: the picture the
// occlusion is composited onto.
struct LambertKernel final : ComputeProgram
{
    LambertKernel() { compile(); }

    void define() override
    {
        auto p = threadId2();
        auto index = p.y() * gridWidth() + p.x();
        auto hit = hits.read4(index * 2u);
        auto direction = primary.read4(index * 2u + 1u).xyz();
        auto normal = facingNormal(hit.xyz(), direction);
        auto light = normalize(float3(constant(0.4f), 1.f, 0.3f));
        auto diffuse = max(dot(normal, light), 0.f) * 0.55f + 0.45f;
        auto surface = float3(constant(0.85f), 0.8f, 0.75f) * diffuse;
        auto sky = float3(constant(0.55f), 0.7f, 0.9f);
        write(image, p, float4(select(hit.w() >= 0.f, surface, sky), 1.f));
    }

    Uniform<InputBuffer> primary;
    Uniform<InputBuffer> hits;
    Uniform<StorageTexture2D<TextureFormat::RGBA16Float>> image;

    EACP_SHADER(primary, hits, image)
};

TraceScene occlusionScene()
{
    auto scene = TraceScene {};
    scene.meshes.add(groundMesh(30.f));
    scene.meshes.add(boxMesh());
    scene.meshes.add(sphereMesh(24, 36));

    auto place = [&](int mesh, const Mat4& transform)
    {
        auto instance = TraceInstance {};
        instance.mesh = mesh;
        instance.transform = transform;
        instance.id = static_cast<std::uint32_t>(scene.instances.size());
        scene.instances.add(instance);
    };

    place(0, Mat4 {});
    place(1, placement({0.f, 0.5f, 0.f}, 0.5f, 0.f, {1.f, 1.f, 1.f}));
    place(1, placement({1.5f, 0.8f, -0.8f}, 0.2f, 0.f, {0.6f, 1.6f, 0.6f}));
    place(2, placement({-1.4f, 0.5f, 0.5f}, 0.f, 0.f, {0.5f, 0.5f, 0.5f}));
    place(1, placement({-0.2f, 1.25f, -1.6f}, 0.f, 0.f, {3.f, 0.1f, 1.f}));
    return scene;
}

TraceCamera occlusionCamera()
{
    return TraceCamera::lookAt({3.4f, 2.8f, 4.4f},
                               {0.f, 0.4f, 0.f},
                               {0.f, 1.f, 0.f},
                               0.75f,
                               static_cast<float>(imageWidth)
                                   / static_cast<float>(imageHeight));
}

Texture storageTexture(int width, int height)
{
    auto descriptor = TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.computeWrite = true;
    return Device::shared().makeTexture(descriptor);
}

Buffer storageBuffer(std::int64_t bytes)
{
    return Device::shared().makeBuffer(bytes, BufferUsage::Storage);
}

enum class Encoding
{
    Linear,
    Gamma
};

float encoded(float linear, Encoding encoding)
{
    auto clamped = std::clamp(linear, 0.f, 1.f);
    return encoding == Encoding::Gamma ? std::pow(clamped, 1.f / 2.2f) : clamped;
}

eacp::Graphics::Image imageOf(const Texture& texture, Encoding encoding)
{
    auto halves = Vector<std::uint16_t>(texture.width() * texture.height() * 4);
    texture.read(halves.data());

    auto image = eacp::Graphics::Image(texture.width(), texture.height());

    for (int y = 0; y < texture.height(); ++y)
        for (int x = 0; x < texture.width(); ++x)
        {
            auto at = (y * texture.width() + x) * 4;
            auto channel = [&](int c)
            { return encoded(halfToFloat(halves[at + c]), encoding); };
            image.set(x, y, {channel(0), channel(1), channel(2), 1.f});
        }

    return image;
}

struct Rendered
{
    eacp::Graphics::Image composite;
    eacp::Graphics::Image occlusion;
};

Rendered renderOcclusion()
{
    auto pixels = imageWidth * imageHeight;
    auto rayCount = pixels * samplesPerPixel;

    auto tracer = makeTracer();
    tracer->setScene(occlusionScene());

    auto primary =
        storageBuffer(static_cast<std::int64_t>(sizeof(TraceRay)) * pixels);
    auto hits = storageBuffer(traceResultBytes(TraceQuery::ClosestHit, pixels));
    auto bounces =
        storageBuffer(static_cast<std::int64_t>(sizeof(TraceRay)) * rayCount);
    auto visibility = storageBuffer(traceResultBytes(TraceQuery::AnyHit, rayCount));
    auto surfaces =
        storageBuffer(static_cast<std::int64_t>(sizeof(Vec4)) * pixels * 2);
    auto signal = storageBuffer(static_cast<std::int64_t>(sizeof(Vec4)) * pixels);
    auto scene = storageTexture(imageWidth, imageHeight);
    auto composite = storageTexture(imageWidth, imageHeight);

    auto cameraRays = CameraRayKernel {};
    auto hitSurfaces = HitSurfaceKernel {};
    auto occlusionRays = OcclusionRayKernel {};
    auto occlusionSignal = VisibilityResolveKernel {};
    auto lambert = LambertKernel {};
    auto compose = TraceCompositeKernel {};

    for (auto* kernel: Array<ComputeProgram*, 6> {&cameraRays,
                                                  &hitSurfaces,
                                                  &occlusionRays,
                                                  &occlusionSignal,
                                                  &lambert,
                                                  &compose})
        kernel->prepare();

    auto denoiser = TraceDenoiser {};
    denoiser.resize(imageWidth, imageHeight);

    for (int frame = 0; frame < frames; ++frame)
    {
        auto commands = Device::shared().makeCommandBuffer();
        tracer->prepare(commands);

        {
            auto pass = commands.beginCompute();
            cameraRays.rays = primary;
            cameraRays.setCamera(occlusionCamera());
            pass.dispatch(cameraRays, imageWidth, imageHeight);

            tracer->trace(pass, TraceQuery::ClosestHit, {&primary, pixels}, hits);

            hitSurfaces.rays = primary;
            hitSurfaces.hits = hits;
            hitSurfaces.surfaces = surfaces;
            pass.dispatch(hitSurfaces, pixels);

            occlusionRays.common.set(
                surfaces, bounces, samplesPerPixel, frame, 1e-3f, 0.f);
            occlusionRays.parameters = Vec4 {occlusionRadius, 0.f, 0.f, 0.f};
            pass.dispatch(occlusionRays, imageWidth * samplesPerPixel, imageHeight);

            tracer->trace(
                pass, TraceQuery::AnyHit, {&bounces, rayCount}, visibility);

            occlusionSignal.visibility = visibility;
            occlusionSignal.surfaces = surfaces;
            occlusionSignal.signal = signal;
            occlusionSignal.samples = static_cast<std::uint32_t>(samplesPerPixel);
            occlusionSignal.lanes = 1u;
            pass.dispatch(occlusionSignal, imageWidth, imageHeight);

            denoiser.denoise(pass, signal, surfaces, 2);

            lambert.primary = primary;
            lambert.hits = hits;
            lambert.image = scene;
            pass.dispatch(lambert, imageWidth, imageHeight);

            compose.traced.set(*denoiser.result(), 1.f, 0.f);
            compose.scene = scene;
            compose.target = composite;
            pass.dispatch(compose, imageWidth, imageHeight);
        }

        commands.commit();
    }

    return {imageOf(composite, Encoding::Gamma),
            imageOf(*denoiser.result(), Encoding::Linear)};
}

// Where a world point lands in the picture.
eacp::Graphics::Color colourAt(const eacp::Graphics::Image& image, const Vec3& point)
{
    auto camera = occlusionCamera();
    auto toPoint = point - camera.eye;
    auto depth = eacp::Maths::dot(toPoint, camera.forward);
    auto u = eacp::Maths::dot(toPoint, camera.right)
             / (depth * eacp::Maths::dot(camera.right, camera.right));
    auto v = eacp::Maths::dot(toPoint, camera.up)
             / (depth * eacp::Maths::dot(camera.up, camera.up));
    auto x = static_cast<int>((u + 1.f) * 0.5f * static_cast<float>(imageWidth));
    auto y = static_cast<int>((1.f - v) * 0.5f * static_cast<float>(imageHeight));
    return image.at(std::clamp(x, 0, imageWidth - 1),
                    std::clamp(y, 0, imageHeight - 1));
}
} // namespace
} // namespace TraceRenderTests

using namespace TraceRenderTests;

auto tOcclusion = test("TraceRender/ambientOcclusionOfASimpleScene") = []
{
    if (!drawsLargeShaders())
        return;

    auto rendered = renderOcclusion();
    check(rendered.composite.isValid() && rendered.occlusion.isValid());

    if (!rendered.composite.isValid())
        return;

    GoldenImages::saveRender(rendered.occlusion, "TraceAmbientOcclusionSignal");

    auto open = colourAt(rendered.occlusion, {2.5f, 0.f, 2.5f});
    auto crease = colourAt(rendered.occlusion, {0.45f, 0.02f, 0.75f});
    auto underShelf = colourAt(rendered.occlusion, {-0.2f, 0.02f, -1.6f});
    auto sky = rendered.composite.at(imageWidth / 2, 2);

    auto measured = eacp::Strings::format(
        "open {}, crease {}, under the shelf {}", open.r, crease.r, underShelf.r);
    check(open.r > 0.9f, "open ground sees the whole sky: " + measured);
    check(crease.r < open.r - 0.15f,
          "the ground by the cube is occluded: " + measured);
    check(underShelf.r < crease.r, "and under the shelf more so: " + measured);
    check(sky.b > sky.r, "the sky passes through the composite");

    auto family = GoldenImages::backendFamily();
    auto golden = GoldenImages::loadGolden(family, "TraceAmbientOcclusion");

    if (!golden.isValid() && !GoldenImages::updatingGoldens())
    {
        GoldenImages::saveRender(rendered.composite, "TraceAmbientOcclusion");
        eacp::Console::print(eacp::Strings::format(
            "TraceAmbientOcclusion: no {} golden yet, compared nothing", family));
        return;
    }

    auto tolerance = GoldenImages::Tolerance {};
    tolerance.meanError = 2.f;
    check(GoldenImages::matchesGolden(
        rendered.composite, "TraceAmbientOcclusion", tolerance));
};

auto tOverlaySurfaces = test("TraceRender/overlaySurfacesOnlyWhereDrawnOver") = []
{
    namespace Overlay = TracedOverlayScene;

    if (!drawsLargeShaders())
        return;

    auto gBuffers = Overlay::GBuffers {};
    auto& device = Device::shared();
    auto records = device.makeBuffer(static_cast<std::int64_t>(sizeof(Vec4))
                                         * traceSurfaceRecordCount * Overlay::side
                                         * Overlay::side,
                                     BufferUsage::Storage);

    auto kernel = GBufferOverlaySurfaceKernel {};
    kernel.prepare();
    check(kernel.isValid(), "the overlay surface kernel");

    if (!kernel.isValid())
        return;

    kernel.camera.set(Overlay::camera());
    kernel.surfaceImage = gBuffers.frontSurface;
    kernel.motionImage = gBuffers.frontMotion;
    kernel.behindMotionImage = gBuffers.behindMotion;
    kernel.surfaces = records;
    auto full = static_cast<float>(Overlay::side);
    kernel.fullSize = Vec4 {full, full, 0.f, 0.f};

    auto commands = device.makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        pass.dispatch(kernel, Overlay::side, Overlay::side);
    }

    commands.commit();

    auto surfaces = Overlay::recordsOf(
        records, traceSurfaceRecordCount * Overlay::side * Overlay::side);
    auto wrong = 0;

    for (int y = 0; y < Overlay::side; ++y)
    {
        for (int x = 0; x < Overlay::side; ++x)
        {
            auto pixel = y * Overlay::side + x;
            const auto& normalAndDepth = surfaces[pixel * 2];

            auto expected = Overlay::drawnOverAt(x) ? Overlay::frontDepth : -1.f;
            auto depthRight = std::abs(normalAndDepth.w - expected) < 1e-4f;
            auto facesViewer = normalAndDepth.z > 0.99f;

            if (!depthRight || !facesViewer)
                ++wrong;
        }
    }

    check(wrong == 0,
          "a surface only where the front lies nearer than the opaque one");
};
