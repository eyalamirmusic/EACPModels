#pragma once

#include "../Program/ComposedProgram.h"

// The small waves wind raises, as slopes to add to the ripples' (they move no
// vertices): octaves of sharp-crested waves about the wind's direction, each
// running at its own speed on deep water and pushing the shorter ones along.
// An octave too short for the pixel it lands in fades out and widens the
// surface's roughness instead, so distant water neither shimmers nor turns
// into a mirror.
namespace EACPModels::Blocks
{
struct WindWaves
{
    // How steep the waves are: roughly their root-mean-square slope. 0 for
    // still air; 0.02 is a sheltered pool, 0.1 a breezy lake.
    float strength = 0.045f;

    // The longest wave's length in world units.
    float longestWave = 0.9f;

    // World (x, z) the wind blows toward.
    Vec2 direction {0.8f, 0.6f};
};

inline constexpr int windWaveOctaves = 9;

struct WindWaveSample final
{
    // The height's change per world unit along x and z.
    GPU::Float2 slope;
    // The variance of the slopes too fine to draw.
    GPU::Float lostVariance;
};

struct WindWaveUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksWindWaves", waves);
        visitor("blocksWindHeading", heading);
    }

    void set(const WindWaves& wind, float timeSeconds);

    // The waves at world (x, z), whose change to the next pixel along x and y
    // is across and down.
    WindWaveSample sampleAt(const GPU::Float2& position,
                            const GPU::Float2& across,
                            const GPU::Float2& down) const;

    // x: strength, y: the longest wave's wave number, z: the time in seconds.
    GPU::Uniform<GPU::Float4> waves;
    // The unit direction in xy.
    GPU::Uniform<GPU::Float4> heading;
};

// The perceptual roughness of a surface whose normals also vary by
// slopeVariance within the pixel.
GPU::Float roughnessWithSlopes(const GPU::Float& perceptualRoughness,
                               const GPU::Float& slopeVariance);
} // namespace EACPModels::Blocks
