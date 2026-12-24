#pragma once

#include "../Program/PipelinePrograms.h"
#include "SurfaceMarkProgram.h"

// Marks laid on a surface as something moves over it (a tyre's rubber, a
// sledge's track), worked out ahead as ribbons that know when each part was
// laid, and shown as they stand at a moment:
//
//   auto mesh = SurfaceMarkMesh {};
//   mesh.addStrip(points);
//   auto marks = SurfaceMarks {mesh, {.loopSeconds = 42.f}};
//   marks.setTime(seconds);
//   marks.prepare(pipelineOfTheScenePass);
//   ...
//   marks.draw(scenePass, viewProjection, eye);
//
// They darken what the pass has drawn, so its light and shadows show through:
// draw them after the solid surfaces and before what is blended.
namespace EACPModels::Blocks
{
class SurfaceMarks final
{
public:
    explicit SurfaceMarks(SurfaceMarkMesh meshToUse = {},
                          const SurfaceMarkSettings& settingsToUse = {});

    SurfaceMarkSettings& settings() { return currentSettings; }
    const SurfaceMarkMesh& getMesh() const { return mesh; }

    // In the seconds the points were given in.
    void setTime(double secondsToShow) { seconds = secondsToShow; }

    // For passes of these formats and sample count, which should have a depth
    // test; blending, culling and depth writes are the marks' own. False with
    // nothing to draw. Call it every frame: a pipeline is built only for a
    // descriptor it has not seen.
    bool prepare(GPU::RenderPipelineDescriptor pipeline);
    int getNumPipelines() const { return program.getNumPipelines(); }

    void draw(GPU::RenderPass& pass, const Mat4& viewProjection, const Vec3& eye);

private:
    SurfaceMarkMesh mesh;
    SurfaceMarkSettings currentSettings;
    double seconds = 0.0;
    PipelinePrograms<SurfaceMarkProgram> program;
};
} // namespace EACPModels::Blocks
