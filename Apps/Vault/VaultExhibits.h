#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <optional>
#include <string>

namespace VaultDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// The vault the app carries inside itself: Assets/Vault.glb, which
// blender_export_assets generates from Assets/src/Vault.py and embeds.
ImportResult importVault();

// One exhibit and the close-up it is seen in: an orbit about the centre of
// a node's mesh (lifted by targetOffset), from yaw and pitch at distance.
struct Exhibit
{
    std::string name;
    std::string material;
    std::string node;
    Vec3 targetOffset;
    float yaw = 0.f;
    float pitch = 0.f;
    float distance = 1.f;
    float verticalFov = 0.6f;
};

// The five, one per material: car paint, brushed steel, beetle and soap
// film, diamond, jade.
const Vector<Exhibit>& vaultExhibits();

// The exhibit's close-up for the model posed by worlds (worldMatrices, or an
// AnimatedModel's nodeWorlds); none when the model has no such node.
std::optional<OrbitCamera> exhibitCamera(const Model& model,
                                         Span<const Mat4> worlds,
                                         const Exhibit& exhibit);

// Where a focus puller would focus the camera: the depth, along the view, of
// the exhibit nearest the middle of the picture, as the model is posed by
// worlds; none when no exhibit is in the middle of the view.
std::optional<float> exhibitFocusDistance(const Model& model,
                                          Span<const Mat4> worlds,
                                          const SceneCamera& camera);
} // namespace VaultDemo
