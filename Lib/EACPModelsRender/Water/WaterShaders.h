#pragma once

#include "../Shaders/FullscreenTriangle.h"
#include "../Transmission/SceneColourSampling.h"

#include <EACPModelsBlocks/GBuffer/GBufferEncoding.h>
#include <EACPModelsBlocks/Shading/SceneUniforms.h>
#include <EACPModelsBlocks/Shadows/CascadedShadowReceiver.h>
#include <EACPModelsBlocks/Trace/TraceSurfaces.h>
#include <EACPModelsBlocks/Water/CausticSampling.h>
#include <EACPModelsBlocks/Water/RippleSampling.h>
#include <EACPModelsBlocks/Water/WaterOptics.h>
#include <EACPModelsBlocks/Water/WindWaves.h>

// The water's three programs, drawn by WaterRenderer: the surface into the
// G-buffer, the surface into the scene, and the water between an eye under
// the surface and what it sees. None has variants. Header-only, for the
// shader tool.
namespace EACPModels::Render
{
// A corner of the grid the surface is drawn as: 0 to 1 across the rectangle.
struct WaterGridVertex
{
    Vec2 position;
};

struct WaterPoint final
{
    // Unit, toward the eye.
    GPU::Float3 normal;
    GPU::Float roughness;
};

// Where the surface is and which way it faces, for both of its programs.
struct WaterShapeUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("waterPlacement", placement);
        visitor("waterShape", shape);
        visitor("waterLens", lens);
        wind.visit(visitor);
        ripples.visit(visitor);
    }

    GPU::Float2 positionOf(const GPU::Float2& corner) const
    {
        return placement.xy() + corner * placement.zw();
    }

    // 1 where there are ripples at world (x, z), 0 elsewhere.
    GPU::Float rippleShare(const GPU::Float2& position) const
    {
        return eacp::GPU::select(
            Blocks::ripplesCover(ripples.lookup(), position), 1.f, 0.f);
    }

    // How deep a point lies under the rippled surface: negative over it and
    // beside the water.
    GPU::Float depthOf(const GPU::Float3& world) const
    {
        using namespace eacp::GPU;

        auto position = float2(world.x(), world.z());
        auto height = Blocks::sampleRippleHeight(ripples.lookup(), position)
                      * rippleShare(position);
        auto from = position - placement.xy();
        auto inside = min(min(from.x(), placement.z() - from.x()),
                          min(from.y(), placement.w() - from.y()));
        return min(shape.x() + height - world.y(), inside);
    }

    // How far a ray under the water goes from `from` to the pool's walls.
    GPU::Float toWalls(const GPU::Float3& from, const GPU::Float3& ray) const
    {
        using namespace eacp::GPU;

        auto low = placement.xy();
        auto high = low + placement.zw();
        auto acrossX = select(ray.x() > 0.f, high.x() - from.x(), from.x() - low.x())
                       / max(abs(ray.x()), 1e-4f);
        auto acrossZ = select(ray.z() > 0.f, high.y() - from.z(), from.z() - low.y())
                       / max(abs(ray.z()), 1e-4f);
        return max(min(acrossX, acrossZ), 0.f);
    }

    GPU::Bool isAstride() const { return lens.x() > 0.f; }

    // Which side of the surface a point of it is seen from: 1 from over it
    // and -1 from under it. With the lens astride it, by the side the point's
    // own ray leaves the lens on.
    GPU::Float sideSeen(Blocks::ComposedProgram& program,
                        const GPU::Float3& world,
                        const GPU::Float3& eye,
                        const GPU::Float& viewDepth) const
    {
        using namespace eacp::GPU;

        auto side = program.var(shape.w());
        program.ifThen(isAstride(),
                       [&]
                       {
                           auto onLens =
                               eye
                               + (world - eye) * (lens.x() / max(viewDepth, 1e-4f));
                           side = select(depthOf(onLens) > 0.f, -1.f, 1.f);
                       });
        return side.get();
    }

    WaterPoint pointAt(const GPU::Float3& world,
                       const GPU::Float& side,
                       const GPU::Float3& towardEye,
                       const GPU::Float3& across,
                       const GPU::Float3& down) const
    {
        using namespace eacp::GPU;

        auto position = float2(world.x(), world.z());
        auto rippled = Blocks::sampleRipples(ripples.lookup(), position).slope
                       * (shape.y() * rippleShare(position));
        auto waves = wind.sampleAt(
            position, float2(across.x(), across.z()), float2(down.x(), down.z()));
        auto slope = rippled + waves.slope;
        auto normal = normalize(float3(-slope.x(), 1.f, -slope.y())) * side;

        // Waves whose far sides show through their crests turn edge on.
        auto facing = dot(normal, towardEye);
        auto turned = normalize(normal + towardEye * max(0.01f - facing, 0.f));
        return {
            turned,
            min(Blocks::roughnessWithSlopes(shape.z(), waves.lostVariance), 0.32f)};
    }

    // The rectangle's corner in xy and its extent in zw.
    GPU::Uniform<GPU::Float4> placement;
    // x: the level, y: the ripples' steepness, z: the roughness, w: 1 with
    // the eye over the water and -1 under it.
    GPU::Uniform<GPU::Float4> shape;
    // x: how far off the lens is, 0 unless the water stands on it.
    GPU::Uniform<GPU::Float4> lens;
    Blocks::WindWaveUniforms wind;
    Blocks::RippleReceiver ripples;
};

struct WaterGBufferShader final : Blocks::ComposedProgram
{
    WaterGBufferShader() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        water.visit(visitor);
        EACP_GPU_FIELDS(visitor,
                        viewProjection,
                        currentViewProjection,
                        previousViewProjection,
                        eyePosition,
                        timing)
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = water.positionOf(vertexInput(&WaterGridVertex::position));
        auto ripples = Blocks::sampleRipples(water.ripples.lookup(), position);
        auto share = water.rippleShare(position);
        auto height = water.shape.x() + ripples.height * share;
        auto velocity = ripples.velocity * share;
        auto world = float3(position.x(), height, position.y());
        auto previous =
            float3(position.x(), height - velocity * timing.x(), position.y());
        setPosition(viewProjection * float4(world, 1.f));

        auto currentClip = varying(currentViewProjection * float4(world, 1.f));
        auto previousClip = varying(previousViewProjection * float4(previous, 1.f));
        auto fragWorld = varying(world);
        auto fragVelocity = varying(velocity);

        auto towardEye = normalize(eyePosition - fragWorld);
        auto across = dfdx(fragWorld);
        auto down = dfdy(fragWorld);
        auto viewDepth = currentClip.w();
        ifThen(viewDepth < water.lens.x(), [this] { discard(); });
        auto side = water.sideSeen(*this, fragWorld, eyePosition, viewDepth);
        auto point = water.pointAt(fragWorld, side, towardEye, across, down);
        auto mirrored = Blocks::Shading::clearReflectionNormal(
            point.normal, towardEye, float3(constant(0.f), 1.f, 0.f) * side);

        // What shows in water moves apart from the water itself, so moving
        // water leans less on last frame's picture.
        auto liveliness = clamp(abs(fragVelocity) * 4.f + timing.y(), 0.f, 1.f);
        auto texels = Blocks::makeGBufferTexels(
            mirrored, point.roughness, currentClip, previousClip);
        texels.motion = Blocks::withResponsiveness(texels.motion, liveliness);
        Blocks::writeGBufferTexels(*this, texels);
    }

    WaterShapeUniforms water;
    GPU::Uniform<GPU::Float4x4> viewProjection;
    GPU::Uniform<GPU::Float4x4> currentViewProjection;
    GPU::Uniform<GPU::Float4x4> previousViewProjection;
    GPU::Uniform<GPU::Float3> eyePosition;
    // x: the seconds since the frame before, y: how lively the wind's waves
    // are by themselves.
    GPU::Uniform<GPU::Float4> timing;
};

// The scene as it was before the water, in colour and in depth, and the
// medium it is seen through.
struct SubmergedSceneUniforms final
{
    SubmergedSceneUniforms()
    {
        behindMotion.sampling = GPU::TextureSampling {
            GPU::TextureFilter::Nearest, GPU::TextureAddressMode::Clamp};
    }

    void visit(GPU::ShaderVisitor& visitor)
    {
        camera.visit(visitor);
        haze.visit(visitor);
        visitor("waterSceneColour", sceneColour);
        visitor("waterBehindMotion", behindMotion);
        visitor("waterJitter", jitter);
        visitor("waterAbsorption", absorption);
        visitor("waterScattering", scattering);
        visitor("waterDaylight", daylight);
        visitor("waterResolveWeight", resolveWeight);
    }

    Blocks::WaterMedium medium() const
    {
        return {absorption.xyz(), scattering.xyz()};
    }

    struct Opaque
    {
        GPU::Bool drawn;
        GPU::Float depth;
        GPU::Float3 world;
    };

    // The nearest opaque point under uv, before the water; far away where
    // nothing was drawn.
    Opaque opaqueAt(const GPU::Float2& uv) const
    {
        using namespace eacp::GPU;

        auto motion = sampleLevel(behindMotion, uv, 0.f);
        auto drawn = motion.w() > 0.5f;
        auto depth = select(drawn, motion.z(), nothingBehind);
        auto ndcX = uv.x() * 2.f - 1.f - jitter.x();
        auto ndcY = 1.f - uv.y() * 2.f - jitter.y();
        return {drawn, depth, camera.pointAt(ndcX, ndcY, depth)};
    }

    // The scene's radiance at uv from the texels around it that `keeps`
    // accepts, so a post standing in front of the water does not bleed into
    // what is seen beside it. Black when it accepts none.
    template <typename Keeps>
    GPU::Float3 colourAt(const GPU::Float2& uv, const Keeps& keeps) const
    {
        using namespace eacp::GPU;

        auto table = sceneColour.read4(0u);
        auto size = float2(table.y(), table.z());
        auto texel = uv * size - 0.5f;
        auto origin = floor(texel);
        auto blend = texel - origin;
        auto sum = float4(uv, uv) * 0.f;

        for (int corner = 0; corner < 4; ++corner)
        {
            auto dx = static_cast<float>(corner % 2);
            auto dy = static_cast<float>(corner / 2);
            auto x = clamp(origin.x() + dx, 0.f, size.x() - 1.f);
            auto y = clamp(origin.y() + dy, 0.f, size.y() - 1.f);
            auto across = corner % 2 == 0 ? 1.f - blend.x() : blend.x();
            auto along = corner / 2 == 0 ? 1.f - blend.y() : blend.y();
            auto stored =
                sceneColour.readHalf4(toUInt(table.x() + y * size.x() + x)).xyz();
            auto tapUv = (float2(x, y) + 0.5f) / size;
            auto weight =
                (across * along + 1e-5f) * select(keeps(opaqueAt(tapUv)), 1.f, 0.f);
            auto radiance =
                Blocks::Shading::expandAfterResolve(stored, resolveWeight);
            sum = sum + float4(radiance, 1.f) * weight;
        }

        return sum.xyz() / max(sum.w(), 1e-6f);
    }

    static constexpr auto nothingBehind = 500.f;

    Blocks::TraceCameraUniforms camera;
    Blocks::HazeUniforms haze;
    // The base level of a SceneColourPyramid.
    GPU::Uniform<GPU::InputBuffer> sceneColour;
    // The G-buffer's motion target from before the water was drawn into it.
    GPU::Uniform<GPU::Texture2D> behindMotion;
    // The projection's offset in clip space, in xy.
    GPU::Uniform<GPU::Float4> jitter;
    // Per world unit in xyz; the depth under the surface in absorption's w.
    GPU::Uniform<GPU::Float4> absorption;
    GPU::Uniform<GPU::Float4> scattering;
    // What the environment shows of a white surface facing up, in xyz.
    GPU::Uniform<GPU::Float4> daylight;
    GPU::Uniform<GPU::Float> resolveWeight;
};

// The surface over the opaque scene. Every ray it follows but the traced
// reflections is one lookup into that scene's own picture.
struct WaterShader final : Blocks::ComposedProgram
{
    WaterShader() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        water.visit(visitor);
        scene.visit(visitor);
        sunShadow.visit(visitor);
        caustics.visit(visitor);
        EACP_GPU_FIELDS(visitor,
                        viewProjection,
                        targetSize,
                        look,
                        environmentCube,
                        environment,
                        sunTravel,
                        sunRadiance,
                        traced,
                        tracedGrid)
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto position = water.positionOf(vertexInput(&WaterGridVertex::position));
        auto height = Blocks::sampleRippleHeight(water.ripples.lookup(), position)
                      * water.rippleShare(position);
        auto vertex = float3(position.x(), water.shape.x() + height, position.y());
        setPosition(viewProjection * float4(vertex, 1.f));

        auto world = varying(vertex);
        auto eye = scene.camera.eye.xyz();
        auto towardEye = normalize(eye - world);
        auto across = dfdx(world);
        auto down = dfdy(world);
        auto viewDepth = dot(world - eye, normalize(scene.camera.forward.xyz()));
        ifThen(viewDepth < water.lens.x(), [this] { discard(); });
        auto side = water.sideSeen(*this, world, eye, viewDepth);
        auto point = water.pointAt(world, side, towardEye, across, down);
        auto uv = fragmentCoordinate().xy() * targetSize.zw();

        // Worked out here, as they lean on the derivatives of `world`, which
        // a loop that follows a ray must not take: FXC warns of it.
        auto normal = var(point.normal);
        auto roughness = var(point.roughness);

        auto view = WaterView {
            .world = world,
            .towardEye = towardEye,
            .normal = normal.get(),
            .roughness = roughness.get(),
            .uv = uv,
            .distance = length(world - eye),
            .depth = viewDepth,
        };

        auto colour = var(world * 0.f);
        ifThen(side > 0.f, [&] { colour = seenFromAbove(view); });
        ifThen(side < 0.f, [&] { colour = seenFromBelow(view); });

        auto stored = Blocks::Shading::compressForResolve(max(colour.get(), 0.f),
                                                          scene.resolveWeight);
        setFragment(float4(stored, 1.f));
    }

    struct WaterView
    {
        GPU::Float3 world;
        GPU::Float3 towardEye;
        GPU::Float3 normal;
        GPU::Float roughness;
        GPU::Float2 uv;
        GPU::Float distance;
        GPU::Float depth;
    };

    GPU::Float2 uvOf(const GPU::Float3& world) const
    {
        using namespace eacp::GPU;

        auto clip = viewProjection * float4(world, 1.f);
        auto ndc = clip.xy() / max(clip.w(), 1e-4f);
        auto inFront = select(clip.w() > 1e-3f, 1.f, 0.f);
        return float2(ndc.x() * 0.5f + 0.5f, 0.5f - ndc.y() * 0.5f) * inFront
               - (1.f - inFront);
    }

    struct Followed
    {
        GPU::Float2 uv;
        GPU::Float distance;
        // 1 where the ray went behind something, 0 where it never did.
        GPU::Float found;
    };

    // Follows a ray under the water through the scene's depth for `reach`
    // units, to the last point still in front of what is drawn there: on what
    // it lands on, or beside whatever hides the rest of it.
    Followed follow(const WaterView& view,
                    const GPU::Float3& direction,
                    const GPU::Float& reach)
    {
        using namespace eacp::GPU;

        // Short enough not to stride over a post in the water, which would
        // tear its edges.
        constexpr auto strides = 12.f;
        constexpr auto halvings = 6.f;
        auto forward = normalize(scene.camera.forward.xyz());

        // What stands over the water farther off hides nothing.
        auto isClear = [&](const Float& share)
        {
            auto point = view.world + direction * (reach * share);
            auto opaque = scene.opaqueAt(clamp(uvOf(point), 0.f, 1.f));
            auto depth = dot(point - scene.camera.eye.xyz(), forward);
            return opaque.depth > depth * 0.998f;
        };

        auto clear = var(constant(0.f));
        auto blocked = var(constant(2.f));
        auto stride = var(constant(1.f));
        loop(stride.get() <= strides && blocked.get() > 1.5f,
             [&]
             {
                 auto share = stride.get() / strides;
                 auto passes = isClear(share);
                 clear = select(passes, share, clear.get());
                 blocked = select(passes, blocked.get(), share);
                 stride = stride.get() + 1.f;
             });

        auto found = select(blocked.get() < 1.5f, 1.f, 0.f);
        auto halving = var(constant(0.f));
        loop(halving.get() < halvings * found,
             [&]
             {
                 auto middle = (clear.get() + blocked.get()) * 0.5f;
                 auto passes = isClear(middle);
                 clear = select(passes, middle, clear.get());
                 blocked = select(passes, blocked.get(), middle);
                 halving = halving.get() + 1.f;
             });

        auto distance = reach * clear.get();
        return {clamp(uvOf(view.world + direction * distance), 0.f, 1.f),
                distance,
                found};
    }

    // 1 well inside the picture, fading to 0 at its edges.
    GPU::Float onScreen(const GPU::Float2& uv, float band) const
    {
        using namespace eacp::GPU;

        auto inside = min(min(uv.x(), 1.f - uv.x()), min(uv.y(), 1.f - uv.y()));
        return smoothstep(0.f, band, inside);
    }

    // From uv to where `world` shows, eased toward the picture's edges but
    // never past them, so what is bent off the picture has no border.
    GPU::Float2 shiftWithinPicture(const GPU::Float2& uv,
                                   const GPU::Float3& world) const
    {
        using namespace eacp::GPU;

        // Less than the whole way, which would smear the edge's own texels.
        constexpr auto farthestToEdge = 0.6f;

        auto clip = viewProjection * float4(world, 1.f);
        auto ndc = clip.xy() / max(clip.w(), 1e-2f);
        auto eased = [](const Float& from, const Float& to)
        {
            auto shift = to - from;
            auto toEdge = select(shift > 0.f, 1.f - from, from);
            auto room = max(toEdge * farthestToEdge, 1e-4f);
            auto beyond = shift / room;
            auto squared = beyond * beyond;
            return shift / sqrt(sqrt(1.f + squared * squared));
        };
        return float2(eased(uv.x(), ndc.x() * 0.5f + 0.5f),
                      eased(uv.y(), 0.5f - ndc.y() * 0.5f));
    }

    // The largest share of `shift` from uv that still lands on what `keeps`
    // accepts, which uv itself does.
    template <typename Keeps>
    GPU::Float longestShift(const GPU::Float2& uv,
                            const GPU::Float2& shift,
                            const Keeps& keeps)
    {
        using namespace eacp::GPU;

        constexpr auto halvings = 6.f;
        auto kept = var(select(keeps(scene.opaqueAt(uv + shift)), 1.f, 0.f));
        auto refused = var(constant(1.f));
        auto halving = var(kept.get() * halvings);
        loop(halving.get() < halvings,
             [&]
             {
                 auto middle = var((kept.get() + refused.get()) * 0.5f);
                 auto lands = var(select(
                     keeps(scene.opaqueAt(uv + shift * middle.get())), 1.f, 0.f));
                 kept = mix(kept.get(), middle.get(), lands.get());
                 refused = mix(middle.get(), refused.get(), lands.get());
                 halving = halving.get() + 1.f;
             });
        return kept.get();
    }

    GPU::Float3 environmentAlong(const GPU::Float3& direction,
                                 const GPU::Float& roughness) const
    {
        using namespace eacp::GPU;

        auto mapped =
            sampleLevel(environmentCube, direction, roughness * environment.x())
                .xyz()
            * environment.y();
        return mix(scene.daylight.xyz(), mapped, environment.z());
    }

    struct TracedTaps
    {
        GPU::Float4 sum;
        GPU::Float weights;
    };

    // The traced reflection under this fragment and its weight. The denoiser
    // averages the frames' moving waves to about what still water mirrors, so
    // the waves are put back here: it is read from where still water would
    // show what this fragment's normal mirrors, or from the fragment itself
    // where that place is hidden or off the picture.
    GPU::Float4 tracedReflection(const WaterView& view,
                                 const GPU::Float3& mirrored) const
    {
        using namespace eacp::GPU;

        // About how far off the mirrored things stand.
        constexpr auto mirroredDistance = 5.f;

        auto eye = scene.camera.eye.xyz();
        auto level = water.shape.x();
        auto seen = view.world + mirrored * mirroredDistance;
        auto image = float3(seen.x(), level * 2.f - seen.y(), seen.z());
        auto towardImage = image - eye;
        auto drop = towardImage.y();
        auto share =
            (level - eye.y()) / select(abs(drop) > 1e-3f, drop, drop * 0.f + 1e-3f);
        auto onWater = eye + towardImage * clamp(share, 0.f, 1.f);
        auto uv = uvOf(onWater);
        auto depth = dot(onWater - eye, normalize(scene.camera.forward.xyz()));

        auto own = tracedTaps(view.uv, view.depth);
        auto waved = tracedTaps(clamp(uv, 0.f, 1.f), max(depth, 1e-2f));
        auto trust = smoothstep(0.2f, 0.8f, waved.weights) * onScreen(uv, 0.02f);
        auto mixed = mix(own.sum / max(own.weights, 1e-6f),
                         waved.sum / max(waved.weights, 1e-6f),
                         trust);
        auto found = max(smoothstep(1e-5f, 1e-3f, own.weights), trust);
        return mixed * (tracedGrid.z() * found);
    }

    // The four trace pixels around uv, those at the water's depth there.
    TracedTaps tracedTaps(const GPU::Float2& uv, const GPU::Float& depth) const
    {
        using namespace eacp::GPU;

        auto grid = tracedGrid.xy();
        auto texel = uv * grid - 0.5f;
        auto origin = floor(texel);
        auto blend = texel - origin;
        auto sum = float4(uv, uv) * 0.f;
        auto weights = depth * 0.f;

        for (int corner = 0; corner < 4; ++corner)
        {
            auto dx = static_cast<float>(corner % 2);
            auto dy = static_cast<float>(corner / 2);
            auto x = clamp(origin.x() + dx, 0.f, grid.x() - 1.f);
            auto y = clamp(origin.y() + dy, 0.f, grid.y() - 1.f);
            auto record = toUInt(y * grid.x() + x) * 3u;
            auto tapDepth = traced.read4(record + 2u).x();
            auto across = corner % 2 == 0 ? 1.f - blend.x() : blend.x();
            auto along = corner / 2 == 0 ? 1.f - blend.y() : blend.y();
            auto weight = (across * along + 1e-4f)
                          * exp(-abs(tapDepth - depth) / (depth * 0.05f))
                          * select(tapDepth >= 0.f, 1.f, 0.f);
            sum = sum + traced.read4(record) * weight;
            weights = weights + weight;
        }

        return {sum, weights};
    }

    GPU::Float sunReaching(const GPU::Float3& world)
    {
        using namespace eacp::GPU;

        auto clipInCascade = [&](const Float& cascade, const Float3& at)
        {
            auto from = float4(at, 1.f);
            return select(cascade < 0.5f,
                          sunShadow.viewProjections[0] * from,
                          select(cascade < 1.5f,
                                 sunShadow.viewProjections[1] * from,
                                 select(cascade < 2.5f,
                                        sunShadow.viewProjections[2] * from,
                                        sunShadow.viewProjections[3] * from)));
        };
        auto lookup = Blocks::CascadedShadowLookup {
            .maps = sunShadow.maps,
            .clipInCascade = clipInCascade,
            .viewDepth = dot(world, sunShadow.viewDepthAxis.xyz())
                         + sunShadow.viewDepthAxis.w(),
            .farDistances = sunShadow.farDistances,
            .blendStartDistances = sunShadow.blendStartDistances,
            .texelWorldSizes = sunShadow.texelWorldSizes,
            .numCascades = sunShadow.parameters.w(),
            .filterRadius = sunShadow.parameters.y(),
            .normalOffsetTexels = sunShadow.parameters.z() * 0.f,
            .fadesIntoNextCascade = false};
        auto up = float3(constant(0.f), 1.f, 0.f);
        auto lit = var(constant(1.f));
        ifThen(sunTravel.w() > 0.5f,
               [&]
               {
                   lit = Blocks::sampleCascadedShadow(
                       *this, lookup, Blocks::ShadowFilter::Taps9, world, up);
               });
        return lit.get();
    }

    GPU::Float3 seenFromAbove(const WaterView& view)
    {
        using namespace eacp::GPU;

        auto level = view.world.y();
        auto medium = scene.medium();
        auto up = float3(constant(0.f), 1.f, 0.f);
        auto straight = scene.opaqueAt(view.uv);
        auto straightPath = length(straight.world - view.world)
                            * select(straight.depth > view.depth, 1.f, 0.f);

        auto bent = refract(
            -view.towardEye, view.normal, 1.f / Blocks::waterRefractiveIndex);
        auto fall = max(-bent.y(), 0.05f);
        auto underWater = [&](const auto& opaque)
        {
            return opaque.world.y() < level + 0.01f
                   && opaque.depth > view.depth * 0.998f;
        };

        // How far the ray is followed: to the bottom seen straight on, and
        // half as far again for one that falls away.
        auto drop = max(level - straight.world.y(), 0.f);
        auto reach = min(drop / fall, 40.f) * 1.5f + 0.02f;
        auto met = follow(view, bent, reach);
        auto shift = (met.uv - view.uv) * look.x() * onScreen(met.uv, 0.12f);
        auto landing = select(
            underWater(scene.opaqueAt(view.uv + shift)), view.uv + shift, view.uv);

        auto bottom = scene.opaqueAt(landing);
        auto path = length(bottom.world - view.world);
        auto sunk = max(level - bottom.world.y(), 0.f);

        auto sunlit = sunReaching(view.world);
        auto towardSun = -sunTravel.xyz();
        auto sunHeight = clamp(towardSun.y(), 0.f, 1.f);
        auto daylight = scene.daylight.xyz()
                        + sunRadiance.xyz() * (sunHeight * sunlit * 0.31830989f);

        auto seen = scene.haze.removeFrom(
            scene.colourAt(landing, underWater), scene.camera.eye.xyz(), view.world);
        auto through = seen * medium.transmittance(path + sunk)
                       + medium.inscatter(daylight, bent, path * 0.f, path);

        auto mirrorNormal =
            Blocks::Shading::clearReflectionNormal(view.normal, view.towardEye, up);
        auto mirrored = reflect(-view.towardEye, mirrorNormal);
        auto tracedLight = tracedReflection(view, mirrored);
        auto reflected = mix(environmentAlong(mirrored, view.roughness),
                             tracedLight.xyz(),
                             clamp(tracedLight.w(), 0.f, 1.f));

        auto index = constant(Blocks::waterRefractiveIndex);
        auto mirrorShare = Blocks::Shading::dielectricFresnel(
            dot(view.normal, view.towardEye), index);
        auto halfway = normalize(view.towardEye + towardSun);
        auto glint =
            min(Blocks::Shading::waterGlint(view.normal,
                                            view.towardEye,
                                            towardSun,
                                            max(view.roughness, 0.06f)),
                2000.f)
            * Blocks::Shading::dielectricFresnel(dot(halfway, view.towardEye), index)
            * sunlit;

        auto surface = mix(through, reflected, mirrorShare)
                       + min(sunRadiance.xyz() * glint, 60.f);

        auto shallowness = clamp(
            1.f
                - min(max(level - straight.world.y(), 0.f), straightPath * 0.8f)
                      / look.y(),
            0.f,
            1.f);
        auto foam = Blocks::Shading::foamMask(float2(view.world.x(), view.world.z()),
                                              shallowness,
                                              water.wind.waves.z())
                    * look.z();
        auto foamed = mix(surface, daylight * 0.9f, clamp(foam, 0.f, 1.f));

        // The film of water where it meets what it wets.
        auto behind = scene.colourAt(view.uv,
                                     [&](const auto& opaque)
                                     { return opaque.depth > view.depth * 0.998f; });
        auto contact = smoothstep(0.f, 0.035f + view.depth * 0.002f, straightPath);
        auto clear =
            scene.haze.removeFrom(behind, scene.camera.eye.xyz(), view.world);
        return scene.haze.applyTo(
            mix(clear, foamed, contact), scene.camera.eye.xyz(), view.world);
    }

    GPU::Float3 seenFromBelow(const WaterView& view)
    {
        using namespace eacp::GPU;

        auto level = view.world.y();
        auto medium = scene.medium();
        auto down = float3(constant(0.f), -1.f, 0.f);
        auto eta = constant(1.f / Blocks::waterRefractiveIndex);
        auto mirrorShare = Blocks::Shading::dielectricFresnel(
            dot(view.normal, view.towardEye), eta);

        // Out through the surface, inside the cone it lets light through:
        // the scene where that ray meets it on screen, the environment else.
        auto refracted =
            refract(-view.towardEye, view.normal, Blocks::waterRefractiveIndex);
        auto leaves = dot(refracted, refracted) > 0.25f;
        auto bent = select(leaves, refracted, -view.towardEye);
        auto straight = scene.opaqueAt(view.uv);
        auto reach = max(length(straight.world - view.world), 0.1f);
        auto shift = shiftWithinPicture(view.uv, view.world + bent * reach);
        auto overWater = [&](const auto& opaque)
        {
            return opaque.world.y() > level - 0.02f
                   && opaque.depth > view.depth * 0.998f;
        };
        auto outside = view.uv + shift * longestShift(view.uv, shift, overWater);
        auto above = mix(environmentAlong(bent, view.roughness),
                         scene.colourAt(outside, overWater),
                         select(scene.opaqueAt(outside).drawn, 1.f, 0.f));

        // Back down off the surface: the traced floor, else the floor's own
        // pixels where they are in the picture, else the water's glow.
        auto mirrorNormal = Blocks::Shading::clearReflectionNormal(
            view.normal, view.towardEye, down);
        auto mirrored = reflect(-view.towardEye, mirrorNormal);
        auto farthest = min(scene.absorption.w() / max(-mirrored.y(), 0.05f),
                            water.toWalls(view.world, mirrored));
        auto met = follow(view, mirrored, farthest * 1.2f);
        auto landed = view.world + mirrored * met.distance;
        auto close =
            1.f
            - smoothstep(0.1f, 0.4f, length(scene.opaqueAt(met.uv).world - landed));
        auto floorShare = onScreen(met.uv, 0.1f) * close * met.found;
        auto fallen = mix(farthest, met.distance, floorShare);
        auto underWater = [&](const auto& opaque)
        { return opaque.world.y() < level; };
        auto tracedLight = tracedReflection(view, mirrored);
        auto guessed = mix(scene.daylight.xyz() * 0.25f,
                           scene.colourAt(met.uv, underWater),
                           floorShare);
        // The trace knows nothing of the web of light on what it meets.
        auto web = var(constant(1.f));
        auto landing = view.world + mirrored * fallen;
        ifThen(caustics.water.isUnder(landing),
               [&] { web = caustics.water.lightBelow(caustics.map, landing); });
        auto lit = mix(guessed,
                       tracedLight.xyz() * (web.get() * 0.75f + 0.25f),
                       clamp(tracedLight.w(), 0.f, 1.f));
        auto sunk = fallen * max(-mirrored.y(), 0.f);
        auto reflected =
            lit * medium.transmittance(fallen + sunk)
            + medium.inscatter(scene.daylight.xyz(), mirrored, fallen * 0.f, fallen);

        auto surface = mix(above, reflected, mirrorShare);
        auto eyeDepth = max(level - scene.camera.eye.y(), 0.f);
        return surface * medium.transmittance(view.distance)
               + medium.inscatter(
                   scene.daylight.xyz(), -view.towardEye, eyeDepth, view.distance);
    }

    WaterShapeUniforms water;
    SubmergedSceneUniforms scene;
    Blocks::CascadedShadowReceiverUniforms sunShadow;
    Blocks::CausticReceiver caustics;

    GPU::Uniform<GPU::Float4x4> viewProjection;
    // The target's size in pixels in xy, its inverse in zw.
    GPU::Uniform<GPU::Float4> targetSize;
    // x: how far refraction bends, y: the foam depth, z: the foam's strength.
    GPU::Uniform<GPU::Float4> look;
    GPU::Uniform<GPU::TextureCube> environmentCube;
    // x: the cube's last level, y: its intensity, z: 1 with a cube.
    GPU::Uniform<GPU::Float4> environment;
    // The way the first directional light travels in xyz; 1 in w to read
    // sunShadow. Its radiance, black without one.
    GPU::Uniform<GPU::Float4> sunTravel;
    GPU::Uniform<GPU::Float4> sunRadiance;
    // TracedLighting's records: the grid in xy, 1 in z while there are any.
    GPU::Uniform<GPU::InputBuffer> traced;
    GPU::Uniform<GPU::Float4> tracedGrid;
};

// The water between an eye under the surface and the opaque scene: a
// full-screen triangle over the scene, before the surface.
struct WaterVolumeShader final : Blocks::ComposedProgram
{
    WaterVolumeShader()
    {
        compile();
        setVertices(fullscreenTriangle);
    }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        water.visit(visitor);
        scene.visit(visitor);
        EACP_GPU_FIELDS(visitor, targetSize)
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto corner = vertexInput(&FullscreenVertex::position);
        setPosition(float4(corner, 0.f, 1.f));

        auto uv = fragmentCoordinate().xy() * targetSize.zw();
        auto eye = scene.camera.eye.xyz();
        auto opaque = scene.opaqueAt(uv);
        auto level = water.shape.x();

        // With the lens astride the surface, only what it holds under it.
        ifThen(water.isAstride(),
               [&]
               {
                   auto share = water.lens.x() / max(opaque.depth, 1e-4f);
                   auto onLens = eye + (opaque.world - eye) * share;
                   ifThen(water.depthOf(onLens) <= 0.f, [this] { discard(); });
               });

        auto toward = opaque.world - eye;
        auto whole = length(toward);
        auto ray = toward / max(whole, 1e-5f);
        auto eyeDepth = max(level - eye.y(), 0.f);
        auto toSurface =
            select(ray.y() > 1e-4f, eyeDepth / max(ray.y(), 1e-4f), whole);
        auto path = min(whole, toSurface);
        auto sunk = max(level - opaque.world.y(), 0.f);

        auto medium = scene.medium();
        auto anywhere = [&](const auto& seen) { return seen.depth > 0.f; };
        auto seen = scene.colourAt(uv, anywhere) * medium.transmittance(path + sunk);
        auto glow = medium.inscatter(scene.daylight.xyz(), ray, eyeDepth, path);
        auto stored = Blocks::Shading::compressForResolve(max(seen + glow, 0.f),
                                                          scene.resolveWeight);
        setFragment(float4(stored, 1.f));
    }

    WaterShapeUniforms water;
    SubmergedSceneUniforms scene;
    GPU::Uniform<GPU::Float4> targetSize;
};
} // namespace EACPModels::Render
