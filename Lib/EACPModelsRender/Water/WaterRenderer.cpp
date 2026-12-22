#include "WaterRenderer.h"
#include "WaterLensShader.h"

#include <EACPModelsBlocks/GBuffer/GBufferTargets.h>
#include <EACPModelsBlocks/Shadows/ShadowTargets.h>
#include <EACPModelsBlocks/Textures/TargetSizes.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels::Render
{
namespace
{
constexpr auto maxGridSide = 256;

Vec4 withW(const Vec3& v, float w)
{
    return {v.x, v.y, v.z, w};
}

Vec4 rectangleOf(const WaterSurface& water)
{
    return {water.origin.x, water.origin.y, water.size.x, water.size.y};
}

Vec4 sizeAndInverse(const WaterFrame& frame)
{
    auto width = static_cast<float>(frame.width);
    auto height = static_cast<float>(frame.height);
    return {width, height, 1.f / width, 1.f / height};
}

Vec3 nonNegative(const Vec3& v)
{
    return {std::max(v.x, 0.f), std::max(v.y, 0.f), std::max(v.z, 0.f)};
}

// A quad for every ripple cell up to the largest grid, and one quad for
// water without ripples, whose surface is flat.
int gridSideFor(const Blocks::RippleField& ripples, float cells)
{
    return ripples.buffer == nullptr
               ? 1
               : std::clamp(static_cast<int>(cells), 1, maxGridSide);
}

Blocks::GpuMesh makeGrid(int columns, int rows)
{
    auto vertices = Vector<WaterGridVertex> {};
    vertices.reserve((columns + 1) * (rows + 1));

    for (int row = 0; row <= rows; ++row)
        for (int column = 0; column <= columns; ++column)
            vertices.add({{static_cast<float>(column) / static_cast<float>(columns),
                           static_cast<float>(row) / static_cast<float>(rows)}});

    auto indices = Vector<std::uint32_t> {};
    indices.reserve(columns * rows * 6);
    auto across = static_cast<std::uint32_t>(columns + 1);

    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column)
        {
            auto corner = static_cast<std::uint32_t>(row) * across
                          + static_cast<std::uint32_t>(column);

            for (auto index: {corner,
                              corner + across,
                              corner + 1,
                              corner + 1,
                              corner + across,
                              corner + across + 1})
                indices.add(index);
        }

    return Blocks::uploadMeshBytes(
        vertices.data(),
        static_cast<int>(sizeof(WaterGridVertex)),
        vertices.size(),
        Span<const std::uint32_t>(indices.data(), indices.size()),
        {});
}

void setShape(WaterShapeUniforms& shape,
              const WaterFrame& frame,
              const GPU::Buffer& standInRipples)
{
    const auto& water = frame.water;
    auto side = frame.sideOfEye();
    shape.lens = Vec4 {
        side == WaterSide::Astride ? frame.lensDistance() : 0.f, 0.f, 0.f, 0.f};
    shape.placement = rectangleOf(water);
    shape.shape = Vec4 {water.level,
                        water.rippleSteepness,
                        std::clamp(water.roughness, 0.f, 1.f),
                        side == WaterSide::Under ? -1.f : 1.f};
    shape.wind.set(water.wind, frame.timeSeconds);
    shape.ripples.set(water.ripples);

    if (water.ripples.buffer == nullptr)
        shape.ripples.field = standInRipples;
}

// What the environment shows of a white surface facing up.
Vec3 daylightOf(const PbrEnvironment& environment)
{
    return nonNegative(environment.irradiance.evaluate({0.f, 1.f, 0.f})
                       * environment.intensity);
}

// 1 as the lens comes up, 0 once it is dry.
float wetnessOf(const WaterSurface& water)
{
    auto seconds = water.secondsSinceSurfacing;
    return seconds < 0.f || water.wetSeconds <= 0.f
               ? 0.f
               : std::clamp(1.f - seconds / water.wetSeconds, 0.f, 1.f);
}

void setSubmergedScene(SubmergedSceneUniforms& scene,
                       const WaterFrame& frame,
                       const WaterSurroundings& surroundings)
{
    const auto& water = frame.water;
    scene.camera.set(frame.rays());
    scene.haze.set(surroundings.fog);
    scene.sceneColour = *surroundings.scene.buffer();
    scene.behindMotion = surroundings.motion;
    scene.jitter = Vec4 {frame.jitter.x, frame.jitter.y, 0.f, 0.f};
    scene.absorption =
        withW(nonNegative(water.absorption), std::max(water.depth, 0.01f));
    scene.scattering = withW(nonNegative(water.scattering), 0.f);
    scene.daylight = withW(daylightOf(surroundings.environment), 0.f);
    scene.resolveWeight = surroundings.resolveWeight;
}
} // namespace

float WaterFrame::lensDistance() const
{
    return std::max(water.lensDistance, camera.nearPlane * 1.01f);
}

Blocks::TraceCamera WaterFrame::rays() const
{
    return Blocks::TraceCamera::fromView(camera.view, camera.verticalFov, aspect());
}

WaterSide WaterFrame::sideOfEye() const
{
    // Higher than ripples stand, but beside a splash.
    constexpr auto rippleReach = 0.15f;

    const auto& eye = camera.eye;
    auto distance = lensDistance();
    auto low = water.origin;
    auto high = water.origin + water.size;
    auto overWater = [&](float slack)
    {
        return eye.x >= low.x - slack && eye.z >= low.y - slack
               && eye.x <= high.x + slack && eye.z <= high.y + slack;
    };

    auto lens = rays();
    auto middle = lens.forward.y * distance;
    auto spread = (std::abs(lens.right.y) + std::abs(lens.up.y)) * distance;
    auto lowest = eye.y + std::min(middle - spread, 0.f);
    auto highest = eye.y + std::max(middle + spread, 0.f);

    if (lowest > water.level + rippleReach || !overWater(distance * 2.f))
        return WaterSide::Over;

    if (highest < water.level - rippleReach)
        return overWater(0.f) ? WaterSide::Under : WaterSide::Over;

    return WaterSide::Astride;
}

WaterRenderer::WaterRenderer() = default;
WaterRenderer::~WaterRenderer() = default;
WaterRenderer::WaterRenderer(WaterRenderer&&) noexcept = default;
WaterRenderer& WaterRenderer::operator=(WaterRenderer&&) noexcept = default;

void WaterRenderer::prepareGrid(const WaterSurface& water)
{
    auto columns = gridSideFor(water.ripples, water.ripples.grid.x);
    auto rows = gridSideFor(water.ripples, water.ripples.grid.y);

    if (columns == gridColumns && rows == gridRows && grid.isValid())
        return;

    grid = makeGrid(columns, rows);
    gridColumns = columns;
    gridRows = rows;
}

const GPU::Buffer& WaterRenderer::standInRecords()
{
    if (!emptyRecords.has_value())
    {
        const auto records = Array<float, 12> {
            0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, -1.f, 0.f, 0.f, 0.f};
        emptyRecords = GPU::Device::shared().makeBuffer(
            records.data(), sizeof(float) * 12, GPU::BufferUsage::Storage);
    }

    return *emptyRecords;
}

const GPU::Texture& WaterRenderer::standInShadows()
{
    if (!emptyShadows.has_value())
        emptyShadows = Blocks::makeShadowTarget(
            {.size = 1, .kind = GPU::TextureType::TwoDArray, .layers = 1});

    return *emptyShadows;
}

void WaterRenderer::drawGrid(GPU::RenderPass& pass, GPU::ShaderProgram& program)
{
    pass.bind(program, *grid.vertices);
    pass.drawIndexed(*grid.indices, grid.indexCount, grid.indexFormat);
}

void WaterRenderer::drawGBuffer(GPU::RenderPass& pass,
                                const WaterFrame& frame,
                                const WaterMotion& motion)
{
    if (!gBufferShader)
    {
        gBufferShader = makeOwned<WaterGBufferShader>();
        auto descriptor = Blocks::GBufferTargets::makePipeline();
        descriptor.cullMode = GPU::CullMode::None;
        gBufferShader->prepare(descriptor);
    }

    prepareGrid(frame.water);

    if (!grid.isValid() || !gBufferShader->pipeline().isValid())
        return;

    auto& shader = *gBufferShader;
    setShape(shader.water, frame, standInRecords());
    shader.viewProjection = frame.viewProjection;
    shader.currentViewProjection = motion.viewProjection;
    shader.previousViewProjection = motion.previousViewProjection;
    shader.eyePosition = frame.camera.eye;
    shader.timing = Vec4 {motion.secondsSincePrevious,
                          motion.secondsSincePrevious > 0.f
                              ? std::min(frame.water.wind.strength * 12.f, 0.6f)
                              : 0.f,
                          0.f,
                          0.f};
    drawGrid(pass, shader);
}

void WaterRenderer::prepareScenePrograms(const SceneKey& key)
{
    if (surfaceShader && volumeShader && sceneKey == key)
        return;

    sceneKey = key;
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = key.colourFormat;
    descriptor.sampleCount = key.sampleCount;
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = true;
    descriptor.depthCompare = GPU::DepthCompare::LessEqual;

    surfaceShader = makeOwned<WaterShader>();
    surfaceShader->prepare(descriptor);

    descriptor.depthCompare = GPU::DepthCompare::Always;
    descriptor.depthWrite = false;
    volumeShader = makeOwned<WaterVolumeShader>();
    volumeShader->prepare(descriptor);
}

void WaterRenderer::drawScene(GPU::RenderPass& pass,
                              const WaterFrame& frame,
                              const WaterSurroundings& surroundings,
                              GPU::PixelFormat colourFormat,
                              int sampleCount)
{
    if (surroundings.scene.buffer() == nullptr)
        return;

    prepareScenePrograms({colourFormat, sampleCount});
    prepareGrid(frame.water);

    if (!grid.isValid() || !surfaceShader->pipeline().isValid()
        || !volumeShader->pipeline().isValid())
        return;

    if (frame.sideOfEye() != WaterSide::Over)
    {
        setShape(volumeShader->water, frame, standInRecords());
        setSubmergedScene(volumeShader->scene, frame, surroundings);
        volumeShader->targetSize = sizeAndInverse(frame);
        pass.draw(*volumeShader);
    }

    const auto& water = frame.water;
    const auto& environment = surroundings.environment;
    auto& shader = *surfaceShader;
    setShape(shader.water, frame, standInRecords());
    setSubmergedScene(shader.scene, frame, surroundings);
    shader.viewProjection = frame.viewProjection;
    shader.targetSize = sizeAndInverse(frame);
    shader.look = Vec4 {std::max(water.refraction, 0.f),
                        std::max(water.foamDepth, 1e-3f),
                        std::clamp(water.foam, 0.f, 1.f),
                        0.f};

    auto hasCube = environment.hasSpecular();
    shader.environmentCube =
        hasCube ? *environment.specularCube : surroundings.fallbackCube;
    shader.environment = Vec4 {environment.specularMaxLevel,
                               environment.specularIntensity(),
                               hasCube ? 1.f : 0.f,
                               0.f};

    auto sun = surroundings.sun.value_or(WaterSun {});
    auto shadowed = surroundings.sun.has_value() && sun.shadow != nullptr;
    shader.sunTravel = withW(normalize(sun.travel), shadowed ? 1.f : 0.f);
    shader.sunRadiance = withW(sun.radiance, 0.f);

    if (shadowed)
        shader.sunShadow.set(*sun.shadow);
    else
        shader.sunShadow.setUnshadowed(standInShadows());

    shader.caustics.set(surroundings.caustics, standInRecords());

    const auto& reflections = surroundings.reflections;
    auto traced = reflections.records != nullptr;
    shader.traced = traced ? *reflections.records : standInRecords();
    shader.tracedGrid = Vec4 {static_cast<float>(traced ? reflections.width : 1),
                              static_cast<float>(traced ? reflections.height : 1),
                              traced ? 1.f : 0.f,
                              0.f};
    drawGrid(pass, shader);
}

void WaterRenderer::prepareLensShader()
{
    if (lensShader)
        return;

    lensShader = makeOwned<WaterLensShader>();
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(GPU::TextureFormat::RGBA16Float);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    lensShader->prepare(descriptor);
}

const GPU::Texture* WaterRenderer::drawLens(GPU::Frame& frame,
                                            const WaterFrame& water,
                                            const WaterPicture& picture)
{
    prepareLensShader();

    const auto& surface = water.water;
    auto side = water.sideOfEye();
    auto wetness = wetnessOf(surface);
    auto altersDepths = surface.motes > 0.f || surface.softness > 0.f;

    if (side != WaterSide::Astride && wetness <= 0.f
        && (side != WaterSide::Under || !altersDepths))
        return nullptr;

    if (!Blocks::hasSize(lensTarget, water.width, water.height))
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = water.width;
        descriptor.height = water.height;
        descriptor.format = GPU::TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        lensTarget = GPU::Device::shared().makeTexture(descriptor, nullptr);
    }

    if (!lensShader->pipeline().isValid() || !lensTarget->isValid())
        return nullptr;

    constexpr auto sunShare = 0.12f;
    auto sun = picture.sun.value_or(WaterSun {});
    auto& shader = *lensShader;
    setShape(shader.water, water, standInRecords());
    shader.camera.set(water.rays());
    shader.sceneImage = picture.scene;
    shader.motionImage = picture.motion;
    shader.targetSize = sizeAndInverse(water);
    shader.medium = withW(
        nonNegative(surface.absorption) + nonNegative(surface.scattering), 0.f);
    shader.light =
        withW(daylightOf(picture.environment) + nonNegative(sun.radiance) * sunShare,
              std::max(surface.softness, 0.f));
    shader.wetness =
        Vec4 {std::max(surface.secondsSinceSurfacing, 0.f), wetness, 0.f, 0.f};
    shader.timing = Vec4 {water.timeSeconds, std::max(surface.motes, 0.f), 0.f, 0.f};

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Water on the lens";
    auto pass = frame.beginPass(*lensTarget, descriptor);
    pass.draw(shader);
    return &*lensTarget;
}

Vector<WaterRenderer::Precompilation> WaterRenderer::describePrecompilation() const
{
    auto described = Vector<Precompilation> {};
    auto describe = [&](const char* name, const auto& program)
    {
        if (program)
            described.add({name, program->isPrecompiled({})});
    };

    describe("WaterGBufferShader", gBufferShader);
    describe("WaterShader", surfaceShader);
    describe("WaterVolumeShader", volumeShader);
    describe("WaterLensShader", lensShader);
    return described;
}
} // namespace EACPModels::Render
