#pragma once

#include "Pose.h"

#include <string>
#include <string_view>

namespace EACPModels
{
// The shapes of a face that looks around, named as ARKit names them. Left is the
// character's own left, and In is toward the nose.
enum class FaceShape
{
    EyeBlinkLeft,
    EyeBlinkRight,
    EyeLookUpLeft,
    EyeLookUpRight,
    EyeLookDownLeft,
    EyeLookDownRight,
    EyeLookInLeft,
    EyeLookInRight,
    EyeLookOutLeft,
    EyeLookOutRight,
    EyeWideLeft,
    EyeWideRight
};

inline constexpr auto faceShapeCount = 12;

const Array<FaceShape, faceShapeCount>& faceShapes();

// "eyeBlinkLeft", "eyeLookInRight".
std::string_view nameOf(FaceShape shape);

// How much of each shape the face shows, from 0 to 1.
struct FaceWeights
{
    float& of(FaceShape shape) { return weights[static_cast<int>(shape)]; }
    float of(FaceShape shape) const { return weights[static_cast<int>(shape)]; }

    Array<float, faceShapeCount> weights {};
};

// The names in the targetNames of the mesh's extras, which Blender writes; empty
// if there are none.
Vector<std::string> morphTargetNames(const Mesh& mesh);

// The model's morph targets that carry the names of faceShapes(), on every mesh
// from firstNode on. A model without any is left as it is.
class FaceMorphs
{
public:
    explicit FaceMorphs(const Model& model, int firstNode = 0);

    bool empty() const;

    // Adds to the weights that the pose has, up to 1, so an animated blink stays
    // whole.
    void addTo(Pose& pose, const FaceWeights& face) const;

private:
    struct Target
    {
        int node = -1;
        int index = -1;
        FaceShape shape = FaceShape::EyeBlinkLeft;
    };

    Vector<Target> targets;
};
} // namespace EACPModels
