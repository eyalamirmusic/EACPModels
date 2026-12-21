#pragma once

#include "TraceScenes.h"

#include <eacp/GPU/GPU.h>

#include <functional>

// A G-buffer drawn by hand for TracedLighting::renderOverlay: a mirror-smooth
// front surface facing the camera across a strip of columns, over opaque
// surfaces that lie behind it in some columns, are the same surface in others
// and are missing in the rest, with an emissive red wall behind the viewer
// for the mirror to reflect.
namespace TracedOverlayScene
{
using namespace TraceScenes;

inline constexpr auto side = 16;
inline constexpr auto frontDepth = 2.f;
inline constexpr auto wallColour = Vec3 {1.f, 0.f, 0.f};

inline bool frontDrawnAt(int x)
{
    return x >= 2;
}

inline bool opaqueBehindAt(int x)
{
    return x >= 2 && x < 8;
}

inline bool opaqueIsFrontAt(int x)
{
    return x >= 8 && x < 12;
}

inline bool drawnOverAt(int x)
{
    return frontDrawnAt(x) && !opaqueIsFrontAt(x);
}

inline TraceScene wallBehindTheViewer()
{
    auto wall = TraceMesh {};
    auto h = 20.f;
    auto z = 4.f;
    addTriangle(wall, {3.f * h, -h, z}, {-h, -h, z}, {-h, 3.f * h, z});

    auto scene = TraceScene {};
    scene.meshes.add(wall);
    scene.instances.add(TraceInstance {});
    return scene;
}

inline Vector<TraceMaterial> wallMaterials()
{
    auto wall = TraceMaterial {};
    wall.baseColour = {0.f, 0.f, 0.f};
    wall.emissive = wallColour;
    return {wall};
}

inline TraceCamera camera()
{
    return TraceCamera::lookAt(
        {0.f, 0.f, 0.f}, {0.f, 0.f, -1.f}, {0.f, 1.f, 0.f}, 0.8f, 1.f);
}

inline TracedLightingSettings reflectionsOnly()
{
    auto settings = TracedLightingSettings {};
    settings.reflections = true;
    settings.tier = makeRayTracingTier(RayTracingProfile::Full);
    return settings;
}

inline eacp::GPU::Texture imageOf(const std::function<Vec4(int)>& texelInColumn)
{
    auto texels = Vector<float> {};

    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            auto texel = texelInColumn(x);
            texels.add(texel.x);
            texels.add(texel.y);
            texels.add(texel.z);
            texels.add(texel.w);
        }
    }

    auto descriptor = eacp::GPU::TextureDescriptor {};
    descriptor.width = side;
    descriptor.height = side;
    descriptor.format = eacp::GPU::TextureFormat::RGBA32Float;
    return eacp::GPU::Device::shared().makeTexture(descriptor, texels.data());
}

struct GBuffers
{
    eacp::GPU::Texture frontSurface =
        imageOf([](int) { return Vec4 {0.f, 0.f, 1.f, 0.f}; });

    eacp::GPU::Texture frontMotion = imageOf(
        [](int x)
        { return Vec4 {0.f, 0.f, frontDepth, frontDrawnAt(x) ? 1.f : 0.f}; });

    eacp::GPU::Texture behindMotion = imageOf(
        [](int x)
        {
            if (opaqueBehindAt(x))
                return Vec4 {0.f, 0.f, frontDepth * 3.f, 1.f};

            if (opaqueIsFrontAt(x))
                return Vec4 {0.f, 0.f, frontDepth, 1.f};

            return Vec4 {};
        });
};

struct FrameView final : eacp::GPU::GPUView
{
    void render(eacp::GPU::Frame& frame) override { draw(frame); }

    std::function<void(eacp::GPU::Frame&)> draw = [](eacp::GPU::Frame&) {};
};

inline bool renderOverlay(TracedLighting& traced,
                          const GBuffers& gBuffers,
                          const TracedLightingSettings& settings)
{
    auto rendered = false;
    auto view = FrameView {};
    view.setBounds({0.f, 0.f, 4.f, 4.f});
    view.draw = [&](eacp::GPU::Frame& frame)
    {
        rendered = traced.renderOverlay(frame,
                                        gBuffers.frontSurface,
                                        gBuffers.frontMotion,
                                        gBuffers.behindMotion,
                                        camera(),
                                        settings);
    };
    view.renderToImage(1.f);
    return rendered;
}

inline Vector<Vec4> recordsOf(const eacp::GPU::Buffer& buffer, int count)
{
    auto records = Vector<Vec4>(count);
    buffer.read(records.data(), static_cast<std::int64_t>(sizeof(Vec4)) * count);
    return records;
}
} // namespace TracedOverlayScene
