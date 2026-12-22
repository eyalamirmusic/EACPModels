#pragma once

#include "../GpuModel.h"

#include <EACPModelsBlocks/Sky/Atmosphere.h>

#include <optional>

namespace EACPModels::Render
{
struct KeyLightSettings
{
    // How far, in radians, the source may move before the light follows. In
    // between the shadow maps are the same texel for texel, so a slow sun's
    // shadows stand still instead of crawling along their edges; a twentieth
    // of a degree shifts a ten metre tower's shadow by less than two
    // centimetres. A sun crossing the sky in under a minute moves further
    // than this every frame, and then the light follows it exactly.
    float holdAngle = 0.00087f;

    // Scales the atmosphere's light.
    float intensity = 1.f;
};

// The first directional light of a model, driven from outside while the scene
// is drawn: the sun, or the moon, of a live atmosphere. The light is the
// model's own, so all that reads its lights follows: shading, the cascades
// (fitted again to the direction), traced shadows and hits, light shafts and
// the fog's glow. A model without a directional light gets one.
class KeyLight
{
public:
    explicit KeyLight(const KeyLightSettings& settingsToUse = {});

    // Call before Renderer::render(), with Atmosphere::getKeyLight(). Nothing
    // is uploaded while the light stays the same.
    void apply(GpuModel& model, const Blocks::AtmosphereLight& light);

    // Toward the source, as last applied.
    const Vec3& getToward() const;

private:
    void follow(const Blocks::AtmosphereLight& light);

    KeyLightSettings settings;
    std::optional<Vec3> held;
    Vec3 toward {0.f, 1.f, 0.f};
};
} // namespace EACPModels::Render
