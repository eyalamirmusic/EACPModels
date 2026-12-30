#pragma once

#include "../Program/ComposedProgram.h"

// The program of CircuitWorld. Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
struct CircuitWorldProgram final : ComposedProgram
{
    CircuitWorldProgram();

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor,
                        sceneImage,
                        sceneMotion,
                        eye,
                        forward,
                        right,
                        up,
                        wipe,
                        wipeShape,
                        lineLook,
                        accentLook,
                        baseLook,
                        traces,
                        focus,
                        tintFrom0,
                        tintFrom1,
                        tintFrom2,
                        tintFrom3,
                        tintFrom4,
                        tintFrom5,
                        tintFrom6,
                        tintFrom7,
                        tintTo0,
                        tintTo1,
                        tintTo2,
                        tintTo3,
                        tintTo4,
                        tintTo5,
                        tintTo6,
                        tintTo7,
                        tintLook0,
                        tintLook1,
                        tintLook2,
                        tintLook3,
                        tintLook4,
                        tintLook5,
                        tintLook6,
                        tintLook7)
    }

    using Tint = GPU::Uniform<GPU::Float4>;

    struct TintMembers
    {
        Tint& from;
        Tint& to;
        Tint& look;
    };

    std::array<TintMembers, 8> tints()
    {
        return {TintMembers {tintFrom0, tintTo0, tintLook0},
                TintMembers {tintFrom1, tintTo1, tintLook1},
                TintMembers {tintFrom2, tintTo2, tintLook2},
                TintMembers {tintFrom3, tintTo3, tintLook3},
                TintMembers {tintFrom4, tintTo4, tintLook4},
                TintMembers {tintFrom5, tintTo5, tintLook5},
                TintMembers {tintFrom6, tintTo6, tintLook6},
                TintMembers {tintFrom7, tintTo7, tintLook7}};
    }

    GPU::Uniform<GPU::Texture2D> sceneImage;
    // The view depth in z, as GBufferTargets::getMotion() keeps it.
    GPU::Uniform<GPU::Texture2D> sceneMotion;

    // xyz: the eye; w: how far the scene reaches.
    GPU::Uniform<GPU::Float4> eye;
    // TraceCamera's axes. forward.w: one over the target's width; right.w: one
    // over its height.
    GPU::Uniform<GPU::Float4> forward;
    GPU::Uniform<GPU::Float4> right;
    GPU::Uniform<GPU::Float4> up;
    // xyz: the centre; w: the radius.
    GPU::Uniform<GPU::Float4> wipe;
    // x: the front's width, y: 1 to invert, z: the front's brightness, w: the
    // height contours start from.
    GPU::Uniform<GPU::Float4> wipeShape;
    // xyz: the colour; w: the intensity.
    GPU::Uniform<GPU::Float4> lineLook;
    // xyz: the colour; w: the line width in pixels of a picture 1080 high.
    GPU::Uniform<GPU::Float4> accentLook;
    // xyz: the colour; w: how much of the scene's shading is kept.
    GPU::Uniform<GPU::Float4> baseLook;
    // x: cells to a metre, y: the distance fine lines fade over, z: how far
    // the pulses have come, in turns, w: their brightness.
    GPU::Uniform<GPU::Float4> traces;
    // xyz: where contours are brightest; w: how far around, 0 for everywhere.
    GPU::Uniform<GPU::Float4> focus;

    // Capsules that tint contours. xyz: one end; w: the radius, 0 for none.
    Tint tintFrom0, tintFrom1, tintFrom2, tintFrom3;
    Tint tintFrom4, tintFrom5, tintFrom6, tintFrom7;
    // xyz: the other end.
    Tint tintTo0, tintTo1, tintTo2, tintTo3;
    Tint tintTo4, tintTo5, tintTo6, tintTo7;
    // xyz: the colour; w: the brightness.
    Tint tintLook0, tintLook1, tintLook2, tintLook3;
    Tint tintLook4, tintLook5, tintLook6, tintLook7;
};
} // namespace EACPModels::Blocks
