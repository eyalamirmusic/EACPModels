#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

using namespace nano;
using namespace EACPModels::Render;
using eacp::Maths::nearlyEqual;
using Graphics::MouseButton;
using Graphics::MouseEvent;
using Graphics::MouseEventType;
using Graphics::Point;
using Graphics::TouchEvent;

namespace
{
struct RecordedGestures
{
    eacp::Vector<MouseEvent> downs;
    eacp::Vector<MouseEvent> drags;
    eacp::Vector<MouseEvent> ups;
    eacp::Vector<MouseEvent> magnifies;
    eacp::Vector<float> forwardMoves;

    MouseGestureTarget target()
    {
        auto result = MouseGestureTarget {};
        result.mouseDown = [this](const MouseEvent& e) { downs.add(e); };
        result.mouseDragged = [this](const MouseEvent& e) { drags.add(e); };
        result.mouseUp = [this](const MouseEvent& e) { ups.add(e); };
        result.mouseMagnify = [this](const MouseEvent& e) { magnifies.add(e); };
        result.moveForward = [this](float pointsUp) { forwardMoves.add(pointsUp); };
        return result;
    }

    float forwardTotal() const
    {
        auto total = 0.f;

        for (auto move: forwardMoves)
            total += move;

        return total;
    }
};

TouchEvent touch(int id, Point pos, int tapCount = 1)
{
    auto event = TouchEvent {};
    event.id = id;
    event.pos = pos;
    event.downPos = pos;
    event.tapCount = tapCount;
    return event;
}

void moveBoth(TouchNavigation& navigation, Point first, Point second)
{
    navigation.touchMoved(touch(1, first));
    navigation.touchMoved(touch(2, second));
}

bool nearPoint(Point a, Point b)
{
    return nearlyEqual(a.x, b.x, 1e-4f) && nearlyEqual(a.y, b.y, 1e-4f);
}
} // namespace

auto tOneFingerDrags = test("TouchNavigation/oneFingerIsALeftDrag") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {10.f, 20.f}));
    navigation.touchMoved(touch(1, {15.f, 18.f}));
    navigation.touchEnded(touch(1, {15.f, 18.f}));

    check(gestures.downs.size() == 1);
    check(gestures.downs[0].button == MouseButton::Left);
    check(gestures.downs[0].type == MouseEventType::Down);
    check(gestures.downs[0].fromTouch);

    check(gestures.drags.size() == 1);
    check(gestures.drags[0].button == MouseButton::Left);
    check(nearPoint(gestures.drags[0].delta, {5.f, -2.f}));

    check(gestures.ups.size() == 1);
    check(gestures.magnifies.empty());
    check(navigation.fingerCount() == 0);
};

auto tDoubleTap = test("TouchNavigation/doubleTapIsADoubleClick") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {10.f, 10.f}, 2));

    check(gestures.downs.size() == 1);
    check(gestures.downs[0].clickCount == 2);
    check(isReframeClick(gestures.downs[0]));
};

auto tPinch = test("TouchNavigation/twoFingersSpreadingPinch") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 0.f}));
    navigation.touchBegan(touch(2, {40.f, 0.f}));
    check(navigation.fingerCount() == 2);
    check(gestures.downs.size() == 1);

    moveBoth(navigation, {-10.f, 0.f}, {50.f, 0.f});
    navigation.touchMoved(touch(2, {70.f, 0.f}));

    check(gestures.magnifies.size() == 2);
    check(gestures.magnifies[0].type == MouseEventType::Magnify);
    check(nearlyEqual(gestures.magnifies[0].magnifyScale, 1.5f, 1e-5f));
    check(nearlyEqual(gestures.magnifies[1].magnifyScale, 80.f / 60.f, 1e-5f));
    check(gestures.drags.empty());
    check(gestures.forwardMoves.empty());
};

auto tAnchoredPinch =
    test("TouchNavigation/oneFingerSpreadingFromAnotherPinches") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 0.f}));
    navigation.touchBegan(touch(2, {10.f, 0.f}));

    navigation.touchMoved(touch(2, {20.f, 0.f}));
    check(gestures.magnifies.empty());

    navigation.touchMoved(touch(2, {40.f, 0.f}));
    check(gestures.magnifies.size() == 1);
    check(nearlyEqual(gestures.magnifies[0].magnifyScale, 4.f, 1e-5f));
    check(gestures.drags.empty());
};

auto tDragUp = test("TouchNavigation/twoFingersUpMoveForward") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 100.f}));
    navigation.touchBegan(touch(2, {40.f, 100.f}));

    moveBoth(navigation, {0.f, 95.f}, {40.f, 95.f});
    moveBoth(navigation, {1.f, 88.f}, {41.f, 88.f});
    moveBoth(navigation, {1.f, 80.f}, {41.f, 80.f});

    check(!gestures.forwardMoves.empty());
    check(nearlyEqual(gestures.forwardTotal(), 20.f, 1e-4f));
    check(gestures.drags.empty());
    check(gestures.magnifies.empty());
};

auto tDragDown = test("TouchNavigation/twoFingersDownMoveBack") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 100.f}));
    navigation.touchBegan(touch(2, {0.f, 140.f}));

    moveBoth(navigation, {0.f, 105.f}, {0.f, 145.f});
    moveBoth(navigation, {0.f, 115.f}, {0.f, 155.f});

    check(nearlyEqual(gestures.forwardTotal(), -15.f, 1e-4f));
    check(gestures.drags.empty());
    check(gestures.magnifies.empty());
};

auto tDragSideways = test("TouchNavigation/twoFingersSidewaysPan") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 0.f}));
    navigation.touchBegan(touch(2, {40.f, 0.f}));

    moveBoth(navigation, {6.f, 1.f}, {46.f, 1.f});
    moveBoth(navigation, {12.f, 1.f}, {52.f, 1.f});

    check(!gestures.drags.empty());
    check(gestures.drags[0].button == MouseButton::Right);
    check(isPanDrag(gestures.drags[0]));

    auto panned = Point {};

    for (auto& drag: gestures.drags)
        panned = panned + drag.delta;

    check(nearPoint(panned, {12.f, 1.f}));
    check(nearPoint(gestures.drags[gestures.drags.size() - 1].pos, {32.f, 1.f}));
    check(gestures.forwardMoves.empty());
    check(gestures.magnifies.empty());
};

auto tGestureLocks = test("TouchNavigation/twoFingerGestureKeepsItsKind") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 100.f}));
    navigation.touchBegan(touch(2, {40.f, 100.f}));

    moveBoth(navigation, {0.f, 90.f}, {40.f, 90.f});
    moveBoth(navigation, {30.f, 90.f}, {70.f, 90.f});

    check(gestures.drags.empty());
    check(nearlyEqual(gestures.forwardTotal(), 10.f, 1e-4f));
};

auto tForwardScale = test("TouchNavigation/forwardScaleFollowsTheSwipe") = []
{
    check(nearlyEqual(forwardMagnifyScale(0.f, 500.f), 1.f, 1e-6f));
    check(nearlyEqual(forwardMagnifyScale(500.f, 500.f), 3.f, 1e-4f));
    check(forwardMagnifyScale(-100.f, 500.f) < 1.f);
    check(nearlyEqual(forwardMagnifyScale(-500.f, 500.f), 1.f / 3.f, 1e-4f));
    check(nearlyEqual(forwardMagnifyScale(100.f, 0.f), 1.f, 1e-6f));
};

auto tPinchPairs = test("TouchNavigation/oneMouseUpEndsAPinch") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchBegan(touch(1, {0.f, 0.f}));
    navigation.touchBegan(touch(2, {10.f, 0.f}));
    navigation.touchEnded(touch(2, {10.f, 0.f}));
    check(gestures.ups.empty());
    check(navigation.fingerCount() == 1);

    navigation.touchEnded(touch(1, {0.f, 0.f}));
    check(gestures.downs.size() == 1);
    check(gestures.ups.size() == 1);
    check(navigation.fingerCount() == 0);
};

auto tUnknownFinger = test("TouchNavigation/unknownFingerIsIgnored") = []
{
    auto gestures = RecordedGestures {};
    auto navigation = TouchNavigation {gestures.target()};

    navigation.touchMoved(touch(7, {3.f, 3.f}));

    check(gestures.drags.empty());
    check(navigation.fingerCount() == 0);
};

auto tDefaultTarget = test("TouchNavigation/defaultTargetDoesNothing") = []
{
    auto navigation = TouchNavigation {MouseGestureTarget {}};

    navigation.touchBegan(touch(1, {0.f, 0.f}));
    navigation.touchMoved(touch(1, {1.f, 1.f}));
    navigation.touchEnded(touch(1, {1.f, 1.f}));

    check(navigation.fingerCount() == 0);
};
