#pragma once

#include "GpuModel.h"
#include "PbrEnvironment.h"
#include "Shaders/ShaderFeatures.h"

#include <EACPModels/Lighting/SpecularAntialiasing.h>
#include <EACPModels/Scene/PunctualLights.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
struct PbrShader;
class SceneColourPyramid;

// Whether the shader should clamp and gamma-encode itself: true for an 8-bit
// linear target (the drawable), false for a float HDR target that a tonemap
// pass reads, or an sRGB target that encodes on write.
bool needsDisplayEncode(GPU::PixelFormat colorFormat);

PbrFeatures pbrFeaturesFor(const GpuModel& model,
                           const GpuMaterial& material,
                           const PbrEnvironment& environment,
                           GPU::PixelFormat colorFormat,
                           bool forceUnlit = false);

// specularAntialiasing widens the material's roughness (and its clearcoat's)
// where the normal turns faster than a pixel can hold the highlight;
// resolveWeight above 0 stores the output for a luma-weighted resolve
// (compressForResolve), the scene colour transmission reads included.
void bindMaterial(
    PbrShader& shader,
    const GpuModel& model,
    const GpuMaterial& material,
    int morphTargetCount = 0,
    const SpecularAntialiasing& specularAntialiasing = SpecularAntialiasing::off(),
    float resolveWeight = 0.f);

// The joint palette a skinned draw reads; any other draw binds the model's
// fallback buffer.
void bindJointMatrices(PbrShader& shader, const GPU::BufferRange& palette);
void bindNoJointMatrices(PbrShader& shader, const GpuModel& model);

// The primitive's morph deltas and its largest weights. A primitive without
// targets binds the fallback buffer and zero weights.
void bindMorphTargets(PbrShader& shader,
                      const GpuModel& model,
                      const GpuPrimitive& primitive,
                      Span<const float> weights);
void bindLights(PbrShader& shader, const GpuModel& model, float lightCutoff);

// The copy of the opaque scene transmissive draws see through; without one
// (null, or a pyramid not built) they see the environment instead.
void bindSceneColour(PbrShader& shader,
                     const GpuModel& model,
                     const SceneColourPyramid* scene);
void bindEnvironment(PbrShader& shader,
                     const GpuModel& model,
                     const PbrEnvironment& environment);

GPU::Buffer makeLightBuffer(GPU::Device& device,
                            const Vector<PunctualLight>& lights);

// Lights the model with these lights in place of its own (or the default
// rig), uploading them to the shared device.
void replaceLights(GpuModel& model, const Vector<PunctualLight>& lights);
} // namespace EACPModels::Render
