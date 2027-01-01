#pragma once

#include "../Model/Model.h"

#include <functional>
#include <optional>
#include <string_view>

namespace EACPModels
{
// The world-space bounds of every mesh drawn from the default scene's roots,
// each instance included; with no default scene, from every parentless node,
// or every mesh's own bounds when there are no nodes. What the glTF importer
// stores in Model::bounds, for models built or edited in code.
Bounds sceneBounds(const Model& model);

// Adds the light and a node carrying it at `placement`, returning the node's
// index. The node is not made a scene root.
int addLightNode(Model& model, const Light& light, const TRS& placement = {});

// The first node with this name from firstNode on, or -1. Give a character's
// first node (see appendModel) where several in the model share names.
int findNode(const Model& model, std::string_view name, int firstNode = 0);

// The world-space centre of a node's mesh bounds, the node placed by its entry
// in `worlds` (from worldMatrices). None when it has no mesh.
std::optional<Vec3>
    meshCentre(const Model& model, int nodeIndex, Span<const Mat4> worlds);

// The world-space bounds of a node's mesh, placed the same way, over all its
// instances where it has them; empty when it has no mesh.
Bounds meshBounds(const Model& model, int nodeIndex, Span<const Mat4> worlds);

// The world-space bounds of every mesh whose node's name starts with prefix.
Bounds meshBoundsWithPrefix(const Model& model,
                            std::string_view prefix,
                            Span<const Mat4> worlds);

// The same scene with every EXT_mesh_gpu_instancing instance turned into a
// child node of its own at the instance's TRS, so it draws as one plain draw
// per instance: for renderers without instancing, and as the reference
// instanced draws are compared against.
Model expandInstances(Model model);

// The same scene with the nodes that draw one mesh again and again drawn as
// the instances of one new node, a draw call each mesh in place of one each
// node. The old nodes stay where they are, without their mesh. Left alone are
// skinned nodes, those with morph weights or instances of their own, any the
// caller says no to (what it finds or moves by node), and any whose place
// is not a translation, a rotation and a scale. Nodes that animate must be
// refused by the caller.
Model instanceRepeatedNodes(
    Model model,
    const std::function<bool(const Node&)>& mayMerge = [](const Node&)
    { return true; });
} // namespace EACPModels
