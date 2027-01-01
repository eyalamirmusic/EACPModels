# Human movement and models plan

Goal: make the library useful to any code that animates people, not only to our
own demos and characters. Started 2027-01-01 from `main` at 2001201.

The library already has smooth transitions, foot locking, arm and leg IK, gaze,
idle life, hair, ragdolls and hit reactions (`docs/human.md`). The steps below
fill the gaps, in order.

This file used to hold the web performance plan, with its open checks and
follow-ups: `git show 2001201:plan.md`.

## Steps

1. **Motion quality checks** (done). Measure foot sliding, knee jerks,
   body parts passing through each other, ground clearance and loop seams, in the
   library and with tests. Much of it exists in the demos:
   - [x] Foot sliding and knee jerks, from `Apps/Human/MovementReport.cpp`.
   - [x] Overlap, clearance and seams, from `Apps/Overclock/MoveChecks.cpp`.
   - [x] Both demos use the library's checks and keep no copy.
2. **Humanoid bone mapping and better retargeting** (done). A character no
   longer has to use our exact bone names or face +z.
   - [x] Recognise the bone names of Mixamo, Rigify and similar rigs, with a way
         to name bones by hand, and report what is missing. Not covered: 3ds Max
         Biped, Reallusion, and Rigify exports with the limbs loose at the root.
   - [x] Retarget between different rest poses, facing directions and
         proportions.
   - [x] `HumanPerformer` and its layers on characters that rest turned or z-up.
         Characters in centimetres must be scaled to metres first.
   - Overclock's captured fight now accepts slides up to 25 cm, as "Vesper
     answers" slides 20 cm since Warden's arms are aligned correctly.
3. **Motion capture import (BVH).** Only `Tools/mocap/bvh.py` reads it today.
   With step 2, a raw capture can play on any character. FBX stays with Blender.
   Handle files whose hips rest at the origin but move at real height: those
   bodies come out too high today.
4. **Body deformation helpers.** Twist bones for forearms and thighs, and
   corrective shapes driven by joint angle. Overclock has both as private code
   (`Apps/Overclock/Fighter.cpp`).
5. **Layers and bone masks.** Wave while walking, aim while running.
   `HumanPerformer`'s layers are a fixed set.
6. **Locomotion.** Follow a path, start, stop, turn, and fit the stride to the
   requested speed. Then connect `HumanPerformer` to the uneven-ground support in
   `HeldFeet` for slopes and stairs.
7. **Holding and touching things.** Grips, fingers that close around an object,
   two hands on one prop. Overclock's grips are a start.

## Later, as bigger projects

- **Speech and expressions**: the face only looks and blinks.
- **Cloth simulation**: clothes are not simulated.
- **Crowds**: shared skinning, and cheaper animation at a distance.
- **Full-body IK and balance**: reaching that moves the whole body, and
  recovering from a push.
- **Motion matching**: needs a large capture library, so after steps 2, 3 and 6.
