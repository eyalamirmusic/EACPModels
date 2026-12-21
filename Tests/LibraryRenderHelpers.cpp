#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/GPU/GPU.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Maths::nearlyEqual;

namespace
{
bool nearVec3(const Vec3& a, const Vec3& b, float allowed = 1e-4f)
{
    return nearlyEqual(a.x, b.x, allowed) && nearlyEqual(a.y, b.y, allowed)
           && nearlyEqual(a.z, b.z, allowed);
}

eacp::Graphics::MouseEvent
    drag(eacp::Graphics::MouseButton button, float dx, float dy, bool shift = false)
{
    auto event = eacp::Graphics::MouseEvent {};
    event.button = button;
    event.delta = {dx, dy};
    event.modifiers.shift = shift;
    return event;
}

Image filledImage(int width, int height, const Color& colour)
{
    auto image = Image {width, height};

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.set(x, y, colour);

    return image;
}

const auto black = Color {0.f, 0.f, 0.f, 1.f};
const auto white = Color {1.f, 1.f, 1.f, 1.f};
const auto grey = Color {0.5f, 0.5f, 0.5f, 1.f};
} // namespace

auto tReframeClick = test("OrbitControls/aDoubleLeftClickReframes") = []
{
    auto click = drag(eacp::Graphics::MouseButton::Left, 0.f, 0.f);
    check(!isReframeClick(click));

    click.clickCount = 2;
    check(isReframeClick(click));

    click.button = eacp::Graphics::MouseButton::Right;
    check(!isReframeClick(click));
};

auto tDragOrbits = test("OrbitControls/aLeftDragOrbitsAndOthersPan") = []
{
    auto camera = OrbitCamera {};
    auto before = camera;

    check(dragOrbitCamera(
        camera, drag(eacp::Graphics::MouseButton::Left, 10.f, 0.f), 100.f));
    check(camera.yaw < before.yaw && camera.target == before.target);

    auto panned = OrbitCamera {};
    check(isPanDrag(drag(eacp::Graphics::MouseButton::Left, 1.f, 0.f, true)));
    check(isPanDrag(drag(eacp::Graphics::MouseButton::Middle, 1.f, 0.f)));
    check(dragOrbitCamera(
        panned, drag(eacp::Graphics::MouseButton::Right, 10.f, 0.f), 100.f));
    check(panned.yaw == before.yaw && !(panned.target == before.target));
    check(panned.hasSameViewAs(panned) && !panned.hasSameViewAs(before));
};

auto tWheel = test("OrbitControls/wheelAndPinchDolly") = []
{
    auto notched = drag(eacp::Graphics::MouseButton::Left, 0.f, 1.f);
    auto precise = notched;
    precise.preciseScrolling = true;

    check(nearlyEqual(wheelDollyFactor(notched), std::exp(-0.1f)));
    check(nearlyEqual(wheelDollyFactor(precise), std::exp(-0.01f)));

    auto camera = OrbitCamera {};
    check(wheelOrbitCamera(camera, notched));
    check(camera.distance < 3.f);

    auto pinch = eacp::Graphics::MouseEvent {};
    pinch.magnifyScale = 2.f;
    auto zoomed = OrbitCamera {};
    check(magnifyOrbitCamera(zoomed, pinch));
    check(nearlyEqual(zoomed.distance, 1.5f));

    pinch.magnifyScale = 0.f;
    check(!magnifyOrbitCamera(zoomed, pinch));
};

auto tDigitKeys = test("OrbitControls/digitKeysCountFromOne") = []
{
    check(digitKeyIndex(eacp::Graphics::KeyCode::Num1) == 0);
    check(digitKeyIndex(eacp::Graphics::KeyCode::Num9) == 8);
    check(digitKeyIndex(eacp::Graphics::KeyCode::A) == -1);
};

auto tFraming = test("OrbitCamera/frameWithFramingTurnsAndZooms") = []
{
    auto bounds = Bounds {};
    bounds.include(Vec3 {-1.f, -1.f, -1.f});
    bounds.include(Vec3 {1.f, 1.f, 1.f});

    auto plain = OrbitCamera {};
    plain.frame(bounds);

    auto turned = OrbitCamera {};
    turned.frame(bounds, {.yaw = 0.2f, .pitch = -0.1f, .zoom = 0.5f});

    check(turned.yaw == 0.2f && turned.pitch == -0.1f);
    check(nearlyEqual(turned.distance, plain.distance * 0.5f));
    check(turned.target == plain.target);

    auto scene = framedCamera(bounds, {.yaw = 0.2f, .pitch = -0.1f, .zoom = 0.5f});
    check(nearVec3(scene.eye, turned.eyePosition()));
};

auto tLookAlong = test("OrbitCamera/lookAlongKeepsTheEyeAndDirection") = []
{
    auto source = OrbitCamera {};
    source.target = {1.f, 2.f, 3.f};
    source.yaw = 0.7f;
    source.pitch = -0.3f;
    source.distance = 4.f;
    auto sceneCamera = source.sceneCamera();

    auto orbit = OrbitCamera {};
    orbit.distance = 2.f;
    orbit.lookAlong(sceneCamera);

    check(nearVec3(orbit.eyePosition(), sceneCamera.eye));
    check(nearVec3(orbit.sceneCamera().forward(), sceneCamera.forward()));
    check(nearlyEqual(orbit.distance, 2.f));
};

auto tSensitivity = test("OrbitControls/sensitivityScalesEveryGesture") = []
{
    auto gentle = OrbitLimits {.sensitivity = 0.25f};
    auto left = eacp::Graphics::MouseButton::Left;

    auto full = OrbitCamera {};
    auto scaled = OrbitCamera {};
    dragOrbitCamera(full, drag(left, 40.f, 0.f), 100.f);
    dragOrbitCamera(scaled, drag(left, 40.f, 0.f), 100.f, gentle);
    auto start = OrbitCamera {}.yaw;
    check(nearlyEqual(scaled.yaw - start, (full.yaw - start) * 0.25f));

    auto panned = OrbitCamera {};
    auto quarterPanned = OrbitCamera {};
    auto right = eacp::Graphics::MouseButton::Right;
    dragOrbitCamera(panned, drag(right, 40.f, 0.f), 100.f);
    dragOrbitCamera(quarterPanned, drag(right, 40.f, 0.f), 100.f, gentle);
    check(nearlyEqual(length(quarterPanned.target), length(panned.target) * 0.25f));

    auto notched = drag(left, 0.f, 1.f);
    check(nearlyEqual(wheelDollyFactor(notched, 0.25f), std::exp(-0.025f)));

    auto pinch = eacp::Graphics::MouseEvent {};
    pinch.magnifyScale = 4.f;
    auto zoomed = OrbitCamera {};
    check(magnifyOrbitCamera(zoomed, pinch, {.sensitivity = 0.5f}));
    check(nearlyEqual(zoomed.distance, 1.5f));
};

auto tInset = test("OrbitCamera/insetBoundsShrinksButNotPastTheCentre") = []
{
    auto room = Bounds {};
    room.include(Vec3 {-2.f, 0.f, -0.2f});
    room.include(Vec3 {2.f, 3.f, 0.2f});

    auto inset = insetBounds(room, 0.25f);
    check(nearVec3(inset.minimum, {-1.75f, 0.25f, 0.f}));
    check(nearVec3(inset.maximum, {1.75f, 2.75f, 0.f}));
    check(insetBounds(Bounds {}, 0.25f).empty());
};

auto tKeepInside = test("OrbitCamera/keepInsideHoldsTheTargetAndEyeInTheRoom") = []
{
    auto room = Bounds {};
    room.include(Vec3 {-3.f, 0.f, -3.f});
    room.include(Vec3 {3.f, 3.f, 3.f});

    auto contains = [&](const Vec3& point)
    {
        constexpr auto slack = 1e-4f;
        return point.x >= room.minimum.x - slack && point.x <= room.maximum.x + slack
               && point.y >= room.minimum.y - slack
               && point.y <= room.maximum.y + slack
               && point.z >= room.minimum.z - slack
               && point.z <= room.maximum.z + slack;
    };

    auto framed = OrbitCamera {};
    framed.frame(room);
    check(!contains(framed.eyePosition()));
    auto kept = framed;
    kept.keepInside(room);
    check(contains(kept.target) && contains(kept.eyePosition()));
    check(kept.target == framed.target && kept.yaw == framed.yaw
          && kept.pitch == framed.pitch && kept.distance < framed.distance);

    auto lookingOut = OrbitCamera {};
    lookingOut.target = {0.f, 1.5f, 10.f};
    lookingOut.yaw = 3.44f;
    lookingOut.pitch = 0.1f;
    lookingOut.distance = 9.f;
    auto eyeBefore = lookingOut.eyePosition();
    check(contains(eyeBefore) && !contains(lookingOut.target));
    lookingOut.keepInside(room);
    check(nearVec3(lookingOut.eyePosition(), eyeBefore));
    check(contains(lookingOut.target));

    auto pannedOut = OrbitCamera {};
    pannedOut.target = {1.f, 1.f, 0.f};
    pannedOut.distance = 1.f;
    for (int step = 0; step < 50; ++step)
        dragOrbitCamera(pannedOut,
                        drag(eacp::Graphics::MouseButton::Right, -40.f, 0.f),
                        100.f,
                        {.room = room});
    check(contains(pannedOut.target) && contains(pannedOut.eyePosition()));

    auto dollied = OrbitCamera {};
    dollied.target = {0.f, 1.f, 0.f};
    dollied.distance = 1.f;
    for (int step = 0; step < 50; ++step)
        wheelOrbitCamera(dollied,
                         drag(eacp::Graphics::MouseButton::Left, 0.f, -5.f),
                         {.room = room});
    check(contains(dollied.eyePosition()) && dollied.distance > 1.f);

    auto free = OrbitCamera {};
    dragOrbitCamera(
        free, drag(eacp::Graphics::MouseButton::Right, -4000.f, 0.f), 100.f);
    check(!contains(free.target));
};

auto tCoverage = test("ImageAnalysis/coverageCountsNonBackgroundPixels") = []
{
    auto image = filledImage(10, 10, black);
    image.set(2, 3, white);
    image.set(5, 7, white);

    auto coverage = measureCoverage(image, black);
    check(nearlyEqual(coverage.fraction, 0.02f));
    check(coverage.box.minX == 2 && coverage.box.minY == 3);
    check(coverage.box.maxX == 5 && coverage.box.maxY == 7);
    check(coverage.box.describe() == "[2,3..5,7]");

    auto empty = measureCoverage(filledImage(4, 4, black), black);
    check(empty.fraction == 0.f && empty.box.empty());
    check(empty.box.describe() == "empty");
};

auto tPixelBox = test("ImageAnalysis/pixelBoxContainsWithMargin") = []
{
    auto outer = PixelBox {};
    outer.include(10, 10);
    outer.include(20, 20);

    auto inner = PixelBox {};
    inner.include(9, 12);
    inner.include(15, 21);

    check(!outer.contains(inner));
    check(outer.contains(inner, 1));
};

auto tProjection = test("ImageAnalysis/projectionMapsClipSpaceToPixels") = []
{
    auto identity = Mat4 {};

    auto centre = projectToPixel(identity, {0.f, 0.f, 0.5f}, 100, 50);
    check(nearlyEqual(centre.x, 50.f) && nearlyEqual(centre.y, 25.f));

    auto topLeft = projectToPixel(identity, {-1.f, 1.f, 0.5f}, 100, 50);
    check(nearlyEqual(topLeft.x, 0.f) && nearlyEqual(topLeft.y, 0.f));

    auto image = filledImage(4, 4, black);
    image.set(3, 0, white);
    check(isNearRgb(pixelAt(image, identity, {5.f, 5.f, 0.5f}), white, 0.01f));

    auto bounds = Bounds {};
    bounds.include(Vec3 {-0.5f, -0.5f, 0.2f});
    bounds.include(Vec3 {0.5f, 0.5f, 0.8f});
    auto box = projectedBox(bounds, identity, 100, 100);
    check(box.minX == 25 && box.maxX == 75 && box.minY == 25 && box.maxY == 75);
};

auto tChange = test("ImageAnalysis/changeAndBrightnessBetweenImages") = []
{
    auto before = filledImage(4, 4, grey);
    auto after = before;
    after.set(0, 0, black);
    after.set(1, 0, white);

    check(nearlyEqual(changedFraction(before, after, 0.1f), 2.f / 16.f));
    check(changedFraction(before, filledImage(2, 2, grey), 0.1f) == 0.f);

    auto change = brightnessChange(before, after, 0.1f);
    check(nearlyEqual(change.darkened, 1.f / 16.f));
    check(nearlyEqual(change.changed, 2.f / 16.f));
    check(nearlyEqual(change.largestBrightening, 0.5f, 0.01f));

    check(nearlyEqual(brightnessSpread(before), 0.f, 1e-3f));
    check(brightnessSpread(after) > 0.1f);
    check(nearlyEqual(brightness(grey), 0.5f));
    check(nearlyEqual(rgbDistance(black, white), 3.f));
    check(isNearRgb(grey, Color {0.52f, 0.49f, 0.5f, 0.f}, 0.03f));
};

auto tOpaqueAndGoldens = test("ImageComparison/opaqueCopyAndGoldenPaths") = []
{
    auto clear = filledImage(2, 2, Color {0.2f, 0.4f, 0.6f, 0.5f});
    auto opaque = opaqueCopy(clear);
    check(opaque.at(1, 1).a == 1.f);
    check(nearlyEqual(opaque.at(1, 1).g, clear.at(1, 1).g, 0.01f));

    auto store =
        GoldenStore {.goldens = FilePath {"goldens"}, .output = FilePath {"out"}};
    check(store.goldenPath("metal", "Cube")
          == FilePath {"goldens"} / "metal" / "Cube.png");
    check(!loadRawImage(FilePath {"no/such/golden.png"}).isValid());
    check(!backendFamily().empty());

    auto difference = differenceImage(opaque, opaqueCopy(filledImage(2, 2, black)));
    check(nearlyEqual(difference.at(0, 0).r, 0.8f, 0.01f));
    check(difference.at(0, 0).g == 1.f);
};

auto tAnimatedModel = test("AnimatedModel/playsTheStripsClips") = []
{
    if (!Device::shared().isValid())
        return;

    auto animated = AnimatedModel {makeSkinnedStrip()};

    check(animated.hasAnimations() && animated.clipCount() == 2);
    check(animated.getGpuModel().isValid());
    check(animated.deformation().skinPalettes.size() > 0);

    auto rest = animated.currentBounds();
    animated.getPlayer().play(0);
    animated.update(1.f);

    check(nearlyEqual(animated.getPlayer().getTime(), 1.f));
    check(!(animated.currentBounds() == rest));
    check(!animated.framingBounds().empty());

    animated.showPose(restPose(animated.getModel()));
    check(static_cast<int>(animated.nodeWorlds().size())
          == animated.getModel().nodes.size());

    auto still = AnimatedModel {makeColouredCube()};
    still.update(1.f);
    check(!still.hasAnimations());
    check(still.framingBounds() == still.getGpuModel().bounds);
};

auto tShownBounds = test("AnimatedModel/boundsFollowTheShownPose") = []
{
    if (!Device::shared().isValid())
        return;

    auto animated = AnimatedModel {makeSkinnedStrip()};
    const auto& model = animated.getModel();
    animated.getPlayer().play(0);
    animated.update(0.5f);
    check(animated.currentBounds() == posedBounds(model, animated.currentPose()));

    auto rest = restPose(model);
    animated.showPose(rest);
    check(animated.currentBounds() == posedBounds(model, rest));

    auto evaluator = PoseEvaluator {model};
    auto moveRootJointAway = [](const TRS& local, const Mat4&)
    {
        auto moved = local;
        moved.translation.x += 100.f;
        return moved;
    };
    check(evaluator.setOverride("Joint0", moveRootJointAway));
    animated.showPose(evaluator.evaluateRest());
    check(animated.currentBounds().minimum.x > 90.f);
    check(animated.currentBounds() == evaluator.getPosedBounds());

    animated.refreshPose();
    check(animated.currentBounds() == posedBounds(model, animated.currentPose()));
};

auto tRenderModelImage = test("ModelImageView/rendersAFramedModel") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = makeColouredCube();
    auto options = RenderOptions {};
    options.sampleCount = 1;

    auto image =
        renderModelImage(model,
                         framedCamera(model.bounds, {.yaw = 0.6f, .pitch = 0.4f}),
                         options,
                         64,
                         48);

    check(image.isValid() && image.width() == 64 && image.height() == 48);

    auto coverage = measureCoverage(image, displayedBackground(options));
    check(coverage.fraction > 0.1f);
    check(!coverage.box.empty() && coverage.box.minX > 0 && coverage.box.maxX < 63);
};
