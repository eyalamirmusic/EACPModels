#include "Plants.h"

#include <algorithm>
#include <cmath>

namespace SunkenTempleDemo
{
namespace
{
constexpr auto padPrefix = std::string_view {"LilyPad_"};
constexpr auto flowerPrefix = std::string_view {"LotusFlower_"};

// Rings run out from a touch as the simulated ones do, and are gone in a few
// seconds.
constexpr auto ringSpeed = 1.1f;
constexpr auto ringSeconds = 4.f;
constexpr auto mostRings = 48;

bool floats(const Node& node)
{
    return node.name.starts_with(padPrefix) || node.name.starts_with(flowerPrefix);
}

float distanceBetween(const Vec2& a, const Vec2& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Over the leaves' own: in the sun, bluish, olive.
constexpr auto treeHues = Array<Vec3, 3> {
    Vec3 {1.f, 0.97f, 0.86f}, Vec3 {0.6f, 0.8f, 0.94f}, Vec3 {0.92f, 0.76f, 0.56f}};

int hueOf(const Node& tree)
{
    const auto& place = tree.local.translation;
    auto number = std::abs(place.x * 7.31f - place.z * 3.17f) * 10.f;
    return static_cast<int>(number) % treeHues.size();
}

Mesh inHue(Mesh mesh, const Model& model, const Vec3& hue)
{
    for (auto& primitive: mesh.primitives)
        if (primitive.materialIndex >= 0
            && model.materials[primitive.materialIndex].name == "Foliage")
            for (auto& vertex: primitive.vertices)
                vertex.colour = {vertex.colour.x * hue.x,
                                 vertex.colour.y * hue.y,
                                 vertex.colour.z * hue.z,
                                 vertex.colour.w};

    return mesh;
}

// The model has one mesh for each kind of tree: gives it one in each hue, and
// each tree one of them.
void varyTrees(Model& model)
{
    auto inHues = Vector<int> {};
    inHues.resize(model.meshes.size(), -1);

    for (auto& node: model.nodes)
    {
        if (node.meshIndex < 0 || !node.name.starts_with("Tree"))
            continue;

        auto& first = inHues[node.meshIndex];

        if (first < 0)
        {
            first = model.meshes.size();

            for (const auto& hue: treeHues)
                model.meshes.add(inHue(model.meshes[node.meshIndex], model, hue));
        }

        node.meshIndex = first + hueOf(node);
    }
}
} // namespace

Model gatherRepeats(Model model)
{
    varyTrees(model);

    auto gathered = instanceRepeatedNodes(
        std::move(model), [](const Node& node) { return !floats(node); });

    // The camera stays about the pool: drawn from there outward, what is near
    // hides what is far before it is shaded.
    auto fromPool = [](const TRS& a, const TRS& b)
    { return length(a.translation) < length(b.translation); };

    for (auto& node: gathered.nodes)
        std::stable_sort(node.instances.begin(), node.instances.end(), fromPool);

    return gathered;
}

void letPlantsSway(GpuModel& gpuModel, const Model& model)
{
    letSway(gpuModel, model, plantMaterials);
}

Blocks::Wind windFor(const TempleMoment& moment)
{
    auto wind = Blocks::Wind {};
    wind.enabled = true;
    wind.heading = windHeading;
    wind.strength = std::lerp(0.1f, 1.25f, moment.wind);
    wind.gusts = std::lerp(0.35f, 0.75f, moment.wind);
    return wind;
}

FloatingPlants::FloatingPlants(const Model& model, const Vec2& waterfallLanding)
    : nodes(worldMatrices(model))
    , waterfall(waterfallLanding)
{
    for (int i = 0; i < model.nodes.size(); ++i)
    {
        const auto& node = model.nodes[i];

        if (node.meshIndex < 0 || !floats(node))
            continue;

        auto reach = model.meshes[node.meshIndex].bounds.transformed(nodes[i]);
        auto centre = reach.centre();
        auto isFlower = node.name.starts_with(flowerPrefix);
        floaters.add({.node = i,
                      .rest = nodes[i],
                      .centre = {centre.x, centre.z},
                      .radius = 0.5f * std::max(reach.size().x, reach.size().z),
                      .phase = centre.x * 2.7f + centre.z * 4.1f,
                      .leaning = isFlower ? 0.6f : 1.f});
    }
}

Span<const Mat4> FloatingPlants::getNodeMatrices() const
{
    return {nodes.data(), nodes.size()};
}

void FloatingPlants::disturb(const Vec2& position, float radius, float depth)
{
    if (rings.size() >= mostRings)
        rings.erase(rings.begin());

    rings.add({.centre = position, .radius = radius, .depth = depth});
}

float FloatingPlants::ringHeightAt(const Vec2& point) const
{
    auto height = 0.f;

    for (const auto& ring: rings)
    {
        auto length = std::max(ring.radius * 2.5f, 0.35f);
        auto behindFront =
            (distanceBetween(point, ring.centre) - ringSpeed * ring.age) / length;

        if (std::abs(behindFront) > 2.f)
            continue;

        auto spread = 1.f / (1.f + 2.f * ring.age);
        auto fading = 1.f - ring.age / ringSeconds;
        height += ring.depth * spread * fading * 0.6f
                  * std::exp(-2.f * behindFront * behindFront)
                  * std::cos(behindFront * 5.f);
    }

    return height;
}

float FloatingPlants::heightAt(const Vec2& point, const TempleMoment& moment) const
{
    auto along = point.x * windHeading.x + point.y * windHeading.y;
    auto across = point.y * windHeading.x - point.x * windHeading.y;
    auto swell = std::lerp(0.0016f, 0.0085f, moment.wind);
    auto waves =
        std::sin(along * 4.2f - time * 2.6f + 0.6f * std::sin(across * 1.3f))
        + 0.6f * std::sin(along * 7.1f + across * 2.9f - time * 3.9f);

    auto fromFall = distanceBetween(point, waterfall);
    auto falling =
        0.012f * std::exp(-0.55f * fromFall) * std::sin(fromFall * 6.f - time * 7.f);

    return swell * waves + falling + ringHeightAt(point);
}

Mat4 FloatingPlants::placed(const Floater& floater, const TempleMoment& moment) const
{
    constexpr auto steepest = 0.075f;
    auto reach = std::max(0.8f * floater.radius, 0.1f);
    const auto& centre = floater.centre;
    auto east = heightAt({centre.x + reach, centre.y}, moment);
    auto west = heightAt({centre.x - reach, centre.y}, moment);
    auto south = heightAt({centre.x, centre.y + reach}, moment);
    auto north = heightAt({centre.x, centre.y - reach}, moment);

    // Raindrops land on a pad one after another, each here and there.
    auto patter = 0.022f * moment.rain;
    auto beat = time * 9.f + floater.phase;
    auto slopeX = (east - west) / (2.f * reach) + patter * std::sin(beat)
                  + 0.6f * patter * std::sin(beat * 2.3f);
    auto slopeZ =
        (south - north) / (2.f * reach) + patter * std::cos(beat * 1.21f + 1.f);

    slopeX = steepest * std::tanh(slopeX / steepest) * floater.leaning;
    slopeZ = steepest * std::tanh(slopeZ / steepest) * floater.leaning;

    // The water is drawn flat, so a pad is held up by half of what its lower
    // edge would sink.
    auto tilt = std::hypot(slopeX, slopeZ);
    auto height = 0.25f * (east + west + south + north);
    auto lift = std::max(0.6f * height, 0.f) + 0.5f * tilt * floater.radius;
    auto drift = 0.008f * std::sin(time * 0.4f + floater.phase);

    auto pivot = Vec3 {centre.x, floater.rest.column(3).y, centre.y};
    auto axis = Vec3 {-slopeZ, 0.f, slopeX};
    auto lean = tilt > 1e-6f
                    ? Quat::fromAxisAngle(axis * (1.f / tilt), std::atan(tilt))
                    : Quat {};

    return Mat4::translation(pivot + Vec3 {drift, lift, 0.6f * drift})
           * lean.toMat4() * Mat4::translation(pivot * -1.f) * floater.rest;
}

void FloatingPlants::update(const TempleMoment& moment, float seconds)
{
    time += seconds;

    for (auto& ring: rings)
        ring.age += seconds;

    while (!rings.empty() && rings.front().age > ringSeconds)
        rings.erase(rings.begin());

    for (const auto& floater: floaters)
        nodes[floater.node] = placed(floater, moment);
}
} // namespace SunkenTempleDemo
