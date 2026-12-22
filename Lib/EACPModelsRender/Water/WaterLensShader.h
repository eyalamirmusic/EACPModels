#pragma once

#include "WaterShaders.h"

#include <EACPModelsBlocks/Shading/RainOnGlass.h>

// What the water does to the lens itself, over the finished picture: the line
// where the surface stands on it, the soft distance and the drifting specks
// under it, and the water that runs off it on the way up. Drawn after the
// temporal resolve, whose history a line sweeping over the picture would
// smear. Header-only, for the shader tool.
namespace EACPModels::Render
{
struct WaterLensShader final : Blocks::ComposedProgram
{
    WaterLensShader()
    {
        motionImage.sampling = GPU::TextureSampling {GPU::TextureFilter::Nearest,
                                                     GPU::TextureAddressMode::Clamp};
        sceneImage.sampling = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                                    GPU::TextureAddressMode::Clamp};
        compile();
        setVertices(fullscreenTriangle);
    }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        water.visit(visitor);
        camera.visit(visitor);
        EACP_GPU_FIELDS(visitor,
                        sceneImage,
                        motionImage,
                        targetSize,
                        medium,
                        light,
                        wetness,
                        timing)
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto corner = vertexInput(&FullscreenVertex::position);
        setPosition(float4(corner, 0.f, 1.f));

        auto uv = fragmentCoordinate().xy() * targetSize.zw();
        auto through = rayThrough(uv);

        // How far under the surface the lens is here, in picture heights.
        auto sunk = var(-water.shape.w());
        ifThen(water.isAstride(),
               [&]
               {
                   auto onLens = camera.eye.xyz() + through * water.lens.x();
                   auto lensHeight = 2.f * length(camera.up.xyz()) * water.lens.x();
                   sunk = water.depthOf(onLens) / lensHeight;
               });
        auto line = waterlineAt(uv, sunk.get());

        auto dry = clamp(-sunk.get() * 40.f, 0.f, 1.f);
        auto running = var(float2(constant(0.f), 0.f));
        ifThen(wetness.y() > 0.f, [&] { running = runningWater(uv) * dry; });

        auto at = clamp(uv + line.bend + running.get(), 0.f, 1.f);
        auto seen = var(sampleLevel(sceneImage, at, 0.f).xyz());
        ifThen(sunk.get() > 0.f,
               [&] { seen = seenUnderWater(at, through, seen.get()); });

        // The light the film gathers is the sky's, from higher in the picture.
        auto above = sampleLevel(
            sceneImage, clamp(uv - float2(constant(0.f), 0.16f), 0.f, 1.f), 0.f);
        auto gathered = min(above.xyz() * 1.3f + light.xyz() * 0.05f, 12.f);
        auto edged = mix(seen.get() * (1.f - line.dark), gathered, line.bright);
        setFragment(float4(max(edged, 0.f), 1.f));
    }

    // To a point a unit of view depth away.
    GPU::Float3 rayThrough(const GPU::Float2& uv) const
    {
        return camera.forward.xyz() + camera.right.xyz() * (uv.x() * 2.f - 1.f)
               + camera.up.xyz() * (1.f - uv.y() * 2.f);
    }

    struct Waterline
    {
        GPU::Float2 bend;
        GPU::Float dark;
        GPU::Float bright;
    };

    // The film the surface draws up the glass, a little lens along the line:
    // it turns the picture over within itself, dark where it curves away and
    // lit along its upper edge.
    Waterline waterlineAt(const GPU::Float2& uv, const GPU::Float& sunk)
    {
        using namespace eacp::GPU;

        constexpr auto thinnest = 0.006f;
        auto along = uv.x() * targetSize.x() * targetSize.w();
        auto thickness =
            thinnest
            + 0.009f
                  * Blocks::Shading::quickValueNoise(
                      float3(along * 5.f, timing.x() * 1.3f, timing.x() * 0.4f));
        auto across = sunk / thickness;
        auto bump = [](const Float& from) { return exp(-from * from); };
        auto astride = select(water.isAstride(), 1.f, 0.f);
        auto bend = across * bump(across * 0.6f) * (thickness * 2.2f * astride);
        return {float2(constant(0.f), -bend),
                bump((across - 0.55f) * 1.1f) * 0.62f * astride,
                bump((across + 0.75f) * 1.9f) * 0.6f * astride};
    }

    // The sheet slides down first, and leaves drops that thin out behind it.
    GPU::Float2 runningWater(const GPU::Float2& uv)
    {
        using namespace eacp::GPU;

        constexpr auto cells = 10.f;
        auto seconds = wetness.x();
        auto share = wetness.y();
        auto aspect = targetSize.x() * targetSize.w();
        auto position = float2(uv.x() * aspect, uv.y());

        auto noise = [&](float wide, float tall, float slides, float slice)
        {
            return Blocks::Shading::quickValueNoise(
                float3(position.x() * wide,
                       position.y() * tall - seconds * slides,
                       seconds * 0.8f + slice));
        };
        auto streaks = noise(9.f, 1.6f, 2.6f, 0.f);
        auto waves = noise(5.f, 3.5f, 4.f, 7.3f);
        auto upperEdge = seconds * 1.25f + (streaks - 0.5f) * 0.5f - 0.15f;
        auto sheet = smoothstep(upperEdge, upperEdge + 0.16f, uv.y());
        auto sheetBend = float2(streaks - 0.5f, (waves - 0.5f) * 1.4f)
                         * (sheet * 0.09f * smoothstep(0.f, 0.3f, share));

        auto drops = Blocks::Shading::rainSlope(
            position * cells, share * 0.7f, constant(9.f), seconds + 3.f);
        auto dropBend =
            drops * ((1.f - sheet) * 0.03f * smoothstep(0.f, 0.5f, share));

        // There is no picture past the edges to bend in.
        auto fromEdge = min(min(uv.x(), 1.f - uv.x()), min(uv.y(), 1.f - uv.y()));
        auto bend = (sheetBend + dropBend) * smoothstep(0.f, 0.12f, fromEdge);
        return float2(bend.x() / aspect, bend.y());
    }

    GPU::Float3 seenUnderWater(const GPU::Float2& uv,
                               const GPU::Float3& through,
                               const GPU::Float3& sharp) const
    {
        using namespace eacp::GPU;

        constexpr auto taps = 8;
        auto stored = sampleLevel(motionImage, uv, 0.f);
        auto depth = select(stored.w() > 0.5f, stored.z(), 60.f);
        auto distance = length(through) * depth;
        auto spread = smoothstep(1.5f, 11.f, distance) * light.w() * 0.0022f;
        auto sum = sharp * 1.5f;

        for (int tap = 0; tap < taps; ++tap)
        {
            auto angle = 6.2831853f * static_cast<float>(tap) / taps;
            auto reach = tap % 2 == 0 ? 1.f : 0.55f;
            auto offset = float2(spread * (std::cos(angle) * reach * targetSize.y())
                                     * targetSize.z(),
                                 spread * (std::sin(angle) * reach));
            sum = sum + sampleLevel(sceneImage, uv + offset, 0.f).xyz();
        }

        auto softened = sum * (1.f / (static_cast<float>(taps) + 1.5f));
        return softened + driftingSpecks(normalize(through), distance);
    }

    // Shells of cells around the eye with a speck in some of them, each seen
    // where its own middle is.
    GPU::Float3 driftingSpecks(const GPU::Float3& ray,
                               const GPU::Float& farthest) const
    {
        using namespace eacp::GPU;

        constexpr auto shells = 7;
        auto sum = ray * 0.f;
        auto pixel = targetSize.w() * 2.f * length(camera.up.xyz());
        auto time = timing.x();

        for (int shell = 0; shell < shells; ++shell)
        {
            auto distance = 0.45f + 0.42f * static_cast<float>(shell);
            auto cellSize = 0.22f + 0.055f * static_cast<float>(shell);
            auto drift = float3(time * 0.021f,
                                sin(time * 0.3f + static_cast<float>(shell)) * 0.02f
                                    - time * 0.008f,
                                time * 0.013f);
            auto point = (camera.eye.xyz() + ray * distance + drift) / cellSize
                         + static_cast<float>(shell) * 13.7f;
            auto cell = floor(point);
            auto chance = hashOf(cell);
            auto middle = cell + 0.25f
                          + float3(hashOf(cell + 3.1f),
                                   hashOf(cell + 7.7f),
                                   hashOf(cell + 11.3f))
                                * 0.5f;
            auto toMiddle = (middle - point) * cellSize;
            auto along = dot(toMiddle, ray);
            auto beside = length(toMiddle - ray * along);
            auto radius = 0.0008f + 0.0016f * chance * chance;
            auto drawn = max(radius, pixel * distance * 0.8f);
            auto shape = exp(-beside * beside / (drawn * drawn))
                         * (radius * radius / (drawn * drawn));
            auto here =
                1.f - smoothstep(0.2f * cellSize, 0.42f * cellSize, abs(along));
            auto clear = select(distance + along < farthest, 1.f, 0.f);
            auto shown = select(hashOf(cell + 19.9f) < timing.y() * 0.4f, 1.f, 0.f);
            auto left = exp(-medium.xyz() * (distance * 2.f));
            sum = sum + left * (shape * here * clear * shown * (0.4f + chance));
        }

        return sum * light.xyz();
    }

    static GPU::Float hashOf(const GPU::Float3& cell)
    {
        using namespace eacp::GPU;

        auto p = fract(cell * 0.1031f);
        p = p + dot(p, float3(p.y(), p.z(), p.x()) + 33.33f);
        return fract((p.x() + p.y()) * p.z());
    }

    WaterShapeUniforms water;
    Blocks::TraceCameraUniforms camera;
    GPU::Uniform<GPU::Texture2D> sceneImage;
    // The G-buffer's motion target with the water in it.
    GPU::Uniform<GPU::Texture2D> motionImage;
    // The target's size in pixels in xy, its inverse in zw.
    GPU::Uniform<GPU::Float4> targetSize;
    // What the water takes out of the light per world unit, in xyz.
    GPU::Uniform<GPU::Float4> medium;
    // The light specks stand in, in xyz; how soft the distance is in w.
    GPU::Uniform<GPU::Float4> light;
    // x: the seconds since the lens came up, y: how wet it still is, 1 to 0.
    GPU::Uniform<GPU::Float4> wetness;
    // x: the time in seconds, y: how many specks there are.
    GPU::Uniform<GPU::Float4> timing;
};
} // namespace EACPModels::Render
