#pragma once

#include "GpuModel.h"
#include "Shaders/ShaderFeatures.h"

#include <eacp/GPU/GPU.h>

#include <optional>

// What GBufferShader reads for one draw, as PbrBinding is PbrShader's.
namespace EACPModels::Render
{
struct GBufferShader;

GBufferFeatures gBufferFeaturesFor(const GpuModel& model,
                                   const GpuMaterial& material,
                                   const GpuPrimitive& primitive,
                                   bool skinned,
                                   bool instanced);

// The alpha cutoff, the roughness and the textures and UV transforms they are
// read through. hairAlphaFrame is bindMaterial's.
void bindGBufferMaterial(GBufferShader& shader,
                         const GpuModel& model,
                         const GpuMaterial& material,
                         const GpuPrimitive& primitive,
                         std::optional<int> hairAlphaFrame = std::nullopt);

// This frame's and last frame's palettes for a skinned draw; the model's
// fallback buffer for both otherwise.
void bindGBufferJointMatrices(GBufferShader& shader,
                              const GpuModel& model,
                              const std::optional<GPU::BufferRange>& current,
                              const std::optional<GPU::BufferRange>& previous);

void bindGBufferMorphTargets(GBufferShader& shader,
                             const GpuModel& model,
                             const GpuPrimitive& primitive,
                             Span<const float> weights);
} // namespace EACPModels::Render
