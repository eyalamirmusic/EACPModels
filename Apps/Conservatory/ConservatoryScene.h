#pragma once

#include "ConservatoryLook.h"

#include <string>

namespace ConservatoryDemo
{
// The palm house the app carries inside itself, which blender_export_assets
// generates from Assets/src and embeds: Assets/Conservatory.glb, or
// ConservatoryLight.glb for the web and phones (CONSERVATORY_LIGHT_ASSET).
std::string conservatoryAsset();
ImportResult importConservatory();

// Where a free camera may go: the nave between its columns, up into the
// vault. Empty for a scene without them.
Bounds naveRoom(const Model& model, Span<const Mat4> worlds);

// Fireflies over the planter beds and round the pool, dust motes under the
// glass vault and the fountain's mist, each in a box found from the nodes it
// belongs to; a scene without a node goes without its particles.
Vector<Blocks::ParticleField> conservatoryParticles(const Model& model,
                                                    Span<const Mat4> worlds,
                                                    DeviceQuality quality);

// Fits the water to the pool's WaterSurface, with drops falling round the rim
// of the fountain's lower bowl, and to the materials Water and FountainWater;
// turned off in a scene without them.
void placeWater(RenderOptions& options, const Model& model, Span<const Mat4> worlds);

// The camera tour, a closed flight lasting four turns of the file's clip:
// from the file's own view down the nave to the laid cafe table, low over the
// koi, the potting bench in its alcove, orchids, the sundial and the
// birdcage, up to a lantern and the gallery's scrollwork, and back under the
// vault. Its stops are the views it lingers at; the path passes through more
// points on its way between them.
class Tour
{
public:
    // The first stop is the file's camera, when it has one.
    void reset(const Model& model, Span<const Mat4> worlds);

    float duration() const;
    int stopCount() const;
    float secondsAt(int stop) const;
    const std::string& nameAt(float seconds) const;

    // Focused on its subjects as worlds has them swaying.
    CameraStop at(float seconds, const Model& model, Span<const Mat4> worlds);

private:
    struct Stop
    {
        std::string name;
        float seconds = 0.f;
    };

    CameraPath path;
    Vector<Stop> stops;
    Vector<int> subjects;
    Vector<Vec3> focusOffsets;
};
} // namespace ConservatoryDemo
