#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

// A thin box standing on a floor, and a ball floating beside it, under one
// soft spot light. A lamp lightSize across lights a floor `behind` the box's
// back through a penumbra lightSize * behind / lampBack wide.
namespace SoftSpotShadowTests
{
namespace
{
constexpr auto boxHalfWidth = 0.15f;
constexpr auto boxHeight = 0.8f;
constexpr auto boxHalfDepth = 0.02f;
constexpr auto lampHeight = 2.5f;
constexpr auto lampBack = 3.f;
constexpr auto lampWidth = 0.3f;
constexpr auto lampMapSize = 2048;
constexpr auto ballRadius = 0.25f;
constexpr auto ballCentre = Vec3 {0.85f, 0.6f, 0.2f};

// How much of a disc's diameter lies between a tenth and nine tenths of its
// area, swept from one side.
constexpr auto discEdgeShare = 0.687f;

MeshGeometry<PositionNormalVertex> floorMesh()
{
    auto mesh = MeshGeometry<PositionNormalVertex> {};

    for (auto corner: {Vec3 {-3.f, 0.f, -3.f},
                       Vec3 {-3.f, 0.f, 3.f},
                       Vec3 {3.f, 0.f, 3.f},
                       Vec3 {3.f, 0.f, -3.f}})
        mesh.vertices.add({corner, {0.f, 1.f, 0.f}});

    for (auto index: {0u, 1u, 2u, 0u, 2u, 3u})
        mesh.indices.add(index);

    return mesh;
}

MeshGeometry<PositionNormalVertex> boxMesh()
{
    auto mesh = MeshGeometry<PositionNormalVertex> {};
    auto half = Vec3 {boxHalfWidth, boxHeight * 0.5f, boxHalfDepth};
    auto centre = Vec3 {0.f, boxHeight * 0.5f, 0.f};

    auto addFace = [&](const Vec3& out, const Vec3& right, const Vec3& up)
    {
        auto first = static_cast<std::uint32_t>(mesh.vertices.size());

        for (auto corner: {out - right - up,
                           out + right - up,
                           out + right + up,
                           out - right + up})
            mesh.vertices.add({centre
                                   + Vec3 {corner.x * half.x,
                                           corner.y * half.y,
                                           corner.z * half.z},
                               out});

        for (auto index: {0u, 1u, 2u, 0u, 2u, 3u})
            mesh.indices.add(first + index);
    };

    auto x = Vec3 {1.f, 0.f, 0.f};
    auto y = Vec3 {0.f, 1.f, 0.f};
    auto z = Vec3 {0.f, 0.f, 1.f};
    addFace(z, x, y);
    addFace(z * -1.f, x * -1.f, y);
    addFace(x, z * -1.f, y);
    addFace(x * -1.f, z, y);
    addFace(y, x, z * -1.f);
    addFace(y * -1.f, x, z);
    return mesh;
}

MeshGeometry<PositionNormalVertex> ballMesh()
{
    constexpr auto around = 96;
    constexpr auto rows = 48;
    constexpr auto pi = std::numbers::pi_v<float>;
    auto mesh = MeshGeometry<PositionNormalVertex> {};

    for (int row = 0; row <= rows; ++row)
        for (int column = 0; column <= around; ++column)
        {
            auto down = pi * static_cast<float>(row) / rows;
            auto turn = 2.f * pi * static_cast<float>(column) / around;
            auto normal = Vec3 {std::sin(down) * std::sin(turn),
                                std::cos(down),
                                std::sin(down) * std::cos(turn)};
            mesh.vertices.add({ballCentre + normal * ballRadius, normal});
        }

    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < around; ++column)
        {
            auto a = static_cast<std::uint32_t>(row * (around + 1) + column);
            auto b = a + around + 1;

            for (auto index: {a, b, b + 1, a, b + 1, a + 1})
                mesh.indices.add(index);
        }

    return mesh;
}

// Writes the light's visibility in red and the surface's n.l in green, or,
// as a picture, a grey of both.
struct SoftReceiverProgram final : ComposedProgram
{
    SoftReceiverProgram()
    {
        maps.sampling = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                              GPU::TextureAddressMode::Clamp,
                                              GPU::TextureCompare::LessEqual};
        compile();
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = vertexInput(&PositionNormalVertex::position);
        auto world = varying(position);
        auto normal = normalize(varying(vertexInput(&PositionNormalVertex::normal)));
        setPosition(viewProjection * float4(position, 1.f));

        auto clipOf = [&](const Float3& point)
        { return lightViewProjection * float4(point, 1.f); };
        auto lookup = SpotShadowLookup {.maps = maps,
                                        .layer = toInt(constant(0.f)),
                                        .clipOf = clipOf,
                                        .lightPosition = lightPosition.xyz(),
                                        .lightAxis = lightAxis.xyz(),
                                        .texelWorldSizePerDistance = parameters.x(),
                                        .filterRadius = parameters.y(),
                                        .normalOffsetTexels = parameters.z()};
        auto soft = SpotSoftShadow {.lightSize = softness.x(),
                                    .nearPlane = softness.y(),
                                    .farPlane = softness.z()};
        auto visibility = sampleSoftSpotShadow(*this, lookup, soft, world, normal);
        auto facing = max(dot(normal, normalize(lightPosition.xyz() - world)), 0.f);
        auto grey = sqrt(0.05f + 0.75f * facing * visibility);
        auto shown = parameters.w();
        setFragment(float4(mix(visibility, grey, shown),
                           mix(facing, grey, shown),
                           mix(constant(0.f), grey, shown),
                           1.f));
    }

    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float4x4> lightViewProjection;
    GPU::Uniform<GPU::Float4> lightPosition;
    GPU::Uniform<GPU::Float4> lightAxis;
    GPU::Uniform<GPU::Float4> parameters;
    GPU::Uniform<GPU::Float4> softness;
    GPU::Uniform<GPU::TextureDepth2DArray> maps;

    EACP_SHADER(viewProjection,
                lightViewProjection,
                lightPosition,
                lightAxis,
                parameters,
                softness,
                maps)
};

struct SoftShadowView final : GPU::GPUView
{
    explicit SoftShadowView(float lightSizeToUse = lampWidth)
        : lightSize(lightSizeToUse)
    {
        setDepth(true);
        setSampleCount(1);

        for (const auto& mesh: {floorMesh(), boxMesh(), ballMesh()})
        {
            bounds.include(boundsOf(mesh));
            meshes.add(uploadMesh(mesh));
        }

        instances.setNumMeshes(meshes.size());

        for (int mesh = 0; mesh < meshes.size(); ++mesh)
            instances.add(mesh, Mat4 {});
    }

    void render(GPU::Frame& frame) override
    {
        auto light =
            makeSpotLight({0.f, lampHeight, lampBack}, {}, 20.f, 0.4f, 0.5f);
        auto range = localShadowRange(light, bounds);
        maps.fitSpot(0, light, range);
        auto spheres = boundingSpheresOf(meshes);
        streams.prepare(
            instances, spheres, nullptr, InstanceData::TransformsOnly, prepared);

        {
            auto pass = maps.beginCasterPass(frame, 0);
            casters.draw(pass, maps, 0, meshes, prepared);
        }

        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        pipeline.sampleCount = 1;
        pipeline.depth = true;
        pipeline.depthCompare = GPU::DepthCompare::LessEqual;
        pipeline.depthWrite = true;
        receiver.prepare(pipeline);

        auto axis = normalize(light.direction);
        const auto& fit = maps.getSpot(0);
        receiver.viewProjection = viewProjection;
        receiver.lightViewProjection = fit.viewProjection;
        receiver.lightPosition =
            Vec4 {light.position.x, light.position.y, light.position.z, 1.f};
        receiver.lightAxis = Vec4 {axis.x, axis.y, axis.z, 0.f};
        receiver.parameters = Vec4 {fit.texelWorldSizePerDistance,
                                    1.5f / static_cast<float>(lampMapSize),
                                    1.5f,
                                    asPicture ? 1.f : 0.f};
        receiver.softness = Vec4 {lightSize, range.nearPlane, range.farPlane, 0.f};
        receiver.maps = maps.getTarget();

        auto pass =
            frame.beginPass(GPU::RenderPassDescriptor {Color {1.f, 0.f, 0.f}});

        for (int mesh = 0; mesh < meshes.size(); ++mesh)
            if (!onlyFloor || mesh == 0)
            {
                pass.bind(receiver, *meshes[mesh].vertices);
                pass.drawIndexed(*meshes[mesh].indices,
                                 meshes[mesh].indexCount,
                                 meshes[mesh].indexFormat);
            }
    }

    Image draw(int width, int height)
    {
        setBounds({0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
        return renderToImage(1.f);
    }

    void lookFrom(const Vec3& eye, const Vec3& target, float aspect, float lens)
    {
        viewProjection = Mat4::perspective(aspect, lens, 0.05f, 30.f)
                         * Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});
        onlyFloor = false;
    }

    float lightSize;
    bool onlyFloor = false;
    bool asPicture = false;
    Mat4 viewProjection;
    Bounds bounds;
    Vector<GpuMesh> meshes;
    InstanceLists<> instances;
    InstanceStreams<> streams;
    PreparedInstances prepared;
    SpotShadowMaps maps {{.size = lampMapSize}};
    ShadowCasters<PositionNormalVertex> casters;
    SoftReceiverProgram receiver;
};

// The floor alone, straight from above: x from -0.1 to 0.4 across the
// picture, 0.1 in front of the box's middle to 1.1 behind it down it.
struct FloorPlan final
{
    static constexpr auto width = 1000;
    static constexpr auto height = 600;
    static constexpr auto left = -0.1f;
    static constexpr auto metresAcross = 0.5f;
    static constexpr auto front = 0.1f;
    static constexpr auto metresDown = 1.2f;

    explicit FloorPlan(float lightSize)
    {
        auto view = SoftShadowView {lightSize};
        auto plan = Mat4 {};
        plan.setColumn(0, {2.f / metresAcross, 0.f, 0.f, 0.f});
        plan.setColumn(1, {0.f, 0.f, 0.f, 0.f});
        plan.setColumn(2, {0.f, 2.f / metresDown, 0.f, 0.f});
        plan.setColumn(3,
                       {-2.f * left / metresAcross - 1.f,
                        1.f - 2.f * front / metresDown,
                        0.5f,
                        1.f});
        view.viewProjection = plan;
        view.onlyFloor = true;
        image = view.draw(width, height);
    }

    float visibilityAt(float x, float behind) const
    {
        auto column = static_cast<int>((x - left) / metresAcross * width);
        auto row =
            static_cast<int>((behind + boxHalfDepth + front) / metresDown * height);
        return image.at(column, row).r;
    }

    // How far the shadow's side edge, `behind` the box's back, takes from a
    // tenth of the light to nine tenths.
    float edgeWidthAt(float behind) const
    {
        constexpr auto step = metresAcross / width;
        auto start = 0.f;

        for (auto x = 0.f; x < left + metresAcross - step; x += step)
        {
            auto visibility = visibilityAt(x, behind);

            if (visibility < 0.1f)
                start = x;

            if (visibility >= 0.9f)
                return x - start;
        }

        return metresAcross;
    }

    Image image;
};

float expectedEdgeWidth(float lightSize, float behind)
{
    return discEdgeShare * lightSize * behind / lampBack;
}

eacp::FilePath inspectionFile(std::string_view name)
{
    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    return directory / name;
}
} // namespace

auto tContact = test("SoftSpotShadow/isFirmAtContactAndWidensAsTheLampSays") = []
{
    if (!Device::shared().isValid())
        return;

    auto report = std::string {};

    for (auto lightSize: {lampWidth, lampWidth * 2.f})
    {
        auto plan = FloorPlan {lightSize};
        check(plan.image.isValid());

        if (!plan.image.isValid())
            return;

        for (auto behind: {0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.45f, 0.6f, 0.8f})
        {
            auto width = plan.edgeWidthAt(behind);
            auto expected = expectedEdgeWidth(lightSize, behind);
            auto line = eacp::Strings::format(
                "lamp {:.2f} m, {:.2f} m behind: {:.1f} mm, expected {:.1f} mm",
                lightSize,
                behind,
                width * 1000.f,
                expected * 1000.f);
            report += line + "\n";

            if (behind <= 0.05f)
                check(width < 0.012f, line);
            else if (behind >= 0.2f && lightSize * behind / lampBack < 0.085f)
                check(width > expected * 0.7f && width < expected * 1.35f, line);
        }
    }

    eacp::Files::writeFile(inspectionFile("SoftSpotWidths.txt"),
                           std::string_view {report});
};

auto tLeak = test("SoftSpotShadow/noLightLeaksAlongTheContactLine") = []
{
    if (!Device::shared().isValid())
        return;

    auto plan = FloorPlan {lampWidth};
    auto brightest = 0.f;

    for (auto behind = 0.004f; behind < 0.1f; behind += 0.002f)
        for (auto x = 0.f; x < boxHalfWidth - 0.015f; x += 0.002f)
            brightest = std::max(brightest, plan.visibilityAt(x, behind));

    check(brightest < 0.02f, eacp::Strings::format("leaks {:.3f}", brightest));
};

auto tSpecks = test("SoftSpotShadow/litFloorAndBallHaveNoSpecks") = []
{
    if (!Device::shared().isValid())
        return;

    auto plan = FloorPlan {lampWidth};
    auto darkestFloor = 1.f;

    for (auto behind = -0.1f; behind < 0.05f; behind += 0.002f)
        for (auto x = boxHalfWidth + 0.03f; x < 0.39f; x += 0.0005f)
            darkestFloor = std::min(darkestFloor, plan.visibilityAt(x, behind));

    check(darkestFloor > 0.99f,
          eacp::Strings::format("the floor falls to {:.3f}", darkestFloor));

    auto view = SoftShadowView {};
    view.lookFrom({0.85f, 1.9f, 2.2f}, ballCentre, 1.f, 0.24f);
    auto image = view.draw(400, 400);
    auto specks = 0;
    auto lit = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto across = (static_cast<float>(x) + 0.5f) / 200.f - 1.f;
            auto down = (static_cast<float>(y) + 0.5f) / 200.f - 1.f;
            auto pixel = image.at(x, y);

            if (across * across + down * down < 0.49f && pixel.g > 0.2f)
            {
                ++lit;
                specks += pixel.r < 0.99f ? 1 : 0;
            }
        }

    check(lit > 20000, eacp::Strings::format("the ball fills {} pixels", lit));
    check(specks == 0, eacp::Strings::format("{} dark pixels", specks));
};

auto tPicture = test("SoftSpotShadow/theThinBoxScene") = []
{
    if (!Device::shared().isValid())
        return;

    auto view = SoftShadowView {};
    view.asPicture = true;
    view.lookFrom({1.5f, 1.5f, -2.2f}, {0.25f, 0.2f, -0.2f}, 1.5f, 0.75f);
    auto image = view.draw(1200, 800);
    check(image.isValid());

    // Android encodes images through Java, which a plain executable lacks.
    if (image.isValid() && !eacp::Platform::isAndroid())
        image.save(inspectionFile("SoftSpotScene.png"));
};
} // namespace SoftSpotShadowTests
