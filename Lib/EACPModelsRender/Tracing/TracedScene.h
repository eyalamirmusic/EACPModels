#pragma once

#include "../Deformation.h"
#include "../GpuModel.h"

// A GpuModel's trace geometry (GpuModel::traceGeometry), built when it is
// uploaded, and its placements as a frame's deformation moves them.
namespace EACPModels::Render
{
TraceGeometry makeTraceGeometry(const Model& model, const GpuModel& gpuModel);

// Each trace instance where this frame's node matrices put it.
Vector<Blocks::TraceInstance>
    posedTraceInstances(const GpuModel& model, const ModelDeformation& deformation);
} // namespace EACPModels::Render
