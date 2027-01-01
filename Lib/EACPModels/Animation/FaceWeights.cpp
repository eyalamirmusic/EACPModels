#include "FaceWeights.h"

#include "Morph.h"

#include <algorithm>

namespace EACPModels
{
namespace
{
constexpr auto faceShapeNames =
    Array<std::string_view, faceShapeCount> {"eyeBlinkLeft",
                                             "eyeBlinkRight",
                                             "eyeLookUpLeft",
                                             "eyeLookUpRight",
                                             "eyeLookDownLeft",
                                             "eyeLookDownRight",
                                             "eyeLookInLeft",
                                             "eyeLookInRight",
                                             "eyeLookOutLeft",
                                             "eyeLookOutRight",
                                             "eyeWideLeft",
                                             "eyeWideRight"};
} // namespace

const Array<FaceShape, faceShapeCount>& faceShapes()
{
    static const auto shapes = []
    {
        auto all = Array<FaceShape, faceShapeCount> {};

        for (int i = 0; i < faceShapeCount; ++i)
            all[i] = static_cast<FaceShape>(i);

        return all;
    }();

    return shapes;
}

std::string_view nameOf(FaceShape shape)
{
    return faceShapeNames[static_cast<int>(shape)];
}

Vector<std::string> morphTargetNames(const Mesh& mesh)
{
    auto names = Vector<std::string> {};
    auto* listed = mesh.extras.find("targetNames");

    if (listed == nullptr || !listed->isArray())
        return names;

    for (const auto& name: listed->asArray())
        names.add(name.isString() ? name.asString() : std::string {});

    return names;
}

FaceMorphs::FaceMorphs(const Model& model, int firstNode)
{
    for (int node = std::max(firstNode, 0); node < model.nodes.size(); ++node)
    {
        auto meshIndex = model.nodes[node].meshIndex;

        if (meshIndex < 0 || meshIndex >= model.meshes.size())
            continue;

        const auto& mesh = model.meshes[meshIndex];
        auto names = morphTargetNames(mesh);
        auto count = std::min(names.size(), morphTargetCount(mesh));

        for (int i = 0; i < count; ++i)
        {
            for (auto shape: faceShapes())
            {
                if (names[i] == nameOf(shape))
                    targets.add(Target {node, i, shape});
            }
        }
    }
}

bool FaceMorphs::empty() const
{
    return targets.empty();
}

void FaceMorphs::addTo(Pose& pose, const FaceWeights& face) const
{
    for (const auto& target: targets)
    {
        auto added = std::clamp(face.of(target.shape), 0.f, 1.f);

        if (added <= 0.f)
            continue;

        if (target.node >= pose.weights.size())
            pose.weights.resize(target.node + 1);

        auto& weights = pose.weights[target.node];

        if (target.index >= weights.size())
            weights.resize(target.index + 1, 0.f);

        auto& weight = weights[target.index];
        weight = std::max(weight, weight + added * (1.f - weight));
    }
}
} // namespace EACPModels
