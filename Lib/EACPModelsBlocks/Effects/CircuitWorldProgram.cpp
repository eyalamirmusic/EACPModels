#include "CircuitWorldProgram.h"

#include "../Program/FullscreenTriangle.h"

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

// Relative steps of inverse depth. The motion target is half floats, whose
// rounding alone comes to about a thousandth.
constexpr auto depthRounding = 0.0015f;
constexpr auto contourFrom = 0.02f;
constexpr auto contourFull = 0.06f;

// Steps across a surface, in metres. What is lower, as a rail's groove or the
// shore of a puddle, breaks into dashes where it is seen at a grazing angle.
constexpr auto stepFrom = 0.03f;
constexpr auto stepFull = 0.07f;

// Changes of slope.
constexpr auto creaseFrom = 0.35f;
constexpr auto creaseFull = 0.9f;

// Where edges crowd: the reach of the count to each side, in taps and in the
// pixels between them in a picture 1080 high, and the breaks a few contours
// side by side come to.
constexpr auto crowdTaps = 4;
constexpr auto crowdSpacing = 4.f;
constexpr auto loneBreaks = 3.f;
constexpr auto crowdedBreaks = 7.f;
constexpr auto crowdedLight = 0.05f;

// The light of contours and of traces far from the focus.
constexpr auto unfocusedLight = 0.16f;
constexpr auto unfocusedTraces = 0.35f;

// The height contours take to come in over the lowest one.
constexpr auto contourFloorBlend = 0.05f;

// In cells.
constexpr auto traceHalfWidth = 0.045f;
constexpr auto busHalfWidth = 0.018f;
constexpr auto padRadius = 0.16f;
constexpr auto pulsesToACell = 0.125f;

constexpr auto shareOfEdgesWithATrace = 0.55f;
constexpr auto cellsBeforeRepeat = 256.f;
constexpr auto busCells = 5.f;

Float wrappedCell(const Float& cell)
{
    return cell - floor(cell / cellsBeforeRepeat) * cellsBeforeRepeat;
}

Float cellHash(const Float& column, const Float& row, float seed)
{
    auto x = fract((wrappedCell(column) + seed) * 0.1031f);
    auto y = fract((wrappedCell(row) + seed) * 0.1031f);
    auto stir = x * (y + 33.33f) + y * (x + 33.33f) + x * (x + 33.33f);
    return fract((x + y + stir * 2.f) * (x + stir));
}

struct Traces
{
    Float line;
    Float pad;
    Float pulse;
};

// Traces join the middles of a grid's cells through the edges they share,
// cut corners short and end in ring-shaped pads.
Traces tracesAt(const Float2& place,
                const Float& footprint,
                const Float& turns,
                float thinnestHalfWidth)
{
    auto cell = floor(place);
    auto within = place - cell - 0.5f;
    auto x = within.x();
    auto y = within.y();

    // An edge belongs to the cell on its left, or below it.
    auto isJoined = [](const Float& column, const Float& row, float seed)
    { return step(cellHash(column, row, seed), shareOfEdgesWithATrace); };

    auto toRight = isJoined(cell.x(), cell.y(), 3.f);
    auto toLeft = isJoined(cell.x() - 1.f, cell.y(), 3.f);
    auto toTop = isJoined(cell.x(), cell.y(), 71.f);
    auto toBottom = isJoined(cell.x(), cell.y() - 1.f, 71.f);

    constexpr auto nowhere = 10.f;
    auto arm = [&](const Float& joined, const Float& along, const Float& across)
    {
        return select(
            joined > 0.5f, length(float2(min(along, 0.f), across)), nowhere);
    };

    auto straight = min(min(arm(toRight, x, y), arm(toLeft, -x, y)),
                        min(arm(toTop, y, x), arm(toBottom, -y, x)));

    auto sideways = toRight - toLeft;
    auto upwards = toTop - toBottom;
    auto isCorner = abs(sideways * upwards) > 0.5f;
    auto cutCorner = abs(x * sideways + y * upwards - 0.5f) * 0.70710678f;

    auto isEnd = abs(toRight + toLeft + toTop + toBottom - 1.f) < 0.5f;
    auto fromMiddle = length(within);
    auto outsidePad = max(straight, padRadius - fromMiddle);
    auto lineDistance =
        select(isCorner, cutCorner, select(isEnd, outsidePad, straight));
    auto padDistance = select(isEnd, abs(fromMiddle - padRadius), nowhere);

    // A line thinner than a pixel is drawn a pixel wide and that much dimmer.
    auto halfWidth = max(thinnestHalfWidth, footprint * 0.5f);
    auto shown = min(thinnestHalfWidth * 2.f / footprint, 1.f)
                 * (1.f - smoothstep(0.12f, 0.35f, footprint));
    auto cover = [&](const Float& away)
    { return clamp((halfWidth - away) / footprint + 0.5f, 0.f, 1.f) * shown; };

    auto phase = fract((place.x() + place.y()) * pulsesToACell - turns);
    auto pulse =
        smoothstep(0.8f, 0.97f, phase) * (1.f - smoothstep(0.97f, 1.f, phase));

    return {cover(lineDistance), cover(padDistance), pulse};
}

// Zero wherever the three depths lie on one plane, at any slant.
Float inverseDepthBend(const Float& depth, const Float& before, const Float& after)
{
    return abs(depth / before + depth / after - 2.f);
}

// The same on the near side of a break alone, so that a contour is drawn once
// and belongs to what stands in front.
Float nearSideBend(const Float& depth, const Float& before, const Float& after)
{
    return max(2.f - depth / before - depth / after, 0.f);
}
} // namespace

CircuitWorldProgram::CircuitWorldProgram()
{
    sceneImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    sceneMotion.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void CircuitWorldProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = clamp(
        fragmentCoordinate().xy() * float2(forward.w(), right.w()), 0.f, 0.99999f);
    auto size = toFloat(dimensions(sceneMotion));
    auto last = size - 1.f;
    auto texel = floor(uv * size);

    auto depthAt = [&](const Float2& at)
    {
        auto inside = min(max(at, 0.f), last);
        return max(load(sceneMotion, toUInt(inside), 0).z(), 1e-3f);
    };
    auto rayAt = [&](const Float2& at)
    {
        auto ndc = (at + 0.5f) / size * 2.f - 1.f;
        return forward.xyz() + right.xyz() * ndc.x() - up.xyz() * ndc.y();
    };

    auto depth = depthAt(texel);
    auto ray = rayAt(texel);
    auto rayLength = length(ray);
    auto reach = eye.w();
    auto distance = min(depth * rayLength, reach);
    auto isSolid = step(depth * rayLength, reach * 0.999f);
    auto toPoint = ray / rayLength;
    auto world = eye.xyz() + toPoint * distance;

    auto pixels = accentLook.w() * size.y() / 1080.f;
    auto contourReach = max(floor(pixels * 0.5f + 0.5f), 1.f);
    auto creaseReach = max(floor(pixels * 1.5f + 0.5f), 3.f);
    auto crowdStep = max(floor(crowdSpacing * size.y() / 1080.f + 0.5f), 1.f);

    // One axis of the picture: how the depth bends, near and further out, and
    // the way along the surface.
    struct Axis
    {
        Float contour;
        Float outerContour;
        Float crease;
        Float breaks;
        Float3 along;
    };

    auto measure = [&](const Float2& way)
    {
        auto from = dot(texel, way);
        auto to = dot(last, way) - from;

        auto isInside = [&](const Float& steps)
        { return step(steps, min(from, to)); };
        auto contourAt = [&](const Float& steps)
        {
            return nearSideBend(depth,
                                depthAt(texel - way * steps),
                                depthAt(texel + way * steps))
                   * isInside(steps);
        };
        auto contour = contourAt(contourReach);
        auto outerContour = contourAt(contourReach + 1.f);

        auto tapAt = [&](int tap)
        {
            auto steps = crowdStep * static_cast<float>(tap);
            return depthAt(texel + way * steps);
        };
        auto breaks = constant(0.f);
        auto before = tapAt(-crowdTaps);
        auto here = tapAt(1 - crowdTaps);

        for (int tap = 2 - crowdTaps; tap <= crowdTaps; ++tap)
        {
            auto after = tapAt(tap);
            breaks = breaks
                     + smoothstep(contourFrom,
                                  contourFull,
                                  inverseDepthBend(here, before, after));
            before = here;
            here = after;
        }

        auto behind = texel - way * creaseReach;
        auto ahead = texel + way * creaseReach;
        auto depthBehind = depthAt(behind);
        auto depthAhead = depthAt(ahead);
        auto crease =
            inverseDepthBend(depth, depthBehind, depthAhead) * isInside(creaseReach);

        // The side that is likelier to be the same surface.
        auto isAheadCloser =
            abs(depth / depthAhead - 1.f) < abs(depth / depthBehind - 1.f);
        auto useAhead = (isAheadCloser && to >= creaseReach) || from < creaseReach;
        auto along = select(useAhead,
                            rayAt(ahead) * (depthAhead / depth) - ray,
                            ray - rayAt(behind) * (depthBehind / depth));
        return Axis {contour, outerContour, crease, breaks, along};
    };

    auto across = measure(float2(constant(1.f), 0.f));
    auto down = measure(float2(constant(0.f), 1.f));

    auto facing = cross(across.along, down.along);
    auto normal = facing / max(length(facing), 1e-12f);

    auto pixelAngle = length(up.xyz()) * 2.f / size.y();
    auto fadeShare = distance / traces.y();
    auto fade = exp(-(fadeShare * fadeShare));

    auto slant = max(abs(dot(normal, toPoint)), 0.08f);
    auto isTallStep = [&](const Float& bend)
    { return smoothstep(stepFrom, stepFull, bend * distance * slant); };

    auto fromFocus = length(world - focus.xyz());
    auto focusRadius = focus.w();
    auto inFocus = 1.f - smoothstep(focusRadius, focusRadius * 3.f, fromFocus);
    auto rank = select(focusRadius > 0.f, mix(unfocusedLight, 1.f, inFocus), 1.f);
    auto crowd =
        smoothstep(loneBreaks, crowdedBreaks, max(across.breaks, down.breaks));
    auto offFloor =
        smoothstep(wipeShape.w(), wipeShape.w() + contourFloorBlend, world.y());
    auto edgeLight = rank * mix(1.f, crowdedLight, crowd) * offFloor;

    auto contourOf = [&](const Float& bend)
    { return smoothstep(contourFrom, contourFull, bend) * isTallStep(bend); };
    auto inner = contourOf(max(across.contour, down.contour));
    auto outer = contourOf(max(across.outerContour, down.outerContour));
    auto contour = max(inner, outer * 0.4f) * (0.35f + 0.65f * fade) * edgeLight;

    auto creaseBend = max(across.crease, down.crease);
    auto bend = max(creaseBend - depthRounding, 0.f) / (pixelAngle * creaseReach);
    // A break has its contour, and needs no crease along it.
    auto isBreak = smoothstep(contourFrom, contourFull, creaseBend);
    auto crease = smoothstep(creaseFrom, creaseFull, bend) * (1.f - isBreak)
                  * smoothstep(0.1f, 0.3f, slant) * fade * edgeLight * isSolid;

    auto leaning = abs(normal);
    auto isFloor = leaning.y() >= leaning.x() && leaning.y() >= leaning.z();
    auto isSide = leaning.x() >= leaning.z();
    auto onSurface = select(isFloor,
                            float2(world.x(), world.z()),
                            select(isSide,
                                   float2(world.z(), world.y()) + 37.31f,
                                   float2(world.x(), world.y()) + 91.73f));
    auto place = onSurface * traces.x();
    auto footprint = max(distance * pixelAngle * traces.x() / slant, 1e-4f);

    auto fine = tracesAt(place, footprint, traces.z(), traceHalfWidth);
    auto bus = tracesAt(
        place / busCells + 0.37f, footprint / busCells, traces.z(), busHalfWidth);
    auto traceRank =
        select(focusRadius > 0.f, mix(unfocusedTraces, 1.f, inFocus), 1.f);
    auto onTraces = fade * isSolid * traceRank;
    auto pulsing = [&](const Traces& laid)
    { return laid.line * (1.f + laid.pulse * traces.w()) * onTraces; };

    auto tintSum = float4(constant(0.f), 0.f, 0.f, 0.f);
    auto tintWeight = constant(0.f);
    auto tinted = constant(0.f);

    for (auto& tint: tints())
    {
        auto along = tint.to.xyz() - tint.from.xyz();
        auto toWorld = world - tint.from.xyz();
        auto share =
            clamp(dot(toWorld, along) / max(dot(along, along), 1e-6f), 0.f, 1.f);
        auto away = length(toWorld - along * share);
        auto depthIn = max(1.f - away / max(tint.from.w(), 1e-6f), 0.f);
        auto weight = depthIn * depthIn * depthIn;
        tintSum = tintSum + tint.look * weight;
        tintWeight = tintWeight + weight;
        tinted = max(tinted, smoothstep(0.f, 0.15f, depthIn));
    }

    auto edges = contour + crease * 0.3f;
    auto tintLook = tintSum / max(tintWeight, 1e-6f);
    auto tintLight = (tintLook.xyz() * tintLook.w() - lineLook.xyz()) * tinted;

    auto amber = edges + pulsing(fine) * 0.22f;
    auto violet =
        pulsing(bus) * 0.45f + (fine.pad * 0.35f + bus.pad * 0.6f) * onTraces;
    auto lines =
        lineLook.xyz() * amber + accentLook.xyz() * violet + tintLight * edges;

    auto scene = sampleLevel(sceneImage, uv, 0.f).xyz();
    auto brightness =
        max(scene.x() * 0.2126f + scene.y() * 0.7152f + scene.z() * 0.0722f, 0.f);
    auto shading = slant * isSolid + brightness * 2.f / (1.f + brightness);
    auto surface = baseLook.xyz() * (1.f + shading * baseLook.w());

    auto fromCentre = length(world - wipe.xyz());
    auto inside = 1.f - smoothstep(wipe.w() - wipeShape.x(), wipe.w(), fromCentre);
    auto shown = mix(inside, 1.f - inside, wipeShape.y());
    auto front = 4.f * inside * (1.f - inside);
    auto frontLight = mix(accentLook.xyz(), lineLook.xyz(), inside)
                      * (front * wipeShape.z() * (0.25f + clamp(amber, 0.f, 1.f)));

    auto light = surface * shown + (lines * shown + frontLight) * lineLook.w();
    setFragment(float4(light, shown));
}
} // namespace EACPModels::Blocks
