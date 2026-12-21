#pragma once

#include "../HeadLookCamera.h"

#include <eacp/Graphics/View/View.h>

namespace EACPModels::Render
{
namespace Graphics = eacp::Graphics;

// The mouse conventions for a HeadLookCamera: a left drag (one finger, through
// TouchNavigation) turns the head, and letting go springs it back. Each
// returns whether the camera took the event, so a view knows to repaint.

bool pressHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event);
bool dragHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event);
bool releaseHeadLook(HeadLookCamera& camera, const Graphics::MouseEvent& event);
} // namespace EACPModels::Render
