#include "LargeShaderDevice.h"
#include "TraceScenes.h"
#include "TracedOverlayScene.h"

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/GPU/Codegen/PackedScalars.h>

#include <algorithm>
#include <cmath>
#include <numbers>

// The tracer on the device, ray for ray against the brute-force reference
// (TraceScenes.h) on every path eacp traces on here: hardware ray queries
// where the device has them, then its compute fallback, forced. Then the
// kernels around the trace, and the denoiser on a known signal. Each case
// skips without a device.
using namespace nano;
using namespace TraceScenes;
using eacp::GPU::Buffer;
using eacp::GPU::BufferUsage;
using eacp::GPU::Device;

namespace TraceDeviceTests
{
namespace
{
template <typename T>
Buffer storageOf(const Vector<T>& values)
{
    return Device::shared().makeBuffer(values, BufferUsage::Storage);
}

template <typename T>
Vector<T> readBack(const Buffer& buffer, int count)
{
    auto values = Vector<T>(count);
    buffer.read(values.data(), static_cast<std::int64_t>(sizeof(T)) * count);
    return values;
}

Vector<Vec4> filled(int count, const Vec4& value)
{
    auto values = Vector<Vec4> {};
    values.resize(count, value);
    return values;
}

template <typename Record>
void recordAndWait(Record&& record)
{
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        record(pass);
    }

    commands.commit();
}

struct Traced
{
    Vector<TraceHit> hits;
    Vector<float> visibility;
};

// Both queries over the rays, after preparing what the tracer staged.
Traced traceOnDevice(Tracer& tracer,
                     const Vector<TraceRay>& rays,
                     const TraceOptions& options = {})
{
    auto& device = Device::shared();
    auto rayBuffer = storageOf(rays);
    auto hits = device.makeBuffer(
        traceResultBytes(TraceQuery::ClosestHit, rays.size()), BufferUsage::Storage);
    auto visibility = device.makeBuffer(
        traceResultBytes(TraceQuery::AnyHit, rays.size()), BufferUsage::Storage);
    auto traced = TraceRays {&rayBuffer, rays.size()};

    auto commands = device.makeCommandBuffer();
    tracer.prepare(commands);

    {
        auto pass = commands.beginCompute();
        tracer.trace(pass, TraceQuery::ClosestHit, traced, hits, options);
        tracer.trace(pass, TraceQuery::AnyHit, traced, visibility, options);
    }

    commands.commit();
    return {readBack<TraceHit>(hits, rays.size()),
            readBack<float>(visibility, rays.size())};
}

// Where float rounding may land a ray either way: on a triangle's edge, at
// the end of its interval, or on two surfaces at the same distance.
bool grazes(const TraceHit& hit, const TraceRay& ray)
{
    constexpr auto edge = 1e-4f;
    auto w = 1.f - hit.u - hit.v;
    auto nearEnd = std::abs(hit.distance - ray.tMax)
                   <= 1e-4f * std::max(1.f, std::abs(ray.tMax));
    return hit.isHit() && (std::min({hit.u, hit.v, w}) < edge || nearEnd);
}

bool closeDistance(float a, float b)
{
    return std::abs(a - b) <= 1e-4f * std::max(1.f, std::abs(a));
}

bool sameClosestHit(const TraceHit& a, const TraceHit& b)
{
    if (a.isHit() != b.isHit() || a.triangle != b.triangle
        || a.instance != b.instance)
        return false;

    if (!a.isHit())
        return a.distance == b.distance && a.triangle == -1.f && a.instance == -1.f;

    return closeDistance(a.distance, b.distance) && std::abs(a.u - b.u) < 1e-3f
           && std::abs(a.v - b.v) < 1e-3f && length(a.normal - b.normal) < 1e-4f;
}

bool excused(const TraceHit& a, const TraceHit& b, const TraceRay& ray)
{
    auto tie = a.isHit() && b.isHit() && closeDistance(a.distance, b.distance);
    return tie || grazes(a, ray) || grazes(b, ray);
}

int allowedGrazing(int rays)
{
    return std::max(2, rays / 1000);
}

// The tracer's hits and visibility against the reference's, ray for ray, with
// a few grazing rays excused. Returns how many rays the reference says hit.
int expectReference(Tracer& tracer,
                    const TraceScene& scene,
                    const Vector<TraceRay>& rays,
                    std::string_view what,
                    const TraceOptions& options = {})
{
    auto traced = traceOnDevice(tracer, rays, options);
    check(tracer.isReady(), what);

    auto reference = referenceOf(scene);
    auto hits = 0;
    auto grazing = 0;
    auto unexcused = 0;
    auto visibilityDiffers = 0;

    for (int i = 0; i < rays.size(); ++i)
    {
        auto expected = bruteForceClosest(reference, rays[i], options.mask);
        const auto& actual = traced.hits[i];
        auto expectedVisibility = expected.isHit() ? 0.f : 1.f;
        hits += expected.isHit() ? 1 : 0;
        visibilityDiffers += traced.visibility[i] != expectedVisibility ? 1 : 0;

        if (sameClosestHit(expected, actual))
            continue;

        if (excused(expected, actual, rays[i]))
        {
            ++grazing;
            continue;
        }

        if (++unexcused <= 4)
            eacp::LOG("TraceDevice: ",
                      what,
                      ": ray ",
                      i,
                      " reference (",
                      expected.distance,
                      ", triangle ",
                      expected.triangle,
                      ", instance ",
                      expected.instance,
                      ") device (",
                      actual.distance,
                      ", triangle ",
                      actual.triangle,
                      ", instance ",
                      actual.instance,
                      ")");
    }

    check(unexcused == 0, what);
    check(grazing <= allowedGrazing(rays.size()), what);
    check(visibilityDiffers <= allowedGrazing(rays.size()), what);
    eacp::LOG("TraceDevice: ",
              what,
              ": ",
              hits,
              " of ",
              rays.size(),
              " rays hit, ",
              grazing,
              " grazing, ",
              visibilityDiffers,
              " visibility differences");
    return hits;
}

// The closest hits a frame's own pass traces, prepared in that frame.
Vector<TraceHit> traceInFrame(Tracer& tracer, const Vector<TraceRay>& rays)
{
    auto rayBuffer = storageOf(rays);
    auto hits = Device::shared().makeBuffer(
        traceResultBytes(TraceQuery::ClosestHit, rays.size()), BufferUsage::Storage);

    auto view = TracedOverlayScene::FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = [&](GPU::Frame& frame)
    {
        tracer.prepare(frame);
        auto pass = frame.beginCompute("Trace");
        tracer.trace(pass, TraceQuery::ClosestHit, {&rayBuffer, rays.size()}, hits);
    };
    view.renderToImage(1.f);
    return readBack<TraceHit>(hits, rays.size());
}

int countDifferent(const Vector<TraceHit>& a, const Vector<TraceHit>& b)
{
    auto different = 0;

    for (int i = 0; i < a.size(); ++i)
        different += sameClosestHit(a[i], b[i]) ? 0 : 1;

    return different;
}

// Device::setRayQueryFallback for one run, put back as it was when it ends.
struct ScopedRayQueryPath
{
    explicit ScopedRayQueryPath(bool fallback)
        : wasForced(Device::shared().supportsRayQueries()
                    && Device::shared().usesRayQueryFallback())
    {
        Device::shared().setRayQueryFallback(fallback);
    }

    ~ScopedRayQueryPath() { Device::shared().setRayQueryFallback(wasForced); }

    ScopedRayQueryPath(const ScopedRayQueryPath&) = delete;
    ScopedRayQueryPath& operator=(const ScopedRayQueryPath&) = delete;

    bool wasForced;
};

// The body once on hardware ray queries, where the device has them and the
// environment does not force the fallback, then on the fallback, forced
// before the body makes its structures and prepares its kernels.
template <typename Body>
auto onEveryPath(Body body)
{
    return [body]
    {
        auto& device = Device::shared();

        if (!drawsLargeShaders())
            return;

        if (device.supportsRayQueries() && !device.usesRayQueryFallback())
        {
            eacp::LOG("TraceDevice: hardware ray queries on ", device.name());
            auto path = ScopedRayQueryPath {false};
            body();
        }

        eacp::LOG("TraceDevice: the compute fallback on ", device.name());
        auto path = ScopedRayQueryPath {true};
        body();
    };
}

// randomRays, then rays that are inactive (tMax at or below tMin) and must
// miss.
Vector<TraceRay> raysWithInactive(int count, std::uint32_t seed)
{
    auto rays = randomRays(count, seed);

    for (int i = 0; i < 16; ++i)
    {
        auto ray = rays[i];
        ray.tMin = 0.5f;
        ray.tMax = i % 2 == 0 ? 0.5f : 0.25f;
        rays.add(ray);
    }

    return rays;
}

// A mesh with no triangles, placed first: the top level holds only the rest.
TraceScene sceneWithAnEmptyMesh()
{
    auto scene = mixedScene(19);
    scene.meshes.add(TraceMesh {});
    auto instance = TraceInstance {};
    instance.mesh = scene.meshes.size() - 1;
    instance.id = 7u;
    scene.instances.insert(0, instance);
    return scene;
}

void moveInstances(TraceScene& scene, float time)
{
    for (int i = 1; i < scene.instances.size(); ++i)
    {
        auto& transform = scene.instances[i].transform;
        transform =
            Mat4::translation(
                {std::sin(time + static_cast<float>(i)) * 0.5f, 0.2f * time, 0.f})
            * transform * Mat4::rotationX(time * 0.4f);
    }
}

float luminanceAt(const Vector<Vec4>& pixels, int width, int x, int y)
{
    return pixels[y * width + x].x;
}

float spreadOf(const Vector<Vec4>& pixels, int width, int x0, int x1, int y0, int y1)
{
    auto sum = 0.f;
    auto squares = 0.f;
    auto count = 0.f;

    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            auto value = luminanceAt(pixels, width, x, y);
            sum += value;
            squares += value * value;
            count += 1.f;
        }

    auto mean = sum / count;
    return std::sqrt(std::max(squares / count - mean * mean, 0.f));
}

float meanOf(const Vector<Vec4>& pixels, int width, int x0, int x1, int y0, int y1)
{
    auto sum = 0.f;
    auto count = 0.f;

    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            sum += luminanceAt(pixels, width, x, y);
            count += 1.f;
        }

    return sum / count;
}
} // namespace
} // namespace TraceDeviceTests

using namespace TraceDeviceTests;

#if defined(__EMSCRIPTEN__)
// On the web this suite only runs as a page with WebGPU, so a case skipping
// for want of a device would hide that the kernels never ran there.
auto tWebDevice = test("TraceDevice/theWebPageHasADevice") = []
{ check(Device::shared().isValid()); };
#endif

auto tDeviceScenes = test("TraceDevice/hitsMatchTheReference") = onEveryPath(
    []
    {
        for (auto seed: {7u, 13u})
        {
            auto scene = mixedScene(seed);
            auto tracer = Tracer {};
            check(tracer.setScene(scene), "the mixed scene");

            auto rays = raysWithInactive(4096, seed + 4u);
            auto hits = expectReference(tracer, scene, rays, "mixed scene");
            check(hits > rays.size() / 3, "most rays reach something");
            check(hits < rays.size(), "and some miss");
        }

        auto scene = sceneWithAnEmptyMesh();
        auto tracer = Tracer {};
        check(tracer.setScene(scene), "with an empty mesh");
        expectReference(tracer, scene, randomRays(2048, 41), "with an empty mesh");
    });

auto tDeviceMasks = test("TraceDevice/masksHideInstances") = onEveryPath(
    []
    {
        auto scene = mixedScene();
        auto tracer = Tracer {};
        check(tracer.setScene(scene));
        auto rays = randomRays(2048, 29);

        for (auto mask: {1u, 2u, 4u, 6u, 0u})
        {
            auto options = TraceOptions {};
            options.mask = mask;
            expectReference(tracer, scene, rays, "masked", options);
        }

        auto options = TraceOptions {};
        options.mask = 2u;
        auto hitOtherMask = false;

        for (const auto& hit: traceOnDevice(tracer, rays, options).hits)
            hitOtherMask =
                hitOtherMask || (hit.isHit() && (hit.instanceId() - 100) % 3 != 1);

        check(!hitOtherMask, "only the instances carrying bit 2");
    });

auto tDeviceRefit = test("TraceDevice/refitsMatchTheReference") = onEveryPath(
    []
    {
        auto scene = mixedScene();
        auto tracer = Tracer {};
        check(tracer.setScene(scene));
        auto rays = randomRays(2048, 37);
        expectReference(tracer, scene, rays, "before moving");

        for (int frame = 1; frame <= 2; ++frame)
        {
            moveInstances(scene, static_cast<float>(frame) * 0.5f);
            check(tracer.updateInstances(scene.instances));
            expectReference(tracer, scene, rays, "moved instances");
        }

        auto& soup = scene.meshes[0];

        for (auto& position: soup.positions)
            position = position * 1.3f + Vec3 {0.1f, -0.2f, 0.05f};

        check(tracer.updateMeshPositions(0, soup.positions));
        expectReference(tracer, scene, rays, "moved mesh positions");

        moveInstances(scene, 1.5f);
        check(tracer.updateInstances(scene.instances));
        expectReference(tracer, scene, rays, "moved positions and instances");

        auto fewer = scene.instances;
        fewer.pop_back();
        check(!tracer.updateInstances(fewer),
              "a different set of instances is refused");
    });

auto tRecordsWritten = test(
    "TraceDevice/framesWriteOnlyMovedInstancesAndTraceThemAtOnce") =
    onEveryPath(
        []
        {
            auto scene = mixedScene();
            auto tracer = Tracer {};
            check(tracer.setScene(scene));
            auto rays = randomRays(2048, 41);
            auto instances = static_cast<int>(scene.instances.size());

            for (int i = 0; i < GPU::StreamingBuffers::framesInFlight; ++i)
            {
                traceInFrame(tracer, rays);
                check(tracer.instanceRecordsWritten() > 0,
                      "each frame in flight takes the scene once");
            }

            check(tracer.updateInstances(scene.instances));
            check(tracer.isReady(), "nothing moved, so nothing to refit");
            traceInFrame(tracer, rays);
            check(tracer.instanceRecordsWritten() == 0, "and nothing to write");

            auto& moved = scene.instances[instances / 2];
            moved.transform =
                Mat4::translation({0.7f, 0.2f, -0.4f}) * moved.transform;
            check(tracer.updateInstances(scene.instances));
            check(!tracer.isReady(), "a moved instance waits for its refit");

            auto fresh = Tracer {};
            check(fresh.setScene(scene));
            auto expected = traceInFrame(fresh, rays);

            for (int i = 0; i < GPU::StreamingBuffers::framesInFlight; ++i)
            {
                auto traced = traceInFrame(tracer, rays);
                check(tracer.instanceRecordsWritten() == 1,
                      "only the moved instance is written");
                check(countDifferent(traced, expected) <= 2,
                      "it is traced where it now is");
            }

            traceInFrame(tracer, rays);
            check(tracer.instanceRecordsWritten() == 0, "until every frame has it");
        });

auto tDeviceEmpty = test("TraceDevice/anEmptySceneMisses") = onEveryPath(
    []
    {
        auto tracer = Tracer {};
        check(tracer.setScene({}));

        auto rays = randomRays(256);
        auto traced = traceOnDevice(tracer, rays);
        check(tracer.isReady());

        auto missed = true;

        for (int i = 0; i < rays.size(); ++i)
            missed =
                missed && !traced.hits[i].isHit() && traced.hits[i].triangle == -1.f
                && traced.hits[i].instance == -1.f && traced.visibility[i] == 1.f;

        check(missed);
    });

auto tMakeTracer = test("TraceDevice/aTracerNeedsADevice") = []
{
    auto tracer = makeTracer();
    check((tracer != nullptr) == Device::shared().isValid());
};

auto tWideMasks = test("TraceDevice/masksAboveEightBitsAreRefused") = []
{
    if (!drawsLargeShaders())
        return;

    auto tracer = Tracer {};
    auto scene = mixedScene();
    check(tracer.setScene(scene));

    auto wide = scene;
    wide.instances[0].mask = maxTraceMask + 1u;
    check(!tracer.updateInstances(wide.instances), "a refit with a ninth bit");
    check(tracer.updateInstances(scene.instances), "and the scene kept");
    check(!tracer.setScene(wide), "a scene with a ninth bit");
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
// Both forms of each kernel come with the build: the hardware one (on D3D12
// Shader Model 6.5 DXIL, which FXC cannot make) and the fallback's.
auto tDevicePrecompiled = test("TraceDevice/rayQueryKernelsArePrecompiled") =
    onEveryPath(
        []
        {
            auto closestHit = RayQueryClosestHitKernel {};
            closestHit.prepare();
            check(closestHit.isPrecompiled() && closestHit.isValid(),
                  "the closest-hit kernel");

            auto anyHit = RayQueryAnyHitKernel {};
            anyHit.prepare();
            check(anyHit.isPrecompiled() && anyHit.isValid(), "the any-hit kernel");
        });
#endif

auto tCameraKernel = test("TraceDevice/cameraRaysMatchTheCpu") = []
{
    if (!drawsLargeShaders())
        return;

    auto width = 37;
    auto height = 21;
    auto camera = TraceCamera::lookAt(
        {1.f, 2.f, 6.f}, {0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, 0.9f, 1.6f);

    auto kernel = CameraRayKernel {};
    kernel.prepare();
    check(kernel.isValid());

    auto rays = Device::shared().makeBuffer(
        static_cast<std::int64_t>(sizeof(TraceRay)) * width * height,
        BufferUsage::Storage);
    kernel.rays = rays;
    kernel.setCamera(camera);
    recordAndWait([&](auto& pass) { pass.dispatch(kernel, width, height); });

    auto written = readBack<TraceRay>(rays, width * height);
    auto agree = true;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto expected = camera.rayThrough(x, y, width, height);
            const auto& actual = written[y * width + x];
            agree = agree && length(expected.origin - actual.origin) < 1e-5f
                    && length(expected.direction - actual.direction) < 1e-4f;
        }

    check(agree);
};

auto tDenoise = test("TraceDevice/denoiserSmoothsNoiseAndKeepsEdges") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto width = 64;
    constexpr auto height = 32;
    auto random = std::mt19937 {5};
    auto signal = Vector<Vec4> {};
    auto guide = Vector<Vec4> {};

    // The left half faces up at 0.25, the right half sideways at 0.75, each
    // with noise; the top rows are empty.
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto left = x < width / 2;
            auto value = (left ? 0.25f : 0.75f) + uniform(random, -0.2f, 0.2f);
            signal.add({value, value, value, 1.f});

            if (y < 4)
                guide.add({0.f, 0.f, 0.f, -1.f});
            else
                guide.add(left ? Vec4 {0.f, 1.f, 0.f, 5.f}
                               : Vec4 {1.f, 0.f, 0.f, 5.f});
        }

    auto signalBuffer = storageOf(signal);
    auto guideBuffer = storageOf(guide);
    auto denoiser = TraceDenoiser {};
    check(denoiser.resize(width, height));

    recordAndWait([&](auto& pass)
                  { denoiser.denoise(pass, signalBuffer, guideBuffer, 1); });

    check(denoiser.result() != nullptr && denoiser.resultBuffer() != nullptr);

    if (denoiser.resultBuffer() == nullptr)
        return;

    auto output = readBack<Vec4>(*denoiser.resultBuffer(), width * height);
    auto inputSpread = spreadOf(signal, width, 4, 28, 8, 28);
    auto outputSpread = spreadOf(output, width, 4, 28, 8, 28);
    check(outputSpread < inputSpread * 0.4f, "the noise mostly gone");

    auto leftMean = meanOf(output, width, 4, 28, 8, 28);
    auto rightMean = meanOf(output, width, 36, 60, 8, 28);
    check(std::abs(leftMean - 0.25f) < 0.05f);
    check(std::abs(rightMean - 0.75f) < 0.05f);

    auto edgeLeft = meanOf(output, width, 31, 32, 8, 28);
    auto edgeRight = meanOf(output, width, 32, 33, 8, 28);
    check(edgeRight - edgeLeft > 0.35f, "the two surfaces not blended at the edge");

    auto emptyKept = true;

    for (int x = 0; x < width; ++x)
        emptyKept = emptyKept && output[x].x == signal[x].x;

    check(emptyKept, "an empty pixel passes through");
};

auto tAccumulate = test("TraceDevice/historyAccumulatesWhileTheSurfaceStays") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto width = 16;
    constexpr auto height = 16;
    auto guide = filled(width * height, {0.f, 0.f, 1.f, 2.f});
    auto guideBuffer = storageOf(guide);
    auto denoiser = TraceDenoiser {};
    check(denoiser.resize(width, height));

    auto settings = TraceDenoiserSettings {};
    settings.iterations = 0;

    for (int frame = 0; frame < 4; ++frame)
    {
        auto value = frame % 2 == 0 ? 1.f : 0.f;
        auto signal = storageOf(filled(width * height, {value, value, value, 1.f}));
        recordAndWait([&](auto& pass)
                      { denoiser.denoise(pass, signal, guideBuffer, 1, settings); });
    }

    auto output = readBack<Vec4>(*denoiser.resultBuffer(), width * height);
    check(std::abs(output[0].x - 0.5f) < 1e-3f, "the mean of four frames");
    check(std::abs(output[0].w - 4.f) < 1e-3f, "four frames of history");

    denoiser.reset();
    auto fresh = storageOf(filled(width * height, {1.f, 1.f, 1.f, 1.f}));
    recordAndWait([&](auto& pass)
                  { denoiser.denoise(pass, fresh, guideBuffer, 1, settings); });
    output = readBack<Vec4>(*denoiser.resultBuffer(), width * height);
    check(std::abs(output[0].x - 1.f) < 1e-3f, "reset forgets");
};

auto tFireflies = test("TraceDevice/loneBrightSampleDimmedSharedHighlightKept") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto width = 16;
    constexpr auto height = 16;
    auto guideBuffer = storageOf(filled(width * height, {0.f, 0.f, 1.f, 2.f}));
    auto values = filled(width * height, {0.2f, 0.2f, 0.2f, 1.f});
    auto lone = 5 * width + 4;
    values[lone] = {10.f, 10.f, 10.f, 1.f};

    for (int y = 10; y < 12; ++y)
        for (int x = 10; x < 12; ++x)
            values[y * width + x] = {5.f, 5.f, 5.f, 1.f};

    auto signal = storageOf(values);

    auto denoiseOnce = [&](bool suppress)
    {
        auto denoiser = TraceDenoiser {};
        check(denoiser.resize(width, height));
        auto settings = TraceDenoiserSettings {};
        settings.iterations = 0;
        settings.suppressFireflies = suppress;
        recordAndWait([&](auto& pass)
                      { denoiser.denoise(pass, signal, guideBuffer, 1, settings); });
        return readBack<Vec4>(*denoiser.resultBuffer(), width * height);
    };

    auto suppressed = denoiseOnce(true);
    check(std::abs(suppressed[lone].x - 0.2f) < 1e-3f, "the lone sample dimmed");
    check(std::abs(suppressed[10 * width + 10].x - 5.f) < 1e-3f,
          "a highlight its neighbours share kept");
    check(std::abs(suppressed[0].x - 0.2f) < 1e-3f, "the rest untouched");

    auto kept = denoiseOnce(false);
    check(std::abs(kept[lone].x - 10.f) < 1e-3f, "off, the lone sample stays");
};

namespace TraceDeviceTests
{
namespace
{
// Surface records (TraceSurfaces.h) for a row of pixels, each facing `normal`
// at view depth 3 with the given roughness, the last pixel empty.
Vector<Vec4> surfaceRow(int count, const Vec3& normal, float roughness)
{
    auto records = Vector<Vec4> {};

    for (int i = 0; i < count; ++i)
    {
        auto empty = i == count - 1;
        records.add({normal.x, normal.y, normal.z, empty ? -1.f : 3.f});
        records.add({static_cast<float>(i), 0.f, 0.f, roughness});
    }

    return records;
}

Vector<TraceRay> raysOf(const Buffer& buffer, int count)
{
    return readBack<TraceRay>(buffer, count);
}

Buffer rayBuffer(int count)
{
    return Device::shared().makeBuffer(
        static_cast<std::int64_t>(sizeof(TraceRay)) * count, BufferUsage::Storage);
}

bool isActive(const TraceRay& ray)
{
    return ray.tMax > ray.tMin;
}
} // namespace
} // namespace TraceDeviceTests

auto tOcclusionRays = test("TraceDevice/occlusionRaysMatchTheCpu") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto pixels = 8;
    constexpr auto samples = 3;
    constexpr auto frame = 5;
    auto normal = normalize(Vec3 {0.3f, 0.9f, -0.2f});
    auto surfaces = storageOf(surfaceRow(pixels, normal, 1.f));
    auto rays = rayBuffer(pixels * samples);

    auto kernel = OcclusionRayKernel {};
    kernel.prepare();
    kernel.common.set(surfaces, rays, samples, frame, 0.01f, 0.f);
    kernel.parameters = Vec4 {2.f, 0.f, 0.f, 0.f};
    recordAndWait([&](auto& pass) { pass.dispatch(kernel, pixels * samples, 1); });

    auto actual = raysOf(rays, pixels * samples);
    auto frameAround = tangentFrameOf(normal);
    auto emptyInactive = true;
    auto directionError = 0.f;
    auto originError = 0.f;
    auto reachError = 0.f;

    for (int pixel = 0; pixel < pixels; ++pixel)
        for (int sample = 0; sample < samples; ++sample)
        {
            const auto& ray = actual[pixel * samples + sample];

            if (pixel == pixels - 1)
            {
                emptyInactive = emptyInactive && !isActive(ray);
                continue;
            }

            auto pair = traceRandomPair(pixel, sample, frame);
            auto direction =
                frameAround.toWorld(sampleCosineHemisphere(pair.first, pair.second));
            auto origin =
                Vec3 {static_cast<float>(pixel), 0.f, 0.f} + normal * 0.01f;
            directionError =
                std::max(directionError, length(ray.direction - direction));
            originError = std::max(originError, length(ray.origin - origin));
            reachError = std::max(reachError, std::abs(ray.tMax - 2.f));
        }

    constexpr auto millionths = 1e6f;
    eacp::LOG("TraceDevice: occlusion rays differ from the CPU by (millionths) ",
              directionError * millionths,
              " in direction, ",
              originError * millionths,
              " in origin, ",
              reachError * millionths,
              " in reach");
    check(emptyInactive, "the empty pixel's rays inactive");
    // WGSL bounds sin and cos within [-pi, pi] to 2^-11 absolute (SwiftShader
    // is off by 1.75e-4); the tangent and bitangent they scale are orthonormal.
    constexpr auto trigError = 1.f / 2048.f;
    check(directionError < std::numbers::sqrt2_v<float> * trigError + 1e-5f,
          "directions agree");
    check(originError < 1e-5f, "origins agree");
    check(reachError < 1e-6f, "reaches agree");
};

auto tShadowRays = test("TraceDevice/shadowRaysReachTheirLights") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto pixels = 4;
    constexpr auto samples = 8;
    constexpr auto lanes = maxTracedShadowLights;

    auto lights = Vector<PunctualLight> {};
    auto sun = makeSunLight(normalize(Vec3 {0.2f, -1.f, 0.1f}));
    sun.size = 0.1f;
    lights.add(sun);
    lights.add(makeRectLight({1.f, 4.f, 0.f}, {1.f, 0.f, 2.f}, 2.f, 1.f));
    lights.add(makePointLight({0.f, -3.f, 0.f}));

    auto lightBuffer =
        storageOf(traceLightRecords(Span<const PunctualLight>(lights.data(), 3)));
    auto surfaces = storageOf(surfaceRow(pixels, {0.f, 1.f, 0.f}, 1.f));
    auto rays = rayBuffer(pixels * lanes * samples);

    auto kernel = ShadowRayKernel {};
    kernel.prepare();
    kernel.common.set(surfaces, rays, samples, 0, 0.f, 0.f);
    kernel.lights = lightBuffer;
    kernel.lightIndices = Vec4 {0.f, 1.f, 2.f, 0.f};
    recordAndWait([&](auto& pass)
                  { pass.dispatch(kernel, pixels * lanes * samples, 1); });

    auto actual = raysOf(rays, pixels * lanes * samples);
    auto sunInCone = true;
    auto onTheRect = true;
    auto behindInactive = true;
    auto emptyInactive = true;
    auto cosHalf = std::cos(0.05f);

    for (int pixel = 0; pixel < pixels; ++pixel)
        for (int lane = 0; lane < lanes; ++lane)
            for (int sample = 0; sample < samples; ++sample)
            {
                const auto& ray = actual[(pixel * lanes + lane) * samples + sample];

                if (pixel == pixels - 1)
                {
                    emptyInactive = emptyInactive && !isActive(ray);
                    continue;
                }

                if (lane == 0)
                    sunInCone = sunInCone && isActive(ray)
                                && dot(normalize(ray.direction), -sun.direction)
                                       >= cosHalf - 1e-4f;
                else if (lane == 1)
                {
                    const auto& rect = lights[1];
                    auto offset = ray.origin + ray.direction - rect.position;
                    auto along = [&](const Vec3& half)
                    { return std::abs(dot(offset, half)) / dot(half, half); };
                    onTheRect = onTheRect && isActive(ray)
                                && std::abs(dot(offset, rect.direction)) < 1e-3f
                                && along(rect.halfWidth) <= 1.f + 1e-3f
                                && along(rect.halfHeight) <= 1.f + 1e-3f;
                }
                else
                    behindInactive = behindInactive && !isActive(ray);
            }

    check(sunInCone, "sun rays within its angular size");
    check(onTheRect, "rect rays end on the rectangle");
    check(behindInactive, "a light below the surface casts no rays");
    check(emptyInactive, "an empty pixel casts no rays");
};

auto tReflectionRays = test("TraceDevice/reflectionRaysMirrorSmoothSurfaces") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto pixels = 4;
    constexpr auto samples = 2;
    auto eye = Vec3 {0.f, 3.f, 4.f};

    auto traceRow = [&](float roughness)
    {
        auto surfaces = storageOf(surfaceRow(pixels, {0.f, 1.f, 0.f}, roughness));
        auto rays = rayBuffer(pixels * samples);
        auto kernel = ReflectionRayKernel {};
        kernel.prepare();
        kernel.common.set(surfaces, rays, samples, 0, 0.f, 0.f);
        kernel.eye = Vec4 {eye.x, eye.y, eye.z, 0.f};
        kernel.parameters = Vec4 {0.6f, 0.05f, 0.f, 0.f};
        recordAndWait([&](auto& pass)
                      { pass.dispatch(kernel, pixels * samples, 1); });
        return raysOf(rays, pixels * samples);
    };

    auto mirror = traceRow(0.f);
    auto mirrored = true;

    for (int pixel = 0; pixel < pixels - 1; ++pixel)
    {
        auto position = Vec3 {static_cast<float>(pixel), 0.f, 0.f};
        auto view = normalize(eye - position);
        auto expected = Vec3 {-view.x, view.y, -view.z};
        mirrored = mirrored && isActive(mirror[pixel * samples])
                   && length(mirror[pixel * samples].direction - expected) < 1e-4f
                   && !isActive(mirror[pixel * samples + 1]);
    }

    check(mirrored, "one mirror ray per pixel");

    auto glossy = traceRow(0.4f);
    auto spread = true;

    for (int pixel = 0; pixel < pixels - 1; ++pixel)
        for (int sample = 0; sample < samples; ++sample)
        {
            const auto& ray = glossy[pixel * samples + sample];
            spread = spread && isActive(ray) && ray.direction.y > 0.f;
        }

    check(spread, "glossy rays leave above the surface");

    auto rough = traceRow(0.9f);
    auto noneRough = true;

    for (const auto& ray: rough)
        noneRough = noneRough && !isActive(ray);

    check(noneRough, "rougher than the cutoff traces nothing");
};

auto tReproject = test("TraceDevice/historyFollowsTheMotionVectors") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto width = 32;
    constexpr auto height = 4;
    constexpr auto shift = 4;
    auto guide = storageOf(filled(width * height, {0.f, 0.f, 1.f, 2.f}));

    // A stripe of 1 that moves shift pixels right between the two frames.
    auto stripeAt = [&](int column)
    {
        auto values = filled(width * height, {0.f, 0.f, 0.f, 1.f});

        for (int y = 0; y < height; ++y)
            for (int x = column; x < column + 2; ++x)
                values[y * width + x] = {1.f, 1.f, 1.f, 1.f};

        return storageOf(values);
    };

    auto motionDescriptor = eacp::GPU::TextureDescriptor {};
    motionDescriptor.width = width;
    motionDescriptor.height = height;
    motionDescriptor.format = eacp::GPU::TextureFormat::RGBA16Float;
    auto motionTexels = Vector<std::uint16_t> {};

    for (int i = 0; i < width * height; ++i)
        for (auto value: {static_cast<float>(shift) / width, 0.f, 2.f, 1.f})
            motionTexels.add(eacp::GPU::halfFromFloat(value));

    auto motion =
        Device::shared().makeTexture(motionDescriptor, motionTexels.data());

    auto settings = TraceDenoiserSettings {};
    settings.iterations = 0;

    auto run = [&](const eacp::GPU::Texture* motionTexture)
    {
        auto denoiser = TraceDenoiser {};
        denoiser.resize(width, height);
        auto first = stripeAt(8);
        auto second = stripeAt(8 + shift);
        recordAndWait(
            [&](auto& pass)
            { denoiser.denoise(pass, first, guide, 1, settings, motionTexture); });
        recordAndWait(
            [&](auto& pass)
            { denoiser.denoise(pass, second, guide, 1, settings, motionTexture); });
        return readBack<Vec4>(*denoiser.resultBuffer(), width * height);
    };

    auto still = run(nullptr);
    auto moving = run(&motion);
    auto at = [&](const Vector<Vec4>& values, int x) { return values[width + x]; };

    check(std::abs(at(still, 8 + shift).x - 0.5f) < 1e-2f,
          "without motion the stripe blends with what was there");
    check(std::abs(at(moving, 8 + shift).x - 1.f) < 1e-2f,
          "with motion it meets its own history");
    check(std::abs(at(moving, 8 + shift).w - 2.f) < 1e-2f, "two frames of history");
    check(std::abs(at(moving, 1).w - 1.f) < 1e-2f,
          "history from off screen is dropped");
};

auto tOverlayReflects = test("TraceDevice/overlayReflectsWhatIsBehindTheViewer") =
    onEveryPath(
        []
        {
            namespace Overlay = TracedOverlayScene;

            auto traced = TracedLighting {};
            auto materials = Overlay::wallMaterials();
            check(traced.setScene(Overlay::wallBehindTheViewer(), materials),
                  "the wall");

            auto gBuffers = Overlay::GBuffers {};
            auto settings = Overlay::reflectionsOnly();
            check(Overlay::renderOverlay(traced, gBuffers, settings), "rendered");

            const auto* result = traced.overlayResult();
            check(result != nullptr, "an overlay result");
            check(traced.result() == nullptr, "and no opaque one");

            if (result == nullptr)
                return;

            auto grid = traced.overlayGridSize();
            auto records = Overlay::recordsOf(
                *result, grid.pixels() * tracedLightingRecordCount);
            auto reflectedRed = 0;
            auto drawnOver = 0;
            auto neutral = 0;
            auto inactive = 0;

            for (int y = 0; y < grid.height; ++y)
            {
                for (int x = 0; x < grid.width; ++x)
                {
                    auto column = static_cast<int>((static_cast<float>(x) + 0.5f)
                                                   * Overlay::side / grid.width);
                    auto pixel = y * grid.width + x;
                    const auto& reflection = records[pixel * 3];
                    const auto& surface = records[pixel * 3 + 2];

                    if (Overlay::drawnOverAt(column))
                    {
                        ++drawnOver;
                        auto red = reflection.x > 0.5f
                                   && reflection.y < 0.1f * reflection.x
                                   && reflection.z < 0.1f * reflection.x
                                   && reflection.w > 0.99f;
                        reflectedRed += red ? 1 : 0;
                    }
                    else
                    {
                        ++inactive;
                        auto none = std::abs(reflection.x) < 1e-6f
                                    && std::abs(reflection.w) < 1e-6f
                                    && surface.x < 0.f;
                        neutral += none ? 1 : 0;
                    }
                }
            }

            check(drawnOver > 0 && reflectedRed == drawnOver,
                  "the glass reflects the red wall behind the viewer");
            check(inactive > 0 && neutral == inactive,
                  "and nothing where nothing was drawn over");
        });

auto tMaterialsChange = test("TraceDevice/reflectedEmissionFollowsItsMaterial") = []
{
    if (!drawsLargeShaders())
        return;

    namespace Overlay = TracedOverlayScene;

    auto traced = TracedLighting {};
    auto materials = Overlay::wallMaterials();
    check(traced.setScene(Overlay::wallBehindTheViewer(), materials));
    materials[0].emissive = {0.f, 0.f, 1.f};
    traced.updateMaterials(materials);

    auto gBuffers = Overlay::GBuffers {};
    check(Overlay::renderOverlay(traced, gBuffers, Overlay::reflectionsOnly()));

    if (traced.overlayResult() == nullptr)
        return;

    auto grid = traced.overlayGridSize();
    auto records = Overlay::recordsOf(*traced.overlayResult(),
                                      grid.pixels() * tracedLightingRecordCount);
    auto pixel = grid.height / 2 * grid.width + grid.width / 4;
    const auto& reflection = records[pixel * tracedLightingRecordCount];
    check(reflection.z > 0.5f && reflection.x < 0.1f * reflection.z,
          "the wall turned blue");
};

auto tComposedNeighbours =
    test("TraceDevice/aPixelTooRoughToReflectBorrowsFromItsNeighbours") = []
{
    if (!Device::shared().isValid())
        return;

    constexpr auto side = 8;
    constexpr auto pixels = side * side;

    // The left half smooth and reflecting, the right half too rough to.
    auto surfaceRecords = Vector<Vec4> {};
    auto reflectionRecords = Vector<Vec4> {};

    for (int i = 0; i < pixels; ++i)
    {
        auto smooth = i % side < side / 2;
        surfaceRecords.add(Vec4 {0.f, 0.f, 1.f, 2.f});
        surfaceRecords.add(Vec4 {0.f, 0.f, -2.f, smooth ? 0.f : 1.f});
        reflectionRecords.add(smooth ? Vec4 {0.5f, 0.5f, 0.5f, 1.f} : Vec4 {});
    }

    auto surfaces = storageOf(surfaceRecords);
    auto reflections = storageOf(reflectionRecords);
    auto bounced = storageOf(filled(pixels, Vec4 {0.25f, 0.25f, 0.25f, 1.f}));
    auto traced = storageOf(filled(pixels * tracedLightingRecordCount, Vec4 {}));

    auto kernel = TracedLightingComposeKernel {};
    kernel.prepare();
    check(kernel.isValid());
    kernel.surfaces = surfaces;
    kernel.reflections = reflections;
    kernel.shadows = surfaces;
    kernel.occlusion = surfaces;
    kernel.bounced = bounced;
    kernel.traced = traced;
    kernel.effects = Vec4 {1.f, 0.f, 0.f, 0.6f};
    kernel.bouncedOn = 1.f;

    // MSVC 14.52 crashes on a constexpr extent in this lambda.
    auto extent = side;
    recordAndWait([&](eacp::GPU::ComputePass& pass)
                  { pass.dispatch(kernel, extent, extent); });

    auto records = readBack<Vec4>(traced, pixels * tracedLightingRecordCount);
    auto right = 0;

    for (int i = 0; i < pixels; ++i)
    {
        auto column = i % side;
        const auto& reflection = records[i * tracedLightingRecordCount];
        const auto& visibility = records[i * tracedLightingRecordCount + 1];
        const auto& light = records[i * tracedLightingRecordCount + 2];
        auto expected = column <= side / 2 ? 0.5f : 0.f;
        auto weight = column < side / 2 ? 1.f : 0.f;
        auto matches = std::abs(reflection.x - expected) < 1e-3f
                       && std::abs(reflection.w - weight) < 1e-3f
                       && visibility.w == 1.f && std::abs(light.y - 0.25f) < 1e-3f;
        right += matches ? 1 : 0;
    }

    check(right == pixels, "its own weight stays 0, so it is only blended from");
};

auto tTracedBytes = test("TraceDevice/tracedLightingAllocatesWhatItEstimates") = []
{
    if (!drawsLargeShaders())
        return;

    namespace Overlay = TracedOverlayScene;

    auto allocatesTheEstimate = [](const TracedLightingSettings& settings)
    {
        auto traced = TracedLighting {};
        auto materials = Overlay::wallMaterials();
        check(traced.setScene(Overlay::wallBehindTheViewer(), materials));

        auto gBuffers = Overlay::GBuffers {};
        auto opaqueRendered = false;
        auto view = Overlay::FrameView {};
        view.setBounds({0.f, 0.f, 4.f, 4.f});
        view.draw = [&](eacp::GPU::Frame& frame)
        {
            opaqueRendered = traced.render(frame,
                                           gBuffers.frontSurface,
                                           gBuffers.frontMotion,
                                           Overlay::camera(),
                                           settings);
        };
        view.renderToImage(1.f);
        check(opaqueRendered, "the opaque layer");
        check(Overlay::renderOverlay(traced, gBuffers, settings), "the overlay");

        auto grid = tracedLightingGrid(Overlay::side, Overlay::side, settings);
        check(traced.gridSize() == grid
              && traced.overlayGridSize() == overlayGrid(grid, settings.tier));
        check(traced.gridBufferBytes() == tracedLightingBytes(grid, settings),
              "allocated as estimated");
    };

    auto everything = Overlay::reflectionsOnly();
    everything.shadows = true;
    everything.occlusion = true;
    allocatesTheEstimate(everything);

    everything.globalIllumination = true;
    allocatesTheEstimate(everything);

    auto balanced = everything;
    balanced.tier = makeRayTracingTier(RayTracingProfile::Balanced);
    allocatesTheEstimate(balanced);

    auto coarser = everything;
    coarser.globalIllumination = false;
    coarser.tier.softLightingScale = 0.5f;
    coarser.tier.overlayScale = 0.5f;
    allocatesTheEstimate(coarser);

    auto mobile = everything;
    mobile.tier = makeRayTracingTier(RayTracingProfile::Mobile);
    allocatesTheEstimate(mobile);
};

auto tRaysAfterCut = test("TraceDevice/aCutsFirstFrameGathersItsOwnHistory") = []
{
    if (!drawsLargeShaders())
        return;

    namespace Overlay = TracedOverlayScene;

    auto settings = Overlay::reflectionsOnly();
    settings.reflections = false;
    settings.occlusion = true;
    settings.tier.occlusionRaysPerPixel = 2;

    auto traced = TracedLighting {};
    auto materials = Overlay::wallMaterials();
    check(traced.setScene(Overlay::wallBehindTheViewer(), materials));
    auto gBuffers = Overlay::GBuffers {};

    auto longestHistoryAfterAFrame = [&]
    {
        auto view = Overlay::FrameView {};
        view.setBounds({0.f, 0.f, 4.f, 4.f});
        view.draw = [&](eacp::GPU::Frame& frame)
        {
            traced.render(frame,
                          gBuffers.frontSurface,
                          gBuffers.frontMotion,
                          Overlay::camera(),
                          settings);
        };
        view.renderToImage(1.f);

        const auto* signal = traced.occlusionDenoiser().resultBuffer();

        if (signal == nullptr)
            return 0.f;

        auto longest = 0.f;

        for (const auto& record:
             Overlay::recordsOf(*signal, traced.gridSize().pixels()))
            longest = std::max(longest, record.w);

        return longest;
    };

    check(longestHistoryAfterAFrame() == 1.f, "one frame's rays unless asked");

    settings.tier.visibilityRaysAfterCut = 16;
    traced.resetHistory();
    check(longestHistoryAfterAFrame() == 8.f, "sixteen rays, two a round");
    check(longestHistoryAfterAFrame() == 9.f, "and one round a frame from there");

    traced.resetHistory();
    check(longestHistoryAfterAFrame() == 8.f, "again after a cut");
};

auto tUpsample = test("TraceDevice/upsamplingKeepsToEachSurface") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto fine = TraceGridSize {8, 4};
    constexpr auto coarse = TraceGridSize {4, 2};
    constexpr auto facing = Vec3 {0.f, 0.f, 1.f};

    // Near on the left, far in the middle, nothing on the right quarter; the
    // edge between near and far falls inside a coarse pixel's reach.
    auto surfacesOf = [&](const TraceGridSize& grid)
    {
        auto records = Vector<Vec4> {};

        for (int y = 0; y < grid.height; ++y)
            for (int x = 0; x < grid.width; ++x)
            {
                auto across = (static_cast<float>(x) + 0.5f) / grid.width;
                auto depth = across < 0.5f ? 2.f : across < 0.75f ? 10.f : -1.f;
                records.add(Vec4 {facing.x, facing.y, facing.z, depth});
                records.add(Vec4 {across, 0.f, -depth, 0.5f});
            }

        return records;
    };

    auto signal = Vector<Vec4> {};

    for (int y = 0; y < coarse.height; ++y)
        for (int x = 0; x < coarse.width; ++x)
        {
            auto value = x < 2 ? 0.25f : x == 2 ? 0.75f : 100.f;
            signal.add(Vec4 {value, value, value, 1.f});
        }

    auto coarseSignal = storageOf(signal);
    auto coarseSurfaces = storageOf(surfacesOf(coarse));
    auto fineSurfaces = storageOf(surfacesOf(fine));
    auto upsampled = storageOf(filled(fine.pixels(), Vec4 {}));

    auto kernel = TraceUpsampleKernel {};
    kernel.prepare();
    check(kernel.isValid());
    kernel.coarseSignal = coarseSignal;
    kernel.coarseSurfaces = coarseSurfaces;
    kernel.surfaces = fineSurfaces;
    kernel.signal = upsampled;
    kernel.coarseSize = Vec4 {static_cast<float>(coarse.width),
                              static_cast<float>(coarse.height),
                              0.f,
                              0.f};
    kernel.nothingNear = Vec4 {1.f, 1.f, 1.f, 1.f};
    recordAndWait([&](eacp::GPU::ComputePass& pass)
                  { pass.dispatch(kernel, fine.width, fine.height); });

    auto values = readBack<Vec4>(upsampled, fine.pixels());

    for (int y = 0; y < fine.height; ++y)
        for (int x = 0; x < fine.width; ++x)
        {
            auto expected = x < 4 ? 0.25f : x < 6 ? 0.75f : 1.f;
            check(std::abs(values[y * fine.width + x].x - expected) < 0.01f,
                  "pixel " + std::to_string(x));
        }
};
