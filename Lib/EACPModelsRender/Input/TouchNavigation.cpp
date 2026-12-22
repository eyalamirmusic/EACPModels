#include "TouchNavigation.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
namespace
{
constexpr auto forwardPerViewHeight = 1.0986123f;
constexpr auto twoFingerDecisionDistance = 8.f;
constexpr auto oneFingerDecisionDistance = 3.f * twoFingerDecisionDistance;
constexpr auto pinchSpreadOverMotion = 1.5f;

Graphics::MouseEvent mouseFromTouch(Graphics::MouseEventType type,
                                    Graphics::MouseButton button,
                                    const Graphics::TouchEvent& touch)
{
    auto event = Graphics::MouseEvent {};
    event.type = type;
    event.button = button;
    event.pos = touch.pos;
    event.downPos = touch.downPos;
    event.timestamp = touch.timestamp;
    event.fromTouch = true;
    return event;
}

Graphics::MouseEvent magnifyEvent(Graphics::Point pos, float scale)
{
    auto magnify = Graphics::MouseEvent {};
    magnify.type = Graphics::MouseEventType::Magnify;
    magnify.pos = pos;
    magnify.magnifyScale = scale;
    magnify.scrollPhase = Graphics::ScrollPhase::Changed;
    magnify.fromTouch = true;
    return magnify;
}

Graphics::Point midpoint(Graphics::Point a, Graphics::Point b)
{
    return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
}

float length(Graphics::Point vector)
{
    return std::hypot(vector.x, vector.y);
}
} // namespace

MouseGestureTarget mouseGestureTargetFor(Graphics::View& view)
{
    auto target = MouseGestureTarget {};
    target.mouseDown = [&view](const Graphics::MouseEvent& e) { view.mouseDown(e); };
    target.mouseDragged = [&view](const Graphics::MouseEvent& e)
    { view.mouseDragged(e); };
    target.mouseUp = [&view](const Graphics::MouseEvent& e) { view.mouseUp(e); };
    target.mouseMagnify = [&view](const Graphics::MouseEvent& e)
    { view.mouseMagnify(e); };
    target.moveForward = [&view](float pointsUp)
    {
        auto bounds = view.getLocalBounds();
        auto centre =
            Graphics::Point {bounds.x + bounds.w * 0.5f, bounds.y + bounds.h * 0.5f};
        view.mouseMagnify(
            magnifyEvent(centre, forwardMagnifyScale(pointsUp, bounds.h)));
    };
    return target;
}

float forwardMagnifyScale(float pointsUp, float viewHeight)
{
    if (viewHeight <= 0.f)
        return 1.f;

    return std::exp(forwardPerViewHeight * pointsUp / viewHeight);
}

std::string withTouchNavigationHint(const std::string& statusLine)
{
    if (!Graphics::primaryPointerIsTouch())
        return statusLine;

    return statusLine + " - two fingers: drag up/down to move, pinch to zoom";
}

TouchNavigation::TouchNavigation(Graphics::View& viewToDrive)
    : TouchNavigation(mouseGestureTargetFor(viewToDrive))
{
}

TouchNavigation::TouchNavigation(MouseGestureTarget targetToDrive)
    : target(std::move(targetToDrive))
{
}

int TouchNavigation::fingerCount() const
{
    return static_cast<int>(fingers.size());
}

TouchNavigation::Finger* TouchNavigation::findFinger(int id)
{
    auto found =
        std::find_if(fingers.begin(),
                     fingers.end(),
                     [id](const Finger& finger) { return finger.id == id; });

    return found == fingers.end() ? nullptr : &*found;
}

void TouchNavigation::startTwoFingerGesture()
{
    twoFingerGesture = TwoFingerGesture::Undecided;

    if (fingers.size() > 1)
    {
        firstStart = fingers[0].pos;
        secondStart = fingers[1].pos;
    }
}

void TouchNavigation::touchBegan(const Graphics::TouchEvent& event)
{
    fingers.add({event.id, event.pos});
    startTwoFingerGesture();

    if (fingers.size() == 1)
    {
        auto down = mouseFromTouch(
            Graphics::MouseEventType::Down, Graphics::MouseButton::Left, event);
        down.clickCount = event.tapCount;
        target.mouseDown(down);
    }
}

void TouchNavigation::touchMoved(const Graphics::TouchEvent& event)
{
    auto* finger = findFinger(event.id);

    if (finger == nullptr)
        return;

    auto previousFirst = fingers[0].pos;
    auto previousSecond = fingers.size() > 1 ? fingers[1].pos : Graphics::Point {};
    auto previous = finger->pos;
    finger->pos = event.pos;

    if (fingers.size() == 1)
        dragWithOneFinger(event, previous);
    else
        moveTwoFingers(previousFirst, previousSecond);
}

void TouchNavigation::touchEnded(const Graphics::TouchEvent& event)
{
    auto wasDragging = fingers.size() == 1;
    fingers.removeIndexesMatching([&event](const Finger& finger)
                                  { return finger.id == event.id; });
    startTwoFingerGesture();

    if (wasDragging && fingers.empty())
        target.mouseUp(mouseFromTouch(
            Graphics::MouseEventType::Up, Graphics::MouseButton::Left, event));
}

void TouchNavigation::dragWithOneFinger(const Graphics::TouchEvent& event,
                                        Graphics::Point previous)
{
    auto drag = mouseFromTouch(
        Graphics::MouseEventType::Dragged, Graphics::MouseButton::Left, event);
    drag.delta = event.pos - previous;
    drag.rawDelta = drag.delta;
    target.mouseDragged(drag);
}

TouchNavigation::TwoFingerGesture TouchNavigation::chooseTwoFingerGesture() const
{
    auto firstMoved = fingers[0].pos - firstStart;
    auto secondMoved = fingers[1].pos - secondStart;
    auto together = midpoint(firstMoved, secondMoved);
    auto spread = std::abs(fingers[0].pos.distanceTo(fingers[1].pos)
                           - firstStart.distanceTo(secondStart));
    auto motion = std::max(length(together), spread);
    auto bothMoved = length(firstMoved) > 0.f && length(secondMoved) > 0.f;

    if (motion < twoFingerDecisionDistance
        || (!bothMoved && motion < oneFingerDecisionDistance))
        return TwoFingerGesture::Undecided;

    if (spread > pinchSpreadOverMotion * length(together))
        return TwoFingerGesture::Pinch;

    return std::abs(together.y) > std::abs(together.x) ? TwoFingerGesture::Move
                                                       : TwoFingerGesture::Pan;
}

void TouchNavigation::moveTwoFingers(Graphics::Point previousFirst,
                                     Graphics::Point previousSecond)
{
    if (twoFingerGesture == TwoFingerGesture::Undecided)
    {
        twoFingerGesture = chooseTwoFingerGesture();
        previousFirst = firstStart;
        previousSecond = secondStart;
    }

    auto previousCentre = midpoint(previousFirst, previousSecond);

    switch (twoFingerGesture)
    {
        case TwoFingerGesture::Pinch:
            pinch(previousFirst, previousSecond);
            break;
        case TwoFingerGesture::Pan:
            pan(previousCentre);
            break;
        case TwoFingerGesture::Move:
            moveForward(previousCentre);
            break;
        case TwoFingerGesture::Undecided:
            break;
    }
}

void TouchNavigation::pinch(Graphics::Point previousFirst,
                            Graphics::Point previousSecond)
{
    auto first = fingers[0].pos;
    auto second = fingers[1].pos;
    auto previousSpan = previousFirst.distanceTo(previousSecond);
    auto span = first.distanceTo(second);

    if (previousSpan > 0.f && span > 0.f)
        target.mouseMagnify(
            magnifyEvent(midpoint(first, second), span / previousSpan));
}

void TouchNavigation::pan(Graphics::Point previousCentre)
{
    auto centre = midpoint(fingers[0].pos, fingers[1].pos);

    auto drag = Graphics::MouseEvent {};
    drag.type = Graphics::MouseEventType::Dragged;
    drag.button = Graphics::MouseButton::Right;
    drag.pos = centre;
    drag.delta = centre - previousCentre;
    drag.rawDelta = drag.delta;
    drag.fromTouch = true;
    target.mouseDragged(drag);
}

void TouchNavigation::moveForward(Graphics::Point previousCentre)
{
    auto centre = midpoint(fingers[0].pos, fingers[1].pos);
    target.moveForward(previousCentre.y - centre.y);
}
} // namespace EACPModels::Render
