#include "ModelMerging.h"

#include "SceneTraversal.h"

#include <utility>

namespace EACPModels
{
namespace
{
void shift(int& index, int offset)
{
    if (index >= 0)
        index += offset;
}

void shift(Vector<int>& indices, int offset)
{
    for (auto& index: indices)
        shift(index, offset);
}

template <typename T>
void moveOnto(Vector<T>& destination, Vector<T>& source)
{
    destination.reserveAtLeast(destination.size() + source.size());

    for (auto& element: source)
        destination.add(std::move(element));
}

template <typename Visitor>
void visitTextureSlots(Material& material, Visitor&& visit)
{
    visit(material.baseColourTexture);
    visit(material.metallicRoughnessTexture);
    visit(material.normalTexture);
    visit(material.occlusionTexture);
    visit(material.emissiveTexture);

    if (auto& specular = material.specular)
    {
        visit(specular->texture);
        visit(specular->colourTexture);
    }

    if (auto& clearcoat = material.clearcoat)
    {
        visit(clearcoat->texture);
        visit(clearcoat->roughnessTexture);
        visit(clearcoat->normalTexture);
    }

    if (auto& transmission = material.transmission)
        visit(transmission->texture);

    if (auto& volume = material.volume)
        visit(volume->thicknessTexture);

    if (auto& sheen = material.sheen)
    {
        visit(sheen->colourTexture);
        visit(sheen->roughnessTexture);
    }

    if (auto& anisotropy = material.anisotropy)
        visit(anisotropy->texture);

    if (auto& iridescence = material.iridescence)
    {
        visit(iridescence->texture);
        visit(iridescence->thicknessTexture);
    }

    if (auto& diffuseTransmission = material.diffuseTransmission)
    {
        visit(diffuseTransmission->texture);
        visit(diffuseTransmission->colourTexture);
    }

    if (auto& height = material.height)
        visit(height->texture);

    if (auto& detail = material.detail)
        visit(detail->normalTexture);
}

AppendedIndices endOf(const Model& model)
{
    return {.meshes = model.meshes.size(),
            .materials = model.materials.size(),
            .textures = model.textures.size(),
            .images = model.images.size(),
            .samplers = model.samplers.size(),
            .nodes = model.nodes.size(),
            .skins = model.skins.size(),
            .animations = model.animations.size(),
            .cameras = model.cameras.size(),
            .lights = model.lights.size(),
            .levelOfDetailChains = model.levelOfDetailChains.size(),
            .collisionVolumes = model.collisionVolumes.size()};
}

void shiftResources(Model& model, const AppendedIndices& start)
{
    for (auto& texture: model.textures)
    {
        shift(texture.imageIndex, start.images);
        shift(texture.samplerIndex, start.samplers);
    }

    for (auto& material: model.materials)
        visitTextureSlots(material,
                          [&](TextureSlot& slot)
                          { shift(slot.textureIndex, start.textures); });

    for (auto& mesh: model.meshes)
        for (auto& primitive: mesh.primitives)
            shift(primitive.materialIndex, start.materials);
}

void shiftNodes(Model& model, const AppendedIndices& start)
{
    for (auto& node: model.nodes)
    {
        shift(node.parent, start.nodes);
        shift(node.children, start.nodes);
        shift(node.meshIndex, start.meshes);
        shift(node.skinIndex, start.skins);
        shift(node.cameraIndex, start.cameras);
        shift(node.lightIndex, start.lights);
    }
}

void shiftNodeReferences(Model& model, const AppendedIndices& start)
{
    for (auto& skin: model.skins)
    {
        shift(skin.joints, start.nodes);
        shift(skin.skeletonRoot, start.nodes);
    }

    for (auto& animation: model.animations)
        for (auto& channel: animation.channels)
            shift(channel.nodeIndex, start.nodes);

    for (auto& chain: model.levelOfDetailChains)
    {
        shift(chain.nodeIndex, start.nodes);

        for (auto& level: chain.levels)
        {
            shift(level.nodeIndex, start.nodes);
            shift(level.meshIndex, start.meshes);
        }
    }

    for (auto& volume: model.collisionVolumes)
        shift(volume.nodeIndex, start.nodes);
}

void addMissingExtras(Extras& extras, Extras& added)
{
    if (extras.empty())
        extras = std::move(added);
    else if (extras.json.isObject() && added.json.isObject())
        extras.json.asObject().merge(added.json.asObject());
}

bool hasNothingToDraw(const Model& model)
{
    return model.nodes.empty() && model.scenes.empty();
}

int drawnScene(const Model& model)
{
    auto isValid =
        model.defaultScene >= 0 && model.defaultScene < model.scenes.size();
    return isValid ? model.defaultScene : 0;
}

void giveDrawnNodesAScene(Model& model)
{
    if (!model.scenes.empty())
        return;

    auto scene = Scene {};
    scene.roots = sceneRoots(model);
    model.scenes.add(std::move(scene));
}

// Shifts and moves added's scenes. Runs before its nodes are shifted and
// moved, while both models still say what they draw.
void mergeScenes(Model& model, Model& added, int firstAddedNode)
{
    if (hasNothingToDraw(added))
        return;

    if (hasNothingToDraw(model))
    {
        model.scenes = std::move(added.scenes);
        model.defaultScene = added.defaultScene;

        for (auto& scene: model.scenes)
            shift(scene.roots, firstAddedNode);

        return;
    }

    if (model.scenes.empty() && added.scenes.empty())
        return;

    giveDrawnNodesAScene(model);
    giveDrawnNodesAScene(added);

    model.defaultScene = drawnScene(model);
    auto addedDrawn = drawnScene(added);

    for (int i = 0; i < added.scenes.size(); ++i)
    {
        auto& scene = added.scenes[i];
        shift(scene.roots, firstAddedNode);

        if (i != addedDrawn)
        {
            model.scenes.add(std::move(scene));
            continue;
        }

        auto& joined = model.scenes[model.defaultScene];
        moveOnto(joined.roots, scene.roots);
        addMissingExtras(joined.extras, scene.extras);
    }
}
} // namespace

AppendedIndices appendModel(Model& model, Model added)
{
    auto start = endOf(model);

    mergeScenes(model, added, start.nodes);
    shiftResources(added, start);
    shiftNodes(added, start);
    shiftNodeReferences(added, start);

    moveOnto(model.meshes, added.meshes);
    moveOnto(model.materials, added.materials);
    moveOnto(model.textures, added.textures);
    moveOnto(model.images, added.images);
    moveOnto(model.samplers, added.samplers);
    moveOnto(model.nodes, added.nodes);
    moveOnto(model.skins, added.skins);
    moveOnto(model.animations, added.animations);
    moveOnto(model.cameras, added.cameras);
    moveOnto(model.lights, added.lights);
    moveOnto(model.levelOfDetailChains, added.levelOfDetailChains);
    moveOnto(model.collisionVolumes, added.collisionVolumes);
    moveOnto(model.warnings, added.warnings);

    model.bounds.include(added.bounds);
    addMissingExtras(model.extras, added.extras);

    return start;
}
} // namespace EACPModels
