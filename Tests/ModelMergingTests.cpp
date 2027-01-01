#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <string>
#include <utility>

using namespace nano;
using namespace EACPModels;
using eacp::Maths::nearlyEqual;

namespace
{
using Names = Vector<std::string>;

constexpr auto entriesPerList = 2;

Extras labelled(const std::string& label)
{
    return parseExtras("{\"label\": \"" + label + "\"}");
}

std::string labelOf(const Extras& extras)
{
    return extras.getString("label").value_or("none");
}

void addTextures(Model& model, const std::string& name, Wrap wrap)
{
    for (int i = 0; i < entriesPerList; ++i)
    {
        auto image = ImageData {};
        image.name = name + "Image" + std::to_string(i);
        image.width = 1;
        image.height = 1;
        image.rgba = {255, 255, 255, 255};
        model.images.add(image);

        auto sampler = Sampler {};
        sampler.wrapS = wrap;
        sampler.magFilter = i == 0 ? Filter::Nearest : Filter::Linear;
        model.samplers.add(sampler);

        model.textures.add(TextureRef {i, entriesPerList - 1 - i});
    }
}

Material materialWithEveryLayer()
{
    auto material = Material {};
    material.specular.emplace();
    material.clearcoat.emplace();
    material.transmission.emplace();
    material.volume.emplace();
    material.sheen.emplace();
    material.anisotropy.emplace();
    material.iridescence.emplace();
    material.diffuseTransmission.emplace();
    material.height.emplace();
    material.detail.emplace();
    return material;
}

Vector<TextureSlot*> everySlot(Material& material)
{
    return {&material.baseColourTexture,
            &material.metallicRoughnessTexture,
            &material.normalTexture,
            &material.occlusionTexture,
            &material.emissiveTexture,
            &material.specular->texture,
            &material.specular->colourTexture,
            &material.clearcoat->texture,
            &material.clearcoat->roughnessTexture,
            &material.clearcoat->normalTexture,
            &material.transmission->texture,
            &material.volume->thicknessTexture,
            &material.sheen->colourTexture,
            &material.sheen->roughnessTexture,
            &material.anisotropy->texture,
            &material.iridescence->texture,
            &material.iridescence->thicknessTexture,
            &material.diffuseTransmission->texture,
            &material.diffuseTransmission->colourTexture,
            &material.height->texture,
            &material.detail->normalTexture};
}

void addMaterialsAndMeshes(Model& model, const std::string& name)
{
    for (int i = 0; i < entriesPerList; ++i)
    {
        auto number = std::to_string(i);
        auto material = materialWithEveryLayer();
        material.name = name + "Material" + number;
        material.extras = labelled(material.name);

        auto slots = everySlot(material);

        for (int slot = 0; slot < slots.size(); ++slot)
            slots[slot]->textureIndex = (slot + i) % entriesPerList;

        model.materials.add(material);

        auto mesh = Mesh {};
        mesh.name = name + "Mesh" + number;
        mesh.extras = labelled(mesh.name);

        auto primitive = Primitive {};
        primitive.materialIndex = entriesPerList - 1 - i;
        mesh.primitives.add(primitive);
        mesh.primitives.add(Primitive {});
        model.meshes.add(mesh);
    }
}

void addNodes(Model& model, const std::string& name)
{
    for (const auto* role: {"Root", "Child", "Coarse"})
    {
        auto node = Node {};
        node.name = name + role;
        node.extras = labelled(node.name);
        model.nodes.add(node);
    }

    auto& root = model.nodes[0];
    root.children.add(1);
    root.lightIndex = 1;
    root.instances.add(TRS {});

    auto& child = model.nodes[1];
    child.parent = 0;
    child.meshIndex = 1;
    child.skinIndex = 1;
    child.cameraIndex = 1;

    model.nodes[2].meshIndex = 0;
}

void addThingsThatNameNodes(Model& model, const std::string& name)
{
    for (int i = 0; i < entriesPerList; ++i)
    {
        auto number = std::to_string(i);

        auto camera = Camera {};
        camera.name = name + "Camera" + number;
        model.cameras.add(camera);

        auto light = Light {};
        light.name = name + "Light" + number;
        model.lights.add(light);

        auto skin = Skin {};
        skin.name = name + "Skin" + number;
        skin.joints = {1, 0};
        skin.skeletonRoot = i;
        model.skins.add(skin);

        auto animation = Animation {};
        animation.name = name + "Clip" + number;
        animation.samplers.add(AnimationSampler {});
        animation.channels.add({0, i, AnimationPath::Translation});
        animation.channels.add({0, -1, AnimationPath::Scale});
        model.animations.add(animation);
    }

    auto chain = LevelOfDetailChain {};
    chain.nodeIndex = 1;
    chain.levels.add(DetailLevel {.nodeIndex = 1, .meshIndex = 1});
    chain.levels.add(DetailLevel {.nodeIndex = 2, .meshIndex = 0});
    model.levelOfDetailChains.add(chain);

    auto volume = CollisionVolume {};
    volume.name = name + "Volume";
    volume.nodeIndex = 1;
    model.collisionVolumes.add(volume);
}

Model modelWithEverything(const std::string& name, Wrap wrap)
{
    auto model = Model {};
    addTextures(model, name, wrap);
    addMaterialsAndMeshes(model, name);
    addNodes(model, name);
    addThingsThatNameNodes(model, name);

    auto unused = Scene {};
    unused.name = name + "OtherScene";
    unused.roots.add(2);
    model.scenes.add(unused);

    auto drawn = Scene {};
    drawn.name = name + "Scene";
    drawn.roots.add(0);
    drawn.extras = labelled(drawn.name);
    model.scenes.add(drawn);
    model.defaultScene = 1;

    model.warnings.add(name + "Warning");
    model.extras = labelled(name);
    return model;
}

Model firstModel()
{
    return modelWithEverything("First", Wrap::Repeat);
}

Model secondModel()
{
    return modelWithEverything("Second", Wrap::ClampToEdge);
}

template <typename T>
std::string nameAt(const Vector<T>& list, int index)
{
    if (index < 0)
        return "none";

    return index < list.size() ? list[index].name : "out of range";
}

std::string nameOfTexture(const Model& model, int index)
{
    if (index < 0 || index >= model.textures.size())
        return "none";

    const auto& texture = model.textures[index];
    const auto& sampler = model.samplers[texture.samplerIndex];
    return nameAt(model.images, texture.imageIndex) + "/"
           + std::to_string(static_cast<int>(sampler.wrapS)) + "/"
           + std::to_string(static_cast<int>(sampler.magFilter));
}

std::string namesOfNodes(const Model& model, const Vector<int>& indices)
{
    auto names = std::string {};

    for (auto index: indices)
        names += nameAt(model.nodes, index) + " ";

    return names;
}

void nameNodeReferences(const Model& model, Names& references)
{
    for (const auto& node: model.nodes)
        references.add(node.name + " " + labelOf(node.extras) + ": "
                       + nameAt(model.nodes, node.parent) + ", "
                       + namesOfNodes(model, node.children) + ", "
                       + nameAt(model.meshes, node.meshIndex) + ", "
                       + nameAt(model.skins, node.skinIndex) + ", "
                       + nameAt(model.cameras, node.cameraIndex) + ", "
                       + nameAt(model.lights, node.lightIndex) + ", "
                       + std::to_string(node.instances.size()));
}

struct NamedReferences
{
    bool operator==(const NamedReferences&) const = default;

    Names nodes, materials, meshes, skins, animations, detailLevels, volumes;
};

void nameSurfaceReferences(Model& model, NamedReferences& references)
{
    for (auto& material: model.materials)
        for (const auto* slot: everySlot(material))
            references.materials.add(material.name + " " + labelOf(material.extras)
                                     + ": "
                                     + nameOfTexture(model, slot->textureIndex));

    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
            references.meshes.add(
                mesh.name + " " + labelOf(mesh.extras) + ": "
                + nameAt(model.materials, primitive.materialIndex));
}

void nameRigReferences(const Model& model, NamedReferences& references)
{
    for (const auto& skin: model.skins)
        references.skins.add(skin.name + ": " + namesOfNodes(model, skin.joints)
                             + ", " + nameAt(model.nodes, skin.skeletonRoot));

    for (const auto& animation: model.animations)
        for (const auto& channel: animation.channels)
            references.animations.add(animation.name + ": "
                                      + std::to_string(channel.samplerIndex) + ", "
                                      + nameAt(model.nodes, channel.nodeIndex));

    for (const auto& chain: model.levelOfDetailChains)
        for (const auto& level: chain.levels)
            references.detailLevels.add(nameAt(model.nodes, chain.nodeIndex) + ": "
                                        + nameAt(model.nodes, level.nodeIndex) + ", "
                                        + nameAt(model.meshes, level.meshIndex));

    for (const auto& volume: model.collisionVolumes)
        references.volumes.add(volume.name + ": "
                               + nameAt(model.nodes, volume.nodeIndex));
}

NamedReferences namedReferences(Model model)
{
    auto references = NamedReferences {};
    nameNodeReferences(model, references.nodes);
    nameSurfaceReferences(model, references);
    nameRigReferences(model, references);
    return references;
}

NamedReferences joined(NamedReferences first, const NamedReferences& second)
{
    first.nodes.addFrom(second.nodes);
    first.materials.addFrom(second.materials);
    first.meshes.addFrom(second.meshes);
    first.skins.addFrom(second.skins);
    first.animations.addFrom(second.animations);
    first.detailLevels.addFrom(second.detailLevels);
    first.volumes.addFrom(second.volumes);
    return first;
}

bool sameMatrix(const Mat4& a, const Mat4& b)
{
    for (int column = 0; column < 4; ++column)
    {
        auto left = a.column(column);
        auto right = b.column(column);

        if (!nearlyEqual(left.x, right.x, 1e-5f)
            || !nearlyEqual(left.y, right.y, 1e-5f)
            || !nearlyEqual(left.z, right.z, 1e-5f)
            || !nearlyEqual(left.w, right.w, 1e-5f))
            return false;
    }

    return true;
}

bool sameMatrices(const Vector<Mat4>& a, const Vector<Mat4>& b)
{
    if (a.size() != b.size())
        return false;

    for (int i = 0; i < a.size(); ++i)
        if (!sameMatrix(a[i], b[i]))
            return false;

    return true;
}

Vector<Mat4> worldsInClip(const Model& model, int clip)
{
    return worldMatrices(model, animatedPose(model, model.animations[clip], 0.8f));
}
} // namespace

auto tMergeCounts = test("ModelMerging/listsHoldBothModelsEntries") = []
{
    auto model = firstModel();
    auto start = appendModel(model, secondModel());

    check(model.meshes.size() == 4 && start.meshes == 2);
    check(model.materials.size() == 4 && start.materials == 2);
    check(model.textures.size() == 4 && start.textures == 2);
    check(model.images.size() == 4 && start.images == 2);
    check(model.samplers.size() == 4 && start.samplers == 2);
    check(model.nodes.size() == 6 && start.nodes == 3);
    check(model.skins.size() == 4 && start.skins == 2);
    check(model.animations.size() == 4 && start.animations == 2);
    check(model.cameras.size() == 4 && start.cameras == 2);
    check(model.lights.size() == 4 && start.lights == 2);
    check(model.levelOfDetailChains.size() == 2 && start.levelOfDetailChains == 1);
    check(model.collisionVolumes.size() == 2 && start.collisionVolumes == 1);
    check(model.warnings == Names {"FirstWarning", "SecondWarning"});
};

auto tMergeReferences = test("ModelMerging/referencesReachTheSameNamedThings") = []
{
    auto expected =
        joined(namedReferences(firstModel()), namedReferences(secondModel()));

    auto model = firstModel();
    appendModel(model, secondModel());
    auto merged = namedReferences(model);

    check(merged.nodes == expected.nodes);
    check(merged.materials == expected.materials);
    check(merged.meshes == expected.meshes);
    check(merged.skins == expected.skins);
    check(merged.animations == expected.animations);
    check(merged.detailLevels == expected.detailLevels);
    check(merged.volumes == expected.volumes);
};

auto tMergeThree = test("ModelMerging/aThirdModelLandsAfterTheSecond") = []
{
    auto third = modelWithEverything("Third", Wrap::MirroredRepeat);
    auto expected =
        joined(joined(namedReferences(firstModel()), namedReferences(secondModel())),
               namedReferences(third));

    auto model = firstModel();
    appendModel(model, secondModel());
    appendModel(model, third);

    check(namedReferences(model) == expected);
};

auto tMergeScenes = test("ModelMerging/drawnScenesJoinAndOthersStay") = []
{
    auto model = firstModel();
    appendModel(model, secondModel());

    check(model.scenes.size() == 3);
    check(nameAt(model.scenes, model.defaultScene) == "FirstScene");
    check(namesOfNodes(model, sceneRoots(model)) == "FirstRoot SecondRoot ");
    check(namesOfNodes(model, model.scenes[0].roots) == "FirstCoarse ");
    check(model.scenes[2].name == "SecondOtherScene");
    check(namesOfNodes(model, model.scenes[2].roots) == "SecondCoarse ");
};

auto tMergeExtras = test("ModelMerging/firstModelsExtrasWinAndNewKeysAreAdded") = []
{
    auto model = firstModel();
    auto added = secondModel();
    added.extras = parseExtras(R"({"label": "Second", "season": 3})");
    added.scenes[1].extras = parseExtras(R"({"label": "Second", "laps": 5})");
    appendModel(model, added);

    const auto& sceneExtras = model.scenes[model.defaultScene].extras;
    check(labelOf(model.extras) == "First");
    check(model.extras.getNumber("season") == 3.0);
    check(labelOf(sceneExtras) == "FirstScene");
    check(sceneExtras.getNumber("laps") == 5.0);
};

auto tMergeWithoutScenes = test("ModelMerging/modelsWithoutScenesKeepDrawing") = []
{
    auto withoutScenes = [](Model model)
    {
        model.scenes.clear();
        model.defaultScene = -1;
        return model;
    };

    auto wanted = std::string {"FirstRoot FirstCoarse SecondRoot "};
    auto model = withoutScenes(firstModel());
    appendModel(model, secondModel());
    check(namesOfNodes(model, sceneRoots(model)) == wanted);

    model = firstModel();
    appendModel(model, withoutScenes(secondModel()));
    check(namesOfNodes(model, sceneRoots(model))
          == "FirstRoot SecondRoot SecondCoarse ");

    model = withoutScenes(firstModel());
    appendModel(model, withoutScenes(secondModel()));
    check(model.scenes.empty());
    check(namesOfNodes(model, sceneRoots(model)) == wanted + "SecondCoarse ");
};

auto tMergeAnimations = test("ModelMerging/clipsAndSkinsMoveTheirOwnNodes") = []
{
    auto strip = makeSkinnedStrip();
    auto stripWorlds = worldsInClip(strip, 1);
    auto model = firstModel();
    auto restBefore = worldMatrices(model);
    auto start = appendModel(model, strip);

    auto worlds = worldsInClip(model, start.animations + 1);
    auto firstWorlds = Vector<Mat4> {};
    auto addedWorlds = Vector<Mat4> {};

    for (int i = 0; i < worlds.size(); ++i)
        (i < start.nodes ? firstWorlds : addedWorlds).add(worlds[i]);

    check(sameMatrices(firstWorlds, restBefore));
    check(sameMatrices(addedWorlds, stripWorlds));
    check(!sameMatrices(addedWorlds, worldMatrices(strip)));
    check(sameMatrices(jointMatrices(model, start.skins, worlds, start.nodes),
                       jointMatrices(strip, 0, stripWorlds, 0)));
};

auto tMergeBounds = test("ModelMerging/boundsCoverBothModels") = []
{
    auto model = Model {};
    model.bounds.include(Vec3 {-1.f, 0.f, 0.f});
    auto added = Model {};
    added.bounds.include(Vec3 {4.f, 2.f, 0.f});
    appendModel(model, added);

    check(model.bounds.minimum.x == -1.f);
    check(model.bounds.maximum.x == 4.f);
};

auto tMergeEmpty = test("ModelMerging/anEmptyModelChangesNothing") = []
{
    auto original = secondModel();
    original.bounds.include(Vec3 {1.f, 2.f, 3.f});

    auto isOriginal = [&](const Model& model)
    {
        return namedReferences(model) == namedReferences(original)
               && model.bounds == original.bounds
               && model.scenes.size() == original.scenes.size()
               && model.defaultScene == original.defaultScene
               && nameAt(model.scenes, 1) == "SecondScene"
               && model.scenes[0].roots == original.scenes[0].roots
               && model.scenes[1].roots == original.scenes[1].roots
               && model.warnings == original.warnings
               && model.extras.json == original.extras.json;
    };

    auto intoEmpty = Model {};
    auto start = appendModel(intoEmpty, original);
    check(start.nodes == 0 && start.images == 0);
    check(isOriginal(intoEmpty));

    auto withEmpty = original;
    appendModel(withEmpty, Model {});
    check(isOriginal(withEmpty));
};

auto tMergeMoves = test("ModelMerging/imagesOfAMovedModelAreNotCopied") = []
{
    auto model = firstModel();
    auto added = secondModel();
    const auto* pixels = &added.images[1].rgba[0];
    auto start = appendModel(model, std::move(added));

    check(&model.images[start.images + 1].rgba[0] == pixels);
};
