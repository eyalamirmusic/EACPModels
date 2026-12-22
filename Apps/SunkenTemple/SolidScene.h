#pragma once

#include <EACPModels/Maths/Bounds.h>
#include <EACPModels/Model/Model.h>

#include <optional>

namespace SunkenTempleDemo
{
using namespace EACPModels;

struct Ray
{
    Vec3 pointAt(float distance) const { return origin + direction * distance; }

    Vec3 origin;
    // Unit length.
    Vec3 direction;
};

// The model's triangles where they stand at rest, to ask on the CPU what a
// pointer or a lens is aimed at.
class SolidScene
{
public:
    SolidScene() = default;
    explicit SolidScene(const Model& model);

    // How far along the ray the first triangle is, seen from either side;
    // empty when there is none within maxDistance.
    std::optional<float> firstHit(const Ray& ray, float maxDistance) const;

    int getNumTriangles() const { return triangles.size(); }

private:
    struct Triangle
    {
        Vec3 corner, edgeA, edgeB;
    };

    // A run of neighbouring triangles.
    struct Cluster
    {
        Bounds bounds;
        int first = 0;
        int count = 0;
    };

    static std::optional<float> hit(const Ray& ray, const Triangle& triangle);

    Vector<Triangle> triangles;
    Vector<Cluster> clusters;
};
} // namespace SunkenTempleDemo
