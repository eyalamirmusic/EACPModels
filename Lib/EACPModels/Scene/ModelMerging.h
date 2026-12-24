#pragma once

#include "../Model/Model.h"

namespace EACPModels
{
// Where each of an appended model's lists starts in the model it joined: its
// node 3 is node nodes + 3 there.
struct AppendedIndices
{
    int meshes = 0;
    int materials = 0;
    int textures = 0;
    int images = 0;
    int samplers = 0;
    int nodes = 0;
    int skins = 0;
    int animations = 0;
    int cameras = 0;
    int lights = 0;
    int levelOfDetailChains = 0;
    int collisionVolumes = 0;
};

// Adds everything in `added` to the end of model's lists, pointing its indices
// at where things land, so the two draw as one model. Indices into model stay
// as they were. Pass std::move(added) to hand over images and vertices without
// a copy.
//
// The scene `added` draws joins the scene model draws, which keeps its name;
// other scenes are added as they are. Names are not made unique, so findNode
// finds model's node before an added one of the same name. Where both models,
// or both drawn scenes, have extras with one key, model's value stays.
AppendedIndices appendModel(Model& model, Model added);
} // namespace EACPModels
