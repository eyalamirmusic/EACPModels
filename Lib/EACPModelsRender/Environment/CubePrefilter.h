#pragma once

#include <EACPModels/Common.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

struct CubePrefilterSettings
{
    int size = 256;
    int levels = 6;
    int sampleCount = 128;

    // As EnvironmentSettings::useGpuMipGeneration, for the source's chain.
    bool useGpuMipGeneration = true;
};

// The GGX-prefiltered specular cube of any source cube: an environment map, or
// a room captured into one. Level m holds perceptual roughness m / maxLevel(),
// as a PbrEnvironment's specularCube and specularMaxLevel expect.
//
// The textures are made by the constructor and the programs on the first
// record(), and both are kept, so recording again makes no pipelines.
class CubePrefilter
{
public:
    explicit CubePrefilter(const CubePrefilterSettings& settings = {});
    CubePrefilter(CubePrefilter&&) noexcept;
    CubePrefilter& operator=(CubePrefilter&&) noexcept;
    ~CubePrefilter();

    // The cube to draw a source into: an RGBA16Float render target with a full
    // chain, of which the caller draws level 0 of every face.
    static GPU::TextureDescriptor sourceDescriptor(int size);

    // False without a device or when the specular cube could not be created.
    bool isValid() const;

    // Fills the source's levels below 0 from level 0, then draws every level of
    // the specular cube from them. Call it with no pass open, once level 0 is
    // drawn; the source must live until the frame has run. False, recording
    // nothing, when the source is not a cube sourceDescriptor describes.
    bool record(GPU::Frame& frame, const GPU::Texture& source);

    // The same a step at a time, for a view that draws meanwhile: recording
    // steps 0 to stepCount(source) - 1 in order, over as many frames as wanted,
    // is record(). A step recorded again draws the same again.
    int stepCount(const GPU::Texture& source) const;
    bool recordStep(GPU::Frame& frame, const GPU::Texture& source, int step);

    // Frees the second cube that builds the source's chain without GPU mip
    // generation, once the frame has run; a later record() makes it again.
    void releaseWorkingTextures();

    const GPU::Texture& specularCube() const;
    float maxLevel() const;

private:
    struct State;

    OwningPointer<State> state;
};
} // namespace EACPModels::Render
