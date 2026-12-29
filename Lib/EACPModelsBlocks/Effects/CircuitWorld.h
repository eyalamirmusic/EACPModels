#pragma once

#include "SceneEffect.h"

namespace EACPModels::Blocks
{
struct CircuitWorldProgram;

// A capsule whose contours and creases have a colour of their own, to tell
// someone in it from the rest. It fades out towards its radius, and where
// several meet, the one a surface is deepest in has the most say.
struct CircuitTint
{
    Vec3 from {};
    Vec3 to {};
    float radius = 0.5f;
    Vec3 colour {1.f, 1.f, 1.f};
    // Of the light contours have elsewhere.
    float brightness = 1.f;
};

// Colours are linear; distances are in the scene's units, taken for metres.
struct CircuitWorldSettings
{
    static constexpr auto maxTints = 8;

    // The radius from which the wipe covers all that is seen from an eye, the
    // sky included.
    float coveringRadius(const Vec3& eye) const;

    // How far the pulses have come at timeSeconds, in whole pulses: the same
    // at the start and the end of a period.
    float pulseTurns() const;

    Vec3 lineColour {1.f, 0.42f, 0.06f};
    Vec3 accentColour {0.46f, 0.14f, 1.f};
    Vec3 baseColour {0.006f, 0.005f, 0.02f};

    // The radiance of a contour; over 1, bloom picks it up.
    float intensity = 6.f;

    // Of contours, in pixels of a picture 1080 high. They dim where many crowd
    // together, and steps of a few centimetres have none.
    float lineWidth = 2.f;

    // The spacing of the finest traces.
    float traceScale = 0.25f;

    // Creases and traces are gone at about twice this distance; contours keep
    // a third of their light.
    float fadeDistance = 30.f;

    // Contours have all their light within the radius and are dim from three
    // times as far; a radius of 0 leaves them alike everywhere.
    Vec3 focusCentre;
    float focusRadius = 0.f;

    // What lies lower than this has no contours: a road's rails and puddles,
    // whose edges break into dashes where they are seen at a grazing angle.
    float contourFloor = -1000.f;

    // The first maxTints are used.
    Vector<CircuitTint> tints;

    // How much of the scene's light and shape the dark surfaces keep.
    float surfaceShading = 1.f;

    // The circuit world shows inside the sphere, or outside it when inverted.
    Vec3 wipeCentre;
    float wipeRadius = 0.f;
    float wipeFrontWidth = 0.6f;
    float wipeFrontBrightness = 1.f;
    bool wipeInverted = false;

    // Sky, and anything further off, is wiped as if it stood at this distance
    // from the eye.
    float skyDistance = 200.f;

    // Pulses run along the traces as a function of the time alone, and repeat
    // over the period, each place passed by pulsesPerPeriod of them. They
    // stand still without a period.
    float timeSeconds = 0.f;
    float pulsePeriod = 6.f;
    int pulsesPerPeriod = 3;
    float pulseBrightness = 5.f;
};

// The scene redrawn as etched circuitry: dark surfaces, bright contours where
// the depth breaks or bends, and traces laid over the surfaces in world space.
// A sphere growing from a point reveals it.
class CircuitWorld final : public SceneEffect
{
public:
    explicit CircuitWorld(const CircuitWorldSettings& settingsToUse = {});
    ~CircuitWorld() override;

    bool prepare(const GPU::RenderPipelineDescriptor& pipeline) override;
    void draw(GPU::RenderPass& pass, const SceneEffectView& view) override;

    int getNumPipelines() const { return program.getNumPipelines(); }

    CircuitWorldSettings settings;

private:
    PipelinePrograms<CircuitWorldProgram> program;
};
} // namespace EACPModels::Blocks
