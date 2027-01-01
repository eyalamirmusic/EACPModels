"""Read a BVH motion capture file with numpy alone."""

from dataclasses import dataclass
from pathlib import Path

import numpy as np

AXES = {"X": 0, "Y": 1, "Z": 2}


@dataclass
class Joint:
    name: str
    parent: int
    offset: np.ndarray
    channels: list


@dataclass
class Motion:
    """Every joint's turn and place in the file's own space, by frame, and its place
    in the file's rest pose, where no joint is turned."""

    rate: float
    turn: dict
    place: dict
    rest: dict


def read_joints(lines) -> list:
    joints, open_joints = [], []

    for line in lines:
        words = line.split()

        if not words or words[0] in ("HIERARCHY", "{"):
            continue

        if words[0] == "MOTION":
            return joints

        if words[0] in ("ROOT", "JOINT", "End"):
            name = words[1] if words[0] != "End" else f"{joints[open_joints[-1]].name} end"
            parent = open_joints[-1] if open_joints else -1
            open_joints.append(len(joints))
            joints.append(Joint(name, parent, np.zeros(3), []))
        elif words[0] == "OFFSET":
            joints[open_joints[-1]].offset = np.array([float(w) for w in words[1:4]])
        elif words[0] == "CHANNELS":
            joints[open_joints[-1]].channels = words[2:]
        elif words[0] == "}":
            open_joints.pop()

    raise ValueError("The file has no MOTION section")


def turns_about(axis: int, degrees: np.ndarray) -> np.ndarray:
    angle = np.radians(degrees)
    b, c = (axis + 1) % 3, (axis + 2) % 3
    turns = np.zeros((len(angle), 3, 3))
    turns[:, axis, axis] = 1
    turns[:, b, b] = turns[:, c, c] = np.cos(angle)
    turns[:, c, b] = np.sin(angle)
    turns[:, b, c] = -np.sin(angle)
    return turns


def read_bvh(path: Path) -> Motion:
    with open(path, encoding="ascii") as lines:
        joints = read_joints(lines)
        count = int(next(lines).split(":")[1])
        rate = 1 / float(next(lines).split(":")[1])
        values = np.loadtxt(lines, ndmin=2)

    if values.shape != (count, sum(len(j.channels) for j in joints)):
        raise ValueError(f"{path} has {values.shape} values, not {count} whole frames")

    if not np.isfinite(values).all():
        raise ValueError(f"{path} has values that are not numbers")

    turns, places, rests = [], [], []
    column = 0

    for joint in joints:
        place = np.tile(joint.offset, (count, 1))
        turn = np.tile(np.eye(3), (count, 1, 1))

        for channel in joint.channels:
            axis = AXES[channel[0]]

            if channel.endswith("position"):
                place[:, axis] = values[:, column]
            else:
                turn = turn @ turns_about(axis, values[:, column])

            column += 1

        rest = joint.offset

        if joint.parent >= 0:
            parent_turn = turns[joint.parent]
            place = places[joint.parent] + np.einsum("fij,fj->fi", parent_turn, place)
            turn = parent_turn @ turn
            rest = rests[joint.parent] + rest

        turns.append(turn)
        places.append(place)
        rests.append(rest)

    names = [j.name for j in joints]
    return Motion(
        rate, dict(zip(names, turns)), dict(zip(names, places)), dict(zip(names, rests))
    )
