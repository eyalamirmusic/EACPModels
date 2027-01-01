# A realistic, moving person

`Assets/Human.glb` is a woman with skin, eyes, hair and clothes, and
`Assets/HumanMoves.glb` has seven motion-captured clips for her.
`HumanPerformer` (`eacp-models`) plays the clips and adds what the capture
lacks, and the PBR renderer (`eacp-models-render`) draws her. `Apps/Human` is
the full demo.

`Assets/HumanLight.glb` is the same woman for phones and the web, at less than
half the size: smaller textures, simpler clothes and fewer, wider cards of hair.
Her joints, face shapes, hair chains and materials have the same names, so either
file works in the code below. `Apps/Human` embeds the light one on iOS, Android
and the web, and elsewhere with `-DHUMAN_LIGHT_ASSET=ON`.

1. [Quick start](#quick-start)
2. [The layers of movement](#the-layers-of-movement)
3. [Your own character](#your-own-character)
4. [Rendering](#rendering)
5. [Making a person](#making-a-person)

An app that ships `HumanMoves.glb` has to credit its source: see
[Sources and licences](#sources-and-licences).

## Quick start

She stands and walks by turns, five seconds each, with the camera ahead of her.

`CMakeLists.txt`, with [CPM](https://github.com/cpm-cmake/CPM.cmake) as
`CPM.cmake` beside it:

```cmake
cmake_minimum_required(VERSION 3.31)
project(MyPerson LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CPM.cmake)
CPMAddPackage(NAME EACPModels
        GITHUB_REPOSITORY eyalamirmusic/eacpmodels
        GIT_TAG main)

eacp_add_app(MyPerson Main.cpp
        BUNDLE_ID com.example.myperson
        DISPLAY_NAME "My Person")
target_link_libraries(MyPerson PRIVATE eacp-models-render)
eacp_models_bundle_assets(MyPerson ALL_PLATFORMS
        DIRECTORY "${EACPModels_SOURCE_DIR}/Assets"
        FILES Human.glb HumanMoves.glb)
```

`Main.cpp`:

```cpp
#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <stdexcept>
#include <string>
#include <utility>

using namespace eacp;
using namespace EACPModels;

namespace
{
Model load(const std::string& name)
{
    auto result = importBundledGltf(name);

    if (!result.model)
        throw std::runtime_error {result.error};

    return std::move(*result.model);
}

struct PersonView final : GPU::GPUView
{
    PersonView()
    {
        setSampleCount(1);
        setContinuous(true);

        options.environmentIntensity = 0.5f;
        human.prepare("walk");
        human.play("idle");
    }

    void update(Threads::FrameTime time) override
    {
        auto delta = static_cast<float>(time.delta);
        sinceChange += delta;

        if (sinceChange > 5.f)
        {
            sinceChange = 0.f;
            walks = !walks;
            human.play(walks ? "walk" : "idle");
        }

        human.advance(delta);
        person.showPose(human.getPlacedPose());
    }

    void render(GPU::Frame& frame) override
    {
        auto middle = human.getRoot().position + Vec3 {0.f, 0.9f, 0.f};
        auto key = middle + Vec3 {-2.1f, 1.6f, 2.5f};
        auto light = [&](const Vec3& from, float size, float candela)
        { return makeRectLight(from, middle, size, size, candela); };

        // Rect lights cast no shadows, so a spot light shares the key's place.
        Render::replaceLights(
            person.getGpuModel(),
            {makeSpotLight(key, middle, 20.f),
             light(key, 2.f, 20.f),
             light(middle + Vec3 {2.5f, 0.5f, 2.1f}, 3.f, 7.f),
             light(middle + Vec3 {1.8f, 1.8f, -3.f}, 1.f, 9.f)});

        renderer.render(
            frame,
            person.getGpuModel(),
            cameraLookingAt(middle + Vec3 {0.f, 0.3f, 4.5f}, middle, 0.5f),
            options,
            person.deformation());
    }

    Render::AnimatedModel person {load("Human.glb")};
    Model moves {load("HumanMoves.glb")};
    HumanPerformer human {person.getModel(), moves};
    Render::RenderOptions options = Render::personRenderOptions();
    Render::Renderer renderer;
    float sinceChange = 0.f;
    bool walks = false;
};
} // namespace

int main()
{
    return Graphics::runWindowedApp<PersonView>({.title = "My Person"});
}
```

- The performer points to the character and the clips, so they are declared
  before it and must not move or change while it lives.
- The lights are listed again each frame because they go along with her.
- `prepare` analyses a clip ahead of time. Without it the first `play` of each
  clip and loop does so, and the frame waits. A real app loads and prepares on
  another thread: `Controls::LoadingScreen` in `Apps/Human/HumanView.cpp` does.
- There is no floor here. To add her to a scene, join her to it with
  `appendModel` and give the performer the whole model with
  `AppendedIndices::nodes` as its `firstNode`. `getPlacedPose` then moves only
  her.
- `getPose` is the same pose in the model's own space, and `getPlacement` takes
  that to the world.

### The clips and their loops

A clip without a loop plays once and holds its last moment (`isFinished()`).
With a loop it goes round for ever and keeps travelling. `HumanMoves.glb` marks
the loops below, in seconds. `PlayOptions::loop` sets another, and
`PlayOptions::once` plays a marked clip to its end.

| Clip | Loop | |
| --- | --- | --- |
| `idle` | 1 to 18 | Stands, both feet still |
| `walk` | 0.25 to 2.93 | Straight ahead, two strides |
| `walk_start_ahead` | | Walks ahead out of a brief halt, already leaning forward |
| `walk_start_left` | | From a stand, turns left about 90 degrees and walks |
| `walk_stop` | | Walks and comes to a stand |
| `walk_turn_left`, `walk_turn_right` | | Walks, turns about 100 degrees, walks on |

`play` joins a clip where its feet are nearest to the character's own.
`PlayOptions::from` picks the moment yourself, and
`PlayOptions::transitionSeconds` the length of the transition. The character
goes where the clips lead; there is no steering between them. `placeAt` puts her
somewhere at once.

```cpp
human.play("walk_stop");                     // and, once isFinished():
human.play("idle");

human.lookAt(ballInWorld);                   // each frame, if it moves
human.lookAround();                          // the default
human.setHandShape(HandSide::Right, looseGrip());
human.breathe(35.f, 2.5f);                   // out of breath
```

Hand shapes are `relaxedHand` (the default), `openHand`, `fist`, `pointingHand`
and `looseGrip`, or a `HandShape` of your own.

## The layers of movement

They are added to each frame's pose in this order. Settings are members of
`HumanPerformerSettings`, the constructor's third argument. Amounts go from 0 to
1 at any moment and act at once: ease them if the change is seen. The fourth
argument is a seed: give each person another one, or they breathe and blink
together.

| Layer | What it does | Less or none |
| --- | --- | --- |
| Arm balance (`ArmBalance`) | Evens out how far the two arms swing in a walk | `armBalance`, 0.6; 0 for none |
| Level head | Takes out the average downward look of a capture | `levelHead = false` |
| Dead-blended transitions (`PoseTransition`) | The old motion carries on and slows while the new one takes over | `transitionSeconds`, 0.4; 0 cuts. `transition.halfLife`, 0.1, is how fast the old one slows |
| Foot keeping (`FootKeeper`) | Planted feet stay put from clip to clip, or take a quick step | `setFootKeepingAmount`; at 0 the feet may slide, and there is no stance step |
| Weight transfer (`WeightTransfer`) | Weight goes over one foot before the first step, and the body swings out after the last | `weight.setOffSeconds`, 0.55; 0 sets off at once. `weight.settleAhead` and `weight.settleLean` at 0 for no swing |
| Stance | One slow step out of an unnatural stand | `stance.pauseSeconds`, 0.6, is how long it waits first |
| Breathing and weight shift (`IdleLife`) | Chest and shoulders breathe; standing, the pelvis moves from foot to foot | `setBreathingAmount` for both, `setWeightShiftAmount` for the shift alone. `idle.breathDepth = 0` stops the breath alone |
| Gaze and blinks (`LivingGaze`) | Eyes jump to a target, head and chest follow, lids blink | `setGazeAmount` for all. `gaze.blinksPerMinute`, 15; 0 for no blinks |
| Hands (`HandLife`) | Fingers hold a shape, drift, and give as the arm swings | `setHandAmount`; at 0 the fingers stay as in rest |
| Hair swing (`HairSwing`) | Hair lags behind the head and slides off neck and shoulders | `setHairAmount`; 0 costs nothing |

The weight shift fades out by itself as the character starts to walk. With
`weight.setOffSeconds` above 0, a walk asked for in a stand starts after that
time: `isSettingOff()` tells.

### One layer on another character

Every layer is a class of its own in `Lib/EACPModels/Animation`, for a pose from
anywhere, such as an `AnimationPlayer`. Its header says what it needs. A
character that only blinks, looks and breathes:

```cpp
// kept with the character
auto life = IdleLife {model, {}, seed};
auto gaze = LivingGaze {model, {}, seed + 1};
auto morphs = FaceMorphs {model};

// each frame
player.update(deltaSeconds);
auto pose = player.evaluate(model);
life.advance(deltaSeconds);
life.applyTo(pose);
gaze.advance(deltaSeconds, pose, placement);
morphs.addTo(pose, gaze.applyTo(pose));
```

- Keep the order of the table, and give the layers a fresh pose each frame, not
  one they have been applied to.
- `IdleLife` does not know whether the character walks: call
  `setWeightShift(0.f)`, eased, while it does.
- `PoseTransition` goes first. Call `start(seconds)` when the poses begin to come
  from something else.
- `HandLife` and `HairSwing` take `advance` and `applyTo` too. `HairSwing` goes
  last, and wants `reset()` after a cut.
- `FootKeeper` has to be told where the clip holds each foot. `TravellingClip`
  works that out from a clip; without it, use `HumanPerformer`.

### Checking the movement

`LegMotionCheck` (`MotionChecks.h`) finds planted feet that slide and knees that
jerk, in any animation and for any skeleton, so a test can judge one. Give it
each step's joint places, and it returns what it finds; `LegMotionLimits` says
how much is too much. The demo's `--report` prints its findings.

```cpp
auto rig = makeBodyRig(model);
auto left = LegMotionCheck {0};

// each step, with where the model's nodes are in the world
if (auto places = legPlaces(rig, nodeWorlds, 0))
    check(left.watch(*places, performer.isPlanted(0), time, deltaSeconds).isEmpty());

// at the end, for a foot that still stands
check(!left.finish());
```

`BodyChecks.h` judges the whole body, also of any skeleton. Its parts are capsules
in the world (`Physics::RoundedSegment`), such as a `Ragdoll`'s `getCapsule`, and
findings name them by index:

- `deepestOverlap` between two bodies, and `deepestOverlapWithin` one, leaving out
  the pairs of neighbours that always touch. `WorstOverlap` keeps the deepest over
  time, and when it was. A depth below zero is how far apart they are.
- `lowestClearance` over the ground, below zero when a part is under it.
- `seamBetween` two poses, as at a loop's end or between two clips: which joint
  moves furthest and which turns most, and how much.

```cpp
auto worst = WorstOverlap {};

// each step
worst.watch(deepestOverlapWithin(parts, neighbours), time);
check(lowestClearance(parts)->height > -0.01f);

// at the end
check(worst.get()->overlap.depth < 0.02f);
check(seamBetween(model, lastPose, firstPose).distance < 0.005f);
```

## Your own character

**At rest** it best stands along y, faces +z and has its soles at y = 0, shoes
included; where it does not, that is worked out (see below). It is in metres. The
soles matter: the height of the ankles over them is what puts the feet on the ground.

**Joints** are found by name. What is missing is left out.

| Joints | Needed by |
| --- | --- |
| `pelvis`, `spine_01` to `spine_03`, `neck_01`, `head` | The body |
| `clavicle_l`, `upperarm_l`, `lowerarm_l`, `hand_l` | The arms; `_r` on the right |
| `thigh_l`, `calf_l`, `foot_l`, `ball_l` | The legs. Without whole ones the feet are not kept and the weight does not shift |
| `thumb_01_l` to `thumb_03_l`, and `index`, `middle`, `ring`, `pinky` alike | `HandLife`; two fingers or more |
| `eye_l`, `eye_r` | `LivingGaze`; other names in `gaze.leftEye` and `gaze.rightEye` |
| `hair_...` | `HairSwing` |

**Other names** for the 22 body joints (the first three rows) are recognised too:
Mixamo's, Blender Rigify's, Unity's and VRM's, and the plain ones of BVH files.
Fingers, eyes and hair need the names above. The character still has to rest as
described here. `findHumanoidBones` says what it found:

```cpp
auto bones = findHumanoidBones(model);  // bones.naming is BoneNaming::Mixamo, say

if (!bones.canBePosed())
    report(bones.missingEssentials());  // the pelvis, the head or part of a limb

bones.set(BodyJoint::Head, findNode(model, "Skull"));
nameBodyNodes(model, bones);            // before anything is made for the model
```

- The bones must hang from each other as in a body. A Rigify export of the deform
  bones alone often has the arms and legs loose at the root, and is not recognised:
  parent them to the spine first.
- `makeBodyRig` takes the bones as well. Everything else looks for them itself, so
  after a change by hand use `nameBodyNodes`, which renames the nodes to the names
  above.

**Eyes and blinks** use morph targets with ARKit's names, in the mesh's
`targetNames` extras as Blender writes them: `eyeBlink`, `eyeWide`, `eyeLookUp`,
`eyeLookDown`, `eyeLookIn` and `eyeLookOut`, each with `Left` and `Right` after
it. Left is the character's own, and In is towards the nose. Every mesh that has
them moves, so give them to lashes and tear lines too. The joints turn the
eyeballs, and the `eyeLook` morphs should move only the lids. For other names,
read `getFaceWeights()` and set the morphs yourself.

**Hair** hangs in chains of two joints or more below `head`, named from
`hair_` on, as `hair_01_01`, `hair_01_02`, `hair_01_03`. Chains that follow each
other in the file are taken to hang side by side, if their roots are within
`hair.neighbourReach` (0.1 m). `hair.prefix` changes the prefix, and
`hair.chains` lists chains by name instead. The defaults suit hair that ends
between chin and shoulders; longer hair wants a lower `hair.frequency` and
`hair.damping`.

**Clips** may have any names: `play` takes the animation's name. They come from a
file whose joints have any of the names above; proportions may differ. Only the 22
body joints are taken from them, not fingers or face. The file may rest facing any
way, with z up, in centimetres, or with its soles away from y = 0, as `BodyFit` and
`MotionTake` work that out from the joints. `findBodyRest` says what they found:

```cpp
auto rest = findBodyRest(clips, makeBodyRig(clips));

if (!rest.isFound())
    report(rest.finding);  // joints are missing, or left and right are swapped
```

- The clip has to play on the ground that the soles rest on. In some BVH files the
  hips rest at the origin but move at their real height: lift the rest pose first.
- The clips' body and the character may rest in different poses, as a T-pose and an
  A-pose, with straight or bent arms, or with hanging feet. `BodyFit` lays each bone
  as the performer's lay, with the same roll. It reads the rest poses from the
  places of the joints, which leaves four things to know:
  - An arm or a leg that rests bent by 30 degrees or more shows what its joint bends
    about. One that rests within 10 degrees of straight does not, and is taken to be
    rolled as in a T-pose with the palms down, or as a straight leg. In between it
    goes from one to the other. An elbow or a knee that rests bent to the side or
    backwards counts as straight.
  - How the palms are turned at rest is read from the roots of the index, middle and
    little (or ring) fingers, by the names of any of the conventions above. Without
    them in both files the hands are taken to rest the same way on the forearm.
  - Without `ball_l` and `ball_r` in both files the feet are taken to rest alike.
    The toes always are, so they are bent if only one of the two rests on tiptoe.
  - The spine and the head turn from the character's own bearing. A character that
    rests with its head turned or its back bent keeps that.
- `BodyFit`, and so `HumanPerformer`, also takes a character that faces another way
  at rest, has z up or its soles elsewhere: on a footing of `{}` it stands upright
  and faces +z. The layers work on such a character by themselves too, on poses that
  stand along y, as `BodyFit` writes them. `restPose` of a z-up character lies down;
  `standingRestPose` stands it up. Distances in the settings are still in metres, so
  a character in centimetres needs scaling first.

A loop
should begin and end at the same moment of a stride. To mark it in the file, give
the animation a `loop` in its extras: `[0.25, 2.93]`, in seconds. In Blender that
is a custom property of the action.

### Materials

Skin, eyes and hair are chosen by the material's extras, which are custom
properties in Blender (export them with "Custom Properties" on). The importer
puts them in `Material::surface`. The person's values are also the defaults,
except for `surfaceModel` and `hairAlpha`.

| Extra | Value | Meaning |
| --- | --- | --- |
| `surfaceModel` | `"skin"`, `"eye"`, `"hair"` | Without it the material is an ordinary one |
| `skinScatterRadius` | `[0.00367, 0.00137, 0.00068]` | How far red, green and blue light spreads under the skin, in metres; one number for all three |
| `skinSecondRoughnessScale` | 1.3 | Roughness of the broader highlight, as a multiple of the material's; at most 4 |
| `eyeIrisRadius` | 0.15 | In texture coordinates, around the middle of the texture |
| `hairShift` | 0.05 | How far the highlight tilts to the root, in radians |
| `hairAlpha` | `"hashed"` | Soft strand edges that need no sorting. Without it, as `alphaMode` says |

- **Skin**: pores are a tiled normal map, the `EACP_materials_detail` extension
  (`detailNormalTexture`, `detailTiling`, `detailStrength`; hers are 29 and 1.8).
  Ears that glow from behind need `KHR_materials_diffuse_transmission`, and
  `KHR_materials_volume` with a thickness in metres.
- **Eye**: the iris is flat and centred at texture coordinate (0.5, 0.5), with a
  vertex exactly there. The cornea is the clearcoat: factor 1, roughness 0.02.
- **Hair**: cards with tangents that run from root to tip. Hers use
  `alphaMode` `MASK`, an `alphaCutoff` of 0.35 and are double-sided.

## Rendering

The options are in `RenderOptions`. Start from `personRenderOptions()`, which
chooses what suits a person; the defaults do not. The view needs
`setSampleCount(1)` with it.

- **Skin**: `skinDiffusion` spreads light under the skin in screen space. It
  needs `sampleCount = 1` (the default is 4) and skin that is not blended.
  Otherwise the light wraps around the skin's curves, which is coarser.
- **Hair**: `reducedHair` leaves out the second, coloured highlight and makes the
  hair's shadow on itself coarser. Hashed hair needs temporal antialiasing or
  upscaling to look soft; without either it is cut at `alphaCutoff`.
- **Eyes**: no options. They need something bright and small to reflect.
- **Device tier**: left unset, `skinDiffusion` is on and `reducedHair` off at
  `DeviceQuality::Full`, and the other way round at `Reduced`.
  `qualityForThisDevice()` tells which one a device gets. `personRenderOptions`
  also picks the size of the spot lights' shadow maps by it.
- **Scale**: a scene that is not in metres sets `worldUnitsPerMetre`, or the skin
  looks like wax or stone.
- After a camera cut, call `renderer.resetTemporalHistory()`.

### Light

What `studioLights` in `Apps/Human/Studio.cpp` does, and why:

- A large soft key from about 40 degrees to one side and above the eyes: a rect
  light about half as wide as it is far away. Small lamps leave oily spots.
- A weaker fill from the other side, as wide as it is far away.
- A small rim light from behind, which shows the hair's edge.
- A small light near the camera, for the glint in both eyes.
- Rect lights cast no shadows, so a spot light in the key's place does, and
  `screenOcclusion.contactOnDirectLight` darkens what the others reach under the
  shoes.

`personRenderOptions` uses `Tonemapper::AcesHill`. It keeps brown hair brown,
while the default, `KhronosPbrNeutral`, turns it chestnut.

### Known limits

- With MSAA, in reflection probes, in `Renderer::drawScene` and for blended skin,
  light wraps instead of spreading.
- Light spreads from all skin, also from skin under hair and collars. Cut away
  skin that clothes always hide.
- Ray-traced shadows on hair are hard, because they cannot tell how much hair
  they cross.
- On D3D12 a combination of options that was not compiled ahead compiles its
  shaders at first use, about 1 s each. For this person, ray tracing is one.
  Another is leaving out any of `multiscatterSpecular`, `shadows` and
  `screenOcclusion`, so `personRenderOptions` has all three. The log names each
  shader that is compiled this way.
- The clothes follow the skeleton. They are not simulated.
- The face only looks and blinks. She has all 52 ARKit shapes, so an app can set
  the others, such as a smile, in the pose's weights.

## Making a person

`Human.glb`, `HumanLight.glb` and `HumanMoves.glb` are in the repository: this is
only for changing them. All need Blender. The build does not rebuild them, because
the scripts need source files that have to be downloaded by hand.

### The body

1. Put three downloads in a folder of their own: `add-on-mpfb-v2.0.18.zip`,
   `makehuman_system_assets_cc0.zip` and `faceunits01.zip`. The top of
   `Assets/src/HumanBase.py` has their addresses, and the script checks their
   hashes.
2. Run `HumanBase.py` twice, once for each file, with an empty folder for
   Blender's own files, so that your Blender stays as it is:

```bash
export BLENDER_USER_RESOURCES=<empty folder>
blender --background --factory-startup --python-exit-code 1 \
    --python Assets/src/HumanBase.py -- <downloads> Assets/Human.glb full
blender --background --factory-startup --python-exit-code 1 \
    --python Assets/src/HumanBase.py -- <downloads> Assets/HumanLight.glb light
```

Any change to the scripts makes both files stale. `HumanBase.py` runs the other
scripts itself. To change one part, edit its script:

| Script in `Assets/src` | Part |
| --- | --- |
| `HumanBase.py` | Body, face shapes, skeleton |
| `HumanHead.py` | Finer head, brows, lashes |
| `HumanEyes.py` | Eyeballs, lids, tears |
| `HumanSkin.py` | Skin maps and materials |
| `HumanClothes.py`, with `Patterns`, `Drape` and `Paint` | Jumper, jeans and shoes |
| `HumanHair.py`, `HumanHairAtlas.py` | Hair cards, chains and textures |
| `HumanPacking.py` | Makes the file small |

### The movements

```bash
python3 -I Tools/mocap/fetch_100style.py
blender --background --python Assets/src/HumanMoves.py
```

The first downloads the takes that `Assets/src/HumanMoves.json` names into
`~/.cache/eacpmodels/100style`. The second cuts the clips, fits them to the
skeleton and writes `Assets/HumanMoves.glb`. To add a clip, add it to the JSON
file and run both again. `-- --sheets <folder>` after the second draws contact
sheets of the clips instead.

### Sources and licences

[Assets/LICENSE.md](../Assets/LICENSE.md) has the full text.

- **`Human.glb`, `HumanLight.glb`**: an original character, CC0 like the other assets made here. It
  starts from CC0 files: MPFB's base mesh, body targets and rigs, the MakeHuman
  system assets (teeth, tongue and a guide for the skin) and Faceunits 01 by Mika
  Suominen. MPFB's code is GPL; it is only used as a tool, and none of it is
  shipped.
- **`HumanMoves.glb`**: not CC0. Its motion is from the 100STYLE dataset, under
  CC BY 4.0. An app that ships it, or clips made from it, has to show a credit,
  for example in its about box:

> Motion from The 100STYLE Dataset by Ian Mason
> (https://zenodo.org/records/8127870, https://www.ianxmason.com/100style/),
> licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/).
> Changes: clips trimmed, turned to face ahead and retargeted to another skeleton.
