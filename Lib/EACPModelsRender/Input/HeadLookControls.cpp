#include "HeadLookControls.h"

namespace EACPModels::Render
{
namespace
{
bool isLookButton(const Graphics::MouseEvent& event)
{
    return event.button == Graphics::MouseButton::Left;
}
} // namespace

bool pressHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event)
{
    if (!isLookButton(event))
        return false;

    camera.beginLook();
    return true;
}

bool dragHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event)
{
    if (!isLookButton(event))
        return false;

    if (!camera.isLooking())
        camera.beginLook();

    camera.look(event.delta.x, event.delta.y);
    return true;
}

bool releaseHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event)
{
    if (!isLookButton(event) || !camera.isLooking())
        return false;

    camera.endLook();
    return true;
}
} // namespace EACPModels::Render
