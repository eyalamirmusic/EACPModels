#pragma once

#include "HumanSequence.h"

#include <EACPModelsRender/EACPModelsRender.h>

#include <algorithm>
#include <cmath>

namespace HumanDemo
{
// A viewer's own look round the person. It begins as one of the sequence's shots and
// keeps that shot's lens and target, whatever the sequence cuts to meanwhile.
struct FreeCamera
{
    // What it turns around, wherever the person has taken that by now, clear of the
    // person, the floor and the walls.
    Render::OrbitCamera around(const Vec3& target) const
    {
        auto result = orbit;
        result.target = target;
        keepClear(result);
        return result;
    }

    // Takes up the camera as it is drawn. A distance a wall shortened is kept, up to
    // the shot's, for when there is room again.
    void settleAt(const Vec3& target)
    {
        auto wanted = std::min(orbit.distance, shotDistance);
        orbit = around(target);
        orbit.distance = std::max(orbit.distance, wanted);
    }

    // Goes back as far as the shot once the window has another shape than the one
    // the viewer chose this view in.
    bool reframeFor(float newWindowShape)
    {
        constexpr auto sameShape = 1.2f;

        auto change = newWindowShape / windowShape;

        if (std::max(change, 1.f / change) < sameShape)
            return false;

        windowShape = newWindowShape;
        orbit.distance = std::max(orbit.distance, shotDistance);
        return true;
    }

    // A wider lens where a wall keeps the camera closer than it should be.
    float lensAt(float distance) const
    {
        auto wanted = std::min(orbit.distance, shotDistance);
        return lens * std::min(distance / wanted, 1.f);
    }

    // A lens stopped down as it comes closer, so that no more of the person blurs
    // than in the shot.
    float fNumberAt(float distance) const
    {
        auto closer = std::max(shotDistance / distance, 1.f);
        return shotFNumber * closer * closer;
    }

    void keepClear(Render::OrbitCamera& camera) const
    {
        constexpr auto steepest = 1.5f;
        constexpr auto lowestEye = 0.05f;

        auto drop = std::max(camera.target.y - lowestEye, 0.f);
        auto lowest = -std::atan2(drop, bodyWidth);
        camera.pitch = std::clamp(camera.pitch, lowest, steepest);
        camera.distance =
            std::max(camera.distance, nearestAt(camera.pitch, camera.target.y));

        if (camera.distance > drop)
            camera.pitch =
                std::max(camera.pitch, -std::asin(drop / camera.distance));

        camera.keepInside(studioRoom());
    }

    float widthToClear() const { return isOfFace ? 0.38f : bodyWidth; }

    // Above the target an ellipsoid over the person's head, and below it a column
    // that widens from there to the whole body.
    float nearestAt(float pitch, float targetHeight) const
    {
        constexpr auto heightToClear = 1.9f;
        constexpr auto pitchOfBody = -0.5f;

        if (pitch <= 0.f)
        {
            auto amount = std::min(pitch / pitchOfBody, 1.f);
            auto width = std::lerp(widthToClear(), bodyWidth, amount);
            return width / std::cos(pitch);
        }

        auto across = std::cos(pitch) / widthToClear();
        auto up = std::sin(pitch) / (heightToClear - targetHeight);
        return 1.f / std::sqrt(across * across + up * up);
    }

    static constexpr auto bodyWidth = 0.65f;

    // Within the flat of the studio's floor.
    static Bounds studioRoom()
    {
        constexpr auto reach = 9.5f;

        auto room = Bounds {};
        room.include(Vec3 {-reach, 0.f, -reach});
        room.include(Vec3 {reach, 9.f, reach});
        return room;
    }

    Shot shot = Shot::Body;
    bool isOfFace = false;
    float shotDistance = 1.f;
    float shotFNumber = 4.f;
    float lens = 85.f;
    // Of the window the viewer last turned the camera in, width by height.
    float windowShape = 1.f;
    // May reach through a wall, which around() keeps it inside.
    Render::OrbitCamera orbit {};
};
} // namespace HumanDemo
