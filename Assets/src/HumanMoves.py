"""Generate Assets/HumanMoves.glb: everyday motion-captured moves for a human.

Fits the stretches of the 100STYLE takes that HumanMoves.json names onto the same
skeleton as OverclockMoves.py and with its code, one glTF animation per clip,
skeleton only. Every clip starts over the origin, facing glTF's +z.

    python3 -I Tools/mocap/fetch_100style.py
    blender --background --python Assets/src/HumanMoves.py
    blender --background --python Assets/src/HumanMoves.py -- --sheets /tmp/moves

A clip's "from" and "to" are seconds of its whole file. "facingOver" is how many
seconds from its start its heading is averaged over, a stride for one that starts
walking. Its "loop" is in seconds of the clip.

The 100STYLE Dataset - Ian Mason, CC BY 4.0.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1] / "Tools/mocap"))

import OverclockMoves as fitting
from bvh import read_bvh

MANIFEST = HERE / "HumanMoves.json"
OUTPUT = HERE.parent / "HumanMoves.glb"
CACHE = Path.home() / ".cache/eacpmodels/100style"
RATE = fitting.RATE

# What each joint the fitting reads is called in 100STYLE. Its chest has a joint
# more than the skeleton, and its wrist both bends and rolls.
CAPTURED = {
    "Hips": "Hips",
    "LowerBack": "Chest",
    "Spine": "Chest2",
    "Spine1": "Chest4",
    "Neck": "Neck",
    "Neck1": "Neck",
    "Head": "Head",
}

CAPTURED_LIMBS = {
    "Shoulder": "Collar",
    "Arm": "Shoulder",
    "ForeArm": "Elbow",
    "Hand": "Wrist",
    "FingerBase": "Wrist",
    "UpLeg": "Hip",
    "Leg": "Knee",
    "Foot": "Ankle",
    "ToeBase": "Toe",
}

for side in ("Left", "Right"):
    CAPTURED |= {side + ours: side + theirs for ours, theirs in CAPTURED_LIMBS.items()}

# From the file's y up, in centimetres, to Blender's z up, in metres.
UPRIGHT = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]])
METRES = 0.01


def read_take(path):
    """The whole file. Its rest pose is the T-pose every turn is measured from."""
    motion = read_bvh(path)

    if abs(motion.rate - RATE) > 0.01:
        raise ValueError(f"{path} has {motion.rate} frames a second, not {RATE}")

    return fitting.Take(
        {ours: UPRIGHT @ motion.turn[theirs] @ UPRIGHT.T for ours, theirs in CAPTURED.items()},
        {ours: motion.place[theirs] @ UPRIGHT.T * METRES for ours, theirs in CAPTURED.items()},
        {ours: UPRIGHT @ motion.rest[theirs] * METRES for ours, theirs in CAPTURED.items()},
    )


def start_at_origin(take, move, seconds):
    """Turn and shift the clip so that it starts over the origin, facing ahead."""
    frames = max(1, round(seconds * RATE))
    hips = (move.place["thigh_l"] - move.place["thigh_r"])[:frames] * (1, 1, 0)
    turn = fitting.swing(fitting.unit(hips).mean(axis=0), fitting.X)
    scale = move.notes["scale"]
    start = move.place["pelvis"][0] * (1, 1, 0)

    for joints, origin in ((take.place, start / scale), (move.place, start)):
        for name in joints:
            joints[name] = fitting.apply(turn, joints[name] - origin)

    for joints in (take.turn, move.turn):
        for name in joints:
            joints[name] = turn @ joints[name]


def fitted(rig, cache, clip):
    take = read_take(cache / f"{clip['take']}.bvh")
    move = fitting.fit(rig, take)
    fitting.trim(take, move, clip["from"], clip["to"])
    start_at_origin(take, move, clip.get("facingOver", 0.1))
    fitting.put_on_ground(rig, move)
    fitting.report(rig, take, move, clip["name"])
    report_motion(move)
    report_sliding(rig, move)
    return move


def report_motion(move):
    """The quickest turn and the sharpest change of speed between frames."""
    turns = {}

    for bone in fitting.SOURCE_OF:
        between = fitting.transposed(move.turn[bone][:-1]) @ move.turn[bone][1:]
        cosine = (np.trace(between, axis1=1, axis2=2) - 1) / 2
        turns[bone] = np.degrees(np.arccos(np.clip(cosine, -1, 1)))

    jerks = {
        bone: np.linalg.norm(np.diff(move.place[bone], n=2, axis=0), axis=1)
        for bone in fitting.SOURCE_OF
    }
    turned = max(turns, key=lambda b: turns[b].max())
    jerked = max(jerks, key=lambda b: jerks[b].max())
    print(
        f"  between frames: {turned} turns up to {turns[turned].max():.1f} degrees at "
        f"{turns[turned].argmax() / RATE:.2f} s, {jerked} changes its step by up to "
        f"{jerks[jerked].max() * 1000:.1f} mm at {jerks[jerked].argmax() / RATE:.2f} s"
    )


def sole_spots(rig, move, side):
    """The heel's and the ball's lowest skin, which carry the foot in turn."""
    foot, ball = rig.sole[f"foot_{side}"], rig.sole[f"ball_{side}"]
    corners = {
        "heel": (f"foot_{side}", foot[foot[:, 1] > np.percentile(foot[:, 1], 75)].mean(axis=0)),
        "ball": (f"ball_{side}", ball[ball[:, 1] > np.percentile(ball[:, 1], 75)].mean(axis=0)),
    }
    return {
        name: move.place[bone] + fitting.apply(move.turn[bone], spot - rig.head[bone])
        for name, (bone, spot) in corners.items()
    }


def stretches(mask):
    edges = np.flatnonzero(np.diff(np.concatenate([[0], mask.astype(int), [0]])))
    return zip(edges[::2], edges[1::2])


def report_sliding(rig, move):
    """How a heel or a ball moves along the ground while it bears the foot: within a
    centimetre of where it usually rests and slower than half a metre a second, which
    leaves out a foot swinging by, for a tenth of a second or more. The two frames at
    each end of that are its landing and its lifting and do not count."""
    speeds, drifts = [], []

    for side in ("l", "r"):
        planted = move.planted[side]

        for name, spot in sole_spots(rig, move, side).items():
            level = spot * (1, 1, 0)
            rest = np.median(spot[planted, 2]) if planted.any() else spot[:, 2].min()
            speed = fitting.speeds(level)
            down = (spot[:, 2] - rest < 0.01) & (speed < 0.5)

            for first, end in stretches(down):
                if end - first < 6:
                    continue

                kept = range(first + 2, end - 2)
                where = f"{name}_{side}"
                speeds += [(speed[i] * 100, i / RATE, where) for i in kept]
                drift = np.linalg.norm(level[kept[-1]] - level[kept[0]]) * 100
                drifts.append((drift, kept[0] / RATE, where))

    found = np.array([s[0] for s in speeds])
    (fastest, when, where), (furthest, start, slid) = max(speeds), max(drifts)
    print(
        f"  sliding: median {np.median(found):.1f} cm/s, 95th percentile "
        f"{np.percentile(found, 95):.1f}, worst {fastest:.1f} at {when:.2f} s on {where}; "
        f"over {len(drifts)} contacts median {np.median([d[0] for d in drifts]):.1f} cm, "
        f"worst {furthest:.1f} cm from {start:.2f} s on {slid}"
    )


def write_sheets(clips, cache, folder):
    folder.mkdir(parents=True, exist_ok=True)

    for clip in clips:
        name = clip["name"]
        rig = fitting.load_rig()
        move = fitted(rig, cache, clip)
        fitting.show(rig, fitting.make_action(rig, move, name))
        fitting.preview(rig, move, name, 0, None, folder)
        sheet = next(folder.glob(f"cmu_{name}_[0-9]*.png"))
        sheet.replace(folder / f"{name}.png")


def mark_loops(clips, path):
    """Write each clip's loop into its animation's extras, for HumanPerformer."""
    from export_gltf import read_glb_document, write_glb_document

    loops = {clip["name"]: clip["loop"] for clip in clips if "loop" in clip}
    document, rest = read_glb_document(path)

    for animation in document["animations"]:
        if loop := loops.get(animation["name"]):
            animation.setdefault("extras", {})["loop"] = [loop["from"], loop["to"]]

    write_glb_document(path, document, rest)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(prog="HumanMoves.py")
    parser.add_argument("--manifest", type=Path, default=MANIFEST)
    parser.add_argument("--cache", type=Path, default=CACHE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument(
        "--sheets", type=Path, help="Render a contact sheet per clip here instead of exporting."
    )
    return parser.parse_args(argv)


def main():
    args = parse_args()
    clips = json.loads(args.manifest.read_text(encoding="utf-8"))["clips"]

    if args.sheets:
        write_sheets(clips, args.cache, args.sheets)
        return

    rig = fitting.load_rig()
    moves = {}

    for clip in clips:
        name = clip["name"]
        moves[name] = fitted(rig, args.cache, clip)
        fitting.show(rig, fitting.make_action(rig, moves[name], name))

    fitting.export(rig, args.output)
    mark_loops(clips, args.output)
    print(f"{args.output}: {args.output.stat().st_size / 1e6:.2f} MB")
    fitting.check_export(rig, moves, args.output)


if __name__ == "__main__":
    main()
