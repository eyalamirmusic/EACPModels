#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;

namespace ScreenOcclusionTests
{
namespace
{
constexpr auto occlusionPictureSize = 128;
constexpr auto boxHalfWidth = 0.5f;
constexpr auto boxHeight = 1.f;

struct SurfacePoint
{
    float distance = 1e30f;
    Vec3 normal;
};

using OcclusionScene = std::function<SurfacePoint(const TraceRay&)>;

SurfacePoint emptyFloor(const TraceRay& ray)
{
    if (ray.direction.y >= 0.f)
        return {};

    return {-ray.origin.y / ray.direction.y, {0.f, 1.f, 0.f}};
}

// The box's front, at z = boxHalfWidth, and its top.
SurfacePoint boxOnFloor(const TraceRay& ray)
{
    auto nearest = emptyFloor(ray);
    auto meet = [&](float distance, const Vec3& normal)
    {
        constexpr auto rounding = 1e-4f;
        auto at = ray.origin + ray.direction * distance;

        if (distance > 0.f && distance < nearest.distance
            && std::abs(at.x) <= boxHalfWidth
            && std::abs(at.z) <= boxHalfWidth + rounding
            && at.y <= boxHeight + rounding && at.y >= 0.f)
            nearest = {distance, normal};
    };

    meet((boxHalfWidth - ray.origin.z) / ray.direction.z, {0.f, 0.f, 1.f});
    meet((boxHeight - ray.origin.y) / ray.direction.y, {0.f, 1.f, 0.f});
    return nearest;
}

// A post far in front of a wall that fills the view behind it.
constexpr auto postHalfWidth = 0.3f;

SurfacePoint postBeforeWall(const TraceRay& ray)
{
    auto distance = ray.origin.z / -ray.direction.z;

    if (std::abs(ray.direction.x * distance) <= postHalfWidth)
        return {distance, {0.f, 0.f, 1.f}};

    return {(ray.origin.z + 6.f) / -ray.direction.z, {0.f, 0.f, 1.f}};
}

struct OcclusionView final : GPU::GPUView
{
    OcclusionView(const OcclusionScene& scene,
                  const TraceCamera& cameraToUse,
                  const ScreenOcclusionSettings& settingsToUse)
        : camera(cameraToUse)
        , settings(settingsToUse)
    {
        auto surfaceTexels = Vector<Vec4> {};
        auto motionTexels = Vector<Vec4> {};

        for (int y = 0; y < occlusionPictureSize; ++y)
            for (int x = 0; x < occlusionPictureSize; ++x)
            {
                auto ray = camera.rayThrough(
                    x, y, occlusionPictureSize, occlusionPictureSize);
                auto hit = scene(ray);
                auto drawn = hit.distance < 100.f;
                auto depth = drawn
                                 ? hit.distance * dot(ray.direction, camera.forward)
                                 : gBufferClearedDepth;
                auto n = drawn ? hit.normal : Vec3 {};
                surfaceTexels.add({n.x, n.y, n.z, 0.5f});
                motionTexels.add({0.f, 0.f, depth, drawn ? 1.f : 0.f});
            }

        surface = imageOf(surfaceTexels);
        motion = imageOf(motionTexels);
        setBounds({0.f, 0.f, 4.f, 4.f});
    }

    static GPU::Texture imageOf(const Vector<Vec4>& texels)
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = occlusionPictureSize;
        descriptor.height = occlusionPictureSize;
        descriptor.format = GPU::TextureFormat::RGBA32Float;
        return Device::shared().makeTexture(descriptor, texels.data());
    }

    void render(GPU::Frame& frame) override
    {
        rendered = occlusion.render(frame, *surface, *motion, camera, settings);
    }

    Vector<Vec4> records()
    {
        renderToImage(1.f);

        if (!rendered)
            return {};

        auto count = occlusion.gridSize().pixels();
        auto read = Vector<Vec4>(count);
        occlusion.result()->read(read.data(),
                                 static_cast<std::int64_t>(sizeof(Vec4)) * count);
        return read;
    }

    TraceCamera camera;
    ScreenOcclusionSettings settings;
    ScreenOcclusion occlusion;
    std::optional<GPU::Texture> surface;
    std::optional<GPU::Texture> motion;
    bool rendered = false;
};

ScreenOcclusionSettings switchedOn()
{
    auto settings = ScreenOcclusionSettings {};
    settings.enabled = true;
    return settings;
}

TraceCamera aboveTheFloor()
{
    return TraceCamera::lookAt(
        {0.f, 2.f, 4.f}, {0.f, 0.3f, 0.f}, {0.f, 1.f, 0.f}, 0.8f, 1.f);
}

constexpr auto gridSide = occlusionPictureSize / 2;

float leftAt(const Vector<Vec4>& records, int x, int y)
{
    return records[y * gridSide + x].x;
}

float leftAt(const Vector<Vec4>& records, const TraceCamera& camera, const Vec3& at)
{
    auto toPoint = at - camera.eye;
    auto through = toPoint * (1.f / dot(toPoint, camera.forward));
    auto side = [&](const Vec3& axis)
    { return dot(through, axis) / dot(axis, axis); };
    auto pixel = [](float ndc)
    { return static_cast<int>((ndc * 0.5f + 0.5f) * static_cast<float>(gridSide)); };
    return leftAt(records, pixel(side(camera.right)), pixel(-side(camera.up)));
}

float leastLeft(const Vector<Vec4>& records)
{
    auto least = 1.f;

    for (int y = 0; y < gridSide; ++y)
        for (int x = 0; x < gridSide; ++x)
            least = std::min(least, leftAt(records, x, y));

    return least;
}
} // namespace

auto tScreenOcclusionOff = test("ScreenOcclusion/offGivesNoResult") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = OcclusionView {boxOnFloor, aboveTheFloor(), {}};
    check(view.records().empty());
    check(view.occlusion.result() == nullptr);
};

auto tScreenOcclusionFlat = test("ScreenOcclusion/aFlatFloorStaysUnshaded") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = OcclusionView {emptyFloor, aboveTheFloor(), switchedOn()};
    auto records = view.records();
    check(!records.empty());

    if (!records.empty())
        check(leastLeft(records) > 0.999f,
              eacp::Strings::format("least {:.4f}", leastLeft(records)));
};

auto tScreenOcclusionBox = test("ScreenOcclusion/aBoxDarkensTheFloorItStandsOn") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = aboveTheFloor();
    auto records = OcclusionView {boxOnFloor, camera, switchedOn()}.records();
    check(!records.empty());

    if (records.empty())
        return;

    auto touching = leastLeft(records);
    auto near = leftAt(records, camera, {0.f, 0.f, boxHalfWidth + 0.4f});
    auto open = leftAt(records, camera, {0.f, 0.f, boxHalfWidth + 0.9f});
    auto measured = eacp::Strings::format(
        "touching {:.3f}, near {:.3f}, open {:.3f}", touching, near, open);
    check(touching < 0.8f, measured);
    check(near > touching + 0.1f, measured);
    check(open > 0.99f, measured);
};

auto tScreenOcclusionContact = test("ScreenOcclusion/contactAloneStaysClose") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = aboveTheFloor();
    auto contactOnly = switchedOn();
    contactOnly.intensity = 0.f;
    contactOnly.contactDistance = 0.3f;
    auto records = OcclusionView {boxOnFloor, camera, contactOnly}.records();
    check(!records.empty());

    if (records.empty())
        return;

    auto touching = leastLeft(records);
    auto near = leftAt(records, camera, {0.f, 0.f, boxHalfWidth + 0.5f});
    auto measured =
        eacp::Strings::format("touching {:.3f}, near {:.3f}", touching, near);
    check(touching < 0.85f, measured);
    check(near > 0.99f, measured);
};

auto tScreenOcclusionDirect =
    test("ScreenOcclusion/directLightIsTakenOnlyWhereAsked") = []
{
    if (!Device::shared().isValid())
        return;

    auto leastDirect = [](float onDirectLight)
    {
        auto settings = switchedOn();
        settings.contactDistance = 0.3f;
        settings.contactOnDirectLight = onDirectLight;
        auto least = 1.f;

        for (const auto& record:
             OcclusionView {boxOnFloor, aboveTheFloor(), settings}.records())
            least = std::min(least, record.y);

        return least;
    };

    auto unasked = leastDirect(0.f);
    auto asked = leastDirect(1.f);
    auto measured =
        eacp::Strings::format("unasked {:.4f}, asked {:.3f}", unasked, asked);
    check(unasked > 0.999f, measured);
    check(asked < 0.8f, measured);
};

auto tScreenOcclusionHalo = test("ScreenOcclusion/aFarWallHasNoHaloAroundAPost") = []
{
    if (!Device::shared().isValid())
        return;

    auto camera = TraceCamera::lookAt(
        {0.f, 0.f, 3.f}, {0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, 0.8f, 1.f);
    auto records = OcclusionView {postBeforeWall, camera, switchedOn()}.records();
    check(!records.empty());

    if (!records.empty())
        check(leastLeft(records) > 0.999f,
              eacp::Strings::format("least {:.4f}", leastLeft(records)));
};
} // namespace ScreenOcclusionTests
