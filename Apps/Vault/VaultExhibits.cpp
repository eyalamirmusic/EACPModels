#include "VaultExhibits.h"

#include <cmath>
#include <numbers>

namespace VaultDemo
{
namespace
{
constexpr auto quarterTurn = std::numbers::pi_v<float> / 2.f;
constexpr auto eighthTurn = std::numbers::pi_v<float> / 4.f;
constexpr auto closeUpNear = 0.02f;
constexpr auto closeUpFar = 30.f;
} // namespace

ImportResult importVault()
{
    return importBundledGltf("Vault.glb");
}

// Each seen from the middle of the room, so the vault's walls and other
// exhibits sit behind it: the sculpture and the lantern along the back
// wall, the watch and the beetle along the front, the diamond on its
// pedestal inside the vitrine at its centre.
const Vector<Exhibit>& vaultExhibits()
{
    static const auto exhibits = Vector<Exhibit> {
        {.name = "CarPaint",
         .material = "metallic flakes under clearcoat",
         .node = "CarPaintSculpture",
         .targetOffset = {0.f, 0.05f, 0.f},
         .yaw = eighthTurn,
         .pitch = 0.15f,
         .distance = 1.7f},
        {.name = "BrushedSteel",
         .material = "anisotropy",
         .node = "WatchCase",
         .targetOffset = {},
         .yaw = quarterTurn + eighthTurn,
         .pitch = 0.6f,
         .distance = 0.4f},
        {.name = "Beetle",
         .material = "iridescence",
         .node = "BeetleShell",
         .targetOffset = {0.08f, 0.12f, 0.05f},
         .yaw = -quarterTurn - eighthTurn,
         .pitch = 0.3f,
         .distance = 0.75f},
        {.name = "Diamond",
         .material = "dispersion",
         .node = "Diamond",
         .targetOffset = {},
         .yaw = 0.f,
         .pitch = 0.35f,
         .distance = 0.95f},
        {.name = "Jade",
         .material = "diffuse transmission",
         .node = "JadeLantern",
         .targetOffset = {},
         .yaw = -eighthTurn,
         .pitch = 0.2f,
         .distance = 0.9f},
    };
    return exhibits;
}

std::optional<OrbitCamera> exhibitCamera(const Model& model,
                                         Span<const Mat4> worlds,
                                         const Exhibit& exhibit)
{
    auto centre = meshCentre(model, findNode(model, exhibit.node), worlds);

    if (!centre)
        return std::nullopt;

    auto camera = OrbitCamera {};
    camera.target = *centre + exhibit.targetOffset;
    camera.yaw = exhibit.yaw;
    camera.pitch = exhibit.pitch;
    camera.distance = exhibit.distance;
    camera.verticalFov = exhibit.verticalFov;
    camera.nearPlane = closeUpNear;
    camera.farPlane = closeUpFar;
    return camera;
}

std::optional<float> exhibitFocusDistance(const Model& model,
                                          Span<const Mat4> worlds,
                                          const SceneCamera& camera)
{
    auto forward = camera.forward();
    auto widestAngle = std::cos(camera.verticalFov * 0.5f);
    auto best = std::optional<float> {};
    auto bestAlignment = widestAngle;

    for (const auto& exhibit: vaultExhibits())
    {
        auto centre = meshCentre(model, findNode(model, exhibit.node), worlds);

        if (!centre)
            continue;

        auto offset = *centre - camera.eye;
        auto distance = length(offset);

        if (distance <= camera.nearPlane)
            continue;

        auto depth = Maths::dot(offset, forward);
        auto alignment = depth / distance;

        if (alignment > bestAlignment)
        {
            bestAlignment = alignment;
            best = depth;
        }
    }

    return best;
}
} // namespace VaultDemo
