#include "Studio.h"

#include <cmath>
#include <numbers>
#include <utility>

namespace HumanDemo
{
namespace
{
constexpr auto floorRadius = 14.f;
constexpr auto coveRadius = 4.f;
constexpr auto ceilingHeight = 14.f;
constexpr auto sides = 96;
constexpr auto coveSteps = 16;

struct ProfilePoint
{
    float radius = 0.f;
    float height = 0.f;
    // Of the surface's normal: 0 on the floor, a quarter turn on the wall and a
    // half on the ceiling.
    float tilt = 0.f;
};

Vector<ProfilePoint> studioProfile()
{
    constexpr auto quarter = 0.5f * std::numbers::pi_v<float>;
    auto profile = Vector<ProfilePoint> {{}};

    auto addCurve = [&](float firstTilt, float centreHeight)
    {
        for (int i = 0; i <= coveSteps; ++i)
        {
            auto tilt = firstTilt + quarter * static_cast<float>(i) / coveSteps;
            profile.add({.radius = floorRadius + coveRadius * std::sin(tilt),
                         .height = centreHeight - coveRadius * std::cos(tilt),
                         .tilt = tilt});
        }
    };

    addCurve(0.f, coveRadius);
    addCurve(quarter, ceilingHeight - coveRadius);
    profile.add({.height = ceilingHeight, .tilt = 2.f * quarter});
    return profile;
}

// The wall and the ceiling are painted lighter than the floor, which the lights
// reach better.
Vec4 paintAt(const ProfilePoint& point)
{
    constexpr auto floorPaint = 0.62f;
    auto isOverhead = point.height > 0.5f * ceilingHeight;
    auto whiteness = isOverhead ? 1.f : std::sin(point.tilt);
    auto paint = floorPaint + (1.f - floorPaint) * whiteness;
    return {paint, paint, paint, 1.f};
}

Primitive makeCove()
{
    auto cove = Primitive {};
    auto profile = studioProfile();

    for (const auto& point: profile)
    {
        for (int side = 0; side <= sides; ++side)
        {
            auto angle =
                2.f * std::numbers::pi_v<float> * static_cast<float>(side) / sides;
            auto outwards = Vec3 {std::sin(angle), 0.f, std::cos(angle)};
            auto vertex = Vertex {};
            vertex.position = outwards * point.radius;
            vertex.position.y = point.height;
            vertex.normal = outwards * -std::sin(point.tilt);
            vertex.normal.y = std::cos(point.tilt);
            vertex.colour = paintAt(point);
            cove.vertices.add(vertex);
            cove.bounds.include(vertex.position);
        }
    }

    auto at = [](int ring, int side)
    { return static_cast<std::uint32_t>(ring * (sides + 1) + side); };

    for (int ring = 0; ring + 1 < profile.size(); ++ring)
        for (int side = 0; side < sides; ++side)
            for (auto index: {at(ring, side),
                              at(ring + 1, side),
                              at(ring + 1, side + 1),
                              at(ring, side),
                              at(ring + 1, side + 1),
                              at(ring, side + 1)})
                cove.indices.add(index);

    return cove;
}

Primitive makeGrid()
{
    constexpr auto reach = 9;
    constexpr auto thickness = 0.02f;
    constexpr auto lift = 0.001f;
    constexpr auto length = 2.f * reach;

    auto grid = Primitive {};

    for (int i = -reach; i <= reach; ++i)
    {
        auto across = static_cast<float>(i) - 0.5f * thickness;
        appendParallelogram(
            grid, {across, lift, reach}, {thickness, 0.f, 0.f}, {0.f, 0.f, -length});
        appendParallelogram(grid,
                            {-reach, lift, across + thickness},
                            {length, 0.f, 0.f},
                            {0.f, 0.f, -thickness});
    }

    return grid;
}

void addSurface(Model& model,
                Primitive surface,
                const std::string& name,
                const Vec4& colour)
{
    auto material = Material {};
    material.name = name;
    material.baseColourFactor = colour;
    material.metallicFactor = 0.f;
    material.roughnessFactor = 0.75f;
    surface.materialIndex = model.materials.size();
    model.materials.add(std::move(material));

    auto mesh = Mesh {};
    mesh.name = name;
    mesh.bounds = surface.bounds;
    mesh.primitives.add(std::move(surface));
    model.meshes.add(std::move(mesh));

    auto node = Node {};
    node.name = name;
    node.meshIndex = model.meshes.size() - 1;
    model.nodes.add(std::move(node));
    model.scenes[0].roots.add(model.nodes.size() - 1);
}

struct Lamp
{
    Vec3 colour {1.f, 1.f, 1.f};
    // On the subject, in lux.
    float lux = 1.f;
    // To the subject's left, from the way they face.
    float degrees = 0.f;
    float height = 2.f;
    float distance = 4.f;
};

Vec3 placeOf(const Lamp& lamp, const Footing& subject)
{
    auto angle = lamp.degrees * std::numbers::pi_v<float> / 180.f;
    return subject.toWorld({lamp.distance * std::sin(angle),
                            lamp.height,
                            lamp.distance * std::cos(angle)});
}

PunctualLight softBox(const Lamp& lamp,
                      const Footing& subject,
                      const Vec3& target,
                      const Vec2& size)
{
    auto place = placeOf(lamp, subject);
    auto away = place - target;
    auto light =
        makeRectLight(place, target, size.x, size.y, lamp.lux * dot(away, away));
    light.colour = lamp.colour;
    return light;
}

// Casts shadows, which a rect light cannot.
PunctualLight shadowingLamp(const Lamp& lamp,
                            const Footing& subject,
                            const Vec3& target,
                            LightPlan plan)
{
    auto place = placeOf(lamp, subject);
    auto away = place - target;
    auto wide = plan == LightPlan::Body;
    auto light = makeSpotLight(place,
                               target,
                               lamp.lux * dot(away, away),
                               wide ? 0.4f : 0.25f,
                               wide ? 0.95f : 0.5f);
    light.colour = lamp.colour;
    return light;
}
} // namespace

Model makeStudio()
{
    auto scene = Scene {};
    scene.name = "Studio";

    auto model = Model {};
    model.scenes.add(std::move(scene));
    model.defaultScene = 0;

    addSurface(model, makeCove(), "Backdrop", {0.74f, 0.74f, 0.75f, 1.f});
    addSurface(model, makeGrid(), "Grid", {0.38f, 0.38f, 0.39f, 1.f});

    model.bounds = sceneBounds(model);
    return model;
}

HdrImage makeStudioBounce()
{
    constexpr auto height = 64;
    constexpr auto fromFloor = 0.45f;
    constexpr auto fromCeiling = 1.f;
    auto image = HdrImage::filled(2 * height, height, {});

    for (int y = 0; y < height; ++y)
    {
        auto down = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
        auto up = 0.5f + 0.5f * std::cos(down * std::numbers::pi_v<float>);
        auto light = fromFloor + (fromCeiling - fromFloor) * up;

        for (int x = 0; x < image.width; ++x)
            image.set(x, y, {light, light, light});
    }

    return image;
}

Vector<PunctualLight> studioLights(const Footing& subject,
                                   LightPlan plan,
                                   Render::DeviceQuality quality)
{
    auto isFace = plan == LightPlan::Face;
    auto target = subject.toWorld({0.f, isFace ? 1.5f : 1.1f, 0.f});
    auto distance = isFace ? 3.2f : 5.5f;

    auto key = Lamp {.colour = {1.f, 0.965f, 0.92f},
                     .lux = isFace ? 1.4f : 1.9f,
                     .degrees = -40.f,
                     .height = isFace ? 2.5f : 3.6f,
                     .distance = distance};
    // Shines broadly where a lamp would leave oily spots, and shows in the eyes,
    // but reaches under shoes.
    auto panel = key;
    panel.lux = isFace ? 1.8f : 0.8f;

    // Small and bright, near the camera: the white glint in both eyes.
    auto eyeLight = Lamp {.lux = isFace ? 0.35f : 0.1f,
                          .degrees = -16.f,
                          .height = 2.2f,
                          .distance = distance};
    auto fill = Lamp {.colour = {0.94f, 0.97f, 1.f},
                      .lux = 0.45f,
                      .degrees = 50.f,
                      .height = isFace ? 1.9f : 2.5f,
                      .distance = distance};
    // Well above the floor: a soft box that reaches it lights one side of a hard
    // line there.
    auto fillSize = Vec2 {distance, isFace ? 2.f : 2.6f};
    auto rim = Lamp {.colour = {0.97f, 0.98f, 1.f},
                     .lux = 1.8f,
                     .degrees = 162.f,
                     .height = 3.8f,
                     .distance = 4.f};
    auto keySize = 0.55f * distance;

    auto keyLamp = shadowingLamp(key, subject, target, plan);

    // A soft shadow costs more than a reduced device has to spare.
    if (quality == Render::DeviceQuality::Full)
        keyLamp.size = (isFace ? 0.1f : 0.15f) * distance;

    // The rim is a lamp with a shadow: as a soft box it shines through her hair
    // onto the skin behind her ears. A soft edge here would cost a millisecond.
    return {keyLamp,
            softBox(panel, subject, target, {keySize, keySize}),
            softBox(eyeLight, subject, target, {0.3f, 0.3f}),
            softBox(fill, subject, target, fillSize),
            shadowingLamp(rim, subject, target, plan)};
}

Render::RenderOptions studioOptions(Render::DeviceQuality quality)
{
    auto options = Render::personRenderOptions(quality);
    options.exposure = 1.1f;
    options.environmentIntensity = 0.5f;
    return options;
}
} // namespace HumanDemo
