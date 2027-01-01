"""Generate Assets/OverclockMoves.glb: motion-captured moves for the Overclock demo.

Fits the CMU motion-capture takes OverclockMoves.json lists onto the skeleton of
OverclockVesperBody.glb, one glTF animation per take, skeleton only.

    python3 Tools/mocap/fetch_cmu.py
    blender --background --python Assets/src/OverclockMoves.py
    blender --background --python Assets/src/OverclockMoves.py -- \\
        --preview 14_01 --start 10 --end 16 --sheets /tmp/moves

A trial's optional "from" and "to" keep only that stretch, in seconds of the take
after its T-pose frame. --catalogue <file> also describes every take as text.

The data used in this project was obtained from mocap.cs.cmu.edu. The database was
created with funding from NSF EIA-0196217.
"""

import argparse
import json
import sys
from dataclasses import dataclass
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "Tools/blender"))

BODY = HERE / "OverclockVesperBody.glb"
MANIFEST = HERE / "OverclockMoves.json"
OUTPUT = HERE.parent / "OverclockMoves.glb"
CACHE = Path.home() / ".cache/eacpmodels/cmu-mocap"

SOURCE_RATE = 120
RATE = 60
STEP = SOURCE_RATE // RATE

X, Y, Z = np.eye(3)
SIDES = (("l", "Left"), ("r", "Right"))

SOURCE_OF = {
    "pelvis": "Hips",
    "spine_01": "LowerBack",
    "spine_02": "Spine",
    "spine_03": "Spine1",
    "neck_01": "Neck1",
    "head": "Head",
}

# The wrist's roll is on the capture's Hand joint and its bend on FingerBase,
# which sits at the same place below it.
LIMBS = {
    "clavicle": "Shoulder",
    "upperarm": "Arm",
    "lowerarm": "ForeArm",
    "hand": "FingerBase",
    "thigh": "UpLeg",
    "calf": "Leg",
    "foot": "Foot",
    "ball": "ToeBase",
}

for short, long in SIDES:
    SOURCE_OF |= {f"{bone}_{short}": long + joint for bone, joint in LIMBS.items()}


def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def dot(a, b):
    return np.sum(a * b, axis=-1, keepdims=True)


def apply(rotations, vectors):
    return np.einsum("...ij,...j->...i", rotations, vectors)


def transposed(rotations):
    return np.swapaxes(rotations, -1, -2)


def swing(a, b):
    """The smallest rotation that turns a to b."""
    a, b = np.broadcast_arrays(unit(a), unit(b))
    v = np.cross(a, b)
    k = np.zeros(v.shape[:-1] + (3, 3))
    k[..., 0, 1], k[..., 0, 2] = -v[..., 2], v[..., 1]
    k[..., 1, 0], k[..., 1, 2] = v[..., 2], -v[..., 0]
    k[..., 2, 0], k[..., 2, 1] = -v[..., 1], v[..., 0]
    c = dot(a, b)[..., None]
    return np.eye(3) + k + k @ k / np.maximum(1 + c, 1e-6)


def frame(along, across):
    along = unit(along)
    across = unit(across - dot(along, across) * along)
    return np.stack([along, across, np.cross(along, across)], axis=-1)


def degrees_between(a, b):
    return np.degrees(np.arccos(np.clip(np.dot(unit(a), unit(b)), -1, 1)))


def quaternions(rotations):
    q = np.array([Matrix(r).to_quaternion()[:] for r in rotations])
    turned = np.sum(q[1:] * q[:-1], axis=1) < 0
    return q * np.concatenate([[1], np.where(np.cumsum(turned) % 2, -1, 1)])[:, None]


@dataclass
class Rig:
    armature: object
    body: object
    order: list
    parent: dict
    rest: dict
    head: dict
    sole: dict


@dataclass
class Take:
    """The capture's joints: turns away from its T-pose, and positions."""

    turn: dict
    place: dict
    stand: dict


@dataclass
class Move:
    turn: dict
    place: dict
    lift: dict
    planted: dict
    notes: dict


def load_rig():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(BODY), bone_heuristic="BLENDER")
    armature = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    body = bpy.data.objects["vesper_body"]

    for other in list(bpy.data.objects):
        if other not in (armature, body):
            bpy.data.objects.remove(other)

    bones = list(armature.data.bones)
    order = [b.name for b in bones]
    parent = {b.name: b.parent.name if b.parent else None for b in bones}
    rest = {b.name: np.array(b.matrix_local)[:3, :3] for b in bones}
    head = {b.name: np.array(b.head_local) for b in bones}
    return Rig(armature, body, order, parent, rest, head, soles_of(body))


def strongest_groups(body):
    names = [g.name for g in body.vertex_groups]
    return [
        names[max(v.groups, key=lambda g: g.weight).group] if v.groups else ""
        for v in body.data.vertices
    ]


def soles_of(body):
    found = {}

    for vertex, group in zip(body.data.vertices, strongest_groups(body)):
        if group.startswith(("foot_", "ball_")) and vertex.co.z < 0.02:
            found.setdefault(group, []).append(vertex.co[:])

    return {group: np.array(points) for group, points in found.items()}


def read_take(path):
    known = set(bpy.data.objects)
    bpy.ops.import_anim.bvh(filepath=str(path), axis_forward="-Z", axis_up="Y")
    source = (set(bpy.data.objects) - known).pop()
    action = source.animation_data.action
    last = int(action.frame_range[1])
    pose = [source.pose.bones[name] for name in needed_joints()]
    matrices = []

    for index in [1, *range(2, last + 1, STEP)]:
        bpy.context.scene.frame_set(index)
        matrices.append([np.array(source.matrix_world @ b.matrix) for b in pose])

    bpy.data.objects.remove(source)
    bpy.data.actions.remove(action)
    matrices = np.array(matrices)
    turn, place, stand = {}, {}, {}

    for i, name in enumerate(needed_joints()):
        turns = matrices[:, i, :3, :3]
        turn[name] = turns[1:] @ turns[0].T
        place[name] = matrices[1:, i, :3, 3]
        stand[name] = matrices[0, i, :3, 3]

    return Take(turn, place, stand)


def needed_joints():
    return sorted({*SOURCE_OF.values(), "Neck", "LeftHand", "RightHand"})


def middle(places, a, b):
    return (places[a] + places[b]) / 2


def leg_length(place, thigh, calf, foot):
    return np.linalg.norm(place[calf] - place[thigh]) + np.linalg.norm(
        place[foot] - place[calf]
    )


def leg_ratio(rig, take):
    target = sum(leg_length(rig.head, f"thigh_{s}", f"calf_{s}", f"foot_{s}") for s, _ in SIDES)
    source = sum(
        leg_length(take.stand, f"{s}UpLeg", f"{s}Leg", f"{s}Foot") for _, s in SIDES
    )
    return target / source


def height_ratio(rig, take):
    target = rig.head["head"] - middle(rig.head, "foot_l", "foot_r")
    source = take.stand["Head"] - middle(take.stand, "LeftFoot", "RightFoot")
    return target[2] / source[2]


def elbow_axis(take, side):
    """The axis the captured elbow bends around, in the T-pose."""
    along = unit(take.stand[f"{side}ForeArm"] - take.stand[f"{side}Arm"])
    fore = take.place[f"{side}Hand"] - take.place[f"{side}ForeArm"]
    bent = np.cross(along, apply(transposed(take.turn[f"{side}Arm"]), unit(fore)))
    return unit(bent[np.linalg.norm(bent, axis=1) > 0.4].mean(axis=0))


def arm_alignment(rig, take, short, long):
    head, stand = rig.head, take.stand
    upper = head[f"lowerarm_{short}"] - head[f"upperarm_{short}"]
    lower = head[f"hand_{short}"] - head[f"lowerarm_{short}"]
    hinge = np.cross(upper, lower)
    axis = elbow_axis(take, long)
    source_upper = stand[f"{long}ForeArm"] - stand[f"{long}Arm"]
    source_lower = stand[f"{long}Hand"] - stand[f"{long}ForeArm"]
    palm = head[f"middle_01_{short}"] - head[f"hand_{short}"]
    to_thumb = head[f"index_01_{short}"] - head[f"pinky_01_{short}"]

    return {
        f"upperarm_{short}": frame(source_upper, axis) @ frame(upper, hinge).T,
        f"lowerarm_{short}": frame(source_lower, axis) @ frame(lower, hinge).T,
        f"hand_{short}": frame(source_lower, -Y) @ frame(palm, to_thumb).T,
    }


def leg_alignment(rig, take, short, long):
    head, stand = rig.head, take.stand
    joints = (("thigh", "UpLeg"), ("calf", "Leg"), ("foot", "Foot"), ("ball", "ToeBase"))
    found = {}

    for (bone, joint), (end, source_end) in zip(joints, joints[1:]):
        target = head[f"{end}_{short}"] - head[f"{bone}_{short}"]
        source = stand[long + source_end] - stand[long + joint]
        level = np.array([1, 1, 0 if bone == "foot" else 1])
        found[f"{bone}_{short}"] = swing(target * level, source * level)

    found[f"ball_{short}"] = found[f"foot_{short}"]
    return found


def flat_frames(take, side, scale):
    """Frames where the foot rests with its heel down."""
    ankle, toe = take.place[f"{side}Foot"] * scale, take.place[f"{side}ToeBase"] * scale
    knee = take.place[f"{side}Leg"] * scale
    speed = np.linalg.norm(np.gradient(ankle, axis=0), axis=1) * RATE
    shin = unit(knee - ankle)[:, 2]
    low = toe[:, 2] < np.percentile(toe[:, 2], 10) + 0.05
    resting = np.flatnonzero((speed < 0.2) & low & (shin > 0.75))

    if len(resting) < 15:
        return resting

    rise = (ankle - toe)[resting, 2]
    return resting[rise <= np.percentile(rise, 30)]


def align(rig, take, scale):
    """Per bone, the turn from the rig's rest pose to the capture's T-pose."""
    found = {bone: np.eye(3) for bone in SOURCE_OF}
    neck = rig.head["head"] - rig.head["neck_01"]
    found["neck_01"] = swing(neck, take.stand["Head"] - take.stand["Neck"])
    tilts = {}

    for short, long in SIDES:
        found |= arm_alignment(rig, take, short, long)
        found |= leg_alignment(rig, take, short, long)
        flat = flat_frames(take, long, scale)

        for bone, joint in ((f"foot_{short}", "Foot"), (f"ball_{short}", "ToeBase")):
            if len(flat) >= 5:
                up = unit(apply(transposed(take.turn[long + joint][flat]), Z).mean(axis=0))
                found[bone] = swing(Z, up) @ found[bone]
                tilts[bone] = round(float(degrees_between(Z, up)), 1)

    return found, tilts


def follow(rig, move, bone):
    parent = rig.parent[bone]
    offset = rig.head[bone] - rig.head[parent]
    move.place[bone] = move.place[parent] + apply(move.turn[parent], offset)


def reach_ankle(rig, move, take, short, long, goal):
    """Bend the leg so its ankle meets the captured one, keeping the knee's plane."""
    thigh, calf, foot = (f"{bone}_{short}" for bone in ("thigh", "calf", "foot"))
    hip = move.place[thigh]
    upper = np.linalg.norm(rig.head[calf] - rig.head[thigh])
    lower = np.linalg.norm(rig.head[foot] - rig.head[calf])
    span = goal - hip
    longest = (upper + lower) * 0.9995
    distance = np.clip(np.linalg.norm(span, axis=1, keepdims=True), 0.1, longest)
    along = unit(span)
    forward = unit(np.cross(along, apply(take.turn[f"{long}UpLeg"], X)))
    reach = (upper**2 + distance**2 - lower**2) / (2 * upper * distance)
    reach = np.clip(reach, -1, 1)
    knee = hip + upper * (along * reach + forward * np.sqrt(1 - reach**2))
    ankle = hip + along * distance

    for bone, end, a, b in ((thigh, calf, hip, knee), (calf, foot, knee, ankle)):
        now = apply(move.turn[bone], rig.head[end] - rig.head[bone])
        move.turn[bone] = swing(now, b - a) @ move.turn[bone]


def bend_toes(rig, move, take, short, long):
    """Hold the toes straight, and level while the heel lifts: the captured toe joint
    hardly flexes upward and at times folds them under the foot."""
    flat = flat_frames(take, long, move.notes["scale"])
    move.turn[f"ball_{short}"] = move.turn[f"foot_{short}"].copy()

    if len(flat) < 5:
        return

    for bone in (f"calf_{short}", f"foot_{short}", f"ball_{short}"):
        follow(rig, move, bone)

    ball = f"ball_{short}"
    rise = move.place[ball][:, 2] - np.median(move.place[ball][flat, 2])
    near = np.clip((0.12 - rise) / 0.08, 0, 1)
    toes = apply(move.turn[ball], -Y)
    dip = np.arcsin(np.clip(-toes[:, 2], 0, 1))
    angle = np.minimum(dip * near, np.radians(55))[:, None]
    level = toes * (1, 1, 0)
    upward = unit(Z - dot(toes, Z) * toes + 1e-9)
    bent = toes * np.cos(angle) + upward * np.sin(angle)
    standing = np.linalg.norm(level, axis=1) > 0.1
    move.turn[ball][standing] = (swing(toes, bent) @ move.turn[ball])[standing]


def fit(rig, take):
    scale = leg_ratio(rig, take)
    aligned, tilts = align(rig, take, scale)
    turn = {bone: take.turn[SOURCE_OF[bone]] @ aligned[bone] for bone in SOURCE_OF}
    hips = middle(take.place, "LeftUpLeg", "RightUpLeg") * scale
    seat = middle(rig.head, "thigh_l", "thigh_r") - rig.head["pelvis"]
    place = {"pelvis": hips - apply(turn["pelvis"], seat)}
    move = Move(turn, place, {}, {}, {"scale": scale, "foot tilts": tilts})

    for short, long in SIDES:
        follow(rig, move, f"thigh_{short}")
        goal = take.place[f"{long}Foot"] * scale
        reach_ankle(rig, move, take, short, long, goal)
        bend_toes(rig, move, take, short, long)

    for bone in rig.order:
        parent = rig.parent[bone]

        if parent in move.place:
            move.turn.setdefault(bone, move.turn[parent])
            follow(rig, move, bone)

    return move


def trim(take, move, start, end):
    """Keep the stretch from start to end seconds, both ends included."""
    frames = len(move.place["pelvis"])
    first = round((start or 0) * RATE)
    last = frames - 1 if end is None else round(end * RATE)

    if not 0 <= first < last < frames:
        raise ValueError(f"{start} to {end} s is not within {(frames - 1) / RATE:.2f} s")

    for joints in (take.turn, take.place, move.turn, move.place):
        for name in joints:
            joints[name] = joints[name][first : last + 1]


def speeds(places):
    return np.linalg.norm(np.gradient(places, axis=0), axis=1) * RATE


def planted_frames(rig, move, heights, standing):
    """Per side, the frames where that foot is nearly still at the floor's height."""
    tall = move.place["pelvis"][:, 2] - np.minimum(*heights.values())
    upright = tall > 0.6 * rig.head["pelvis"][2]
    still = {
        side: (speeds(move.place[f"ball_{side}"]) < 0.15)
        & (speeds(move.place[f"foot_{side}"]) < 0.25)
        & (upright | (not standing))
        for side in heights
    }
    lower = np.minimum(*heights.values())
    resting = lower[np.any([still[s] & (heights[s] == lower) for s in heights], axis=0)]

    if len(resting) < 15:
        return None

    level = np.median(resting)
    return {side: still[side] & (abs(heights[side] - level) < 0.05) for side in heights}


def put_on_ground(rig, move):
    """Put the planted soles' median height at 0. A take that never stands goes by
    any feet at rest, and one whose feet never rest by its soles' 5th percentile."""
    heights = sole_heights(rig, move)
    lowest = min(h.min() for h in heights.values())
    grounded_by = "standing feet"
    planted = planted_frames(rig, move, heights, True)

    if planted is None:
        grounded_by = "resting feet"
        planted = planted_frames(rig, move, heights, False)

    if planted is None:
        grounded_by = "low soles"
        ground = np.percentile(np.minimum(*heights.values()), 5)
        planted = {side: h <= ground for side, h in heights.items()}
    else:
        ground = np.median(np.concatenate([heights[s][planted[s]] for s in heights]))

    for bone in move.place:
        move.place[bone] = move.place[bone] - Z * ground

    move.lift = {side: h - ground for side, h in heights.items()}
    move.planted = planted
    move.notes["grounded by"] = grounded_by
    move.notes["hover before"] = ground - lowest


def sole_heights(rig, move):
    heights = {}

    for bone, points in rig.sole.items():
        offsets = points - rig.head[bone]
        rises = np.einsum("fj,vj->fv", move.turn[bone][:, 2], offsets)
        lowest = move.place[bone][:, 2] + rises.min(axis=1)
        side = bone[-1]
        heights[side] = np.minimum(heights.get(side, np.inf), lowest)

    return heights


def bone_rotations(rig, move, bone):
    rest = rig.rest[bone]
    parent = transposed(move.turn[rig.parent[bone]]) if rig.parent[bone] in move.turn else np.eye(3)
    return quaternions(rest.T @ parent @ move.turn[bone] @ rest)


def make_action(rig, move, name):
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    slot = action.slots.new(id_type="OBJECT", name=rig.armature.name)
    strip = action.layers.new("Layer").strips.new(type="KEYFRAME")
    curves = strip.channelbag(slot, ensure=True).fcurves

    def key(bone, channel, values):
        path = f'pose.bones["{bone}"].{channel}'

        for index, column in enumerate(np.asarray(values).T):
            points = curves.new(path, index=index).keyframe_points
            points.add(len(column))
            times = np.arange(len(column))
            points.foreach_set("co", np.stack([times, column], axis=1).ravel())
            points.foreach_set("interpolation", np.ones(len(column), dtype=np.int32))

    key("pelvis", "location", (move.place["pelvis"] - rig.head["pelvis"]) @ rig.rest["pelvis"])

    for bone in SOURCE_OF:
        key(bone, "rotation_quaternion", bone_rotations(rig, move, bone))

    return action


def show(rig, action):
    data = rig.armature.animation_data or rig.armature.animation_data_create()
    data.action = action
    data.action_slot = action.slots[0]


COMPARED = {
    "head": "Head",
    "hand_l": "LeftHand",
    "hand_r": "RightHand",
    "foot_l": "LeftFoot",
    "foot_r": "RightFoot",
}


def report(rig, take, move, name):
    frames = len(move.place["pelvis"])
    scale = height_ratio(rig, take)
    centre = middle(take.place, "LeftUpLeg", "RightUpLeg")
    seat = middle(move.place, "thigh_l", "thigh_r")
    print(
        f"{name}: {(frames - 1) / RATE:.2f} s, {frames} keys on "
        f"{len(SOURCE_OF)} joints, leg scale {move.notes['scale']:.4f}, height "
        f"scale {scale:.4f}, foot tilts {move.notes['foot tilts']}"
    )

    for bone, joint in COMPARED.items():
        by_height, by_legs = (
            100 * np.linalg.norm(
                (take.place[joint] - centre) * ratio - (move.place[bone] - seat), axis=1
            )
            for ratio in (scale, move.notes["scale"])
        )
        print(
            f"  {bone:7} mean {by_height.mean():5.1f} cm, worst {by_height.max():5.1f} cm "
            f"at {by_height.argmax() / RATE:.2f} s; at leg scale mean "
            f"{by_legs.mean():5.1f} cm, worst {by_legs.max():5.1f} cm"
        )

    for side, lift in move.lift.items():
        planted = move.planted[side]
        rest = np.percentile(lift[planted], [10, 50, 90]) * 100 if planted.any() else []
        print(
            f"  sole_{side}  lowest {lift.min() * 100:.1f} cm at "
            f"{lift.argmin() / RATE:.2f} s, highest "
            f"{lift.max() * 100:.1f} cm at {lift.argmax() / RATE:.2f} s, planted "
            f"{planted.sum() / RATE:.2f} s at {np.round(rest, 1)} cm"
        )

    rest = np.concatenate([move.lift[s][move.planted[s]] for s in move.lift])
    lower = np.minimum(*move.lift.values())
    print(
        f"  ground {name} by {move.notes['grounded by']}: planted median "
        f"{move.notes['hover before'] * 100:.1f} cm before, {np.median(rest) * 100:.1f} cm "
        f"after, deepest sole {lower.min() * 100:.1f} cm, under -2 cm for "
        f"{(lower < -0.02).mean() * 100:.0f}% of the take"
    )

    facing = apply(move.turn["pelvis"][0], -Y)
    start = move.place["pelvis"][0]
    travel = np.ptp(move.place["pelvis"], axis=0)
    print(
        f"  start facing glTF x {facing[0]:.2f} z {-facing[1]:.2f}, pelvis x "
        f"{start[0]:.2f} y {start[2]:.2f} z {-start[1]:.2f}, spans "
        f"{travel[0]:.2f} by {travel[1]:.2f} m, pelvis height "
        f"{move.place['pelvis'][:, 2].min():.2f} to {move.place['pelvis'][:, 2].max():.2f} m"
    )
    lowest = {b: p[:, 2].min() for b, p in move.place.items() if not b.startswith(("foot", "ball"))}
    bone = min(lowest, key=lowest.get)
    print(f"  lowest other joint {bone} at {lowest[bone] * 100:.1f} cm")


def fastest(move, bone):
    found = {side: speeds(move.place[f"{bone}_{side}"]) for side in ("l", "r")}
    side = max(found, key=lambda s: found[s].max())
    name = {"l": "left", "r": "right"}[side]
    return f"{name} {found[side].max():.1f} m/s at {found[side].argmax() / RATE:.2f} s"


def exported_bytes(move):
    """A time, the pelvis' place and every joint's quaternion per key, as floats."""
    return 4 * (1 + 3 + 4 * len(SOURCE_OF)) * len(move.place["pelvis"])


def catalogue_entry(trial, move):
    pelvis = move.place["pelvis"]
    level = pelvis * (1, 1, 0)
    path = np.linalg.norm(np.diff(level, axis=0), axis=1).sum()
    stretch = ""

    if "from" in trial or "to" in trial:
        stretch = f", from {trial.get('from', 0)} s to {trial.get('to', 'the end')} of the take"

    return "\n".join(
        (
            f"cmu_{trial['id']}  {trial['description']}",
            f"  length        {(len(pelvis) - 1) / RATE:.2f} s{stretch}, "
            f"{exported_bytes(move) / 1e6:.2f} MB",
            f"  pelvis        travels {path:.2f} m, ends "
            f"{np.linalg.norm(level[-1] - level[0]):.2f} m from its start, height "
            f"{pelvis[:, 2].min():.2f} to {pelvis[:, 2].max():.2f} m",
            f"  fastest hand  {fastest(move, 'hand')}",
            f"  fastest foot  {fastest(move, 'ball')}",
        )
    )


def write_catalogue(trials, moves, path):
    seconds = sum((len(m.place["pelvis"]) - 1) / RATE for m in moves.values())
    entries = [catalogue_entry(t, moves[f"cmu_{t['id']}"]) for t in trials]
    entries.insert(0, f"{len(trials)} takes, {seconds:.1f} s")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n\n".join(entries) + "\n", encoding="utf-8")


def export(rig, path):
    from export_gltf import record_blender_version

    bpy.data.objects.remove(rig.body)
    bpy.context.scene.render.fps = RATE
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(path),
        export_format="GLB",
        export_yup=True,
        export_animations=True,
        export_animation_mode="ACTIONS",
        export_force_sampling=False,
        export_optimize_animation_size=False,
        export_rest_position_armature=True,
        export_skins=True,
        export_materials="NONE",
        export_cameras=False,
        export_lights=False,
    )
    record_blender_version(path)


def check_export(rig, moves, path):
    """Import the file again and compare its poses with the ones written."""
    head = dict(rig.head)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = RATE
    bpy.ops.import_scene.gltf(filepath=str(path), bone_heuristic="BLENDER")
    armature = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    drift = max(
        np.linalg.norm(np.array(armature.data.bones[b].head_local) - p) for b, p in head.items()
    )
    print(f"imported again: {len(bpy.data.actions)} animations, rest pose off by {drift:.6f} m")

    if len(bpy.data.actions) != len(moves):
        raise RuntimeError(f"{path} has {len(bpy.data.actions)} animations, not {len(moves)}")

    for name, move in moves.items():
        action = next(a for a in bpy.data.actions if a.name.startswith(name))
        armature.animation_data.action = action
        armature.animation_data.action_slot = action.slots[0]
        worst = 0

        for index in np.linspace(0, len(move.place["pelvis"]) - 1, 12).astype(int):
            bpy.context.scene.frame_set(int(index))

            for bone in ("head", "hand_l", "hand_r", "ball_l", "ball_r", "index_03_l"):
                place = armature.matrix_world @ armature.pose.bones[bone].head
                worst = max(worst, np.linalg.norm(np.array(place) - move.place[bone][index]))

        first, last = action.frame_range
        print(f"  {name}: {first / RATE:.2f} to {last / RATE:.2f} s, poses off by {worst:.6f} m")

        if abs(first) > 0.01 or abs(last - len(move.place["pelvis"]) + 1) > 0.01 or worst > 0.001:
            raise RuntimeError(f"{name} does not match the move it was written from")


PREVIEW_POSES = 8
PREVIEW_CELL = 1.7
PREVIEW_ROW = 2.1


def flat_material(name, colour):
    material = bpy.data.materials.new(name)
    material.diffuse_color = (*colour, 1)
    material.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (*colour, 1)
    material.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 1
    return material


def colour_sides(body):
    """Paint the left limbs blue and the right ones orange."""
    body.data.materials.clear()

    for name, colour in (
        ("middle", (0.6, 0.6, 0.6)),
        ("left", (0.15, 0.35, 0.8)),
        ("right", (0.85, 0.35, 0.1)),
    ):
        body.data.materials.append(flat_material(name, colour))

    slots = [1 if g.endswith("_l") else 2 if g.endswith("_r") else 0 for g in strongest_groups(body)]

    for polygon in body.data.polygons:
        polygon.material_index = slots[polygon.vertices[0]]


def pose_copy(body, turn, centre, cell):
    evaluated = body.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = bpy.data.meshes.new_from_object(evaluated)
    mesh.transform(Matrix.Translation(cell) @ Matrix(turn).to_4x4() @ Matrix.Translation(-centre))
    copy = bpy.data.objects.new("pose", mesh)
    bpy.context.scene.collection.objects.link(copy)


def add_ground(width, height):
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, height - 0.01))
    line = bpy.context.object
    line.scale = (width, 3, 0.02)
    line.data.materials.append(flat_material("ground", (0.05, 0.05, 0.05)))


def light_preview(scene):
    world = bpy.data.worlds.new("World")
    scene.world = world
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.8, 0.8, 0.8, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = 0.5

    for rotation, energy in (((0.7, 0.3, 0), 2.0), ((1.4, 0, -0.3), 1.5)):
        bpy.ops.object.light_add(type="SUN", rotation=rotation)
        bpy.context.object.data.energy = energy


def preview(rig, move, trial, start, end, folder):
    """Two rows of poses: from the fighter's right, facing the image's right, and
    from the front. Both views are fixed to the way the first pose faces."""
    scene = bpy.context.scene
    last = len(move.place["pelvis"]) - 1
    first = min(int(start * RATE), last)
    final = last if end is None else min(int(end * RATE), last)
    indices = np.linspace(first, final, PREVIEW_POSES).astype(int)
    colour_sides(rig.body)
    facing = apply(move.turn["pelvis"][first], -Y) * (1, 1, 0)
    width = PREVIEW_CELL * PREVIEW_POSES

    for column, index in enumerate(indices):
        scene.frame_set(int(index))
        centre = Vector(move.place["pelvis"][index] * (1, 1, 0))
        across = (column - (PREVIEW_POSES - 1) / 2) * PREVIEW_CELL

        for row, towards in enumerate((-Y, X)):
            cell = Vector((across, 0, row * PREVIEW_ROW))
            pose_copy(rig.body, swing(facing, towards), centre, cell)

    rig.body.hide_render = True

    for row in range(2):
        add_ground(width, row * PREVIEW_ROW)

    light_preview(scene)
    bpy.ops.object.camera_add(location=(0, -20, PREVIEW_ROW - 0.05), rotation=(np.pi / 2, 0, 0))
    scene.camera = bpy.context.object
    scene.camera.data.type = "ORTHO"
    scene.camera.data.ortho_scale = width
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 12
    scene.cycles.use_denoising = False
    scene.view_settings.view_transform = "Standard"
    scene.render.resolution_x = 2000
    scene.render.resolution_y = int(2000 * 2 * PREVIEW_ROW / width)
    path = folder.resolve() / f"cmu_{trial}_{first / RATE:.1f}-{final / RATE:.1f}s.png"
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
    print(f"{path}: poses at {', '.join(f'{i / RATE:.2f}' for i in indices)} s")


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(prog="OverclockMoves.py")
    parser.add_argument("--manifest", type=Path, default=MANIFEST)
    parser.add_argument("--cache", type=Path, default=CACHE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument(
        "--preview",
        nargs="+",
        metavar="TRIAL",
        help="Render a contact sheet of these takes instead of exporting.",
    )
    parser.add_argument("--start", type=float, default=0.0, help="Seconds into the take.")
    parser.add_argument("--end", type=float, help="Seconds into the take.")
    parser.add_argument("--sheets", type=Path, default=Path("."), help="Folder for the sheets.")
    parser.add_argument("--catalogue", type=Path, help="Also describe every take in this text file.")
    return parser.parse_args(argv)


def fitted(rig, cache, trial):
    take = read_take(cache / f"{trial['id']}.bvh")
    move = fit(rig, take)
    trim(take, move, trial.get("from"), trial.get("to"))
    put_on_ground(rig, move)
    report(rig, take, move, f"cmu_{trial['id']}")
    return move


def main():
    args = parse_args()
    trials = json.loads(args.manifest.read_text(encoding="utf-8"))["trials"]

    if args.preview:
        listed = {trial["id"]: trial for trial in trials}

        for name in args.preview:
            rig = load_rig()
            move = fitted(rig, args.cache, listed.get(name, {"id": name}))
            show(rig, make_action(rig, move, f"cmu_{name}"))
            preview(rig, move, name, args.start, args.end, args.sheets)

        return

    rig = load_rig()
    moves = {}

    for trial in trials:
        name = f"cmu_{trial['id']}"
        moves[name] = fitted(rig, args.cache, trial)
        show(rig, make_action(rig, moves[name], name))

    if args.catalogue:
        write_catalogue(trials, moves, args.catalogue)

    export(rig, args.output)
    print(f"{args.output}: {args.output.stat().st_size / 1e6:.2f} MB")
    check_export(rig, moves, args.output)


if __name__ == "__main__":
    main()
