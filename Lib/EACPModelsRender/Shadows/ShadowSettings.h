#pragma once

namespace EACPModels::Render
{
// Shadow maps for the lights that cast them (PunctualLight::castsShadows, as
// many as assignShadowSlots fits). Off by default, which leaves the lighting
// exactly as it is without them.
struct ShadowSettings
{
    bool enabled = false;

    // Directional cascades (1 to 4) and the size of each cascade's map.
    int cascadeCount = 4;
    int directionalMapSize = 2048;
    int spotMapSize = 1024;
    int pointMapSize = 512;

    // How far from the eye the cascades reach; 0 fits them to the scene.
    float maxDistance = 0.f;

    // 1 splits the cascades logarithmically, 0 evenly.
    float splitBlend = 0.75f;

    // The casters' polygon offset (RenderPipelineDescriptor::depthBias).
    float depthBiasConstant = 2.f;
    float depthBiasSlope = 2.5f;

    // How far a receiver is pushed along its normal before the lookup, and
    // the spacing of the 3x3 filter, both in shadow-map texels.
    float normalOffset = 1.5f;
    float filterStep = 1.f;

    // Leaves out of each map the casters outside its volume: a cascade's box
    // up to the light's side of the scene, a spot light's pyramid and each
    // face of a point light's to its range. Casters the wind sways are tested
    // with room for how far it moves them. Skinned and morphed casters are
    // always drawn.
    bool cullCasters = true;

    // With cullCasters, the cascades also leave out casters whose bounding
    // sphere is narrower than this many of the cascade's texels; 0 keeps all.
    float minCasterTexels = 1.f;

    // With cullCasters, the cascades draw each caster at the coarsest of its
    // model's levels of detail (UploadSettings::coarserDetailShares) that
    // strays from the finest by no more than this many of the cascade's
    // texels; 0 draws the finest.
    float detailTexelError = 1.f;

    // Keeps a map from the frame before when its light, every caster in its
    // volume and these settings are as they were. A skinned or morphed caster
    // has its maps drawn whenever its pose changes, and one swaying in the wind
    // whenever the wind moves it.
    bool reuseMaps = true;

    // Draws the third and fourth cascades only every so many frames, by
    // turns, while the camera stays inside what they covered (they are fitted
    // 5% wider to leave it room, so their texels are that much larger) and the
    // sun turns by no more than half a degree a frame.
    // Moving casters' shadows in them then lag by up to that many frames less
    // one. 1 draws them whenever they change; needs reuseMaps.
    int farCascadeInterval = 1;

    // How much wider than its slice each cascade is fitted, as a share of the
    // slice's radius, so that a moving camera keeps the cascade until the slice
    // leaves it. The texels grow by the same share: 0.2 makes them 20% wider,
    // as a map of 1707 texels rather than 2048 would. Above 0 it takes the
    // place of farCascadeInterval's 5%. 0 fits the cascades to every move of
    // the camera; needs reuseMaps.
    float cascadeMargin = 0.f;

    // How many frames the shadows of what sways in the wind stand still between
    // moves, in every map at once, while the plants themselves sway every
    // frame. 1 moves them together; needs reuseMaps.
    int windInterval = 1;

    // How many of the point light's six faces a frame may draw, by turns, the
    // others held as they were drawn while the light keeps its range and
    // moves by no more than a flame shakes. 6 draws them whenever they
    // change; needs reuseMaps.
    int pointFacesPerFrame = 6;

    bool operator==(const ShadowSettings&) const = default;
};
} // namespace EACPModels::Render
