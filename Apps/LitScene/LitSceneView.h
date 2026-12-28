#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace LitSceneDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// The room made for this demo (Assets/LitRoom.glb), when the build knows where
// the assets are.
std::optional<FilePath> defaultSceneFile();

// A lit room with shadows, seen through the file's camera as its animation
// flies it around. Space pauses the fly-through, F switches between it and
// an orbit camera (a drag also switches to orbiting), S turns shadows on and
// off, 1-9 toggle whether that light casts a shadow, E toggles the
// environment light, = and - change exposure, R reframes the orbit camera, U
// cycles the render resolution, O opens another glTF scene.
struct LitSceneView final : TouchNavigable<GPU::GPUView>
{
    explicit LitSceneView(const std::optional<FilePath>& file = {});

    void loadScene(Model newModel, const std::string& name);
    bool loadSceneFile(const FilePath& path);
    void openFilePicker();

    bool hasFlyThrough() const;

    // What the view draws with: the file's camera while flying through, the
    // orbit camera otherwise.
    SceneCamera currentCamera() const;

    void toggleLightShadow(int lightIndex);
    std::string statusLine() const;

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    bool fileDragEnter(const Vector<std::string>& files, Graphics::Point) override;
    bool fileDragMove(const Vector<std::string>& files, Graphics::Point) override;
    void filesDropped(const Vector<std::string>& files, Graphics::Point) override;

    Model model;
    std::string sceneName;
    GpuModel gpuModel;
    std::optional<AnimationPlayer> player;
    FlyThroughCamera camera;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};

private:
    void addLoading(const std::optional<FilePath>& file);
    bool showImported(ImportResult result, const FilePath& path);
    void updateContinuous();
    Vector<Mat4> posedWorlds() const;
    void useOrbitCamera();
    void toggleFlyThrough();
    void updateTitle();

    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Lit Scene"};
};
} // namespace LitSceneDemo
