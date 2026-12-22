#include "SceneBuilding.h"

#include "SceneTraversal.h"

#include <utility>

namespace EACPModels
{
Bounds sceneBounds(const Model& model)
{
    struct Visit
    {
        int index;
        Mat4 parent;
    };

    auto bounds = Bounds {};
    auto stack = Vector<Visit> {};

    if (model.defaultScene >= 0)
    {
        for (auto root: model.scenes[model.defaultScene].roots)
            stack.add(Visit {root, {}});
    }
    else
    {
        for (int i = 0; i < model.nodes.size(); ++i)
            if (model.nodes[i].parent < 0)
                stack.add(Visit {i, {}});

        if (model.nodes.empty())
            for (const auto& mesh: model.meshes)
                bounds.include(mesh.bounds);
    }

    while (!stack.empty())
    {
        auto [index, parent] = stack.back();
        stack.pop_back();
        const auto& node = model.nodes[index];
        const auto& t = node.local;
        auto world = parent * Mat4::fromTRS(t.translation, t.rotation, t.scale);

        if (node.meshIndex >= 0)
            for (const auto& instance: instanceMatrices(node))
                bounds.include(model.meshes[node.meshIndex].bounds.transformed(
                    world * instance));

        for (auto child: node.children)
            stack.add(Visit {child, world});
    }

    return bounds;
}

int addLightNode(Model& model, const Light& light, const TRS& placement)
{
    model.lights.add(light);

    auto node = Node {};
    node.local = placement;
    node.lightIndex = model.lights.size() - 1;
    model.nodes.add(node);
    return model.nodes.size() - 1;
}

int findNode(const Model& model, std::string_view name)
{
    for (int i = 0; i < model.nodes.size(); ++i)
        if (model.nodes[i].name == name)
            return i;

    return -1;
}

namespace
{
const Mesh* placedMesh(const Model& model, int nodeIndex, Span<const Mat4> worlds)
{
    if (nodeIndex < 0 || nodeIndex >= model.nodes.size()
        || nodeIndex >= static_cast<int>(worlds.size()))
        return nullptr;

    auto meshIndex = model.nodes[nodeIndex].meshIndex;

    if (meshIndex < 0 || meshIndex >= model.meshes.size())
        return nullptr;

    return &model.meshes[meshIndex];
}
} // namespace

std::optional<Vec3>
    meshCentre(const Model& model, int nodeIndex, Span<const Mat4> worlds)
{
    if (const auto* mesh = placedMesh(model, nodeIndex, worlds))
        return transformPoint(worlds[nodeIndex], mesh->bounds.centre());

    return std::nullopt;
}

Bounds meshBounds(const Model& model, int nodeIndex, Span<const Mat4> worlds)
{
    const auto* mesh = placedMesh(model, nodeIndex, worlds);

    if (mesh == nullptr)
        return {};

    const auto& world = worlds[nodeIndex];
    const auto& instances = model.nodes[nodeIndex].instances;

    if (instances.empty())
        return mesh->bounds.transformed(world);

    auto bounds = Bounds {};

    for (const auto& instance: instances)
        bounds.include(mesh->bounds.transformed(world
                                                * Mat4::fromTRS(instance.translation,
                                                                instance.rotation,
                                                                instance.scale)));

    return bounds;
}

Bounds meshBoundsWithPrefix(const Model& model,
                            std::string_view prefix,
                            Span<const Mat4> worlds)
{
    auto bounds = Bounds {};

    for (int i = 0; i < model.nodes.size(); ++i)
        if (model.nodes[i].name.starts_with(prefix))
            bounds.include(meshBounds(model, i, worlds));

    return bounds;
}

Model expandInstances(Model model)
{
    auto originalCount = model.nodes.size();

    for (int i = 0; i < originalCount; ++i)
    {
        if (model.nodes[i].instances.empty())
            continue;

        auto instances = model.nodes[i].instances;
        auto meshIndex = model.nodes[i].meshIndex;
        model.nodes[i].instances.clear();
        model.nodes[i].meshIndex = -1;

        for (const auto& instance: instances)
        {
            auto child = Node {};
            child.parent = i;
            child.local = instance;
            child.meshIndex = meshIndex;
            child.weights = model.nodes[i].weights;
            model.nodes[i].children.add(static_cast<int>(model.nodes.size()));
            model.nodes.add(std::move(child));
        }
    }

    return model;
}
} // namespace EACPModels
