#include "LargeShaderDevice.h"
#include "TraceScenes.h"
#include "TracedOverlayScene.h"

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Logging.h>

#include <algorithm>
#include <cmath>
#include <numbers>

// TracedLighting's global illumination on the device: a 4 m box room whose
// back wall fills the G-buffer, lit in ways that reach that wall only by
// bouncing, against a brute-force sum over every light on the CPU. Each case
// skips without a device.
using namespace nano;
using namespace TraceScenes;

namespace GlobalIlluminationTests
{
namespace
{
namespace Overlay = TracedOverlayScene;

constexpr auto pictureSide = Overlay::side;
constexpr auto half = 2.f;
constexpr auto convergedFrames = 300;

struct Room
{
    void add(const Vec3& a,
             const Vec3& b,
             const Vec3& c,
             const Vec3& d,
             const TraceMaterial& material)
    {
        auto mesh = TraceMesh {};
        addQuad(mesh, a, b, c, d);

        auto instance = TraceInstance {};
        instance.mesh = scene.meshes.size();
        instance.id = static_cast<std::uint32_t>(materials.size());
        scene.meshes.add(mesh);
        scene.instances.add(instance);
        materials.add(material);
    }

    TraceScene scene;
    Vector<TraceMaterial> materials;
    Vector<PunctualLight> lights;
};

TraceMaterial matte(const Vec3& colour)
{
    auto material = TraceMaterial {};
    material.baseColour = colour;
    return material;
}

// Closed but for its right wall.
Room openRoom(const TraceMaterial& leftWall)
{
    constexpr auto h = half;
    auto grey = matte({0.5f, 0.5f, 0.5f});
    auto room = Room {};
    room.add({-h, -h, -h}, {h, -h, -h}, {h, h, -h}, {-h, h, -h}, grey);
    room.add({-h, -h, h}, {h, -h, h}, {h, h, h}, {-h, h, h}, grey);
    room.add({-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h}, grey);
    room.add({-h, h, -h}, {h, h, -h}, {h, h, h}, {-h, h, h}, grey);
    room.add({-h, -h, -h}, {-h, -h, h}, {-h, h, h}, {-h, h, -h}, leftWall);
    return room;
}

void closeRightWall(Room& room)
{
    constexpr auto h = half;
    room.add(
        {h, -h, -h}, {h, -h, h}, {h, h, h}, {h, h, -h}, matte({0.5f, 0.5f, 0.5f}));
}

TracedLightingSettings bouncedOnly()
{
    auto settings = TracedLightingSettings {};
    settings.globalIllumination = true;
    settings.tier = makeRayTracingTier(RayTracingProfile::Full);
    return settings;
}

// Long histories and no luminance stop, so what is left is the estimator.
TracedLightingSettings unbiased(TracedLightingSettings settings)
{
    settings.denoiser.maxHistory = 1000.f;
    settings.denoiser.luminanceSigma = 1e6f;
    return settings;
}

Vector<Vec4> tracedRecords(const Room& room,
                           const TracedLightingSettings& settings,
                           int frames)
{
    auto traced = TracedLighting {};
    check(traced.setScene(room.scene, room.materials), "the room");
    traced.setLights(room.lights);
    auto dark = TraceEnvironment {};
    dark.tint = {0.f, 0.f, 0.f};
    traced.setEnvironment(dark);

    auto surface = Overlay::imageOf([](int) { return Vec4 {0.f, 0.f, 1.f, 0.f}; });
    auto motion = Overlay::imageOf([](int) { return Vec4 {0.f, 0.f, half, 1.f}; });
    auto rendered = true;
    auto view = Overlay::FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = [&](eacp::GPU::Frame& frame)
    {
        rendered = traced.render(frame, surface, motion, Overlay::camera(), settings)
                   && rendered;
    };

    for (int i = 0; i < frames; ++i)
        view.renderToImage(1.f);

    check(rendered && traced.result() != nullptr, "traced");

    if (traced.result() == nullptr)
        return Vector<Vec4>(pictureSide * pictureSide * tracedLightingRecordCount);

    return Overlay::recordsOf(*traced.result(),
                              pictureSide * pictureSide * tracedLightingRecordCount);
}

Vec3 bouncedAt(const Vector<Vec4>& records, int pixel)
{
    const auto& record = records[pixel * tracedLightingRecordCount + 2];
    return {record.y, record.z, record.w};
}

Vec3 meanBounced(const Vector<Vec4>& records)
{
    auto sum = Vec3 {};

    for (int pixel = 0; pixel < pictureSide * pictureSide; ++pixel)
        sum = sum + bouncedAt(records, pixel);

    return sum * (1.f / static_cast<float>(pictureSide * pictureSide));
}

float greenest(const Vector<Vec4>& records)
{
    auto most = 0.f;

    for (int pixel = 0; pixel < pictureSide * pictureSide; ++pixel)
        most = std::max(most, bouncedAt(records, pixel).y);

    return most;
}

// Every point and directional light at a hit, shadow-tested.
Vec3 directLightAt(const Room& room, const Vec3& position, const Vec3& normal)
{
    auto sum = Vec3 {};

    for (const auto& light: room.lights)
    {
        auto isSun = light.type == LightType::Directional;
        auto toLight = isSun ? light.direction * -100.f : light.position - position;
        auto toward = normalize(toLight);
        auto cosine = dot(normal, toward);
        auto ray = TraceRay {};
        ray.origin = position + normal * 1e-3f;
        ray.direction = toLight;
        ray.tMax = 0.999f;

        if (cosine <= 0.f || bruteForceVisibility(room.scene, ray) == 0.f)
            continue;

        auto falloff = isSun ? 1.f : 1.f / dot(toLight, toLight);
        sum = sum + light.colour * (light.intensity * falloff * cosine);
    }

    return sum;
}

Vec3 referenceBounced(const Room& room)
{
    constexpr auto perPixel = 400;
    constexpr auto inversePi = 1.f / std::numbers::pi_v<float>;
    auto camera = Overlay::camera();
    auto sum = Vec3 {};
    auto count = 0;

    for (int y = 1; y < pictureSide; y += 4)
        for (int x = 1; x < pictureSide; x += 4)
            for (int sample = 0; sample < perPixel; ++sample)
            {
                auto view = camera.rayThrough(x, y, pictureSide, pictureSide);
                auto along = half / dot(view.direction, camera.forward);
                auto random =
                    traceRandomPair(static_cast<std::uint32_t>(y * pictureSide + x),
                                    static_cast<std::uint32_t>(sample),
                                    0u,
                                    9u);
                auto ray = TraceRay {};
                ray.origin =
                    view.origin + view.direction * along + Vec3 {0.f, 0.f, 4e-3f};
                ray.direction = sampleCosineHemisphere(random.first, random.second);
                auto hit = bruteForceClosest(room.scene, ray);
                ++count;

                if (!hit.isHit())
                    continue;

                auto normal =
                    dot(hit.normal, ray.direction) > 0.f ? -hit.normal : hit.normal;
                const auto& material = room.materials[hit.instanceId()];
                auto light = directLightAt(
                    room, ray.origin + ray.direction * hit.distance, normal);
                sum = sum + light * material.baseColour * inversePi
                      + material.emissive;
            }

    return sum * (1.f / static_cast<float>(count));
}

void logMeans(const char* name, const Vec3& actual, const Vec3& expected)
{
    eacp::LOG("GlobalIllumination ",
              name,
              ": traced (",
              actual.x,
              ", ",
              actual.y,
              ", ",
              actual.z,
              "), reference (",
              expected.x,
              ", ",
              expected.y,
              ", ",
              expected.z,
              ")");
}

bool within(const Vec3& actual, const Vec3& expected, float fraction)
{
    auto close = [&](float a, float b)
    { return std::abs(a - b) <= std::max(b * fraction, 1e-4f); };
    return close(actual.x, expected.x) && close(actual.y, expected.y)
           && close(actual.z, expected.z);
}
} // namespace
} // namespace GlobalIlluminationTests

using namespace GlobalIlluminationTests;

auto tColourBleed =
    test("GlobalIllumination/aLitWallColoursOneTheLightMisses", Tags::nightly()) = []
{
    if (!drawsLargeShaders())
        return;

    auto room = openRoom(matte({0.9f, 0.1f, 0.05f}));
    room.lights.add(makeSunLight({-1.f, 0.f, 0.f}));

    auto expected = referenceBounced(room);
    auto actual =
        meanBounced(tracedRecords(room, unbiased(bouncedOnly()), convergedFrames));
    logMeans("colour bleed", actual, expected);
    check(actual.x > 0.05f && actual.x > 5.f * actual.y, "red from the red wall");
    check(within(actual, expected, 0.05f), "as much as the reference");

    auto filtered = meanBounced(tracedRecords(room, bouncedOnly(), 32));
    logMeans("colour bleed, default denoiser", filtered, expected);
    check(within(filtered, expected, 0.25f), "the denoiser keeps the light");
};

auto tNoLeak = test("GlobalIllumination/lightBehindAWallDoesNotLeak") = []
{
    if (!drawsLargeShaders())
        return;

    auto room = openRoom(matte({0.9f, 0.9f, 0.9f}));
    closeRightWall(room);
    room.lights.add(makeSunLight({-1.f, 0.f, 0.f}));
    room.lights.add(makePointLight({half + 0.2f, 0.f, 0.f}, 50.f));
    room.lights.add(makePointLight({0.f, half + 0.2f, 0.f}, 50.f));

    check(greenest(tracedRecords(room, bouncedOnly(), 32)) < 1e-4f,
          "a closed room stays dark");
};

auto tEmissive = test("GlobalIllumination/anEmissiveWallLightsItsNeighbour") = []
{
    if (!drawsLargeShaders())
        return;

    auto lamp = matte({0.f, 0.f, 0.f});
    lamp.emissive = {0.f, 2.f, 0.f};
    auto room = openRoom(lamp);

    auto expected = referenceBounced(room);
    auto actual =
        meanBounced(tracedRecords(room, unbiased(bouncedOnly()), convergedFrames));
    logMeans("emissive", actual, expected);
    check(actual.y > 0.1f && within(actual, expected, 0.05f));
};

auto tManyLights = test("GlobalIllumination/oneLightAHitAveragesToAllOfThem") = []
{
    if (!drawsLargeShaders())
        return;

    auto room = openRoom(matte({0.8f, 0.2f, 0.2f}));
    closeRightWall(room);
    // A shelf that shades part of the room from each lamp.
    room.add({-0.5f, 0.3f, -0.5f},
             {1.5f, 0.3f, -0.5f},
             {1.5f, 0.3f, 1.5f},
             {-0.5f, 0.3f, 1.5f},
             matte({0.3f, 0.6f, 0.3f}));

    auto addLamp = [&](const Vec3& position, const Vec3& colour, float candela)
    {
        auto lamp = makePointLight(position, candela);
        lamp.colour = colour;
        room.lights.add(lamp);
    };
    addLamp({0.5f, 1.4f, 0.5f}, {1.f, 0.8f, 0.6f}, 3.f);
    addLamp({-1.2f, -1.f, 0.f}, {0.2f, 0.4f, 1.f}, 2.f);
    addLamp({1.f, -1.f, 1.f}, {0.3f, 1.f, 0.3f}, 0.5f);

    auto settings = unbiased(bouncedOnly());
    settings.globalIlluminationClamp = 0.f;
    auto expected = referenceBounced(room);
    auto actual = meanBounced(tracedRecords(room, settings, convergedFrames));
    logMeans("three lamps", actual, expected);
    check(within(actual, expected, 0.08f), "as much as the reference");

    settings.globalIlluminationClamp = 0.01f;
    auto clamped = meanBounced(tracedRecords(room, settings, 4));
    auto luminance = clamped.x * 0.2126f + clamped.y * 0.7152f + clamped.z * 0.0722f;
    check(luminance > 0.f && luminance <= 0.01f + 1e-5f, "the clamp bounds a ray");
};

auto tOthersUntouched = test("GlobalIllumination/theOtherEffectsStayAsTheyWere") = []
{
    if (!drawsLargeShaders())
        return;

    auto room = openRoom(matte({0.9f, 0.1f, 0.05f}));
    room.lights.add(makeSunLight(normalize(Vec3 {-1.f, -0.2f, -0.5f})));
    room.lights.add(makePointLight({0.5f, 1.f, 0.f}));

    auto without = bouncedOnly();
    without.globalIllumination = false;
    without.reflections = true;
    without.shadows = true;
    without.occlusion = true;
    auto with = without;
    with.globalIllumination = true;

    auto before = tracedRecords(room, without, 3);
    auto after = tracedRecords(room, with, 3);
    auto same = true;
    auto neutral = true;
    auto bounced = 0.f;

    for (int pixel = 0; pixel < pictureSide * pictureSide; ++pixel)
    {
        auto first = pixel * tracedLightingRecordCount;
        auto equal = [&](int record)
        {
            const auto& a = before[first + record];
            const auto& b = after[first + record];
            return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
        };
        same = same && equal(0) && equal(1)
               && before[first + 2].x == after[first + 2].x;
        neutral = neutral && length(bouncedAt(before, pixel)) == 0.f;
        bounced += length(bouncedAt(after, pixel));
    }

    check(same, "reflections, shadows, occlusion and depth bit for bit");
    check(neutral, "no bounced light where it is off");
    check(bounced > 0.f, "and some where it is on");
};
