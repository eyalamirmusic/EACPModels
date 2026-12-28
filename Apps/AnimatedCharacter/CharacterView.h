#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace AnimatedCharacterDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// Fox, then CesiumMan, from the Khronos samples the tests fetch, when there.
std::optional<FilePath> defaultCharacterFile();

// Plays a skinned, morphing glTF character. Space pauses, the arrows scrub
// (left/right) and change speed (up/down), 1-9 cut to a clip, [ and ] crossfade
// to the previous or next clip, C crossfades back to the clip before, K shows
// the skeleton, L toggles looping, R frames the model, U cycles the render
// resolution, O opens a file.
struct CharacterView final : TouchNavigable<GPU::GPUView>
{
    // startClip is zero-based; one out of range plays the first clip.
    explicit CharacterView(const std::optional<FilePath>& file = {},
                           int startClip = 0);

    void loadModel(Model newModel, const std::string& name);
    bool loadModelFile(const FilePath& path);
    void openFilePicker();

    void playClip(int clip);
    void crossfadeToClip(int clip);
    void frameCamera();

    const Model& model() const;
    AnimationPlayer& player();
    int clipCount() const;
    std::string clipName(int clip) const;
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

    AnimatedModel character;
    std::string modelName;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    SkeletonOverlay skeleton;
    SkeletonOverlayOptions skeletonOptions;
    bool showSkeleton = true;
    float crossfadeSeconds = 0.4f;
    int clipBefore = -1;
    int firstClip = 0;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};

private:
    void addLoading(const std::optional<FilePath>& file);
    bool showImported(ImportResult result, const FilePath& path);
    void updateContinuous();
    void scrub(float seconds);
    void changeSpeed(float factor);
    void updateTitle();

    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Animated Character"};
};
} // namespace AnimatedCharacterDemo
