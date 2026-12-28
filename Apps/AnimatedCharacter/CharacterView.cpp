#include "CharacterView.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <utility>

namespace AnimatedCharacterDemo
{
namespace
{
constexpr auto scrubStep = 1.f / 30.f;
} // namespace

std::optional<FilePath> defaultCharacterFile()
{
#ifdef EACP_MODELS_SAMPLE_DIRECTORY
    for (auto name: {"Fox.glb", "CesiumMan.glb"})
    {
        auto path = FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / name;

        if (Files::isFile(path))
            return path;
    }
#endif

    return bundledAssetFile("TwoBoneRig.glb");
}

CharacterView::CharacterView(const std::optional<FilePath>& file, int startClip)
    : firstClip(startClip)
{
    setSampleCount(1);
    setHandlesMouseEvents(true);
    setGrabsFocusOnMouseDown(true);
    setAcceptsFileDrops(true);
    settings.onResolutionChange = [this] { updateContinuous(); };
    settings.addToggle(
        "Skeleton",
        [this] { return showSkeleton; },
        [this](bool on) { showSkeleton = on; });

    addLoading(file ? file : defaultCharacterFile());
}

void CharacterView::addLoading(const std::optional<FilePath>& file)
{
    loading.addWork(
        "Reading the character",
        [file] { return file ? importModel(*file) : ImportResult {}; },
        [this, file](ImportResult result)
        {
            if (!file || !showImported(std::move(result), *file))
                loadModel(makeSkinnedStrip(), "Fallback strip");
        });
}

void CharacterView::loadModel(Model newModel, const std::string& name)
{
    character.setModel(std::move(newModel));
    modelName = name;
    clipBefore = -1;

    Console::print(Strings::format(
        "AnimatedCharacter: {} with {} clip(s)", modelName, clipCount()));

    for (int i = 0; i < clipCount(); ++i)
        Console::print(Strings::format(
            "  {}: {} ({:.2f} s)", i + 1, clipName(i), player().getClipDuration(i)));

    if (clipCount() > 0)
        player().play(firstClip >= 0 && firstClip < clipCount() ? firstClip : 0);

    character.refreshPose();
    frameCamera();
    updateContinuous();
    updateTitle();
    repaint();
}

void CharacterView::updateContinuous()
{
    setContinuous(clipCount() > 0 || resolution.upscales());
}

bool CharacterView::loadModelFile(const FilePath& path)
{
    return showImported(importModel(path), path);
}

bool CharacterView::showImported(ImportResult result, const FilePath& path)
{
    if (!result.model)
    {
        Console::print(Strings::format(
            "AnimatedCharacter: failed to load {}: {}", path.str(), result.error));
        return false;
    }

    loadModel(std::move(*result.model), path.fileName());
    return true;
}

void CharacterView::openFilePicker()
{
    auto pickerOptions = Apps::FilePickerOptions {};
    pickerOptions.allowedExtensions = pickerExtensions(
        {.obj = false, .blend = false, .environments = false, .companions = false});
    pickerOptions.title = "Open an Animated glTF Character";

    Apps::chooseFileAsync(pickerOptions,
                          [this](const std::optional<std::string>& chosen)
                          {
                              if (chosen)
                                  loadModelFile(FilePath {*chosen});
                          });
}

const Model& CharacterView::model() const
{
    return character.getModel();
}

AnimationPlayer& CharacterView::player()
{
    return character.getPlayer();
}

int CharacterView::clipCount() const
{
    return character.clipCount();
}

std::string CharacterView::clipName(int clip) const
{
    return clipDisplayName(model(), clip);
}

void CharacterView::playClip(int clip)
{
    if (clip < 0 || clip >= clipCount())
        return;

    clipBefore = player().getClip();
    player().play(clip);
    character.refreshPose();
    updateTitle();
}

void CharacterView::crossfadeToClip(int clip)
{
    if (clip < 0 || clip >= clipCount() || clip == player().getClip())
        return;

    clipBefore = player().getClip();
    player().crossfadeTo(clip, crossfadeSeconds);
    character.refreshPose();
    updateTitle();
}

void CharacterView::frameCamera()
{
    camera.frame(character.framingBounds());
    repaint();
}

std::string CharacterView::statusLine() const
{
    if (clipCount() == 0)
        return Strings::format("{} - no animations", modelName);

    const auto& playing = character.getPlayer();
    auto clip = playing.getClip();
    return Strings::format("{} - {} ({}/{}) {:.1f}/{:.1f} s x{:.2f}{}{}{}",
                           modelName,
                           clipName(clip),
                           clip + 1,
                           clipCount(),
                           playing.getTime(),
                           playing.getClipDuration(clip),
                           playing.getSpeed(),
                           playing.isPlaying() ? "" : " [paused]",
                           playing.isLooping() ? "" : " [once]",
                           playing.isCrossfading() ? " [crossfading]" : "");
}

void CharacterView::updateTitle()
{
    auto title = withTouchNavigationHint("Animated Character - " + statusLine());

    if (title == shownTitle)
        return;

    shownTitle = title;

    if (auto* window = getWindow())
        window->setTitle(title);
}

void CharacterView::update(Threads::FrameTime time)
{
    if (!loading.canUpdate())
        return;

    character.update(static_cast<float>(time.delta));
    updateTitle();
}

void CharacterView::render(GPU::Frame& frame)
{
    if (!loading.canRender(frame))
        return;

    resolution.apply(options, frame.pixelSize());
    renderer.render(
        frame, character.getGpuModel(), camera, options, character.deformation());

    if (showSkeleton)
        skeleton.drawOver(frame,
                          model(),
                          character.nodeWorlds(),
                          camera.sceneCamera(),
                          sampleCount(),
                          skeletonOptions);
}

void CharacterView::scrub(float seconds)
{
    if (clipCount() == 0)
        return;

    player().pause();
    player().setTime(player().getTime() + seconds);
    character.refreshPose();
    updateTitle();
    repaint();
}

void CharacterView::changeSpeed(float factor)
{
    player().setSpeed(std::clamp(player().getSpeed() * factor, 1.f / 16.f, 16.f));
    updateTitle();
}

void CharacterView::mouseDown(const Graphics::MouseEvent& event)
{
    if (isReframeClick(event))
        frameCamera();
}

void CharacterView::mouseDragged(const Graphics::MouseEvent& event)
{
    if (dragOrbitCamera(camera, event, getLocalBounds().h))
        repaint();
}

void CharacterView::mouseWheel(const Graphics::MouseEvent& event)
{
    if (wheelOrbitCamera(camera, event))
        repaint();
}

void CharacterView::mouseMagnify(const Graphics::MouseEvent& event)
{
    if (magnifyOrbitCamera(camera, event))
        repaint();
}

void CharacterView::keyDown(const Graphics::KeyEvent& event)
{
    using namespace Graphics::KeyCode;

    if (!loading.isLoaded())
        return passKeyOn();

    auto coarse = event.modifiers.shift ? 10.f : 1.f;
    auto digitClip = digitKeyIndex(event.keyCode);
    auto current = player().getClip();
    auto count = std::max(clipCount(), 1);

    if (digitClip >= 0)
        playClip(digitClip);
    else if (event.keyCode == Space)
        player().togglePlaying();
    else if (event.keyCode == LeftArrow)
        scrub(-scrubStep * coarse);
    else if (event.keyCode == RightArrow)
        scrub(scrubStep * coarse);
    else if (event.keyCode == UpArrow)
        changeSpeed(1.25f);
    else if (event.keyCode == DownArrow)
        changeSpeed(0.8f);
    else if (event.keyCode == RightBracket)
        crossfadeToClip((current + 1) % count);
    else if (event.keyCode == LeftBracket)
        crossfadeToClip((current + count - 1) % count);
    else if (event.keyCode == C)
        crossfadeToClip(clipBefore);
    else if (event.keyCode == K)
        showSkeleton = !showSkeleton;
    else if (event.keyCode == L)
        player().setLooping(!player().isLooping());
    else if (event.keyCode == R)
        frameCamera();
    else if (event.keyCode == U)
        resolution.cycle();
    else if (event.keyCode == O)
        openFilePicker();
    else
        return passKeyOn();

    settings.refresh();
    updateTitle();
    repaint();
}

bool CharacterView::fileDragEnter(const Vector<std::string>& files, Graphics::Point)
{
    return sortAssetFiles(files).firstModel().has_value();
}

bool CharacterView::fileDragMove(const Vector<std::string>& files, Graphics::Point)
{
    return sortAssetFiles(files).firstModel().has_value();
}

void CharacterView::filesDropped(const Vector<std::string>& files, Graphics::Point)
{
    if (!loading.finishNow())
        return;

    if (auto path = sortAssetFiles(files).firstModel())
        loadModelFile(*path);
}
} // namespace AnimatedCharacterDemo
