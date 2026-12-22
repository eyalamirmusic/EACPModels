#pragma once

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Graphics/View/View.h>
#include <eacp/Graphics/Window/Display.h>

#include <functional>
#include <string>
#include <utility>

namespace EACPModels::Render
{
namespace Graphics = eacp::Graphics;

// Where TouchNavigation sends the mouse gestures it makes. Each does nothing
// until set. moveForward takes the points two fingers moved up the screen
// (down is negative).
struct MouseGestureTarget
{
    using Handler = std::function<void(const Graphics::MouseEvent&)>;

    Handler mouseDown = [](const Graphics::MouseEvent&) {};
    Handler mouseDragged = [](const Graphics::MouseEvent&) {};
    Handler mouseUp = [](const Graphics::MouseEvent&) {};
    Handler mouseMagnify = [](const Graphics::MouseEvent&) {};
    std::function<void(float)> moveForward = [](float) {};
};

// The target that calls the view's own mouse handlers. It moves forward as a
// magnify of forwardMagnifyScale, so every view that dollies on a pinch moves
// on a two-finger drag too.
MouseGestureTarget mouseGestureTargetFor(Graphics::View& view);

// The magnify that moving pointsUp up a view viewHeight tall stands for: a
// swipe the whole height up brings the camera three times closer.
float forwardMagnifyScale(float pointsUp, float viewHeight);

// statusLine with how to move by touch after it, where a finger is the
// primary pointer, and statusLine alone elsewhere.
std::string withTouchNavigationHint(const std::string& statusLine);

// Fingers as the mouse gestures OrbitControls answers: one finger drags with
// the left button (orbit) and a double tap is a double click (reframe). Two
// fingers make one gesture each time they touch, chosen by how they first
// move: spreading or closing pinches, as a trackpad's magnify (dolly); moving
// together up or down moves forward or back; moving together sideways is a
// right-button drag (pan).
class TouchNavigation
{
public:
    explicit TouchNavigation(Graphics::View& viewToDrive);
    explicit TouchNavigation(MouseGestureTarget targetToDrive);

    void touchBegan(const Graphics::TouchEvent& event);
    void touchMoved(const Graphics::TouchEvent& event);
    void touchEnded(const Graphics::TouchEvent& event);

    int fingerCount() const;

private:
    struct Finger
    {
        int id = 0;
        Graphics::Point pos;
    };

    enum class TwoFingerGesture
    {
        Undecided,
        Pinch,
        Pan,
        Move
    };

    Finger* findFinger(int id);
    void startTwoFingerGesture();
    void dragWithOneFinger(const Graphics::TouchEvent& event,
                           Graphics::Point previous);
    void moveTwoFingers(Graphics::Point previousFirst,
                        Graphics::Point previousSecond);
    TwoFingerGesture chooseTwoFingerGesture() const;
    void pinch(Graphics::Point previousFirst, Graphics::Point previousSecond);
    void pan(Graphics::Point previousCentre);
    void moveForward(Graphics::Point previousCentre);

    MouseGestureTarget target;
    eacp::Vector<Finger> fingers;
    TwoFingerGesture twoFingerGesture = TwoFingerGesture::Undecided;
    Graphics::Point firstStart;
    Graphics::Point secondStart;
};

// A view that takes touches as TouchNavigation's gestures wherever a finger is
// the primary pointer (iOS, Android, a phone's browser), and the mouse as
// before everywhere else.
template <typename ViewType>
class TouchNavigable : public ViewType
{
public:
    template <typename... Args>
    explicit TouchNavigable(Args&&... args)
        : ViewType(std::forward<Args>(args)...)
    {
        this->setHandlesTouchEvents(Graphics::primaryPointerIsTouch());
    }

    void touchBegan(const Graphics::TouchEvent& event) override
    {
        navigation.touchBegan(event);
    }

    void touchMoved(const Graphics::TouchEvent& event) override
    {
        navigation.touchMoved(event);
    }

    void touchEnded(const Graphics::TouchEvent& event) override
    {
        navigation.touchEnded(event);
    }

private:
    TouchNavigation navigation {static_cast<Graphics::View&>(*this)};
};
} // namespace EACPModels::Render
