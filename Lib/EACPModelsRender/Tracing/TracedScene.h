#pragma once

#include "../Deformation.h"
#include "../GpuModel.h"

// A GpuModel's trace geometry (GpuModel::traceGeometry), built when it is
// uploaded, and its placements as a frame's deformation moves them.
namespace EACPModels::Render
{
TraceGeometry makeTraceGeometry(const Model& model, const GpuModel& gpuModel);

// A model's trace instances where the last frame's node matrices put them. Only
// those of nodes that moved are placed again, so a few cars moving through a
// circuit of tens of thousands of still instances cost no more than the cars.
class PosedTraceInstances
{
public:
    // The rest pose.
    void reset(const GpuModel& model);

    // Whether any node moved since the last call. The model is reset()'s.
    bool pose(const GpuModel& model, const ModelDeformation& deformation);

    const Vector<Blocks::TraceInstance>& get() const { return instances; }

private:
    Vector<Blocks::TraceInstance> instances;
    // Where each GpuModel draw instance's trace instances start; one more
    // entry than there are draw instances.
    Vector<int> firstOf;
    Vector<Mat4> nodeWorlds;
};
} // namespace EACPModels::Render
