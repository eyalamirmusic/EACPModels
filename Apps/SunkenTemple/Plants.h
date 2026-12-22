#pragma once

#include "TempleLook.h"

#include <initializer_list>
#include <string_view>

namespace SunkenTempleDemo
{
// The model with a draw call for each kind of plant and stone in place of one
// for each of its thousands of nodes. What floats keeps nodes of its own.
Model gatherRepeats(Model model);

// What the plants alone are made of.
inline constexpr auto plantMaterials =
    std::initializer_list<std::string_view> {"Foliage", "Bark", "PlantGlow"};

// Lets the wind move the plants, once the model is uploaded.
void letPlantsSway(GpuModel& gpuModel, const Model& model);

// The one wind of the courtyard: the rain, the mist and the leaves blow with
// it too.
Blocks::Wind windFor(const TempleMoment& moment);

// The lily pads and lotus flowers, riding the pool. The ripples live on the
// GPU, so these follow a likeness of them kept here: the wind's waves, the
// rain's patter, the waterfall's rings and those of the latest touches.
class FloatingPlants
{
public:
    FloatingPlants() = default;
    FloatingPlants(const Model& model, const Vec2& waterfallLanding);

    // A drop, or a step of a stroke, of this radius and depth in metres.
    void disturb(const Vec2& position, float radius, float depth);

    void update(const TempleMoment& moment, float seconds);

    // Every node of the model where it stands now.
    Span<const Mat4> getNodeMatrices() const;

private:
    struct Floater
    {
        int node = -1;
        Mat4 rest;
        Vec2 centre;
        float radius = 0.f;
        float phase = 0.f;
        // A flower stands on a pad's worth of root and leans less.
        float leaning = 1.f;
    };

    struct Ring
    {
        Vec2 centre;
        float radius = 0.f;
        float depth = 0.f;
        float age = 0.f;
    };

    float ringHeightAt(const Vec2& point) const;
    float heightAt(const Vec2& point, const TempleMoment& moment) const;
    Mat4 placed(const Floater& floater, const TempleMoment& moment) const;

    Vector<Mat4> nodes;
    Vector<Floater> floaters;
    Vector<Ring> rings;
    Vec2 waterfall;
    float time = 0.f;
};
} // namespace SunkenTempleDemo
