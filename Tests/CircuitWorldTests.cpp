#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;

namespace CircuitWorldTests
{
namespace
{
constexpr auto circuitPictureSize = 128;
constexpr auto circuitFieldOfView = 0.9f;
constexpr auto ballRadius = 1.f;
constexpr auto ballCentre = Vec3 {0.f, 1.f, 0.f};
constexpr auto circuitEye = Vec3 {0.f, 2.f, 6.f};

TraceCamera circuitCamera()
{
    return TraceCamera::lookAt(
        circuitEye, ballCentre, {0.f, 1.f, 0.f}, circuitFieldOfView, 1.f);
}

// A ball on an endless floor under an open sky.
float distanceAlong(const TraceRay& ray)
{
    auto nearest = ray.tMax;

    if (ray.direction.y < 0.f)
        nearest = -ray.origin.y / ray.direction.y;

    auto toBall = ballCentre - ray.origin;
    auto middle = dot(toBall, ray.direction);
    auto inside = ballRadius * ballRadius - (dot(toBall, toBall) - middle * middle);

    if (inside > 0.f)
        nearest = std::min(nearest, middle - std::sqrt(inside));

    return nearest;
}

GPU::Texture ballSceneMotion()
{
    auto camera = circuitCamera();
    auto texels = Vector<Vec4> {};

    for (int y = 0; y < circuitPictureSize; ++y)
        for (int x = 0; x < circuitPictureSize; ++x)
        {
            auto ray =
                camera.rayThrough(x, y, circuitPictureSize, circuitPictureSize);
            auto depth = distanceAlong(ray) * dot(ray.direction, camera.forward);
            texels.add({0.f, 0.f, std::min(depth, gBufferClearedDepth), 1.f});
        }

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = circuitPictureSize;
    descriptor.height = circuitPictureSize;
    descriptor.format = GPU::TextureFormat::RGBA32Float;
    return Device::shared().makeTexture(descriptor, texels.data());
}

GPU::Texture greySceneImage()
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = 1;
    descriptor.height = 1;
    descriptor.format = GPU::TextureFormat::RGBA32Float;
    auto texel = Vec4 {0.5f, 0.5f, 0.5f, 1.f};
    return Device::shared().makeTexture(descriptor, &texel);
}

struct CircuitView final : GPU::GPUView
{
    explicit CircuitView(const CircuitWorldSettings& settings)
        : effect(settings)
        , scene(greySceneImage())
        , motion(ballSceneMotion())
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, circuitPictureSize, circuitPictureSize});
    }

    void render(GPU::Frame& frame) override
    {
        auto view = SceneEffectView {};
        view.lighting.camera = circuitCamera();
        view.lighting.sceneDepth = ParticleSceneDepth::fromMotion(motion);
        view.scene = &scene;

        auto pipeline = GPU::RenderPipelineDescriptor {};
        pipeline.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        pipeline.depth = false;
        check(effect.prepare(pipeline));

        auto pass = frame.beginPass({Color {0.5f, 0.5f, 0.5f, 1.f}});
        effect.draw(pass, view);
    }

    CircuitWorld effect;
    GPU::Texture scene;
    GPU::Texture motion;
};

Image pictureOf(const CircuitWorldSettings& settings)
{
    return CircuitView {settings}.renderToImage(1.f);
}

float differenceAt(const Image& first, const Image& second, int x, int y)
{
    auto a = first.at(x, y);
    auto b = second.at(x, y);
    return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
}

template <typename Combine>
float combineDifferences(const Image& first,
                         const Image& second,
                         float start,
                         Combine&& combine)
{
    for (int y = 0; y < first.height(); ++y)
        for (int x = 0; x < first.width(); ++x)
            start = combine(start, differenceAt(first, second, x, y));

    return start;
}

float largestDifference(const Image& first, const Image& second)
{
    return combineDifferences(
        first, second, 0.f, [](float a, float b) { return std::max(a, b); });
}

float smallestDifference(const Image& first, const Image& second)
{
    return combineDifferences(
        first, second, 1.f, [](float a, float b) { return std::min(a, b); });
}

Image untouchedPicture()
{
    return pictureOf({});
}

CircuitWorldSettings coveringSettings()
{
    auto settings = CircuitWorldSettings {};
    settings.wipeCentre = ballCentre;
    settings.wipeRadius = settings.coveringRadius(circuitEye);
    return settings;
}

CircuitWorldSettings withoutLines(CircuitWorldSettings settings)
{
    settings.intensity = 0.f;
    return settings;
}

constexpr auto samePicture = 1.5f / 255.f;

auto tCircuitUntouched = test("CircuitWorld/radiusZeroLeavesTheScene") = []
{
    if (!Device::shared().isValid())
        return;

    auto untouched = untouchedPicture();
    auto corner = untouched.at(0, 0);

    for (int y = 0; y < untouched.height(); ++y)
        for (int x = 0; x < untouched.width(); ++x)
            check(untouched.at(x, y).r == corner.r);

    check(corner.r > 0.4f);

    auto outOfSight = CircuitWorldSettings {};
    outOfSight.wipeCentre = {0.f, 0.f, 60.f};
    outOfSight.wipeRadius = 5.f;
    check(largestDifference(pictureOf(outOfSight), untouched) == 0.f);
};

auto tCircuitCovers = test("CircuitWorld/theCoveringRadiusCoversTheSkyToo") = []
{
    if (!Device::shared().isValid())
        return;

    auto covered = pictureOf(withoutLines(coveringSettings()));
    check(smallestDifference(covered, untouchedPicture()) > 0.15f);

    auto farOff = withoutLines(coveringSettings());
    farOff.wipeCentre = {80.f, 0.f, -40.f};
    farOff.wipeRadius = farOff.coveringRadius(circuitEye);
    check(largestDifference(pictureOf(farOff), covered) <= samePicture);
};

auto tCircuitWipe = test("CircuitWorld/theWipeStartsAtItsCentre") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = CircuitWorldSettings {};
    settings.wipeCentre = ballCentre;
    settings.wipeRadius = 2.f;
    auto wiped = pictureOf(settings);
    auto untouched = untouchedPicture();
    auto middle = circuitPictureSize / 2;

    check(differenceAt(wiped, untouched, middle, middle) > 0.15f);
    check(differenceAt(wiped, untouched, middle, 1) == 0.f);
    check(differenceAt(wiped, untouched, 1, circuitPictureSize - 1) == 0.f);
};

auto tCircuitInverted = test("CircuitWorld/invertedTheSceneComesBack") = []
{
    if (!Device::shared().isValid())
        return;

    auto covering = coveringSettings();
    auto inverted = covering;
    inverted.wipeInverted = true;
    check(largestDifference(pictureOf(inverted), untouchedPicture()) <= samePicture);

    inverted.wipeRadius = 0.f;
    check(largestDifference(pictureOf(inverted), pictureOf(covering))
          <= samePicture);
};

auto tCircuitPulses = test("CircuitWorld/pulsesRepeatOverTheirPeriod") = []
{
    auto settings = coveringSettings();
    settings.pulsePeriod = 7.5f;
    settings.pulsesPerPeriod = 3;
    auto atStart = settings;
    auto atEnd = settings;
    atEnd.timeSeconds = settings.pulsePeriod;
    auto between = settings;
    between.timeSeconds = settings.pulsePeriod * 0.15f;

    check(atStart.pulseTurns() == atEnd.pulseTurns());
    check(between.pulseTurns() > 0.4f);

    auto still = between;
    still.pulsePeriod = 0.f;
    check(still.pulseTurns() == 0.f);

    if (!Device::shared().isValid())
        return;

    auto first = pictureOf(atStart);
    check(largestDifference(first, pictureOf(atEnd)) == 0.f);
    check(largestDifference(first, pictureOf(between)) > 0.1f);
};

auto tCircuitContours = test("CircuitWorld/contoursFollowTheDepth") = []
{
    if (!Device::shared().isValid())
        return;

    // So near a fade leaves the contours alone.
    auto settings = coveringSettings();
    settings.fadeDistance = 0.5f;
    auto lined = pictureOf(settings);
    auto plain = pictureOf(withoutLines(settings));

    auto middle = circuitPictureSize / 2;
    auto brightestInRow = 0.f;

    for (int x = 0; x < circuitPictureSize; ++x)
        brightestInRow =
            std::max(brightestInRow, differenceAt(lined, plain, x, middle));

    check(brightestInRow > 0.5f);

    // The bare floor and the open sky have none.
    check(differenceAt(lined, plain, middle, circuitPictureSize - 8) <= samePicture);
    check(differenceAt(lined, plain, 4, 4) <= samePicture);
};

float brightestContour(const CircuitWorldSettings& settings)
{
    return largestDifference(pictureOf(settings), pictureOf(withoutLines(settings)));
}

auto tCircuitFocus = test("CircuitWorld/contoursAreDimFarFromTheFocus") = []
{
    if (!Device::shared().isValid())
        return;

    // So near a fade leaves the contours alone.
    auto near = coveringSettings();
    near.fadeDistance = 0.5f;
    near.intensity = 1.f;
    near.focusCentre = ballCentre;
    near.focusRadius = 2.f;
    auto everywhere = near;
    everywhere.focusRadius = 0.f;
    auto far = near;
    far.focusCentre = {0.f, 0.f, 60.f};

    check(std::abs(brightestContour(near) - brightestContour(everywhere))
          <= samePicture);
    check(brightestContour(far) < brightestContour(near) * 0.7f);
};

auto tCircuitContourFloor = test("CircuitWorld/noContoursBelowTheirFloor") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = coveringSettings();
    settings.fadeDistance = 0.5f;
    settings.contourFloor = 0.2f;
    check(brightestContour(settings) > 0.5f);

    settings.contourFloor = 1000.f;
    check(brightestContour(settings) <= samePicture);
};

auto tCircuitTints = test("CircuitWorld/tintsColourTheContoursInsideThem") = []
{
    if (!Device::shared().isValid())
        return;

    auto settings = coveringSettings();
    settings.fadeDistance = 0.5f;
    settings.intensity = 1.f;
    settings.lineColour = {1.f, 0.f, 0.f};
    settings.accentColour = {};
    auto plain = pictureOf(settings);

    auto blue = CircuitTint {.from = ballCentre,
                             .to = ballCentre + Vec3 {0.f, 0.2f, 0.f},
                             .radius = 3.f,
                             .colour = {0.f, 0.f, 1.f}};
    auto tinted = settings;
    tinted.tints = {blue};
    auto picture = pictureOf(tinted);

    auto reddest = Color {};
    auto bluest = Color {};

    for (int y = 0; y < plain.height(); ++y)
        for (int x = 0; x < plain.width(); ++x)
        {
            if (plain.at(x, y).r > reddest.r)
                reddest = plain.at(x, y);

            if (picture.at(x, y).b > bluest.b)
                bluest = picture.at(x, y);
        }

    check(reddest.r > reddest.b + 0.3f);
    check(bluest.b > bluest.r + 0.3f);

    auto elsewhere = settings;
    blue.from = blue.to = {0.f, 0.f, 60.f};
    elsewhere.tints = {blue};
    check(largestDifference(pictureOf(elsewhere), plain) == 0.f);

    auto likeTheLines = settings;
    blue.from = blue.to = ballCentre;
    blue.colour = settings.lineColour;
    likeTheLines.tints = {blue};
    check(largestDifference(pictureOf(likeTheLines), plain) <= samePicture);
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tCircuitPrecompiled = test("CircuitWorld/theProgramIsPrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto program = CircuitWorldProgram {};
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    program.prepare(effectPipeline(pipeline));
    check(program.isPrecompiled() && program.pipeline().isValid());
};
#endif
} // namespace
} // namespace CircuitWorldTests
