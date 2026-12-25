#include "ConservatoryScene.h"

#include <cmath>
#include <numbers>

namespace ConservatoryDemo
{
namespace
{
enum class Placed
{
    InTheNave,
    RoundItsSubject
};

struct TourPoint
{
    CameraStop camera;

    // Empty for a point the tour only passes through.
    std::string name {};

    // The node the lens focuses on; camera.focus is then from the centre of
    // its mesh, and so are the eye and the target of a point placed round it.
    std::string subject {};
    Placed placed = Placed::InTheNave;
};

// In the nave's own metres (Assets/src/Conservatory.py, turned Y-up: the pool
// lies along z from -1.3 to 5.3, the fountain at (0, 0, 2), the lanterns hang
// at x = +-2.4, y = 3.6).
Vector<TourPoint> tourPoints()
{
    using enum Placed;
    constexpr auto centre = Vec3 {};

    return {
        {{0.f, {0.62f, 1.68f, 12.45f}, {-0.12f, 3.05f, 0.f}, centre, 0.977f},
         "The nave",
         "Fountain"},
        {{6.f, {0.2f, 1.5f, 10.1f}, {-1.6f, 1.05f, 5.8f}, centre, 0.92f},
         "",
         "TeaSet"},
        {{12.f, {1.17f, 0.49f, 0.99f}, {0.f, -0.14f, 0.f}, centre, 0.85f},
         "The cafe table",
         "TeaSet",
         RoundItsSubject},
        {{16.f, {0.8f, 0.36f, 0.78f}, {0.f, -0.06f, 0.f}, centre, 0.75f},
         "",
         "TeaSet",
         RoundItsSubject},
        {{21.f, {0.1f, 1.1f, 7.1f}, {-0.1f, 0.2f, 3.4f}, {0.f, 0.f, 4.f}, 0.85f}},
        {{26.f,
          {-0.15f, 0.95f, 5.15f},
          {0.5f, -0.25f, 3.75f},
          {0.5f, -0.25f, 3.75f},
          0.8f},
         "The koi pool"},
        {{30.f,
          {0.15f, 0.8f, 4.3f},
          {0.9f, -0.25f, 2.8f},
          {0.9f, -0.25f, 2.8f},
          0.8f}},
        {{36.f, {1.75f, 1.45f, 4.f}, {-0.2f, 1.3f, 1.2f}, centre, 0.9f},
         "",
         "Fountain"},
        {{42.f, {3.1f, 1.55f, 1.2f}, {4.7f, 1.2f, -1.6f}, centre, 0.85f},
         "",
         "BenchTools"},
        {{47.f, {-1.35f, 0.5f, 0.01f}, {0.1f, -0.02f, -0.19f}, centre, 0.88f},
         "The potting bench",
         "BenchTools",
         RoundItsSubject},
        {{52.f, {-0.85f, 0.38f, 0.1f}, {0.05f, -0.05f, 0.f}, centre, 0.82f},
         "",
         "BenchTools",
         RoundItsSubject},
        {{57.f,
          {3.3f, 1.35f, -2.75f},
          {2.8f, 0.9f, -4.f},
          {2.62f, 0.7f, -4.22f},
          0.8f}},
        {{61.f,
          {2.1f, 0.95f, -3.2f},
          {2.4f, 0.74f, -4.15f},
          {2.62f, 0.7f, -4.22f},
          0.5f},
         "The orchids"},
        {{66.f,
          {2.15f, 0.9f, -3.3f},
          {2.46f, 0.74f, -4.25f},
          {2.62f, 0.7f, -4.22f},
          0.44f}},
        {{71.f, {0.8f, 1.45f, -4.7f}, {1.7f, 1.3f, -7.6f}, centre, 0.85f},
         "",
         "ArmillarySphere"},
        {{75.f, {-1.5f, 0.29f, 1.45f}, {0.f, -0.1f, 0.f}, centre, 0.86f},
         "The sundial",
         "ArmillarySphere",
         RoundItsSubject},
        {{79.f, {-1.25f, 0.2f, 1.05f}, {0.f, -0.05f, 0.f}, centre, 0.8f},
         "",
         "ArmillarySphere",
         RoundItsSubject},
        {{84.f, {0.45f, 1.6f, -6.3f}, {-0.3f, 1.6f, -10.f}, centre, 0.85f},
         "",
         "Doorway"},
        {{88.f,
          {0.85f, 0.68f, 1.35f},
          {-0.1f, 0.42f, 0.f},
          {0.f, 0.45f, 0.f},
          0.78f},
         "The birdcage",
         "Birdcage",
         RoundItsSubject},
        {{94.f, {-0.2f, 3.f, -4.4f}, {-2.3f, 3.5f, -2.9f}, centre, 0.8f},
         "",
         "Lantern_L4_Glass"},
        {{99.f, {-1.45f, 3.75f, -1.9f}, {-2.45f, 3.6f, -3.1f}, centre, 0.62f},
         "A lantern",
         "Lantern_L4_Glass"},
        {{105.f,
          {-1.2f, 4.f, 2.6f},
          {-3.05f, 3.8f, 3.6f},
          {-3.05f, 3.9f, 3.6f},
          0.75f}},
        {{110.f,
          {-2.15f, 3.95f, 6.6f},
          {-3.05f, 3.88f, 6.1f},
          {-3.05f, 3.9f, 6.1f},
          0.75f},
         "The gallery's scrollwork"},
        {{114.f,
          {-1.95f, 4.f, 7.1f},
          {-3.05f, 3.9f, 6.2f},
          {-3.05f, 3.9f, 6.2f},
          0.75f}},
        {{121.f, {0.2f, 4.2f, 9.4f}, {-0.3f, 3.2f, -1.f}, centre, 0.95f},
         "",
         "Fountain"},
    };
}

constexpr auto tourDurationSeconds = 128.f;

Bounds grown(Bounds bounds, const Vec3& below, const Vec3& above)
{
    bounds.minimum = bounds.minimum - below;
    bounds.maximum = bounds.maximum + above;
    return bounds;
}

Blocks::ParticleField fieldIn(const Bounds& bounds)
{
    auto field = Blocks::ParticleField {};
    field.centre = bounds.centre();
    field.halfExtents = bounds.size() * 0.5f;
    return field;
}

Blocks::ParticleField fireflies(const Bounds& bounds, int count, std::uint32_t seed)
{
    auto field = fieldIn(bounds);
    field.style = Blocks::ParticleStyle::Emissive;
    field.count = count;
    field.minSize = 0.05f;
    field.maxSize = 0.1f;
    field.colour = {0.8f, 1.f, 0.18f};
    field.intensity = 16.f;
    field.drift = {0.015f, 0.01f, 0.02f};
    field.wanderAmplitude = 0.45f;
    field.wanderSpeed = 0.07f;
    field.flickerRate = 0.35f;
    field.flickerDepth = 0.95f;
    field.lifetime = 14.f;
    field.seed = seed;
    return field;
}

Blocks::ParticleField dustMotes(const Bounds& vault, int count)
{
    auto field = fieldIn(vault);
    field.style = Blocks::ParticleStyle::Lit;
    field.count = count;
    field.minSize = 0.004f;
    field.maxSize = 0.011f;
    field.colour = {1.f, 0.97f, 0.9f};
    field.intensity = 6.f;
    field.drift = {0.02f, -0.012f, 0.015f};
    field.wanderAmplitude = 0.2f;
    field.wanderSpeed = 0.05f;
    field.lifetime = 20.f;
    field.anisotropy = 0.6f;
    field.seed = 77;
    return field;
}

Blocks::ParticleField fountainMist(const Bounds& air, int count)
{
    auto field = fieldIn(air);
    field.style = Blocks::ParticleStyle::Lit;
    field.count = count;
    field.minSize = 0.003f;
    field.maxSize = 0.008f;
    field.colour = {0.85f, 0.93f, 1.f};
    field.intensity = 0.4f;
    field.drift = {0.03f, -0.3f, 0.02f};
    field.wanderAmplitude = 0.08f;
    field.wanderSpeed = 0.4f;
    field.lifetime = 2.2f;
    field.anisotropy = 0.7f;
    field.seed = 19;
    return field;
}

// Drips off the widest bowl, unevenly spaced and out of step.
Vector<Blocks::WaterRing> ringsUnderRim(const Bounds& fountain)
{
    auto rings = Vector<Blocks::WaterRing> {};

    if (fountain.empty())
        return rings;

    auto centre = fountain.centre();
    auto rim = fountain.size().x * 0.49f;

    for (int i = 0; i < Blocks::maxWaterRings; ++i)
    {
        auto stray = std::fmod(static_cast<float>(i) * 0.618f, 1.f);
        auto angle = (static_cast<float>(i) + 0.5f * stray)
                     * (2.f * std::numbers::pi_v<float> / Blocks::maxWaterRings);

        auto ring = Blocks::WaterRing {};
        ring.centre = {centre.x + rim * std::cos(angle),
                       centre.z + rim * std::sin(angle)};
        ring.height = 0.0014f;
        ring.reach = 0.9f;
        ring.period = 0.8f + 0.5f * stray;
        ring.delay = stray;
        rings.add(ring);
    }

    return rings;
}
} // namespace

std::string conservatoryAsset()
{
#ifdef CONSERVATORY_LIGHT_ASSET
    return "ConservatoryLight.glb";
#else
    return "Conservatory.glb";
#endif
}

ImportResult importConservatory()
{
    return importBundledGltf(conservatoryAsset());
}

Bounds naveRoom(const Model& model, Span<const Mat4> worlds)
{
    constexpr auto columnMargin = 0.6f;
    constexpr auto aboveFloor = 0.25f;
    constexpr auto intoVault = 2.4f;

    auto columns = meshBoundsWithPrefix(model, "Column_", worlds);

    if (columns.empty())
        return columns;

    auto room = insetBounds(columns, columnMargin);
    room.minimum.y = columns.minimum.y + aboveFloor;
    room.maximum.y = columns.maximum.y + intoVault;
    return room;
}

Vector<Blocks::ParticleField> conservatoryParticles(const Model& model,
                                                    Span<const Mat4> worlds,
                                                    DeviceQuality quality)
{
    auto share = quality == DeviceQuality::Full ? 1.f : 0.35f;
    auto scaled = [&](int count) { return static_cast<int>(count * share); };
    auto fields = Vector<Blocks::ParticleField> {};

    auto addOver = [&](std::string_view prefix, const auto& makeField)
    {
        auto bounds = meshBoundsWithPrefix(model, prefix, worlds);

        if (!bounds.empty())
            fields.add(makeField(bounds));
    };

    auto overBeds = [&](std::uint32_t seed)
    {
        return [&scaled, seed](const Bounds& soil)
        {
            return fireflies(grown(soil, {0.5f, -0.1f, 0.3f}, {0.5f, 1.5f, 0.3f}),
                             scaled(130),
                             seed);
        };
    };

    addOver("Bed_AisleLeft", overBeds(1));
    addOver("Bed_AisleRight", overBeds(2));
    addOver("PoolKerb",
            [&](const Bounds& pool)
            {
                return fireflies(grown(pool, {0.9f, 0.f, 0.9f}, {0.9f, 1.2f, 0.9f}),
                                 scaled(70),
                                 3);
            });
    addOver("VaultBay_",
            [&](const Bounds& vault)
            {
                return dustMotes(
                    grown(vault, {-0.4f, 2.2f, -0.4f}, {-0.4f, -0.6f, -0.4f}),
                    scaled(9000));
            });
    addOver("Fountain",
            [&](const Bounds& fountain)
            {
                return fountainMist(
                    grown(fountain, {0.25f, -0.4f, 0.25f}, {0.25f, 0.1f, 0.25f}),
                    scaled(5000));
            });
    return fields;
}

void placeWater(RenderOptions& options, const Model& model, Span<const Mat4> worlds)
{
    auto surface = meshBounds(model, findNode(model, "WaterSurface"), worlds);
    options.waterMaterials.clear();

    for (auto name: {"Water", "FountainWater"})
        if (auto material = findMaterialIndex(model, name); material >= 0)
            options.waterMaterials.add(material);

    options.water.enabled = !surface.empty() && !options.waterMaterials.empty();

    if (!options.water.enabled)
        return;

    options.water.level = surface.maximum.y;
    options.water.areaMinimum = {surface.minimum.x, surface.minimum.z};
    options.water.areaMaximum = {surface.maximum.x, surface.maximum.z};
    options.water.rings =
        ringsUnderRim(meshBounds(model, findNode(model, "Fountain"), worlds));
}

void Tour::reset(const Model& model, Span<const Mat4> worlds)
{
    path = {};
    path.duration = tourDurationSeconds;
    stops.clear();
    subjects.clear();
    focusOffsets.clear();

    for (const auto& point: tourPoints())
    {
        auto camera = point.camera;
        auto subject = point.subject.empty() ? -1 : findNode(model, point.subject);

        if (auto centre = meshCentre(model, subject, worlds);
            centre && point.placed == Placed::RoundItsSubject)
        {
            camera.eye = camera.eye + *centre;
            camera.target = camera.target + *centre;
        }

        if (!point.name.empty())
            stops.add({point.name, camera.seconds});

        path.stops.add(camera);
        subjects.add(subject);
        focusOffsets.add(camera.focus);
    }

    if (auto file = cameraAtNode(model, firstCameraNode(model), worlds))
    {
        auto& first = path.stops[0];
        auto reach = length(first.target - first.eye);
        first.eye = file->eye;
        first.target = file->eye + file->forward() * reach;
        first.verticalFov = file->verticalFov;
    }
}

float Tour::duration() const
{
    return path.duration;
}

int Tour::stopCount() const
{
    return static_cast<int>(stops.size());
}

float Tour::secondsAt(int stop) const
{
    return stops[stop].seconds;
}

const std::string& Tour::nameAt(float seconds) const
{
    auto latest = 0;
    auto time = path.at(seconds).seconds;

    for (int i = 0; i < stopCount(); ++i)
        if (stops[i].seconds <= time)
            latest = i;

    return stops[latest].name;
}

CameraStop Tour::at(float seconds, const Model& model, Span<const Mat4> worlds)
{
    for (int i = 0; i < static_cast<int>(path.stops.size()); ++i)
        if (auto centre = meshCentre(model, subjects[i], worlds))
            path.stops[i].focus = *centre + focusOffsets[i];

    return path.at(seconds);
}
} // namespace ConservatoryDemo
