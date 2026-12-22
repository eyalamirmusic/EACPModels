#include <EACPModels/EACPModels.h>
#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;

namespace ShelterTests
{
namespace
{
constexpr auto waterLevel = 0.1f;
constexpr auto roofHeight = 3.f;

// A floor with a roof over everything left of x = 0, and a slab of water.
Model makeRoofedFloor()
{
    auto primitive = Primitive {};
    appendParallelogram(
        primitive, {-4.f, 0.f, 4.f}, {8.f, 0.f, 0.f}, {0.f, 0.f, -8.f});
    appendParallelogram(
        primitive, {-4.f, roofHeight, 4.f}, {4.f, 0.f, 0.f}, {0.f, 0.f, -8.f});

    auto mesh = Mesh {};
    mesh.primitives.add(primitive);
    auto model = Model {};
    model.meshes.add(mesh);
    auto node = Node {};
    node.meshIndex = 0;
    node.local.translation = {0.f, 0.f, 1.f};
    model.nodes.add(node);
    return model;
}

ParticleSettings poolSplashes(const ShelterMap& shelter)
{
    auto splashes =
        splashParticles({ParticleArea {{0.f, waterLevel, 1.f}, {3.f, 0.f, 2.f}}});
    splashes.shelter = &shelter;
    return splashes;
}

ShelterMap makeShelter()
{
    auto shelter = ShelterMap::fromModel(makeRoofedFloor());
    shelter.addRectangle({-3.f, -1.f}, {6.f, 4.f}, waterLevel);
    return shelter;
}
} // namespace

auto tShelterHeights = test("Shelter/theHighestSurfaceCounts") = []
{
    auto shelter = ShelterMap::fromModel(makeRoofedFloor());
    check(std::abs(shelter.heightAt({-2.f, 1.f}) - roofHeight) < 1e-4f);
    check(std::abs(shelter.heightAt({2.f, 1.f})) < 1e-4f);
    check(std::abs(shelter.heightAt({2.f, 4.9f})) < 1e-4f,
          "the node's place counts");
    check(shelter.heightAt({2.f, -3.4f}) == ShelterMap::openSky);
    check(shelter.heightAt({200.f, 0.f}) == ShelterMap::openSky);
    check(shelter.isSheltered({-2.f, 0.f, 1.f}));
    check(!shelter.isSheltered({-2.f, roofHeight, 1.f}));
    check(!shelter.isSheltered({2.f, 0.f, 1.f}));
};

auto tShelterOpenMaterials = test("Shelter/rainFallsThroughOpenMaterials") = []
{
    auto canopy = makeRoofedFloor();
    auto leaf = Material {};
    leaf.name = "Leaf";
    canopy.materials.add(leaf);
    canopy.meshes[0].primitives[0].materialIndex = 0;

    auto model = makeRoofedFloor();
    model.materials.add(leaf);
    model.meshes.add(canopy.meshes[0]);
    auto above = Node {};
    above.meshIndex = 1;
    above.local.translation = {0.f, 5.f, 1.f};
    model.nodes.add(above);

    auto grid = ShelterGrid {{-4.f, -4.f}, {8.f, 8.f}, 64, 64};
    auto closed = ShelterMap::fromModel(model, grid);
    auto open = ShelterMap::fromModel(model, grid, {"Leaf"});
    check(closed.isSheltered({2.f, 0.f, 1.f}));
    check(!open.isSheltered({2.f, 0.f, 1.f}));
    check(open.isSheltered({-2.f, 0.f, 1.f}));
};

auto tShelterHasNoCracks = test("Shelter/sharedEdgesLeaveNoCracks") = []
{
    auto shelter = ShelterMap {{{0.f, 0.f}, {4.f, 4.f}, 64, 64}};
    auto middle = Vec3 {1.71f, 1.f, 2.13f};
    auto corners = Array<Vec3, 4> {
        {0.f, 1.f, 0.f}, {4.f, 1.f, 0.f}, {4.f, 1.f, 4.f}, {0.f, 1.f, 4.f}};

    for (int i = 0; i < 4; ++i)
        shelter.addTriangle(middle, corners[i], corners[(i + 1) % 4]);

    const auto& heights = shelter.getHeights();
    check(std::all_of(heights.begin(),
                      heights.end(),
                      [](float height) { return std::abs(height - 1.f) < 1e-4f; }));
};

auto tShelterRevisions = test("Shelter/changesShowInTheRevision") = []
{
    auto first = ShelterMap {{}};
    auto second = ShelterMap {{}};
    check(first.getRevision() != second.getRevision());
    auto before = first.getRevision();
    first.addTriangle({0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
    check(first.getRevision() != before);
};

auto tHitsStayOutside = test("Shelter/hitsLandOnlyInTheOpen") = []
{
    auto shelter = makeShelter();
    auto splashes = poolSplashes(shelter);
    auto open = splashes;
    open.shelter = nullptr;
    auto hits = RainHits {splashes};
    auto allHits = RainHits {open};
    auto landed = 0;
    auto expected = 0;

    for (int frame = 0; frame < 120; ++frame)
    {
        for (const auto& hit: hits.advance(1.f / 60.f))
        {
            check(hit.position.x > -0.05f, "nothing lands under the roof");
            check(std::abs(hit.position.y - waterLevel) < 1e-4f);
            ++landed;
        }

        for (const auto& hit: allHits.advance(1.f / 60.f))
            expected += shelter.isSheltered(hit.position) ? 0 : 1;
    }

    check(landed == expected);
    check(landed > 200, eacp::Strings::format("{} hits", landed));
};

auto tCrownsStandOnTheRoof = test("Shelter/crownsAgreeWithTheHitsAndTheRoof") = []
{
    if (!Device::shared().isValid())
        return;

    auto shelter = makeShelter();
    auto splashes = poolSplashes(shelter);
    auto system = ParticleSystem {};
    auto& emitter = system.add(splashes);
    constexpr auto seconds = 0.15f;
    emitter.prewarm(seconds);
    auto commands = Device::shared().makeCommandBuffer();
    {
        auto pass = commands.beginCompute();
        check(system.simulate(pass, 0.f));
    }
    commands.commit();

    auto records = Vector<Vec4> {};
    records.resize(splashes.capacity * recordsPerParticle);
    commands.read(*emitter.getRecords(),
                  records.data(),
                  static_cast<std::int64_t>(records.size() * sizeof(Vec4)));

    auto hits = RainHits {splashes};
    auto open = Vector<RainHit> {hits.advance(seconds)};
    auto inTheOpen = 0;
    auto onTheRoof = 0;
    auto worst = 0.f;

    for (int serial = 0; serial < emitter.getNumAlive(); ++serial)
    {
        const auto& record = records[serial * recordsPerParticle];
        auto place = Vec3 {record.x, record.y, record.z};
        auto due = particleBirthPlace(splashes, static_cast<std::uint32_t>(serial));
        worst = std::max(worst, length(place - due));

        if (place.y > roofHeight - 0.01f)
        {
            check(place.x < 0.05f);
            ++onTheRoof;
        }
        else if (inTheOpen < open.size())
            worst = std::max(worst, length(place - open[inTheOpen++].position));
    }

    check(worst < 1e-3f, eacp::Strings::format("{} apart", worst));
    check(inTheOpen == open.size());
    check(inTheOpen > 15 && onTheRoof > 15,
          eacp::Strings::format("{} and {}", inTheOpen, onTheRoof));
};
} // namespace ShelterTests
