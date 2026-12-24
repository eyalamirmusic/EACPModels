"""Generate Assets/RacewayCircuit.glb: the Raceway demo's circuit (CC0).

A fictional clockwise circuit in rolling, wooded country: a grandstand
straight, a hairpin at the end of a heavy braking zone, a fast sweeper, an S
section and a banked last corner.

Layout. The centre line is a polygon with rounded corners (CORNER_POLYGON)
smoothed so that its curvature is continuous, sampled at stations about a metre
apart. `track` (Track) holds a station's place, left vector, height and bank;
everything else is placed by (s, u): metres along the lap from the start line
and metres to the left of the centre line. The node `Track` carries every
fourth station as extras `racewayLayout` (glTF axes), with the racing line as
`racingLine`, one u per point.

Placing things from another module, in Blender's Z-up axes:
- `track.surface(s, u)`: points on the road and its shoulders;
- `track.nearest(x, y)`: (s, u) of the closest point of the centre line;
- `ground_height(x, y)`: the landscape, flattened over PADS;
- `PADS`: the flat places left for stands and the pit building;
- `track.corner(name)`: a corner's s0, s1, centre, radius and turn;
- `barrier_offset(s, side)`: where the barrier stands, metres from the centre;
- `Soup`, `add_box`, `make_mesh`, `place`, `Materials`: mesh building.

Road detail. The renderer has no decals, so there are three layers: a tiling
asphalt of aggregate with its normal map, a vertex colour carrying what is
metres wide (racing line, lanes, patches), and thin blended meshes 3 to 5 mm
above it for what is sharp (rubber, skid marks, paint, cracks, oil, marbles).
The rubber wears the asphalt's normal map through a second UV set.

RacewayStadium.py, beside this file, adds the stands, the crowd, the pits and
what stands beside and over the road; its file is a dependency of the export.

Repeated parts are linked duplicates, which the export hook gathers into one
EXT_mesh_gpu_instancing node for each mesh. The hook also replaces the PNGs by
Basis Universal KTX2 images, as SunkenTemple.py does, writes the layout extras
and lets light through the leaves. It finds basisu through EACP_MODELS_BASISU.
Export with --quantize --meshopt.

A Blender point (x, y, z) lands at glTF (x, z, -y).
"""

import atexit
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import traceback
import types
import zlib
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parent))
import RacewayStadium

TAU = 2.0 * math.pi
HOOK_MODULE = "eacp_raceway_circuit_gltf_hooks"
TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="raceway-textures-"))
atexit.register(shutil.rmtree, TEXTURE_DIRECTORY, ignore_errors=True)

HALF_WIDTH = 6.0
START_X = -70.0
LAYOUT_STEP = 4
CHUNK = 96
LEFT, RIGHT = 1, -1

# (name, x, y, radius): the corners of the rounded polygon, in race direction.
CORNER_POLYGON = [
    ("hairpin", 285.0, 0.0, 23.0),
    ("kink", 20.0, -153.0, 75.0),
    ("sweeper", 82.0, -425.0, 98.0),
    ("ess1", -95.0, -425.0, 58.0),
    ("ess2", -180.0, -318.0, 58.0),
    ("ess3", -300.0, -335.0, 62.0),
    ("last", -372.0, 0.0, 76.0),
]

# (corner, how far through it, height): the elevation between is smooth.
ELEVATION = [("hairpin", 0.9, 0.0), ("kink", 0.5, -6.0), ("sweeper", 0.1, -10.0),
             ("sweeper", 0.9, -11.0), ("ess1", 0.5, -8.0), ("ess2", 0.5, -1.5),
             ("ess3", 0.5, 4.0), ("last", 0.0, 3.6), ("last", 0.55, 0.9),
             ("last", 0.95, 0.0)]

BANKS = {"hairpin": 3.0, "kink": 3.0, "sweeper": 4.5, "ess1": 2.5, "ess2": 2.5,
         "ess3": 2.5, "last": 9.0}


def array_rng(*names) -> np.random.Generator:
    return np.random.default_rng(zlib.crc32("/".join(map(str, names)).encode()))


def smooth(values, low: float, high: float):
    """0 at low, 1 at high (which may be the lower), smooth between."""
    share = np.clip((np.asarray(values) - low) / (high - low), 0.0, 1.0)
    return share * share * (3.0 - 2.0 * share)


def mix(a, b, share):
    a, b, share = np.asarray(a), np.asarray(b), np.asarray(share)
    if a.shape[-1:] == (3,) and share.ndim and share.shape[-1:] != (1,):
        share = share[..., None]
    return a + (b - a) * share


def periodic_blur(values, deviation: float):
    """A Gaussian blur round the lap, deviation in samples."""
    values = np.asarray(values, float)
    frequency = np.fft.rfftfreq(len(values))
    reach = np.exp(-2.0 * (math.pi * deviation * frequency) ** 2)
    reach = reach.reshape((-1,) + (1,) * (values.ndim - 1))
    return np.fft.irfft(np.fft.rfft(values, axis=0) * reach, n=len(values), axis=0)


# --- Layout -----------------------------------------------------------------


@dataclass
class Corner:
    """An arc of the layout: the lap distances it lies between, its centre,
    and its turn in radians, negative to the right."""

    name: str
    s0: float
    s1: float
    centre: tuple
    radius: float
    turn: float

    def at(self, share: float) -> float:
        return self.s0 + (self.s1 - self.s0) * share

    @property
    def outside(self) -> int:
        return LEFT if self.turn < 0.0 else RIGHT


def resampled(points, count: int):
    closed = np.vstack([points, points[:1]])
    lengths = np.linalg.norm(np.diff(closed, axis=0), axis=1)
    along = np.concatenate([[0.0], np.cumsum(lengths)])
    wanted = np.arange(count) * along[-1] / count
    return np.stack([np.interp(wanted, along, closed[:, k]) for k in (0, 1)], 1), along[-1]


class Track:
    def __init__(self):
        points, arcs = self.rounded_polygon()
        dense, length = resampled(points, 8192)
        dense = periodic_blur(dense, 9.0 * 8192 / length)
        for _ in range(3):
            dense, length = resampled(dense, 8192)
        self.count = LAYOUT_STEP * round(length / LAYOUT_STEP)
        on_straight = np.where(np.abs(dense[:, 1]) < 1.0, dense[:, 0], 1e9)
        first = int(np.argmin(np.abs(on_straight - START_X)))
        dense = np.roll(dense, -first, axis=0)
        self.centre, self.length = resampled(dense, self.count)
        self.step = self.length / self.count
        self.s = np.arange(self.count) * self.step

        ahead = np.roll(self.centre, -1, 0) - np.roll(self.centre, 1, 0)
        self.forward = ahead / np.linalg.norm(ahead, axis=1, keepdims=True)
        self.left = np.stack([-self.forward[:, 1], self.forward[:, 0]], 1)
        heading = np.unwrap(np.arctan2(self.forward[:, 1], self.forward[:, 0]))
        turned = np.roll(heading, -1) - np.roll(heading, 1)
        self.curvature = (np.mod(turned + math.pi, TAU) - math.pi) / (2.0 * self.step)

        self.corners = [self.placed(*arc) for arc in arcs]
        self.z = self.elevation()
        self.bank = self.banking()
        self.level = self.levelling()
        self.line = self.racing_line()

    @staticmethod
    def rounded_polygon():
        corners = [(name, np.array([x, y]), r) for name, x, y, r in CORNER_POLYGON]
        points, arcs = [], []
        for k, (name, at, radius) in enumerate(corners):
            before, after = corners[k - 1][1], corners[(k + 1) % len(corners)][1]
            way_in = (at - before) / np.linalg.norm(at - before)
            way_out = (after - at) / np.linalg.norm(after - at)
            turn = math.atan2(way_in[0] * way_out[1] - way_in[1] * way_out[0],
                              float(way_in @ way_out))
            start = at - way_in * radius * math.tan(abs(turn) / 2.0)
            side = math.copysign(1.0, turn) * np.array([-way_in[1], way_in[0]])
            centre = start + side * radius
            steps = max(int(radius * abs(turn) / 0.5), 2)
            for angle in np.linspace(0.0, turn, steps):
                c, s = math.cos(angle), math.sin(angle)
                offset = -side * radius
                points.append(centre + np.array([offset[0] * c - offset[1] * s,
                                                 offset[0] * s + offset[1] * c]))
            arcs.append((name, start, points[-1], centre, radius, turn))
        return np.array(points), arcs

    def placed(self, name, start, end, centre, radius, turn) -> Corner:
        s0 = float(self.nearest(*start)[0])
        s1 = float(self.nearest(*end)[0])
        return Corner(name, s0, s1, tuple(centre), radius, turn)

    def corner(self, name: str) -> Corner:
        return next(corner for corner in self.corners if corner.name == name)

    def elevation(self):
        keys = [(self.corner(name).at(share), z) for name, share, z in ELEVATION]
        at, z = zip(*sorted(keys))
        rough = np.interp(self.s, at, z, period=self.length)
        return periodic_blur(rough, 28.0 / self.step)

    def banking(self):
        total = np.zeros(self.count)
        for corner in self.corners:
            peak = -math.copysign(math.radians(BANKS[corner.name]), corner.turn)
            total += peak * self.window(corner.s0 + 8.0, corner.s1 - 8.0, 26.0)
        return periodic_blur(total, 6.0 / self.step)

    def window(self, start: float, end: float, ramp: float):
        """Over the stations, 1 from start to end, falling to 0 over ramp
        metres outside them."""
        middle, half = 0.5 * (start + end), 0.5 * (end - start)
        away = np.abs(np.mod(self.s - middle + self.length / 2.0, self.length)
                      - self.length / 2.0)
        return smooth(away, half + ramp, half)

    def racing_line(self):
        """The u of least curvature within the road, by ADMM."""
        centre, left = self.centre[::LAYOUT_STEP], self.left[::LAYOUT_STEP]
        n = len(centre)
        identity = np.eye(n)
        bend = np.roll(identity, 1, 1) + np.roll(identity, -1, 1) - 2.0 * identity
        rows = [bend * left[:, k] for k in (0, 1)]
        hessian = sum(row.T @ row for row in rows) + 2e-6 * identity
        gradient = sum(row.T @ (bend @ centre[:, k]) for k, row in enumerate(rows))
        rho = 2e-3
        solve = np.linalg.inv(hessian + rho * identity)
        z, y = np.zeros(n), np.zeros(n)
        for _ in range(4000):
            u = solve @ (rho * (z - y) - gradient)
            z = np.clip(u + y, -4.7, 4.7)
            y += u - z
        fine = np.interp(self.s, self.s[::LAYOUT_STEP], z, period=self.length)
        return periodic_blur(fine, 5.0 / self.step)

    def along(self, values, s):
        """A station array read at lap distances s, linear between stations, as
        the road's mesh is."""
        values = np.asarray(values)
        at = np.mod(np.asarray(s, float), self.length) / self.step
        low = np.floor(at).astype(int)
        share = at - low
        low %= self.count
        if values.ndim == 2:
            share = share[..., None]
        return values[low] * (1.0 - share) + values[(low + 1) % self.count] * share

    def surface(self, s, u, lift=0.0):
        """Points u metres left of the centre line at s: the road's plane, and
        beyond its edges shoulders whose bank fades out."""
        s, u = np.broadcast_arrays(np.asarray(s, float), np.asarray(u, float))
        bank = self.along(self.bank, s)
        on_road = np.clip(u, -HALF_WIDTH, HALF_WIDTH)
        beyond = u - on_road
        across = on_road * np.cos(bank) + beyond
        place = self.along(self.centre, s) + self.along(self.left, s) * across[..., None]
        z = self.along(self.z, s) + on_road * np.sin(bank) + self.shoulder(s, beyond)
        return np.concatenate([place, (z + lift)[..., None]], -1)

    def shoulder(self, s, beyond):
        reach = 9.0
        slope = np.tan(self.along(self.bank, s))
        away = np.abs(beyond)
        fall = 0.015 * np.minimum(away, 30.0) * (1.0 - self.along(self.level, s))
        return slope * np.sign(beyond) * reach * (1.0 - np.exp(-away / reach)) - fall

    def levelling(self):
        """1 where the shoulders do not fall away: along the straight."""
        last, hairpin = self.corner("last"), self.corner("hairpin")
        return self.window(last.s1 - self.length, hairpin.s0 - 10.0, 40.0)

    def nearest(self, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float)
        away = (x[..., None] - self.centre[:, 0]) ** 2 + (y[..., None]
                                                          - self.centre[:, 1]) ** 2
        k = np.argmin(away, -1)
        dx, dy = x - self.centre[k, 0], y - self.centre[k, 1]
        s = self.s[k] + dx * self.forward[k, 0] + dy * self.forward[k, 1]
        return np.mod(s, self.length), dx * self.left[k, 0] + dy * self.left[k, 1]

    def layout(self) -> dict:
        z_up = np.concatenate([self.centre, self.z[:, None]], 1)[::LAYOUT_STEP]
        bank = self.bank[::LAYOUT_STEP]
        points = [[round(float(v), 4) for v in (x, z, -y, HALF_WIDTH, HALF_WIDTH, b)]
                  for (x, y, z), b in zip(z_up, bank)]
        return {"closed": True, "length": round(self.length, 4), "startLine": 0,
                "points": points,
                "racingLine": [round(float(u), 3) for u in self.line[::LAYOUT_STEP]]}


track = Track()


# --- Zones along the lap ----------------------------------------------------


@dataclass
class Zones:
    """One side of the road, over the stations: the width of the kerb, of the
    asphalt and the gravel past the road's edge, and how far out the barrier
    stands."""

    kerb: object
    asphalt: object
    gravel: object
    barrier: object
    kind: object


HAIRPIN, KINK = track.corner("hairpin"), track.corner("kink")
SWEEPER, LAST = track.corner("sweeper"), track.corner("last")
ESSES = [track.corner(f"ess{k}") for k in (1, 2, 3)]
STRAIGHT_START = LAST.s1 - track.length
STRAIGHT_END = HAIRPIN.s0

PIT_WALL = 9.8
PIT_LANE_END = 26.0
PIT_IN = STRAIGHT_START + 18.0
PIT_OUT = STRAIGHT_END - 22.0


def over(*spans, ramp: float = 25.0):
    """The most of value * window over spans of (start, end, value)."""
    return np.max([value * track.window(a, b, ramp) for a, b, value in spans], axis=0)


def zone_side(side: int) -> Zones:
    out = [c for c in [*ESSES, KINK] if c.outside == side]
    kerbs = np.zeros(track.count)
    for corner in track.corners:
        if corner.outside == side:
            spans = [(corner.at(0.9) - 4.0, corner.s1 + 42.0),
                     (corner.s0 - 34.0, corner.at(0.08))]
        else:
            spans = [(corner.at(0.16), corner.at(0.88))]
        for a, b in spans:
            kerbs = np.maximum(kerbs, track.window(a, b, 2.5))

    asphalt = over(*[(c.at(0.5), c.s1 + 40.0, 3.2) for c in out], (0.0, 1.0, 0.0))
    gravel = over(*[(c.at(0.25), c.s1 + 30.0, 9.0) for c in out], (0.0, 1.0, 0.0))
    barrier = over(*[(c.at(0.2), c.s1 + 35.0, 8.0) for c in out], (0.0, 1.0, 0.0),
                   ramp=45.0) + 13.0
    kind = np.full(track.count, "steel", dtype=object)

    def wall(start, end, name):
        kind[track.window(start, end, 0.01) > 0.5] = name

    if side == LEFT:
        walled = track.window(LAST.s0 - track.length - 20.0, STRAIGHT_END - 45.0, 32.0)
        barrier = barrier * (1.0 - walled) + 9.6 * walled
        asphalt = np.maximum(asphalt, 5.0 * track.window(
            LAST.s0 - track.length - 5.0, STRAIGHT_END - 25.0, 30.0))
        for c, paved, stones, start, end in (
                (HAIRPIN, 9.5, 14.0, HAIRPIN.s0 - 10.0, HAIRPIN.s1 + 12.0),
                (SWEEPER, 4.5, 17.0, SWEEPER.at(0.12), SWEEPER.s1 + 25.0)):
            away = track.window(start, end, 34.0)
            asphalt = np.maximum(asphalt, paved * away)
            gravel = np.maximum(gravel, stones * track.window(start + 6, end - 6, 30.0))
            barrier = np.maximum(barrier, 13.0 + 19.0 * away)
        wall(LAST.s0 - track.length - 20.0, STRAIGHT_END - 12.0, "wall")
        wall(HAIRPIN.s0 - 8.0, HAIRPIN.s1 + 14.0, "tyre")
        wall(SWEEPER.at(0.3), SWEEPER.at(0.95), "tyre")
    else:
        pits = track.window(PIT_IN + 45.0, PIT_OUT - 45.0, 45.0)
        lane = track.window(PIT_IN + 30.0, PIT_OUT - 30.0, 45.0)
        asphalt = np.maximum(asphalt, (PIT_LANE_END - HALF_WIDTH + 1.0) * lane)
        barrier = barrier * (1.0 - pits) + (PIT_LANE_END + 2.0) * pits
        wall(PIT_IN + 25.0, PIT_OUT - 12.0, "none")
        for c in ESSES:
            if c.outside == RIGHT:
                wall(c.at(0.4), c.s1 + 10.0, "tyre")

    asphalt, gravel = periodic_blur(asphalt, 4.0), periodic_blur(gravel, 4.0)
    asphalt = np.where(asphalt < 0.06, 0.0, asphalt)
    gravel = np.where(gravel < 0.15, 0.0, gravel)
    return Zones(kerbs, asphalt, gravel, periodic_blur(barrier, 6.0), kind)


ZONES = {side: zone_side(side) for side in (LEFT, RIGHT)}
CORRIDOR = 3.5


def barrier_offset(s, side: int):
    """How far from the centre line the barrier stands on that side (LEFT or
    RIGHT)."""
    return track.along(ZONES[side].barrier, s)


# --- Landscape --------------------------------------------------------------


def world_noise(x, y, scale: float, key: str, octaves: int = 4):
    """Gradient noise over the plane, about -1 to 1, its largest features
    scale metres apart."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    total, weight = np.zeros(np.broadcast(x, y).shape), 0.0
    for k in range(octaves):
        angles = array_rng("world", key, k).random((256, 256)) * TAU
        u, v = x * 2 ** k / scale + 91.7, y * 2 ** k / scale + 37.3
        i, j = np.floor(u).astype(int), np.floor(v).astype(int)
        a, b = u - i, v - j

        def dot(di, dj):
            angle = angles[(j + dj) % 256, (i + di) % 256]
            return np.cos(angle) * (a - di) + np.sin(angle) * (b - dj)

        sa, sb = a * a * a * (a * (a * 6 - 15) + 10), b * b * b * (b * (b * 6 - 15) + 10)
        low = dot(0, 0) * (1 - sa) + dot(1, 0) * sa
        high = dot(0, 1) * (1 - sa) + dot(1, 1) * sa
        total = total + 0.5 ** k * (low * (1 - sb) + high * sb)
        weight += 0.5 ** k
    return 1.8 * total / weight


@dataclass
class Pad:
    """A flat place at height z. A rectangle x0, x1, y0, y1, or a ring sector
    about a centre: radii and angles (radians, anticlockwise from +x)."""

    name: str
    z: float
    box: tuple = None
    centre: tuple = None
    radii: tuple = None
    angles: tuple = None

    def outside(self, x, y):
        """Metres from the pad, 0 on it."""
        if self.box:
            x0, x1, y0, y1 = self.box
            return np.hypot(np.maximum(np.maximum(x0 - x, x - x1), 0.0),
                            np.maximum(np.maximum(y0 - y, y - y1), 0.0))
        dx, dy = x - self.centre[0], y - self.centre[1]
        radius = np.hypot(dx, dy)
        middle, half = 0.5 * sum(self.angles), 0.5 * (self.angles[1] - self.angles[0])
        turn = np.abs(np.mod(np.arctan2(dy, dx) - middle + math.pi, TAU) - math.pi)
        radial = np.maximum(np.maximum(self.radii[0] - radius, radius - self.radii[1]), 0)
        return np.hypot(radial, np.maximum(turn - half, 0.0) * radius)


PADS = [
    Pad("MainStand", 0.0, box=(-215.0, 135.0, 15.0, 60.0)),
    Pad("PitBuilding", 0.0, box=(-165.0, 105.0, -52.0, -27.0)),
    Pad("Paddock", 0.0, box=(-165.0, 80.0, -78.0, -52.0)),
    Pad("HairpinStand", 0.0, centre=HAIRPIN.centre, radii=(60.0, 90.0),
        angles=(math.radians(-55.0), math.radians(88.0))),
    Pad("LastCornerStand", 1.2, centre=LAST.centre, radii=(91.0, 118.0),
        angles=(math.radians(96.0), math.radians(168.0))),
    Pad("CarPark", 0.0, box=(-228.0, 96.0, 60.0, 106.0)),
]


def off_pads(x, y):
    return np.min([pad.outside(x, y) for pad in PADS], axis=0)


def ground_height(x, y):
    """The landscape's height, without the road's own trench: near the lap it
    is the road's shoulders, on a pad flat, and far off wooded hills."""
    x, y = np.broadcast_arrays(np.asarray(x, float), np.asarray(y, float))
    shape = x.shape
    x, y = x.ravel(), y.ravel()
    height = np.empty(len(x))
    step = LAYOUT_STEP
    centre, left = track.centre[::step], track.left[::step]
    s = track.s[::step]

    for start in range(0, len(x), 20000):
        part = slice(start, start + 20000)
        dx = x[part, None] - centre[:, 0]
        dy = y[part, None] - centre[:, 1]
        away2 = dx * dx + dy * dy
        nearest = np.sqrt(away2.min(1, keepdims=True))
        spread = 3.0 + 0.25 * nearest
        weights = np.exp(-(away2 - nearest ** 2) / (2.0 * spread ** 2))
        u = np.clip(dx * left[:, 0] + dy * left[:, 1], -36.0, 36.0)
        on_road = np.clip(u, -HALF_WIDTH, HALF_WIDTH)
        edge = track.z[::step] + on_road * np.sin(track.bank[::step])
        shoulders = edge + track.shoulder(np.broadcast_to(s, u.shape), u - on_road)
        height[part] = (weights * shoulders).sum(1) / weights.sum(1)
        far = nearest[:, 0]
        height[part] += (smooth(far, 45.0, 260.0)
                         * hills(x[part], y[part], far, height[part]))

    for pad in PADS:
        height = mix(height, pad.z, smooth(pad.outside(x, y), 14.0, 1.0))
    return height.reshape(shape)


def hills(x, y, far, base):
    rolling = 9.0 * world_noise(x, y, 260.0, "rolling")
    ridge = (0.62 + 0.80 * world_noise(x, y, 620.0, "ridge", 5)
             + 0.22 * world_noise(x, y, 210.0, "spurs", 3))
    return rolling - 0.6 * base + smooth(far, 260.0, 1150.0) * 150.0 * np.maximum(ridge, 0.08)


# Farmland beyond the circuit: a grid of fields, turned, with hedges between.
FIELD_TURN = 0.38
FIELD_SIZE = (210.0, 145.0)
FARMED_FROM = 210.0


def field_axes():
    c, s = math.cos(FIELD_TURN), math.sin(FIELD_TURN)
    return np.array((c, s)), np.array((-s, c))


@cache
def field_draws():
    return array_rng("fields").random((64, 64, 3))


def field_at(x, y):
    """Three numbers from 0 to 1 that belong to the field round a place."""
    a, b = field_axes()
    i = np.floor((x * a[0] + y * a[1]) / FIELD_SIZE[0]).astype(int)
    j = np.floor((x * b[0] + y * b[1]) / FIELD_SIZE[1]).astype(int)
    return field_draws()[i % 64, j % 64]


def farmed(x, y, far):
    return (field_at(x, y)[..., 0] < 0.36) & (far > FARMED_FROM)


def forest_share(x, y, far):
    """How wooded a place is, 0 to 1."""
    patches = world_noise(x, y, 190.0, "forest", 3) + 1.1 * smooth(far, 120.0, 650.0)
    return smooth(patches, 0.28, 0.5) * ~farmed(x, y, far)


def grass_dryness(x, y):
    broad = world_noise(x, y, 85.0, "grass broad", 3)
    small = world_noise(x, y, 11.0, "grass small", 3)
    return np.clip(0.40 + 0.62 * broad + 0.50 * small, 0.0, 1.0)


LUSH, DRY = (0.60, 0.74, 0.58), (1.0, 0.88, 0.76)


def grass_tint(x, y):
    """A vertex colour for the turf: dry and lush patches of several sizes."""
    tone = (0.84 + 0.14 * world_noise(x, y, 4.0, "grass tone", 2)
            + 0.10 * world_noise(x, y, 23.0, "grass shade", 3))
    return np.clip(mix(LUSH, DRY, grass_dryness(x, y)) * tone[..., None], 0.0, 1.0)


# --- Texture fields ---------------------------------------------------------


@dataclass
class Cells:
    nearest: object
    second: object
    number: object
    count: int
    seed: tuple

    def pick(self, key: str):
        return array_rng(*self.seed, key).random(self.count, np.float32)[self.number]


class Tile:
    """A square of texture as arrays that wrap round its edges; rows run up the
    texture (v)."""

    def __init__(self, name: str, size: int, metres):
        self.name, self.size, self.metres = name, size, metres
        self.texel, self.texel_up = metres[0] / size, metres[1] / size
        steps = (np.arange(size, dtype=np.float32) + 0.5) / size
        self.u, self.v = np.meshgrid(steps, steps)

    def gradient_noise(self, across: int, up: int, key: str, at=None):
        u, v = at if at is not None else (self.u, self.v)
        angles = array_rng(self.name, key).random((up, across)) * TAU
        gx, gy = np.cos(angles).astype(np.float32), np.sin(angles).astype(np.float32)
        x, y = u * across, v * up
        x0, y0 = np.floor(x), np.floor(y)
        fx, fy = x - x0, y - y0
        x0, y0 = x0.astype(np.int32), y0.astype(np.int32)

        def corner(dx, dy):
            i, j = (y0 + dy) % up, (x0 + dx) % across
            return gx[i, j] * (fx - dx) + gy[i, j] * (fy - dy)

        sx = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
        sy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)
        low = corner(0, 0) * (1.0 - sx) + corner(1, 0) * sx
        high = corner(0, 1) * (1.0 - sx) + corner(1, 1) * sx
        return low * (1.0 - sy) + high * sy

    def noise(self, cells, key: str, octaves: int = 5, gain: float = 0.5, at=None):
        """Fractal noise of mean 0 and deviation 1; cells: how many of its
        largest features cross the tile, or (across, up)."""
        across, up = cells if isinstance(cells, tuple) else (cells, cells)
        total = np.zeros((self.size, self.size), np.float32)
        for k in range(octaves):
            total += gain ** k * self.gradient_noise(across << k, up << k,
                                                     f"{key}/{k}", at)
        return (total - total.mean()) / total.std()

    def cells(self, across: int, key: str, at=None) -> Cells:
        u, v = at if at is not None else (self.u, self.v)
        points = array_rng(self.name, key).random((across, across, 2), np.float32)
        x, y = u * across, v * across
        x0, y0 = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32)
        nearest = np.full(u.shape, 9.0, np.float32)
        second = np.full(u.shape, 9.0, np.float32)
        number = np.zeros(u.shape, np.int32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                i, j = (y0 + dy) % across, (x0 + dx) % across
                distance = np.hypot(x0 + dx + points[i, j, 0] - x,
                                    y0 + dy + points[i, j, 1] - y)
                closer = distance < nearest
                second = np.where(closer, nearest, np.minimum(second, distance))
                number = np.where(closer, i * across + j, number)
                nearest = np.where(closer, distance, nearest)
        return Cells(nearest, second, number, across * across, (self.name, key))

    def blur(self, values, metres: float):
        u = np.fft.rfftfreq(self.size, self.texel)
        v = np.fft.fftfreq(self.size, self.texel_up)
        reach = np.exp(-2.0 * (math.pi * metres) ** 2 * (u[None, :] ** 2
                                                         + v[:, None] ** 2))
        return np.fft.irfft2(np.fft.rfft2(values) * reach,
                             s=values.shape).astype(np.float32)


def splat(size: int, x, y, angle, length, width, bend, leaf: bool = False,
          steps: int = 40, across: int = 5):
    """The texels a set of blades covers, later blades over earlier ones: their
    rows and columns, each one's blade, its way along (0 to 1) and across (-1
    to 1). Positions are in texels."""
    t = np.linspace(0.0, 1.0, steps)[None, :, None]
    c = np.linspace(-1.0, 1.0, across)[None, None, :]
    x, y, angle, length, width, bend = (np.asarray(v, float)[:, None, None]
                                        for v in (x, y, angle, length, width, bend))
    shape = (np.sin(math.pi * t ** 0.75) ** 0.8 if leaf else (1.0 - t) ** 0.6 + 0.12)
    turn = angle + bend * t
    px = x + np.cos(turn) * length * t - np.sin(turn) * c * 0.5 * width * shape
    py = y + np.sin(turn) * length * t + np.cos(turn) * c * 0.5 * width * shape
    blade = np.broadcast_to(np.arange(len(x))[:, None, None], px.shape)
    way = np.broadcast_to(t, px.shape)
    side = np.broadcast_to(c, px.shape)
    return (np.floor(py).astype(int).ravel(), np.floor(px).astype(int).ravel(),
            blade.ravel(), way.ravel(), side.ravel())


# --- Texture sets -----------------------------------------------------------


@dataclass
class Surface:
    """Colour in linear light, height in metres, and alpha where the material
    has it."""

    colour: object
    roughness: object
    height: object
    alpha: object = None


@dataclass
class Recipe:
    name: str
    paint: object
    size: int
    albedo_size: int
    normal_size: int
    data_size: int
    metres: tuple
    kind: str = "albedo"
    normal_kind: str = "normal"


def asphalt(t: Tile) -> Surface:
    """Rolled aggregate, 8 to 14 mm stones worn flat in dark binder."""
    warp = (t.u + 0.0012 * t.noise(40, "wu", 3), t.v + 0.0012 * t.noise(40, "wv", 3))
    big = t.cells(285, "stones", warp)
    fine = t.cells(600, "chippings", warp)
    gap = big.second - big.nearest
    stone = smooth(gap, 0.08, 0.30) * (big.pick("bare") > 0.30)
    chip = smooth(fine.second - fine.nearest, 0.08, 0.3)
    grain = t.noise(300, "grain", 3)
    shade = big.pick("shade")
    colour = mix((0.118, 0.118, 0.122), (0.255, 0.250, 0.242), shade[..., None])
    colour = mix(colour, (0.27, 0.225, 0.175), (big.pick("tan") > 0.90) * 0.75)
    colour = mix(colour, (0.40, 0.395, 0.38), (big.pick("pale") > 0.955) * 0.8)
    binder = mix((0.052, 0.052, 0.055), (0.125, 0.123, 0.120),
                 (chip * fine.pick("shade"))[..., None])
    colour = mix(binder, colour, stone)
    broad = t.noise(5, "broad", 5)
    colour = colour * (1.0 + 0.05 * grain + 0.035 * broad)[..., None]
    voids = smooth(t.noise(130, "voids", 2), 1.15, 1.9) * (1.0 - 0.7 * stone)
    colour = colour * (1.0 - 0.65 * voids)[..., None]
    height = (0.0011 * stone * (0.65 + 0.35 * big.pick("tall"))
              + 0.00035 * chip * (1.0 - stone) - 0.0014 * voids + 0.00005 * grain)
    return Surface(colour, 0.93 - 0.17 * stone + 0.03 * grain, height)


def turf(t: Tile) -> Surface:
    """Mown grass from above: some 90000 blades over thatch."""
    rng = array_rng("turf")
    n = 90000
    size = t.size
    tones = np.array([(0.190, 0.262, 0.068), (0.250, 0.312, 0.092), (0.325, 0.340, 0.128),
                      (0.480, 0.415, 0.225), (0.130, 0.190, 0.048)])
    x, y = rng.random(n) * size, rng.random(n) * size
    # Dead thatch and clover grow in clumps.
    clumps = t.noise(11, "clumps", 4)[y.astype(int), x.astype(int)]
    pick = rng.choice(5, n, p=(0.34, 0.30, 0.19, 0.05, 0.12))
    pick = np.where((clumps > 1.0) & (rng.random(n) < 0.55), 3, pick)
    pick = np.where((clumps < -1.2) & (rng.random(n) < 0.5), 4, pick)
    row, column, blade, way, side = splat(
        size, x, y, rng.random(n) * TAU,
        rng.uniform(14.0, 40.0, n), rng.uniform(1.6, 3.2, n), rng.normal(0, 0.9, n),
        steps=30, across=3)
    row, column = row % size, column % size
    colour = np.empty((size, size, 3), np.float32)
    colour[:] = (0.095, 0.082, 0.045)
    tone = tones[pick] * rng.uniform(0.72, 1.25, n)[:, None]
    tone = tone * (0.40 + 0.60 * np.arange(n) / n)[:, None]
    colour[row, column] = tone[blade] * (0.62 + 0.45 * way)[:, None]
    colour *= (1.0 + 0.09 * np.clip(t.noise(23, "patches", 3), -2, 2))[..., None]
    height = np.zeros((size, size), np.float32)
    height[row, column] = 0.004 + 0.013 * blade / n + 0.004 * way
    height = t.blur(height, 0.0018)
    height += 0.002 * t.noise(9, "lie", 4)
    return Surface(colour, 0.86, height)


def gravel(t: Tile) -> Surface:
    """Rounded 10 to 20 mm stones raked into furrows along the track."""
    big, small = t.cells(88, "stones"), t.cells(190, "small")
    dome = np.clip(1.0 - 1.35 * big.nearest, 0.0, 1.0) ** 0.6
    grit = np.clip(1.0 - 1.4 * small.nearest, 0.0, 1.0) ** 0.6
    top = smooth(big.second - big.nearest, 0.02, 0.2)
    shade = big.pick("shade")[..., None]
    colour = mix((0.26, 0.215, 0.155), (0.50, 0.45, 0.365), shade)
    colour = mix(colour, (0.60, 0.575, 0.52), (big.pick("pale") > 0.88) * 0.8)
    colour = mix(colour, (0.20, 0.17, 0.145), (big.pick("dark") > 0.90) * 0.7)
    colour = mix(np.asarray((0.21, 0.175, 0.13)) * (0.5 + 0.7 * small.pick("s"))[..., None],
                 colour, top)
    phase = t.u * TAU * 8.0 + 0.35 * t.noise(4, "wander", 3)
    furrow = 0.5 + 0.5 * np.cos(phase)
    colour = colour * (0.62 + 0.38 * dome)[..., None] * (0.72 + 0.32 * furrow)[..., None]
    height = 0.0075 * dome * top + 0.0025 * grit + 0.024 * furrow
    return Surface(colour, 0.93, height)


def concrete(t: Tile) -> Surface:
    pour = t.noise(6, "pour", 6)
    streak = t.noise((36, 2), "streak", 4)
    pores = smooth(t.noise(120, "pores", 2), 1.6, 2.3)
    colour = mix((0.42, 0.41, 0.385), (0.60, 0.585, 0.55), smooth(pour, -1.6, 1.6))
    colour = colour * (1.0 - 0.22 * smooth(streak, 0.3, 2.0))[..., None]
    colour = colour * (1.0 - 0.6 * pores)[..., None]
    return Surface(colour, 0.84 + 0.05 * pour,
                   0.0006 * t.noise(30, "face", 5) - 0.0025 * pores)


def kerb_paint(t: Tile) -> Surface:
    """Thick paint over concrete, worn through and streaked with rubber."""
    grain = t.noise(90, "grain", 4)
    wear = smooth(t.noise(16, "wear", 6), 1.0, 1.9)
    scuffs = smooth(t.noise((46, 2), "scuffs", 3), 0.3, 2.4)
    tyres = smooth(t.noise((9, 1), "tyres", 3), 0.5, 2.0)
    grime = smooth(t.noise(5, "grime", 5), -0.6, 2.4)
    colour = mix((0.86, 0.85, 0.82), (0.44, 0.42, 0.39), wear)
    colour = colour * (1.0 + 0.03 * grain)[..., None]
    colour = mix(colour, (0.30, 0.265, 0.215), 0.45 * grime)
    colour = mix(colour, (0.035, 0.034, 0.034), 0.55 * scuffs)
    colour = mix(colour, (0.035, 0.034, 0.034), 0.50 * tyres)
    return Surface(np.clip(colour, 0, 1), 0.50 + 0.28 * wear + 0.12 * scuffs,
                   0.0005 * grain - 0.0009 * wear)


def road_paint(t: Tile) -> Surface:
    """White lines: paint worn off the tops of the stones."""
    chips = t.cells(190, "chips")
    worn = smooth(0.6 * t.noise((40, 9), "worn", 5) + 2.4 * (chips.pick("p") - 0.5), 0.95, 1.9)
    dirt = smooth(t.noise((24, 5), "dirt", 5), 0.0, 2.4)
    colour = mix((0.88, 0.875, 0.85), (0.42, 0.41, 0.40), 0.75 * dirt)
    return Surface(colour, 0.62, 0.0004 * t.noise(150, "grain", 3),
                   np.clip(0.95 - 0.85 * worn, 0.0, 1.0))


def rubber(t: Tile) -> Surface:
    """u below a half: the racing line's film of rubber, streaked and feathered
    out. Above: one tyre's skid mark."""
    streaks = t.noise((90, 2), "streaks", 4)
    broad = t.noise((10, 3), "broad", 5)
    speck = t.noise(170, "speck", 3)
    across = t.u * 2.0
    film = np.clip(np.minimum(across, 1.0 - across) * 4.2, 0.0, 1.0)
    film = smooth(film, 0.0, 1.0) * np.clip(0.86 + 0.13 * streaks + 0.09 * broad
                                            + 0.05 * speck, 0.0, 1.0)
    inside = (across - 1.0) * 2.0 - 1.0
    wobble = inside + 0.02 * t.noise((2, 24), "edge", 4)
    mark = smooth(np.abs(wobble), 0.92, 0.70) * (0.72 + 0.28 * np.abs(inside) ** 2)
    ribs = 0.84 + 0.16 * np.cos(inside * math.pi * 5.0)
    mark = mark * ribs * np.clip(0.80 + 0.16 * streaks + 0.10 * speck, 0.0, 1.0)
    alpha = np.where(across < 1.0, film, mark)
    return Surface(np.full((t.size, t.size, 3), 0.014, np.float32), 0.85, 0.0 * t.u, alpha)


def soil(t: Tile) -> Surface:
    """Worn earth and dust, thick at u = 0 and breaking up towards u = 1."""
    clods = t.cells(90, "clods")
    rough = t.noise((5, 20), "rough", 6)
    grain = t.noise(120, "grain", 3)
    colour = mix((0.115, 0.082, 0.052), (0.255, 0.198, 0.132),
                 smooth(t.noise((4, 16), "damp", 5), -1.6, 1.6))
    colour = mix(colour, (0.40, 0.36, 0.29), 0.6 * (clods.pick("stone") > 0.93)
                 * smooth(clods.nearest, 0.45, 0.25))
    colour = colour * (1.0 + 0.08 * grain)[..., None]
    alpha = smooth(0.36 + 0.24 * rough + 0.08 * grain - 1.05 * t.u, -0.28, 0.32)
    alpha = alpha * smooth(t.u, 0.0, 0.04) * smooth(t.u, 0.99, 0.80)
    return Surface(np.clip(colour, 0.0, 1.0), 0.95, 0.0 * t.u, 0.94 * alpha)


def stains(t: Tile) -> Surface:
    """Four marks: cracks, oil, marbles, and a sealed patch. (DECALS)"""
    colour = np.full((t.size, t.size, 3), 0.018, np.float32)
    alpha = np.zeros((t.size, t.size), np.float32)
    x, y = np.mod(t.u * 2.0, 1.0) * 2.0 - 1.0, np.mod(t.v * 2.0, 1.0) * 2.0 - 1.0
    edge = smooth(np.maximum(np.abs(x), np.abs(y)), 0.97, 0.72)
    radius = np.hypot(x, y)

    warp = (t.u + 0.012 * t.noise(9, "cu", 5), t.v + 0.012 * t.noise(9, "cv", 5))
    net = t.cells(7, "cracks", warp)
    line = smooth(net.second - net.nearest, 0.035, 0.010)
    keep = smooth(t.noise(5, "keep", 3), -0.35, 0.35)
    fines = t.cells(22, "fine cracks", warp)
    hair = smooth(fines.second - fines.nearest, 0.05, 0.015) * smooth(
        t.noise(6, "hair", 3), 0.7, 1.3)
    cracked = np.maximum(line * keep, 0.7 * hair) * edge

    rng = array_rng("oil")
    oil = 0.55 * smooth(radius + 0.16 * t.noise(8, "oil", 5), 0.62, 0.15)
    for _ in range(60):
        cx, cy = rng.normal(0.0, 0.38, 2)
        size = rng.uniform(0.008, 0.055)
        oil = np.maximum(oil, rng.uniform(0.5, 0.9)
                         * smooth(np.hypot(x - cx, y - cy), size, 0.55 * size))
    oil = oil * smooth(radius, 0.98, 0.8)

    crumbs = t.cells(110, "crumbs")
    crumb = smooth(crumbs.nearest, 0.30, 0.18) * (
        crumbs.pick("there") > 0.60 + 0.12 * t.noise(8, "drift", 4))
    crumb = crumb * smooth(np.abs(x), 1.0, 0.35)

    box = np.maximum(np.abs(x), np.abs(y)) + 0.012 * t.noise(16, "patch edge", 5)
    seal = smooth(np.abs(box - 0.86), 0.055, 0.028) * 0.92
    fill = (0.36 + 0.05 * t.noise(60, "fill", 3)) * smooth(box, 0.87, 0.85)
    patch = np.maximum(seal, fill)

    lower, right = t.v < 0.5, t.u >= 0.5
    for where, mark in ((lower & ~right, cracked), (lower & right, oil),
                        (~lower & ~right, crumb), (~lower & right, patch)):
        alpha = np.where(where, mark, alpha)
    return Surface(colour, 0.8, 0.0 * t.u, np.clip(alpha, 0.0, 1.0))


DECALS = {"cracks": (0, 0), "oil": (1, 0), "marbles": (0, 1), "patch": (1, 1)}


def bark(t: Tile) -> Surface:
    ridges = np.abs(t.noise((9, 2), "ridges", 5))
    grey = t.noise(5, "grey", 5)
    colour = mix((0.075, 0.058, 0.043), (0.24, 0.205, 0.165), smooth(ridges, 0.1, 1.5))
    return Surface(colour * (1.0 + 0.10 * grey)[..., None], 0.92,
                   0.012 * np.minimum(ridges, 1.6))


def chain_link(t: Tile) -> Surface:
    """Diamond mesh, 5 cm apart, of 4 mm wire, on a cable every 70 cm. It is
    blended, so that far off its smaller levels thin it to an even veil."""
    a, b = (t.u + t.v) * 14.0, (t.u - t.v) * 14.0
    away = np.minimum(np.abs(a - np.round(a)), np.abs(b - np.round(b)))
    metres = away / 14.0 / math.sqrt(2.0) * t.metres[0]
    wire = np.clip(1.6 - metres / 0.0017, 0.0, 1.0)
    cable = np.clip(1.5 - np.abs(t.v - 0.5) * t.metres[1] / 0.007, 0.0, 1.0)
    return Surface(np.full((t.size, t.size, 3), (0.36, 0.37, 0.38), np.float32), 0.6,
                   0.0 * t.u, np.maximum(wire, cable))


# The foliage atlas: region -> its corner, in halves of the atlas, v upwards.
FOLIAGE = {"broad": (0, 0), "fine": (1, 0), "needles": (0, 1), "grass": (1, 1)}


def foliage(t: Tile) -> Surface:
    size, half = t.size, t.size // 2
    colour = np.zeros((size, size, 3), np.float32)
    alpha = np.zeros((size, size), np.float32)
    rng = array_rng("foliage")

    def paint(region, tones, dark, blades, **more):
        x, y, angle, length, width, bend = blades
        n = len(x)
        row, column, blade, way, side = splat(size, x, y, angle, length, width, bend,
                                              **more)
        inside = (row >= 2) & (row < half - 2) & (column >= 2) & (column < half - 2)
        row, column = row[inside], column[inside]
        blade, way, side = blade[inside], way[inside], side[inside]
        tone = np.asarray(tones)[rng.integers(len(tones), size=n)]
        tone = tone * rng.uniform(0.75, 1.25, n)[:, None]
        tone = tone * (dark + (1.0 - dark) * np.arange(n) / n)[:, None]
        cu, cv = FOLIAGE[region]
        vein = 0.86 + 0.20 * np.abs(side)
        colour[row + cv * half, column + cu * half] = (
            tone[blade] * ((0.72 + 0.34 * way) * vein)[:, None])
        alpha[row + cv * half, column + cu * half] = 1.0

    def cluster(n, length, width, reach):
        turn, away = rng.random(n) * TAU, half * reach * np.sqrt(rng.random(n))
        x = half / 2 + np.cos(turn) * away
        y = half / 2 + np.sin(turn) * away
        return (x, y, turn + rng.normal(0.0, 0.9, n), rng.uniform(0.7, 1.2, n) * length,
                rng.uniform(0.8, 1.2, n) * width, rng.normal(0.0, 0.35, n))

    def sprays(twigs, leaves, length, width):
        """Leaves in pairs along twigs that fan out from the card's middle, so
        that its outline is ragged and light comes through."""
        turn = np.arange(twigs) * 2.39996 + rng.normal(0.0, 0.2, twigs)
        reach = half * rng.uniform(0.24, 0.45, twigs)
        of = np.repeat(np.arange(twigs), leaves)
        way = np.tile(np.linspace(0.12, 1.0, leaves), twigs) + rng.normal(0, 0.03, len(of))
        angle = turn[of] + rng.normal(0.0, 0.25, twigs)[of] * way
        x = half / 2 + np.cos(angle) * reach[of] * way
        y = half / 2 + np.sin(angle) * reach[of] * way
        aside = np.where(np.arange(len(of)) % 2, 0.95, -0.95) * (1.1 - 0.6 * way)
        shuffled = rng.permutation(len(of))
        return tuple(v[shuffled] for v in (
            x, y, angle + aside + rng.normal(0.0, 0.3, len(of)),
            rng.uniform(0.7, 1.2, len(of)) * length, rng.uniform(0.8, 1.2, len(of)) * width,
            rng.normal(0.0, 0.35, len(of))))

    # Pale enough for the vertex colours to make summer or autumn of them.
    paint("broad", [(0.34, 0.37, 0.100), (0.42, 0.43, 0.130), (0.50, 0.46, 0.155),
                    (0.28, 0.32, 0.085)], 0.5, sprays(23, 21, 62, 31), leaf=True, steps=88,
          across=44)
    paint("fine", [(0.40, 0.42, 0.125), (0.50, 0.48, 0.160), (0.32, 0.36, 0.100)], 0.55,
          sprays(30, 28, 38, 20), leaf=True, steps=54, across=30)

    twigs = 120
    x, y, angle, length, _, bend = cluster(twigs, 190, 10, 0.34)
    needles = 44
    way = np.tile(np.linspace(0.05, 1.0, needles), twigs)
    of = np.repeat(np.arange(twigs), needles)
    turn = angle[of] + bend[of] * way
    nx = x[of] + np.cos(turn) * length[of] * way
    ny = y[of] + np.sin(turn) * length[of] * way
    sides = np.where(np.arange(len(of)) % 2, 0.75, -0.75)
    paint("needles", [(0.075, 0.125, 0.048), (0.100, 0.150, 0.052), (0.130, 0.165, 0.058)],
          0.45, (nx, ny, turn + sides, rng.uniform(34, 56, len(of)),
                 np.full(len(of), 5.2), rng.normal(0, 0.3, len(of))),
          steps=60, across=6)

    n = 95
    x = rng.uniform(0.08, 0.92, n) * half
    lean = (x / half - 0.5) * 0.7 + rng.normal(0.0, 0.16, n)
    paint("grass", [(0.17, 0.29, 0.052), (0.23, 0.34, 0.075), (0.30, 0.34, 0.11),
                    (0.42, 0.38, 0.19)], 0.75,
          (x, np.full(n, 2.0), math.pi / 2 - lean,
           half * rng.uniform(0.40, 0.98, n) * (1.0 - 0.35 * np.abs(x / half - 0.5) * 2),
           rng.uniform(11, 22, n), -lean * rng.uniform(0.3, 2.0, n)), steps=1100,
          across=24)

    for cu, cv in FOLIAGE.values():
        part = (slice(cv * half, (cv + 1) * half), slice(cu * half, (cu + 1) * half))
        covered = alpha[part] > 0.5
        colour[part][~covered] = colour[part][covered].mean(0)
    return Surface(colour, 0.75, 0.0 * t.u, alpha)


RECIPES = [
    Recipe("Asphalt", asphalt, 2048, 2048, 2048, 1024, (3.0, 3.0)),
    Recipe("Grass", turf, 2048, 2048, 1024, 256, (3.0, 3.0), normal_kind="light normal"),
    Recipe("Gravel", gravel, 1024, 1024, 1024, 256, (1.6, 1.6),
           normal_kind="light normal"),
    Recipe("Concrete", concrete, 1024, 512, 512, 256, (4.0, 4.0),
           normal_kind="light normal"),
    Recipe("KerbPaint", kerb_paint, 1024, 1024, 512, 512, (2.0, 2.0),
           normal_kind="light normal"),
    Recipe("RoadPaint", road_paint, 1024, 1024, 0, 0, (2.0, 2.0), kind="blend"),
    Recipe("Rubber", rubber, 2048, 1024, 0, 0, (4.0, 8.0), kind="blend"),
    Recipe("Stains", stains, 2048, 2048, 0, 0, (4.0, 4.0), kind="blend"),
    Recipe("Soil", soil, 1024, 1024, 0, 0, (1.3, 5.0), kind="blend"),
    Recipe("Bark", bark, 512, 512, 256, 0, (1.0, 2.0), normal_kind="light normal"),
    Recipe("ChainLink", chain_link, 512, 512, 0, 0, (0.7, 0.7), kind="blend"),
    Recipe("Foliage", foliage, 2048, 2048, 0, 0, (1.0, 1.0), kind="cutout"),
]


@dataclass
class TextureSet:
    recipe: Recipe
    albedo: object = None
    normal: object = None
    data: object = None


COLOUR_KINDS = ("albedo", "blend", "cutout", "sign")
NORMAL_KINDS = ("normal", "light normal")
ALPHA_KINDS = ("blend", "cutout")
CUTOFF = 0.5


def normal_from_height(t: Tile, height):
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 / t.texel
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 / t.texel_up
    normal = np.stack([-du, -dv, np.ones_like(height)], axis=-1)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def cavity_occlusion(t: Tile, height):
    shut = np.zeros_like(height)
    for metres in (0.003, 0.010, 0.035):
        shut += np.maximum(t.blur(height, metres) - height, 0.0) / metres
    return np.clip(1.0 / (1.0 + 1.6 * shut), 0.25, 1.0)


def halved(values, kind: str):
    h, w = max(values.shape[0] // 2, 1), max(values.shape[1] // 2, 1)
    smaller = values[:h * 2, :w * 2].reshape(h, 2, w, 2, -1).mean(axis=(1, 3))
    if kind in NORMAL_KINDS:
        smaller /= np.maximum(np.linalg.norm(smaller, axis=-1, keepdims=True), 1e-8)
    return smaller


def srgb_from_linear(colour):
    colour = np.clip(colour, 0.0, 1.0)
    return np.where(colour <= 0.0031308, colour * 12.92,
                    1.055 * np.power(colour, 1.0 / 2.4) - 0.055)


def as_stored(values, kind: str):
    """RGBA, 0 to 1."""
    if values.shape[2] == 3:
        values = np.concatenate([values, np.ones((*values.shape[:2], 1))], axis=2)
    rgb = values[..., :3]
    if kind in COLOUR_KINDS:
        rgb = srgb_from_linear(rgb)
    elif kind in NORMAL_KINDS:
        rgb = rgb * 0.5 + 0.5
    return np.clip(np.concatenate([rgb, values[..., 3:]], axis=2), 0.0, 1.0)


def bake_image(name: str, values, kind: str, size: int):
    """The image at size, recorded for encode_ktx2 and saved as a PNG that
    stands in for it until the export hook replaces it."""
    while values.shape[0] > size:
        values = halved(values, kind)
    KTX2_SOURCES[name] = (np.ascontiguousarray(values[::-1]), kind)
    has_alpha = kind in ALPHA_KINDS
    image = bpy.data.images.new(name, size, size, alpha=has_alpha)
    image.pixels.foreach_set(as_stored(values, kind).astype(np.float32).ravel())
    path = TEXTURE_DIRECTORY / f"{name}.png"
    image.file_format = "PNG"
    image.save(filepath=str(path))
    bpy.data.images.remove(image)
    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    if has_alpha:
        loaded.alpha_mode = "CHANNEL_PACKED"
    loaded.colorspace_settings.name = "sRGB" if kind in COLOUR_KINDS else "Non-Color"
    return loaded


def painted(recipe: Recipe) -> dict:
    t = Tile(recipe.name, recipe.size, recipe.metres)
    surface = recipe.paint(t)
    colour = np.asarray(surface.colour, np.float32)
    if surface.alpha is not None:
        colour = np.concatenate([colour, surface.alpha[..., None]], axis=2)
    maps = {"albedo": colour.astype(np.float32)}
    height = np.asarray(surface.height, np.float32)
    if recipe.normal_size:
        maps["normal"] = normal_from_height(t, height)
    if recipe.data_size:
        rough = np.broadcast_to(np.asarray(surface.roughness, np.float32), t.u.shape)
        maps["data"] = np.stack([cavity_occlusion(t, height), rough,
                                 np.zeros_like(rough)], axis=-1)
    return maps


def bake_texture_sets() -> dict:
    began = time.monotonic()
    sets = {}
    with ThreadPoolExecutor(6) as pool:
        for recipe, maps in zip(RECIPES, pool.map(painted, RECIPES)):
            made = sets[recipe.name] = TextureSet(recipe)
            name = recipe.name
            made.albedo = bake_image(f"{name}_Albedo", maps["albedo"], recipe.kind,
                                     recipe.albedo_size)
            if "normal" in maps:
                made.normal = bake_image(f"{name}_Normal", maps["normal"],
                                         recipe.normal_kind, recipe.normal_size)
            if "data" in maps:
                made.data = bake_image(f"{name}_ORM", maps["data"], "data",
                                       recipe.data_size)
    print(f"baked {len(sets)} texture sets in {time.monotonic() - began:.0f} s")
    return sets


@cache
def mean_colour(name: str, region: str = None):
    """The average linear colour of an albedo, or of what a region of the
    foliage atlas shows."""
    pixels = KTX2_SOURCES[f"{name}_Albedo"][0][::-1]
    if region is None:
        return pixels[..., :3].reshape(-1, 3).mean(0)
    half = pixels.shape[0] // 2
    cu, cv = FOLIAGE[region]
    part = pixels[cv * half:(cv + 1) * half, cu * half:(cu + 1) * half]
    return part[part[..., 3] > CUTOFF][:, :3].mean(0)


# --- KTX2 encoding ------------------------------------------------------------

BASISU_EXTENSION = "KHR_texture_basisu"
BASISU_ENVIRONMENT = "EACP_MODELS_BASISU"
BASISU_VERSION_ENVIRONMENT = "EACP_MODELS_BASISU_VERSION"
BASISU_ARGUMENTS = {
    "albedo": ["-etc1s", "-srgb", "-quality", "90", "-effort", "5"],
    "blend": ["-etc1s", "-srgb", "-quality", "70", "-effort", "5"],
    "cutout": ["-etc1s", "-srgb", "-quality", "60", "-effort", "5"],
    "sign": ["-uastc", "-uastc_level", "2", "-srgb", "-uastc_rdo_l", "1.0",
             "-uastc_rdo_d", "32768"],
    "normal": ["-uastc", "-uastc_level", "2", "-linear", "-normal_map",
               "-separate_rg_to_color_alpha", "-uastc_rdo_l", "2.0",
               "-uastc_rdo_d", "32768"],
    "light normal": ["-uastc", "-uastc_level", "2", "-linear", "-normal_map",
                     "-separate_rg_to_color_alpha", "-uastc_rdo_l", "5.0",
                     "-uastc_rdo_d", "32768"],
    "data": ["-etc1s", "-linear", "-quality", "80", "-effort", "5"],
}

# See SunkenTemple.py: the layout a UASTC image's descriptor names, two
# channels as RRRG, which a loader reads to transcode to BC5.
KHR_DF_MODEL_UASTC = 166
UASTC_TWO_CHANNELS = 5
KTX2_LEVEL_COUNT_OFFSET = 40
KTX2_DFD_OFFSET = 48
DFD_COLOUR_MODEL = 12
DFD_FIRST_CHANNEL = 31
DXGI_FORMAT_R8G8B8A8_UNORM = 28
DDS_FLAGS = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000
DDS_CAPS = 0x8 | 0x1000 | 0x400000

KTX2_SOURCES = {}


def dds_file(levels: list) -> bytes:
    height, width = levels[0].shape[:2]
    header = struct.pack("<7I", 124, DDS_FLAGS, height, width, width * 4, 0,
                         len(levels)) + bytes(44)
    pixel_format = struct.pack("<2I4s5I", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    caps = struct.pack("<4I", DDS_CAPS, 0, 0, 0) + bytes(4)
    dx10 = struct.pack("<5I", DXGI_FORMAT_R8G8B8A8_UNORM, 3, 0, 1, 0)
    return (b"DDS " + header + pixel_format + caps + dx10
            + b"".join(level.tobytes() for level in levels))


@cache
def basisu_executable() -> str:
    path = os.environ.get(BASISU_ENVIRONMENT, "")
    if not path or not Path(path).is_file():
        raise RuntimeError(
            f"RacewayCircuit.py encodes its textures with Basis Universal's basisu: "
            f"set {BASISU_ENVIRONMENT} to it (blender_export_assets does where it "
            f"finds one; cmake -P Tools/basisu/BuildBasisu.cmake builds it)")
    wanted = os.environ.get(BASISU_VERSION_ENVIRONMENT, "")
    if wanted:
        output = subprocess.run([path, "-version"], capture_output=True,
                                text=True).stdout
        found = re.search(r"System v(\d+\.\d+\.\d+)", output)
        version = found.group(1) if found else "unknown"
        if version != wanted:
            raise RuntimeError(f"{path} is basisu {version}, not {wanted}")
    return path


def keep_coverage(levels: list) -> None:
    """Scales each smaller level's alpha, a quarter of the atlas at a time, so
    that as much of it passes the cutoff as in the first."""
    def quarters(level):
        h = level.shape[0] // 2
        for row in (0, 1):
            for column in (0, 1):
                yield level[row * h:(row + 1) * h, column * h:(column + 1) * h]

    wanted = [float((q[..., 3] >= CUTOFF).mean()) for q in quarters(levels[0])]
    for level in levels[1:]:
        if level.shape[0] < 16:
            break
        for quarter, share in zip(quarters(level), wanted):
            alpha = quarter[..., 3]
            edge = float(np.quantile(alpha, min(max(1.0 - share, 0.0), 1.0)))
            quarter[..., 3] = np.clip(alpha * CUTOFF / max(edge, 0.05), 0.0, 1.0)


def encode_ktx2(pixels, kind: str) -> bytes:
    chain = [np.array(pixels)]
    while chain[-1].shape[0] > 1:
        chain.append(halved(chain[-1], kind))
    if kind == "cutout":
        keep_coverage(chain)
    levels = [np.ascontiguousarray(np.rint(as_stored(level, kind) * 255.0)
                                   .astype(np.uint8)) for level in chain]

    with tempfile.TemporaryDirectory(prefix="raceway-basisu-") as directory:
        source = Path(directory) / "source.dds"
        output = Path(directory) / "texture.ktx2"
        source.write_bytes(dds_file(levels))
        result = subprocess.run(
            [basisu_executable(), "-ktx2", "-output_file", str(output),
             *BASISU_ARGUMENTS[kind], str(source)], capture_output=True, text=True)
        if result.returncode != 0 or not output.is_file():
            raise RuntimeError(f"basisu failed ({result.returncode}):\n"
                               f"{result.stdout}\n{result.stderr}")
        ktx2 = bytearray(output.read_bytes())

    written = struct.unpack_from("<I", ktx2, KTX2_LEVEL_COUNT_OFFSET)[0]
    if written != len(levels):
        raise RuntimeError(f"basisu wrote {written} levels of {len(levels)}")
    if kind in NORMAL_KINDS:
        dfd = struct.unpack_from("<I", ktx2, KTX2_DFD_OFFSET)[0]
        if ktx2[dfd + DFD_COLOUR_MODEL] != KHR_DF_MODEL_UASTC:
            raise RuntimeError("basisu wrote no UASTC data format descriptor")
        at = dfd + DFD_FIRST_CHANNEL
        ktx2[at] = (ktx2[at] & 0xF0) | UASTC_TWO_CHANNELS
    return bytes(ktx2)


# --- Materials --------------------------------------------------------------

TINT = "Tint"
UV_MAIN, UV_SECOND = "UVMap", "Overlay"


def gltf_output_group():
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


class Materials:
    """Every material by its attribute. All are tinted by the vertex colour
    TINT, and the blended ones faded by its alpha."""

    def __init__(self, sets: dict):
        self.sets = sets
        self.asphalt = self.make("Asphalt")
        self.grass = self.make("Grass", specular=0.2)
        self.gravel = self.make("Gravel", specular=0.3)
        self.concrete = self.make("Concrete")
        self.kerb = self.make("KerbPaint")
        self.paint = self.make("RoadPaint", 0.55)
        self.rubber = self.make("Rubber", 0.85, normal="Asphalt", overlay=True)
        self.stains = self.make("Stains", 0.8, normal="Asphalt", overlay=True)
        self.soil = self.make("Soil", 0.95, overlay=True)
        self.bark = self.make("Bark", 0.92)
        self.fence = self.make("ChainLink", 0.45, 0.7, two_sided=True)
        self.leaves = self.make("Foliage", 0.72, two_sided=True, specular=0.15)
        sets["GrassBlades"] = sets["Foliage"]
        self.blades = self.make("GrassBlades", 0.8, specular=0.15)
        self.steel = self.make("GalvanisedSteel", 0.42, 0.85, two_sided=True)
        self.tyre = self.make("TyreRubber", 0.82)
        self.belt = self.make("PaintedBelt", 0.55, two_sided=True)
        self.land = self.make("Land", 0.95)
        self.car_paint = self.make("ParkedPaint", 0.25)

    def make(self, name: str, roughness: float = 0.8, metallic: float = 0.0,
             two_sided: bool = False, specular: float = 0.5, normal: str = None,
             overlay: bool = False):
        material = bpy.data.materials.new(name)
        material.use_backface_culling = not two_sided
        if material.node_tree is None:
            material.use_nodes = True
        nodes, links = material.node_tree.nodes, material.node_tree.links
        shader = nodes["Principled BSDF"]
        shader.inputs["Roughness"].default_value = roughness
        shader.inputs["Metallic"].default_value = metallic
        shader.inputs["Specular IOR Level"].default_value = specular
        tint = nodes.new("ShaderNodeVertexColor")
        tint.layer_name = TINT
        textures = self.sets.get(name)

        def image_node(image, uv):
            node = nodes.new("ShaderNodeTexImage")
            node.image = image
            where = nodes.new("ShaderNodeUVMap")
            where.uv_map = uv
            links.new(where.outputs["UV"], node.inputs["Vector"])
            return node

        if textures is None:
            links.new(tint.outputs["Color"], shader.inputs["Base Color"])
            return material

        image = image_node(textures.albedo, UV_SECOND if overlay else UV_MAIN)
        product = nodes.new("ShaderNodeMix")
        product.data_type, product.blend_type = "RGBA", "MULTIPLY"
        sockets = {socket.identifier: socket for socket in product.inputs}
        sockets["Factor_Float"].default_value = 1.0
        links.new(image.outputs["Color"], sockets["A_Color"])
        links.new(tint.outputs["Color"], sockets["B_Color"])
        links.new(next(s for s in product.outputs if s.identifier == "Result_Color"),
                  shader.inputs["Base Color"])

        kind = textures.recipe.kind
        if kind in ALPHA_KINDS:
            alpha = nodes.new("ShaderNodeMath")
            # Rounding the alpha is how the exporter is told to write MASK.
            alpha.operation = "ROUND" if kind == "cutout" else "MULTIPLY"
            links.new(image.outputs["Alpha"], alpha.inputs[0])
            if kind == "blend":
                links.new(tint.outputs["Alpha"], alpha.inputs[1])
            links.new(alpha.outputs[0], shader.inputs["Alpha"])

        if textures.data is not None:
            group = nodes.new("ShaderNodeGroup")
            group.node_tree = gltf_output_group()
            channels = nodes.new("ShaderNodeSeparateColor")
            links.new(image_node(textures.data, UV_MAIN).outputs["Color"],
                      channels.inputs["Color"])
            links.new(channels.outputs["Red"], group.inputs["Occlusion"])
            links.new(channels.outputs["Green"], shader.inputs["Roughness"])
            links.new(channels.outputs["Blue"], shader.inputs["Metallic"])

        relief = self.sets[normal].normal if normal else textures.normal
        if relief is not None:
            normal_map = nodes.new("ShaderNodeNormalMap")
            normal_map.uv_map = UV_MAIN
            links.new(image_node(relief, UV_MAIN).outputs["Color"],
                      normal_map.inputs["Color"])
            links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
        return material


# --- Meshes -----------------------------------------------------------------


def rgba(colour, count: int, alpha=1.0):
    """count vertex colours from one colour or an array of them."""
    colour = np.broadcast_to(np.asarray(colour, float), (count, np.shape(colour)[-1]))
    if colour.shape[1] == 4:
        return colour
    return np.concatenate([colour, np.broadcast_to(np.asarray(alpha, float).reshape(-1, 1),
                                                   (count, 1))], 1)


@dataclass
class Soup:
    """Quads gathered from pieces. Every vertex has a normal of its own, so a
    hard edge is two vertices."""

    parts: list = field(default_factory=list)
    count: int = 0

    def add(self, material, points, quads, normals, uv, colour=(1.0, 1.0, 1.0),
            alpha=1.0, uv2=None) -> None:
        points = np.asarray(points, float).reshape(-1, 3)
        n = len(points)
        if n == 0:
            return
        uv = np.asarray(uv, float).reshape(-1, 2)
        self.parts.append((
            material, points, np.asarray(quads, int).reshape(-1, 4) + self.count,
            np.broadcast_to(np.asarray(normals, float), (n, 3)), uv,
            rgba(colour, n, alpha), uv if uv2 is None else np.reshape(uv2, (-1, 2))))
        self.count += n

    def grid(self, material, points, normals, uv, colour=(1.0, 1.0, 1.0), alpha=1.0,
             uv2=None, flip: bool = False) -> None:
        """points: rows by columns; the quads face row x column direction."""
        rows, columns = points.shape[:2]
        k = np.arange(rows * columns).reshape(rows, columns)
        quads = np.stack([k[:-1, :-1], k[1:, :-1], k[1:, 1:], k[:-1, 1:]], -1)
        if flip:
            quads = quads[..., ::-1]

        def flat(values):
            values = np.asarray(values, float)
            return values.reshape(-1, values.shape[-1])

        self.add(material, points, quads, flat(normals), uv, flat(colour),
                 np.asarray(alpha, float).reshape(-1), uv2)


def make_mesh(name: str, soup: Soup):
    materials = []
    for part in soup.parts:
        if part[0] not in materials:
            materials.append(part[0])
    points = np.concatenate([part[1] for part in soup.parts])
    quads = np.concatenate([part[2] for part in soup.parts])
    slots = np.concatenate([np.full(len(part[2]), materials.index(part[0]))
                            for part in soup.parts])
    normals = np.concatenate([part[3] for part in soup.parts])
    normals = normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
    corners = quads.ravel()

    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(points))
    mesh.vertices.foreach_set("co", points.astype(np.float32).ravel())
    mesh.loops.add(len(corners))
    mesh.loops.foreach_set("vertex_index", corners.astype(np.int32))
    mesh.polygons.add(len(quads))
    mesh.polygons.foreach_set("loop_start", np.arange(len(quads), dtype=np.int32) * 4)
    mesh.polygons.foreach_set("material_index", slots.astype(np.int32))
    for material in materials:
        mesh.materials.append(material)
    layers = [(UV_MAIN, 4)]
    if any(part[6] is not part[4] for part in soup.parts):
        layers.append((UV_SECOND, 6))
    for layer_name, column in layers:
        uv = np.concatenate([part[column] for part in soup.parts])
        layer = mesh.uv_layers.new(name=layer_name)
        layer.data.foreach_set("uv", uv[corners].astype(np.float32).ravel())
    tint = mesh.color_attributes.new(TINT, "FLOAT_COLOR", "POINT")
    colour = np.clip(np.concatenate([part[5] for part in soup.parts]), 0.0, 1.0)
    tint.data.foreach_set("color", colour.astype(np.float32).ravel())
    mesh.update(calc_edges=True)
    mesh.polygons.foreach_set("use_smooth", np.ones(len(quads), dtype=bool))
    mesh.normals_split_custom_set_from_vertices(normals.tolist())
    return mesh


def place(name: str, mesh, matrix=None):
    thing = bpy.data.objects.new(name, mesh)
    if matrix is not None:
        thing.matrix_world = matrix
    bpy.context.scene.collection.objects.link(thing)
    return thing


def place_chunks(name: str, soups: dict) -> None:
    for key, soup in sorted(soups.items()):
        if soup.count:
            place(f"{name}_{key:02d}", make_mesh(f"{name}_{key:02d}", soup))


def frame_at(origin, along, up=(0.0, 0.0, 1.0), scale=(1.0, 1.0, 1.0)) -> Matrix:
    """x runs along, z as near up as it can."""
    x = np.asarray(along, float) / np.linalg.norm(along)
    y = np.cross(up, x)
    y /= np.linalg.norm(y)
    z = np.cross(x, y)
    m = np.eye(4)
    m[:3, 0], m[:3, 1], m[:3, 2], m[:3, 3] = (x * scale[0], y * scale[1], z * scale[2],
                                             origin)
    return Matrix(m.tolist())


def standing(x, y, z, yaw: float, scale=1.0) -> Matrix:
    scale = scale if isinstance(scale, tuple) else (scale,) * 3
    return frame_at((x, y, z), (math.cos(yaw), math.sin(yaw), 0.0), scale=scale)


def add_box(soup: Soup, material, low, high, colour=(1.0, 1.0, 1.0), tile: float = 4.0,
            skip=()) -> None:
    """An axis-aligned box without the faces skip names, such as "-z"."""
    low, high = np.asarray(low, float), np.asarray(high, float)
    for axis in range(3):
        a, b = (axis + 1) % 3, (axis + 2) % 3
        for sign in (-1, 1):
            if ("-" if sign < 0 else "+") + "xyz"[axis] in skip:
                continue
            corners = np.zeros((4, 3))
            corners[:, axis] = high[axis] if sign > 0 else low[axis]
            corners[:, a] = [low[a], high[a], high[a], low[a]]
            corners[:, b] = [low[b], low[b], high[b], high[b]]
            quad = [0, 1, 2, 3] if sign > 0 else [3, 2, 1, 0]
            normal = np.zeros(3)
            normal[axis] = sign
            uv = corners[:, [a, b]] if axis != 0 else corners[:, [1, 2]]
            soup.add(material, corners, quad, normal, uv / tile, colour)


def add_profile(soup: Soup, material, profile, x0: float, x1: float,
                colour=(1.0, 1.0, 1.0), tile: float = 4.0, rounded: bool = False) -> None:
    """A section of (y, z) points run from x0 to x1; it faces the right of its
    own direction. colour may be one for each strip."""
    profile = np.asarray(profile, float)
    way = np.diff(profile, axis=0)
    normals = np.stack([way[:, 1], -way[:, 0]], 1)
    normals /= np.linalg.norm(normals, axis=1, keepdims=True)
    reach = np.concatenate([[0.0], np.cumsum(np.linalg.norm(way, axis=1))])
    colours = np.broadcast_to(np.asarray(colour, float), (len(way), 3))
    for k in range(len(way)):
        ends = (normals[k], normals[k])
        if rounded:
            ends = (normals[max(k - 1, 0)] + normals[k],
                    normals[k] + normals[min(k + 1, len(way) - 1)])
        points = [(x, *profile[j]) for j in (k, k + 1) for x in (x0, x1)]
        normal = [(0.0, *ends[j]) for j in (0, 1) for _ in (0, 1)]
        uv = [(x / tile, reach[j] / tile) for j in (k, k + 1) for x in (x0, x1)]
        soup.add(material, points, [0, 2, 3, 1], normal, uv, colours[k])


def add_tube(soup: Soup, material, points, radii, sides: int, colour=(1.0, 1.0, 1.0),
             tile=(1.0, 2.0)) -> None:
    points = np.asarray(points, float)
    way = np.gradient(points, axis=0)
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    aside = np.cross(way, (0.31, 0.95, 0.02))
    aside /= np.linalg.norm(aside, axis=1, keepdims=True)
    other = np.cross(way, aside)
    turn = np.linspace(0.0, TAU, sides + 1)
    round_it = (aside[:, None] * np.cos(turn)[None, :, None]
                + other[:, None] * np.sin(turn)[None, :, None])
    radii = np.broadcast_to(np.asarray(radii, float), (len(points),))
    places = points[:, None] + round_it * radii[:, None, None]
    reach = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])
    around = max(round(TAU * float(radii.max()) / tile[0]), 1)
    uv = np.stack(np.broadcast_arrays(turn[None] / TAU * around, reach[:, None] / tile[1]), -1)
    soup.grid(material, places, round_it, uv,
              np.broadcast_to(np.asarray(colour, float), places.shape),
              np.ones(places.shape[:2]), flip=True)


# --- The road and its verges ------------------------------------------------

UV_TILE = 3.0


def road_uv(s, u, tile: float = UV_TILE):
    """Metres to the asphalt's tile, whole round the lap."""
    around = round(track.length / tile) / track.length
    s, u = np.broadcast_arrays(s, u)
    shift = np.floor(np.min(s) * around)
    return np.stack([-u / tile, s * around - shift], -1)


def surface_normals(s, u):
    reach = 0.05
    along = track.surface(s + reach, u) - track.surface(s - reach, u)
    across = track.surface(s, u + reach) - track.surface(s, u - reach)
    normal = np.cross(along, across)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def lap_chunks(margin: int = 0):
    """(number, station indices with the first of the next), CHUNK at a time."""
    count = math.ceil(track.count / CHUNK)
    edges = np.linspace(0, track.count, count + 1).round().astype(int)
    for k in range(count):
        yield k, np.arange(edges[k], edges[k + 1] + 1)


def corridor_width(side: int):
    return ZONES[side].barrier + CORRIDOR


def verge_surface(s, u):
    """The shoulders, running into the landscape behind the barrier."""
    points = track.surface(s, u)
    side = np.sign(u)
    barrier = np.where(side > 0, barrier_offset(s, LEFT), barrier_offset(s, RIGHT))
    past = smooth(np.abs(u) - barrier, 0.2, CORRIDOR - 0.6)
    if np.any(past > 0.0):
        ground = ground_height(points[..., 0], points[..., 1])
        points[..., 2] = mix(points[..., 2], ground, past)
        points[..., 2] -= 0.45 * smooth(np.abs(u) - barrier, CORRIDOR - 0.55, CORRIDOR)
    return points


def asphalt_tint(s, u):
    """What is metres wide on the road: the dark, polished racing line, the
    paver's lanes, sections laid at different times and pale dust off line."""
    line = track.along(track.line, s)
    x, y = s * 1.0, u * 1.0
    curve = smooth(np.abs(track.along(track.curvature, s)), 0.002, 0.014)
    off = np.abs(u - line)
    groove = np.exp(-(off / 1.7) ** 2) * (0.34 + 0.12 * curve + 0.14 * braking(s))
    dust = smooth(off, 2.6, 6.5) * 0.17
    lanes = 0.035 * np.sin(np.floor((u + HALF_WIDTH) / 4.0) * 2.4 + 0.7)
    section = np.floor(s / 83.0 + 0.4 * (u > 0))
    laid = 0.05 * np.sin(section * 12.9898)
    mottle = 0.05 * world_noise(x, y * 3.0, 24.0, "mottle", 3)
    mottle = mottle + 0.035 * world_noise(x, y, 4.0, "fine mottle", 2)
    tone = 0.74 + dust + lanes + laid + mottle
    tone = tone * (1.0 - groove)
    warm = np.stack([tone * (1.0 + 0.12 * dust), tone, tone * (1.0 - 0.35 * dust)], -1)
    return np.clip(warm, 0.05, 1.0)


@cache
def braking_stations():
    spans = [(HAIRPIN.s0 - 95.0, HAIRPIN.at(0.4), 1.0), (SWEEPER.s0 - 40, SWEEPER.at(0.2), 0.45),
             (ESSES[2].s0 - 30.0, ESSES[2].at(0.4), 0.5), (LAST.s0 - 70.0, LAST.at(0.45), 0.9),
             (ESSES[0].s0 - 25.0, ESSES[0].at(0.4), 0.35)]
    return over(*spans, ramp=30.0)


def braking(s):
    return track.along(braking_stations(), s)


def build_road(m) -> None:
    columns = np.concatenate([[-6.0], np.arange(-5.4, 5.5, 0.6), [6.0]])
    for k, stations in lap_chunks():
        s, u = np.meshgrid(stations * track.step, columns, indexing="ij")
        soup = Soup()
        soup.grid(m.asphalt, track.surface(s, u), surface_normals(s, u), road_uv(s, u),
                  asphalt_tint(s, u), np.ones(s.shape))
        place(f"Road_{k:02d}", make_mesh(f"Road_{k:02d}", soup))


def zone_strip(soup, material, stations, side, inner, outer, columns: int, uv, tint):
    """One zone over the stations where it has any width."""
    s = stations * track.step
    a, b = inner[stations % track.count], outer[stations % track.count]
    wide = (b - a) > 0.03
    wide = wide | np.roll(wide, 1) | np.roll(wide, -1)
    for run in np.split(np.arange(len(s)), np.where(np.diff(wide.astype(int)))[0] + 1):
        if not wide[run[0]] or len(run) < 2:
            continue
        shares = np.linspace(0.0, 1.0, columns)
        away = a[run, None] + (b[run] - a[run])[:, None] * shares
        u = side * away
        if side < 0:
            u = u[:, ::-1]
        along = np.broadcast_to(s[run, None], u.shape)
        points = verge_surface(along, u)
        normals = surface_normals(along, u)
        soup.grid(material, points, normals, uv(along, u, points), tint(along, u, points),
                  np.ones(u.shape))


def turf_edge(zones: Zones):
    """How far from the centre line the grass begins."""
    return HALF_WIDTH + np.maximum(zones.asphalt + zones.gravel, 1.45 * zones.kerb)


def build_verges(m) -> None:
    def planar(s, u, points):
        shift = np.floor(points[..., :2].reshape(-1, 2).min(0) / UV_TILE)
        return points[..., :2] / UV_TILE - shift

    def lap(s, u, points):
        return road_uv(s, u)

    def raked(s, u, points):
        return road_uv(s, u, 1.6)

    def grass(s, u, points):
        x, y = points[..., 0], points[..., 1]
        zones = ZONES[LEFT if np.mean(u) > 0 else RIGHT]
        away = np.abs(u) - track.along(turf_edge(zones), s)
        tint = grass_tint(x, y)
        mown = np.tanh(3.0 * np.sin(away * TAU / 3.4))
        tint = tint * np.stack([1.0 + 0.16 * mown, 1.0 + 0.14 * mown, 1.0 + 0.06 * mown], -1)
        patchy = np.clip(0.55 + 0.75 * world_noise(x, y, 5.0, "worn", 3), 0.0, 1.0)
        tint = mix(tint, (0.66, 0.44, 0.62), 0.65 * patchy * smooth(away, 1.5, 0.2))
        foot = smooth(np.abs(np.abs(u) - track.along(zones.barrier, s)), 1.0, 0.3)
        return np.clip(mix(tint, tint * (1.12, 0.92, 0.85), foot), 0.0, 1.0)

    def runoff(s, u, points):
        tone = 0.86 + 0.07 * world_noise(s, u * 2.0, 17.0, "runoff", 3)
        tone = tone - 0.10 * smooth(np.abs(u), 7.5, 6.0)
        return np.stack([tone, 0.99 * tone, 0.96 * tone], -1)

    def stones(s, u, points):
        tone = 0.88 + 0.12 * world_noise(points[..., 0], points[..., 1], 9.0, "gravel", 3)
        return np.stack([tone, tone, tone], -1)

    for side, letter in ((LEFT, "L"), (RIGHT, "R")):
        zones = ZONES[side]
        edge = np.full(track.count, HALF_WIDTH)
        paved = edge + zones.asphalt
        stony = paved + zones.gravel
        behind = corridor_width(side)
        for k, stations in lap_chunks():
            soup = Soup()
            zone_strip(soup, m.asphalt, stations, side, edge, paved, 5, lap, runoff)
            zone_strip(soup, m.gravel, stations, side, paved, stony, 7, raked, stones)
            if soup.count:
                place(f"Runoff_{letter}_{k:02d}", make_mesh(f"Runoff_{letter}_{k:02d}", soup))
            turfed = Soup()
            wall = np.maximum(zones.barrier + 0.2, stony)
            zone_strip(turfed, m.grass, stations, side, stony, wall, 15, planar, grass)
            zone_strip(turfed, m.grass, stations, side, wall, behind, 8, planar, grass)
            place(f"Ground_Verge_{letter}_{k:02d}",
                  make_mesh(f"Ground_Verge_{letter}_{k:02d}", turfed))


# (across, height) of a kerb, from the road outwards.
KERB_SECTION = np.array([(0.0, 0.004), (0.06, 0.012), (0.45, 0.034), (0.95, 0.062),
                         (1.20, 0.070), (1.38, 0.052), (1.48, -0.03)])
KERB_STRIPE = 1.0
KERB_RIDGES = 3
KERB_RIDGE = 0.030


def kerb_tint(paint, stripe: int, s, u):
    """Paint of its own age, blackened by tyres near the road and buried in soil
    at the back."""
    across = np.abs(u) - HALF_WIDTH
    age = array_rng("kerb age", stripe, int(u.flat[0] > 0)).random()
    paint = np.asarray(paint) * (0.80 + 0.20 * age)
    tint = mix(np.broadcast_to(paint, (*s.shape, 3)), (0.50, 0.36, 0.30), 0.10 + 0.16 * (1 - age))
    smear = world_noise(s, across * 9.0, 14.0, "kerb smears", 3)
    smear = smooth(smear, -0.10, 0.55) * smooth(across, 1.15, 0.55)
    tint = mix(tint, (0.045, 0.043, 0.042), 0.72 * smear)
    earth = world_noise(s, across * 2.0, 3.5, "kerb earth", 3)
    earth = smooth(across + 0.35 * earth, 0.95, 1.38)
    return mix(tint, (0.205, 0.155, 0.105), 0.88 * earth)


def build_kerbs(m) -> None:
    """Red and white stripes a metre long, each with KERB_RIDGES ramped ridges."""
    red, white = (0.56, 0.035, 0.03), (0.93, 0.93, 0.90)
    ways, rise = [0.0], [0.0]
    for k in range(KERB_RIDGES):
        for way, high in ((0.02, 0.0), (0.72, 1.0), (0.80, 1.0), (0.94, 0.0)):
            ways.append((k + way) / KERB_RIDGES)
            rise.append(high)
    ways, rise = np.array([*ways, 1.0]), np.array([*rise, 0.0])
    for side, letter in ((LEFT, "L"), (RIGHT, "R")):
        present = ZONES[side].kerb > 0.02
        starts = np.where(present & ~np.roll(present, 1))[0]
        for number, first in enumerate(starts):
            length = int(np.argmin(np.roll(present, -first))) * track.step
            stripes = int(length / KERB_STRIPE)
            begin = first * track.step
            soup = Soup()
            across = KERB_SECTION[:, 0]
            for stripe in range(stripes):
                s = begin + (stripe + ways) * KERB_STRIPE
                ends = np.minimum(s - begin, begin + stripes * KERB_STRIPE - s)
                fade = smooth(ends, 0.0, 3.0)[:, None]
                ridge = KERB_RIDGE * rise[:, None] * smooth(across, 0.05, 0.6) * smooth(
                    across, 1.42, 1.05)
                lift = (KERB_SECTION[:, 1] + ridge) * fade + 0.004 * (1.0 - fade)
                u = side * (HALF_WIDTH + across)
                ss, uu = np.meshgrid(s, u, indexing="ij")
                points = track.surface(ss, uu)
                points[..., 2] += lift
                if side < 0:
                    ss, uu, points = ss[:, ::-1], uu[:, ::-1], points[:, ::-1]
                normal = np.cross(np.gradient(points, axis=0), np.gradient(points, axis=1))
                normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-9)
                colour = red if stripe % 2 else white
                soup.grid(m.kerb, points, normal, road_uv(ss, uu, 2.0),
                          kerb_tint(colour, stripe, ss, uu), np.ones(ss.shape))
            if soup.count:
                name = f"Kerb_{letter}_{number:02d}"
                place(name, make_mesh(name, soup))


# --- What lies on the road --------------------------------------------------


class Overlays:
    """Blended quads a few millimetres over the road, in chunks round the lap
    and by layer, so that each is one mesh."""

    def __init__(self, m):
        self.m = m
        self.layers = {name: {} for name in ("Stains", "Rubber", "Paint", "Soil")}

    def soup(self, layer: str, s: float) -> Soup:
        return self.layers[layer].setdefault(int(np.mod(s, track.length) // 100.0), Soup())

    def ribbon(self, layer, material, s, low, high, columns, lift, colour, alpha, uv2):
        """A strip over lap distances s, from low to high across."""
        shares = np.linspace(0.0, 1.0, columns)
        low, high = np.broadcast_to(low, s.shape), np.broadcast_to(high, s.shape)
        u = low[:, None] + (high - low)[:, None] * shares
        ss = np.broadcast_to(s[:, None], u.shape)
        alpha = np.broadcast_to(np.asarray(alpha, float), u.shape)
        self.soup(layer, float(s[0])).grid(
            material, track.surface(ss, u, lift), surface_normals(ss, u),
            road_uv(ss, u, 2.0 if layer == "Paint" else UV_TILE),
            np.broadcast_to(np.asarray(colour, float), (*u.shape, 3)), alpha,
            uv2(ss, u) if uv2 else None)

    def paint(self, s0, s1, u0, u1, colour=(1.0, 1.0, 1.0), alpha=1.0, lift=0.004):
        """A painted bar; u0 and u1 may be functions of s."""
        cuts = np.arange(math.ceil(s0 / track.step + 1e-6),
                         math.floor(s1 / track.step - 1e-6) + 1) * track.step
        s = np.concatenate([[s0], cuts, [s1]])
        for k in range(0, len(s) - 1, 96):
            part = s[k:k + 97]
            low = u0(part) if callable(u0) else u0
            high = u1(part) if callable(u1) else u1
            columns = 2 if np.max(np.abs(np.subtract(high, low))) < 1.0 else 7
            self.ribbon("Paint", self.m.paint, part, low, high, columns, lift, colour,
                        alpha, None)

    def film(self, s0, s1, centre, width, strength, half: int, lift, columns=3,
             shift: float = 0.0):
        """Rubber along the u of centre(s): half 0 a wide film, 1 one tyre."""
        s = np.arange(s0, s1 + 0.01, track.step if half == 0 else 1.0)
        for k in range(0, len(s) - 1, 96):
            part = s[k:k + 97]
            middle = centre(part)

            def uv2(ss, u):
                away = (u - middle[:, None]) / width + 0.5
                return np.stack([0.5 * half + 0.5 * np.clip(away, 0.004, 0.996),
                                 (ss - part[0] + (k + shift)) / 8.0], -1)

            self.ribbon("Rubber", self.m.rubber, part, middle - width / 2,
                        middle + width / 2, columns, lift, (1.0, 1.0, 1.0),
                        strength(part)[:, None], uv2)

    def earth(self, stations, side, edge, width, strength, lift):
        """Worn soil from edge outwards (or inwards, for a width below 0)."""
        s = stations * track.step
        ends = np.sort(np.stack([side * edge, side * (edge + width)]), axis=0)
        first = float(s[0])

        def uv2(ss, u):
            away = (np.abs(u) - edge[:, None]) / width
            return np.stack([np.clip(away, 0.004, 0.996), (ss - first) / 5.0 + 0.37 * side], -1)

        self.ribbon("Soil", self.m.soil, s, ends[0], ends[1], 3, lift, (1.0, 1.0, 1.0),
                    strength[:, None], uv2)

    def stain(self, kind, s, u, length, width, turn, alpha):
        a, b = np.meshgrid(np.linspace(-0.5, 0.5, 5), np.linspace(-0.5, 0.5, 4),
                           indexing="ij")
        x, y = a * length, b * width
        ss = s + x * math.cos(turn) - y * math.sin(turn)
        uu = u + x * math.sin(turn) + y * math.cos(turn)
        cu, cv = DECALS[kind]
        uv2 = np.stack([(cu + 0.5 + b * 0.985) / 2, (cv + 0.5 + a * 0.985) / 2], -1)
        self.soup("Stains", s).grid(
            self.m.stains, track.surface(ss, uu, 0.0025), surface_normals(ss, uu),
            road_uv(ss, uu), np.ones((*ss.shape, 3)), np.full(ss.shape, alpha), uv2)

    def place(self) -> None:
        for name, soups in self.layers.items():
            place_chunks(f"Road_{name}", soups)


def wear_verges(o: Overlays) -> None:
    """Bare earth where the grass meets the road and the kerbs, and what of it
    the wheels carry onto the road's edge."""
    for side in (LEFT, RIGHT):
        zones = ZONES[side]
        turfed = (zones.asphalt < 0.02) & (zones.gravel < 0.02)
        turfed &= zones.kind != "none"
        kerbed = np.where(zones.kerb > 0.02, 1.0, 0.0)
        edge = turf_edge(zones)
        jump = np.abs(np.diff(edge, append=edge[0])) > 0.2
        patchy = 0.5 + 0.5 * world_noise(track.s, 3.0 * side, 26.0, "earth", 3)
        strength = np.clip(0.42 + 0.5 * patchy + 0.35 * kerbed, 0.0, 1.0)
        for _, stations in lap_chunks():
            at = stations % track.count
            fine = turfed[at] & ~jump[at]
            for run in np.split(np.arange(len(at)), np.where(np.diff(fine.astype(int)))[0] + 1):
                if not fine[run[0]] or len(run) < 3:
                    continue
                here, k = stations[run], at[run]
                o.earth(here, side, edge[k] - 0.02, 1.3, strength[k], 0.012)
                if not kerbed[k].any():
                    o.earth(here, side, edge[k], -0.55, 0.55 * strength[k], 0.0042)


def lay_rubber(o: Overlays) -> None:
    def line(s):
        return track.along(track.line, s)

    def groove(s):
        bent = smooth(np.abs(track.along(track.curvature, s)), 0.002, 0.014)
        return np.clip(0.54 + 0.24 * bent + 0.40 * braking(s), 0.0, 1.0)

    lap = track.length
    for k in range(0, track.count, CHUNK):
        end = min(k + CHUNK, track.count)
        o.film(k * track.step, end * track.step, line, 4.6, groove, 0, 0.003, 9)
        for shift in (-0.8, 0.8):
            o.film(k * track.step, end * track.step,
                   lambda s, a=shift: line(s) + a, 0.75,
                   lambda s: 0.85 * groove(s), 0, 0.0034, 3, shift=2.7)

    rng = array_rng("skids")
    zones = [(HAIRPIN.s0 - 90.0, HAIRPIN.s0 + 6.0, 56, 1.4),
             (HAIRPIN.at(0.5), HAIRPIN.s1 + 25.0, 12, 1.4),
             (SWEEPER.s0 - 35.0, SWEEPER.at(0.15), 9, 1.0),
             (ESSES[0].s0 - 20.0, ESSES[0].at(0.2), 7, 0.9),
             (ESSES[2].s0 - 28.0, ESSES[2].at(0.2), 11, 1.1),
             (LAST.s0 - 65.0, LAST.at(0.35), 36, 1.2)]
    for start, end, count, spread in zones:
        for _ in range(count):
            s0 = rng.uniform(start, end - 10.0)
            s1 = min(s0 + rng.uniform(12.0, 55.0), end + 14.0)
            aside, drift = rng.normal(0.0, spread), rng.normal(0.0, 0.012)
            dark = rng.uniform(0.45, 1.0)
            tail = rng.uniform(2.0, 9.0)
            for wheel in (-0.81, 0.81):
                if rng.random() < 0.12:
                    continue

                def path(s, wheel=wheel):
                    middle = np.clip(line(s) + aside + drift * (s - s0), -4.95, 4.95)
                    return middle + wheel

                def strength(s, s0=s0, s1=s1):
                    return dark * smooth(s, s0, s0 + tail) * smooth(s, s1, s1 - 1.5)

                o.film(s0, s1, path, 0.29, strength, 1, 0.0045, 2,
                       shift=float(rng.uniform(0, 8)))

    for slot, (s, u) in enumerate(grid_slots()):
        spin = rng.uniform(5.0, 13.0)
        dark = rng.uniform(0.35, 0.85)
        for wheel in (-0.8, 0.8):
            o.film(s - 3.6, s - 3.6 + spin, lambda q, v=u + wheel: np.full(q.shape, v), 0.31,
                   lambda q, a=s - 3.6, b=spin, d=dark: d * smooth(q, a + b, a + 0.3 * b),
                   1, 0.0045, 2, shift=slot * 1.3)

    wander = [(HAIRPIN.s0 - 30.0, 46.0, 5.0, 0.16), (HAIRPIN.s0 - 14.0, 40.0, 4.2, 0.24),
              (SWEEPER.at(0.55), 38.0, 4.6, 0.12), (LAST.s1 - 30.0 - lap, 40.0, 5.0, 0.07)]
    for start, length, u, slope in wander:
        for wheel in (-0.8, 0.8):
            o.film(start, start + length,
                   lambda q, a=start, b=u + wheel, c=slope: b + c * (q - a), 0.3,
                   lambda q, a=start, b=length: 0.9 * smooth(q, a, a + 6) * smooth(
                       q, a + b, a + b - 8), 1, 0.0045, 2)


GRID_COUNT = 16
GRID_GAP = 8.0


def grid_slots():
    """(s, u) of each grid box's front, pole first."""
    return [(-6.0 - GRID_GAP * k, 2.6 if k % 2 == 0 else -2.6) for k in range(GRID_COUNT)]


# A stencil's bars, as (from, to) up and across a digit 1 by 0.55 m.
DIGIT_BARS = {"a": (0.87, 1.0, 0.0, 0.55), "g": (0.435, 0.565, 0.0, 0.55),
              "d": (0.0, 0.13, 0.0, 0.55), "f": (0.5, 1.0, 0.0, 0.13),
              "b": (0.5, 1.0, 0.42, 0.55), "e": (0.0, 0.5, 0.0, 0.13),
              "c": (0.0, 0.5, 0.42, 0.55)}
DIGITS = ["abcdef", "bc", "abged", "abgcd", "fgbc", "afgcd", "afgedc", "abc", "abcdefg",
          "abcdfg"]


def paint_number(o: Overlays, number: int, s: float, u: float) -> None:
    """Read by a driver on the lap; (s, u) is the foot of its left edge."""
    for k, digit in enumerate(str(number)):
        for bar in DIGITS[int(digit)]:
            low, high, near, far = DIGIT_BARS[bar]
            left = u - 0.68 * k
            o.paint(s + 1.2 * low, s + 1.2 * high, left - far, left - near, lift=0.0045)


def paint_lines(o: Overlays) -> None:
    white = (1.0, 1.0, 1.0)
    for k in range(0, track.count, CHUNK):
        a, b = k * track.step, min(k + CHUNK, track.count) * track.step
        for u in (-5.92, 5.76):
            o.paint(a, b, u, u + 0.16, white)

    for row in range(3):
        for column in range(30):
            if (row + column) % 2 == 0:
                o.paint(0.4 * row - 0.6, 0.4 * row - 0.2, -6.0 + 0.4 * column,
                        -5.6 + 0.4 * column, white, 0.95, 0.005)
            else:
                o.paint(0.4 * row - 0.6, 0.4 * row - 0.2, -6.0 + 0.4 * column,
                        -5.6 + 0.4 * column, (0.025, 0.025, 0.025), 0.95, 0.005)

    for place_on_grid, (s, u) in enumerate(grid_slots(), 1):
        wide = 0.68 * len(str(place_on_grid)) - 0.13
        outer = 5.55 if u > 0 else -4.05 - (1.23 - wide)
        paint_number(o, place_on_grid, s - 1.35, outer)
        o.paint(s, s + 0.16, u - 1.25, u + 1.25, white)
        for edge in (u - 1.25, u + 1.09):
            o.paint(s - 1.1, s, edge, edge + 0.16, white)
        o.paint(s - 5.2, s - 5.05, u - 0.35, u + 0.35, (0.95, 0.62, 0.05))

    # Pit entry and exit, the pit lane's lines and its boxes.
    straight0, straight1 = PIT_IN + 62.0, PIT_OUT - 62.0
    o.paint(PIT_IN + 8.0, straight0,
            lambda s: -6.15 - 3.0 * smooth(s, PIT_IN + 8.0, straight0),
            lambda s: -6.0 - 3.0 * smooth(s, PIT_IN + 8.0, straight0), white)
    o.paint(straight1, PIT_OUT + 6.0,
            lambda s: -6.15 - 3.0 * smooth(s, PIT_OUT + 6.0, straight1),
            lambda s: -6.0 - 3.0 * smooth(s, PIT_OUT + 6.0, straight1), white)
    o.paint(straight0, straight1, -11.0, -10.85, white)
    o.paint(straight0, straight1, -15.6, -15.45, white)
    o.paint(straight0, straight1, -21.6, -21.45, (0.95, 0.62, 0.05))
    for limit in (straight0, straight1):
        o.paint(limit, limit + 0.35, -15.5, -10.9, white)
    for s in np.arange(-150.0 - START_X, 95.0 - START_X, 9.0):
        o.paint(s, s + 0.12, -21.5, -15.6, white)
        o.paint(s + 4.4, s + 4.6, -19.2, -17.6, (0.95, 0.62, 0.05))

    # Bands over the hairpin's and the sweeper's asphalt runoff.
    blue = (0.035, 0.12, 0.42)
    for start, end, bands in (
            (HAIRPIN.s0 - 14.0, HAIRPIN.s1 + 12.0, 4), (SWEEPER.at(0.2), SWEEPER.s1 + 18.0, 2)):
        for band in range(bands):
            inner = 7.9 + 1.75 * band
            o.paint(start, end, inner, inner + 0.95, blue if band % 2 == 0 else white, 0.92)
    for corner in ESSES:
        side = corner.outside
        ends = sorted((side * 7.6, side * 8.5))
        o.paint(corner.at(0.55), corner.s1 + 34.0, *ends, blue, 0.9)

    # Seams the pavers left, sealed with tar.
    rng = array_rng("seams")
    tar = (0.022, 0.022, 0.024)
    for u in (-2.0, 2.0):
        for k in range(0, track.count, CHUNK // 2):
            a, b = k * track.step, min(k + CHUNK // 2, track.count) * track.step
            phase = rng.uniform(0, 9)
            o.paint(a, b, lambda s: u - 0.022 + 0.012 * np.sin(s * 0.9 + phase),
                    lambda s: u + 0.022 + 0.014 * np.sin(s * 1.7 + phase), tar, 0.8, 0.003)
    for k in range(1, int(track.length / 83.0)):
        o.paint(83.0 * k, 83.0 * k + 0.05, -6.0, 6.0, tar, 0.85, 0.003)


def scatter_stains(o: Overlays) -> None:
    rng = array_rng("stains")
    for _ in range(150):
        o.stain("cracks", rng.uniform(0, track.length), rng.uniform(-3.8, 3.8),
                rng.uniform(2.5, 4.5), rng.uniform(2.5, 4.2), rng.integers(4) * math.pi / 2,
                rng.uniform(0.45, 0.85))
    for _ in range(34):
        u = float(rng.choice([-4.0, 0.0, 4.0]))
        o.stain("patch", rng.uniform(0, track.length), u, rng.uniform(3.0, 9.0),
                rng.uniform(2.2, 3.7), 0.0, rng.uniform(0.6, 0.95))
    for _ in range(46):
        o.stain("oil", rng.uniform(0, track.length), rng.uniform(-4.5, 4.5),
                rng.uniform(0.6, 1.8), rng.uniform(0.5, 1.2), rng.uniform(0, TAU),
                rng.uniform(0.35, 0.8))
    for s, u in grid_slots():
        o.stain("oil", s - 3.0 + rng.normal(0, 0.4), u + rng.normal(0, 0.2), 1.5, 1.0,
                rng.uniform(0, TAU), 0.75)
    for s in np.arange(-146.0 - START_X, 95.0 - START_X, 9.0):
        o.stain("oil", s, -18.5 + rng.normal(0, 0.5), 2.2, 1.6, rng.uniform(0, TAU), 0.8)

    for s in np.arange(0.0, track.length, 3.9):
        bend = float(track.along(track.curvature, s))
        busy = max(float(smooth(abs(bend), 0.003, 0.012)), float(braking(s)) * 0.8, 0.12)
        line = float(track.along(track.line, s))
        for side in (LEFT, RIGHT):
            u = side * 4.7
            if abs(u - line) > 3.2:
                o.stain("marbles", s, u, 4.4, 2.5, 0.0, 0.9 * busy)


# --- Barriers ---------------------------------------------------------------

MODULE = 4.0


def steel_barrier_mesh(m):
    """Three W-beams, 4 m long, on I-section posts; +y is the track's side."""
    soup = Soup()
    beam = np.array([(0.0, 0.0), (0.035, 0.03), (0.08, 0.055), (0.08, 0.105), (0.02, 0.14),
                     (0.02, 0.17), (0.08, 0.205), (0.08, 0.255), (0.035, 0.28), (0.0, 0.31)])
    for base in (0.16, 0.50, 0.84):
        section = beam + (0.05, base)
        add_profile(soup, m.steel, section, 0.0, MODULE,
                    (0.55, 0.565, 0.58), rounded=True)
        for x in (1.0, 3.0):
            add_box(soup, m.steel, (x - 0.02, 0.125, base + 0.135), (x + 0.02, 0.085, base + 0.175),
                    (0.35, 0.36, 0.37), skip=("-y",))
    for x in (1.0, 3.0):
        add_box(soup, m.steel, (x - 0.05, -0.10, -0.4), (x + 0.05, 0.05, 1.18),
                (0.44, 0.45, 0.46), skip=("-z",))
    return make_mesh("Barrier_Steel", soup)


BURIED_END = 9.0


def steel_end_mesh(m):
    """Where a steel barrier ends: its beams run down into the ground over 9 m
    and turn a little away from the road. +y is the track's side."""
    soup = Soup()
    beam = np.array([(0.0, 0.0), (0.035, 0.03), (0.08, 0.055), (0.08, 0.105), (0.02, 0.14),
                     (0.02, 0.17), (0.08, 0.205), (0.08, 0.255), (0.035, 0.28), (0.0, 0.31)])
    shares = np.linspace(0.0, 1.0, 10)
    fall, flare = 1.45 * smooth(shares, 0.0, 1.0) * shares, 0.9 * shares ** 2
    for base in (0.16, 0.50, 0.84):
        points = np.stack([np.stack([np.full(len(beam), share * BURIED_END),
                                     beam[:, 0] + 0.05 - away, beam[:, 1] + base - down], -1)
                           for share, down, away in zip(shares, fall, flare)])
        normals = np.cross(np.gradient(points, axis=1), np.gradient(points, axis=0))
        soup.grid(m.steel, points, normals, points[..., [0, 2]],
                  np.broadcast_to((0.55, 0.565, 0.58), points.shape),
                  np.ones(points.shape[:2]), flip=True)
    for x in (1.0, 3.0, 5.0, 7.0):
        down, away = np.interp(x / BURIED_END, shares, fall), np.interp(x / BURIED_END, shares,
                                                                      flare)
        if 1.18 - down > 0.1:
            add_box(soup, m.steel, (x - 0.05, -0.10 - away, -0.4),
                    (x + 0.05, 0.05 - away, 1.18 - down), (0.44, 0.45, 0.46), skip=("-z",))
    return make_mesh("Barrier_SteelEnd", soup)


def bury_barrier_ends(m) -> None:
    """The steel barrier at both sides of the pit lane's gap, and cushions of
    tyres at the pit wall's ends."""
    end = steel_end_mesh(m)
    for start, stop in barrier_runs(RIGHT, ["steel", "tyre"]):
        for s, way in ((start, -1), (stop, 1)):
            number = int(round(s / track.step + way)) % track.count
            if ZONES[RIGHT].kind[number] != "none" and track.length > stop - start:
                continue
            stations = np.array([s, s + way * BURIED_END])
            points = verge_surface(stations, -barrier_offset(stations, RIGHT))
            along = points[1] - points[0]
            # Along the lap +y falls on the road's side; against it, mirrored.
            matrix = frame_at(points[0], along * way, scale=(way, 1.0, 1.0))
            place("Barrier_SteelEnd", end, matrix)

    soup = Soup()
    for row, count in enumerate((1, 2, 2)):
        for column in range(count):
            for level in range(4):
                add_tyre(soup, m, (0.35 + 0.62 * row, (column - (count - 1) / 2) * 0.64,
                                   0.13 + 0.25 * level), 0.32,
                         (0.62, 0.05, 0.04) if (row + level) % 2 else (0.75, 0.74, 0.70))
    cushion = make_mesh("Barrier_Cushion", soup)
    for s, way in ((PIT_IN + 62.0, -1), (PIT_OUT - 62.0, 1)):
        x, y, z = track.surface(s + way * 2.0, -PIT_WALL)
        place("Barrier_Cushion", cushion, standing(x, y, z, 0.0 if way < 0 else math.pi))


# (out, up) of the lower and upper edge of the part of a concrete unit's face
# that it leaves out: the stadium's boards are the face there.
WALL_BOARD = ((0.17, 0.30), (0.1194, 0.95))
WALL_JOINT = 0.012


def concrete_wall_mesh(m, name: str, band):
    """A 4 m cast unit with a battered foot, its top painted, for a board to
    close."""
    soup = Soup()
    top = [(-0.20, 1.05), (0.09, 1.05), (0.115, 1.02), WALL_BOARD[1]]
    foot = [WALL_BOARD[0], (0.27, 0.12), (0.28, -0.4)]
    gap = WALL_JOINT
    add_profile(soup, m.concrete, top[::-1], gap, MODULE - gap, band)
    add_profile(soup, m.concrete, foot[::-1], gap, MODULE - gap,
                [(0.55, 0.54, 0.52), (0.86, 0.85, 0.82)])
    add_profile(soup, m.concrete, [(-0.20, 1.05), (-0.24, -0.4)], gap, MODULE - gap)
    for x, normal in ((gap, -1.0), (MODULE - gap, 1.0)):
        points = [(x, -0.24, -0.4), (x, 0.28, -0.4), (x, 0.09, 1.05), (x, -0.20, 1.05)]
        soup.add(m.concrete, points, [0, 1, 2, 3] if normal > 0 else [3, 2, 1, 0],
                 (normal, 0, 0), np.array(points)[:, 1:] / 4.0, (0.4, 0.4, 0.4))
    return make_mesh(name, soup)


def add_tyre(soup: Soup, m, centre, radius: float, colour) -> None:
    """A slick lying flat."""
    section = np.array([(0.62, -0.09), (0.70, -0.13), (0.94, -0.125), (1.0, -0.08),
                        (1.0, 0.08), (0.94, 0.125), (0.70, 0.13), (0.62, 0.09)])
    turn = np.linspace(0.0, TAU, 17)
    across = section[:, 0] * radius
    points = np.stack([centre[0] + across[None] * np.cos(turn)[:, None],
                       centre[1] + across[None] * np.sin(turn)[:, None],
                       np.broadcast_to(centre[2] + section[:, 1], (17, 8))], -1)
    normal = np.cross(np.gradient(points, axis=1), np.gradient(points, axis=0))
    normal[[0, -1]] = 0.5 * (normal[0] + normal[-1])
    uv = np.stack(np.broadcast_arrays(turn[:, None], section[None, :, 1]), -1)
    soup.grid(m.tyre, points, -normal, uv, np.broadcast_to(colour, points.shape),
              np.ones((17, 8)))


def tyre_wall_mesh(m, name: str, band):
    """2 m of tyres stacked three deep behind a painted conveyor belt."""
    soup = Soup()
    rng = array_rng(name)
    for row in range(3):
        for column in range(3):
            for level in range(5 if row == 0 else 4, 3 if row else 1, -1):
                centre = (0.34 + 0.664 * column + rng.normal(0, 0.012),
                          -0.36 - 0.66 * row + rng.normal(0, 0.012), 0.13 + 0.245 * (level - 1))
                add_tyre(soup, m, centre, 0.325, np.full(3, rng.uniform(0.018, 0.038)))
    low, high = 0.06, 1.0
    waves = np.linspace(0.0, 2.0, 9)
    bulge = 0.012 * np.sin(waves / 2.0 * TAU * 3.0)
    levels = np.array([low, 0.5, 0.501, high])
    for k, colour in ((0, (0.80, 0.80, 0.77)), (2, band)):
        points = np.array([[(x, 0.005 + b, z) for x, b in zip(waves, bulge)]
                           for z in levels[k:k + 2]])
        soup.grid(m.belt, points, np.broadcast_to((0.0, 1.0, 0.0), points.shape),
                  points[..., [0, 2]], np.broadcast_to(colour, points.shape),
                  np.ones(points.shape[:2]))
    for x in (0.34, 1.0, 1.66):
        for z in (0.28, 0.76):
            add_box(soup, m.steel, (x - 0.035, 0.015, z - 0.035), (x + 0.035, 0.035, z + 0.035),
                    (0.4, 0.4, 0.4), skip=("-y",))
    return make_mesh(name, soup)


def catch_fence_mesh(m):
    """4 m of debris fence: a post that leans over the track, mesh and cables."""
    soup = Soup()
    post = [(0.0, 0.0, -0.3), (0.0, 0.0, 3.2), (0.0, 0.22, 3.75), (0.0, 0.70, 4.25)]
    add_tube(soup, m.steel, post, 0.055, 7, (0.36, 0.37, 0.38))
    line = np.array(post)[1:]
    lean = [np.array((0.0, 0.0, 0.95)), *line]
    for x0, x1 in ((0.0, MODULE),):
        reach = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(lean, axis=0), axis=1))])
        points = np.array([[(x, p[1] + 0.06, p[2]) for x in (x0, x1)] for p in lean])
        uv = np.array([[(x / 0.7, r / 0.7) for x in (x0, x1)] for r in reach])
        soup.grid(m.fence, points, np.broadcast_to((0.0, 1.0, 0.0), points.shape), uv,
                  np.ones(points.shape), np.ones(points.shape[:2]))
    add_tube(soup, m.steel, [(0.0, 0.76, 4.25), (MODULE, 0.76, 4.25)], 0.024, 5,
             (0.45, 0.46, 0.47))
    return make_mesh("Barrier_CatchFence", soup)


def barrier_runs(side: int, wanted):
    """(start, end) lap distances of the stretches whose kind is wanted."""
    kind = ZONES[side].kind
    there = np.isin(kind.astype(str), wanted)
    if there.all():
        return [(0.0, track.length)]
    starts = np.where(there & ~np.roll(there, 1))[0]
    return [(k * track.step, (k + int(np.argmin(np.roll(there, -k)))) * track.step)
            for k in starts]


def along_barrier(name: str, choose, length: float, side: int, start: float, end: float,
                  offset: float = 0.0, u=None) -> None:
    """Modules set end to end along the barrier's line, or along a constant u,
    stretched a little to fit. choose(k) gives the k-th mesh."""
    s = np.arange(start, end + 0.3, 0.3)
    away = np.full(s.shape, u) if u is not None else side * (barrier_offset(s, side) + offset)
    points = verge_surface(s, away)
    if side == LEFT:
        points = points[::-1]
    reach = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])
    count = max(round(reach[-1] / length), 1)
    cuts = np.linspace(0.0, reach[-1], count + 1)
    posts = np.stack([np.interp(cuts, reach, points[:, k]) for k in range(3)], 1)
    for k in range(count):
        way = posts[k + 1] - posts[k]
        stretch = np.linalg.norm(way) / length
        place(name, choose(k), frame_at(posts[k], way, scale=(stretch, 1.0, 1.0)))


def build_barriers(m) -> None:
    steel, fence = steel_barrier_mesh(m), catch_fence_mesh(m)
    blue, white, red = (0.05, 0.15, 0.50), (0.93, 0.93, 0.90), (0.60, 0.04, 0.035)
    walls = [concrete_wall_mesh(m, "Barrier_WallWhite", white),
             concrete_wall_mesh(m, "Barrier_WallBlue", blue)]
    tyres = [tyre_wall_mesh(m, "Barrier_TyresRed", red),
             tyre_wall_mesh(m, "Barrier_TyresWhite", white)]

    for side in (LEFT, RIGHT):
        for start, end in barrier_runs(side, ["steel", "tyre"]):
            along_barrier("Barrier_Steel", lambda k: steel, MODULE, side, start, end)
        for start, end in barrier_runs(side, ["tyre"]):
            along_barrier("Barrier_Tyres", lambda k: tyres[k // 2 % 2], 2.0, side, start, end,
                          -0.25)
        for start, end in barrier_runs(side, ["wall"]):
            along_barrier("Barrier_Wall", lambda k: walls[k // 3 % 2], MODULE, side, start, end)
            along_barrier("Barrier_CatchFence", lambda k: fence, MODULE, side, start, end, 0.32)

    along_barrier("Barrier_CatchFence", lambda k: fence, MODULE, LEFT, HAIRPIN.s0 - 12.0,
                  HAIRPIN.s1 + 30.0, 2.6)
    along_barrier("Barrier_PitWall", lambda k: walls[0], MODULE, RIGHT, PIT_IN + 62.0,
                  PIT_OUT - 62.0, u=-PIT_WALL)
    bury_barrier_ends(m)


# --- Landscape meshes -------------------------------------------------------

NEAR_STEP = 4.0
FAR_STEP = 16.0
NEAR_BOX = (-560.0, 432.0, -576.0, 192.0)
FAR_REACH = 1536.0
MIDDLE = (-64.0, -192.0)
NEAR_CHUNK = 128.0


def corridor_depth(x, y):
    """How far inside the road's corridor of strips a place is, metres."""
    s, u = track.nearest(x, y)
    outer = np.where(u > 0, track.along(corridor_width(LEFT), s),
                     track.along(corridor_width(RIGHT), s))
    return outer - np.abs(u)


def track_distance(x, y):
    x, y = np.asarray(x, float), np.asarray(y, float)
    flat = np.empty(x.size)
    xs, ys = x.ravel(), y.ravel()
    centre = track.centre[::LAYOUT_STEP]
    for k in range(0, len(xs), 40000):
        part = slice(k, k + 40000)
        flat[part] = np.sqrt(((xs[part, None] - centre[:, 0]) ** 2
                              + (ys[part, None] - centre[:, 1]) ** 2).min(1))
    return flat.reshape(x.shape)


def landscape_tint(x, y):
    far = track_distance(x, y)
    colour = grass_tint(x, y)
    mown = np.tanh(2.0 * np.sin(far * TAU / 16.0)) * smooth(far, 95.0, 60.0)
    colour = colour * (1.0 + 0.07 * mown)[..., None]
    rough = world_noise(x, y, 34.0, "rough", 4)
    colour = mix(colour, colour * (1.0, 0.84, 0.70), smooth(rough, 0.0, 0.8)
                 * smooth(far, 24.0, 50.0))
    woods = forest_share(x, y, far) * smooth(far, 40.0, 70.0)
    return np.clip(mix(colour, (0.42, 0.38, 0.40), 0.85 * woods), 0.0, 1.0)


# What fields grow: pasture, hay, stubble, ploughed earth, winter wheat.
CROPS = np.array([(0.135, 0.180, 0.050), (0.215, 0.215, 0.080), (0.310, 0.255, 0.115),
                  (0.165, 0.120, 0.078), (0.105, 0.185, 0.042)])


def land_colour(x, y):
    """The far land's colour itself; it has no texture."""
    far = track_distance(x, y)
    colour = landscape_tint(x, y) * mean_colour("Grass")
    draws = field_at(x, y)
    crop = CROPS[np.minimum((draws[..., 1] * len(CROPS)).astype(int), len(CROPS) - 1)]
    crop = crop * (0.82 + 0.36 * draws[..., 2])[..., None]
    crop = crop * (1.0 + 0.10 * world_noise(x, y, 60.0, "crop", 3))[..., None]
    return mix(colour, crop, 0.92 * farmed(x, y, far) * smooth(far, FARMED_FROM, 300.0))


def grid_normals(x, y, reach: float):
    dx = ground_height(x + reach, y) - ground_height(x - reach, y)
    dy = ground_height(x, y + reach) - ground_height(x, y - reach)
    normal = np.stack([-dx, -dy, np.full(x.shape, 2.0 * reach)], -1)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def build_landscape(m) -> None:
    x0, x1, y0, y1 = NEAR_BOX
    xs, ys = np.arange(x0, x1 + 1, NEAR_STEP), np.arange(y0, y1 + 1, NEAR_STEP)
    x, y = np.meshgrid(xs, ys, indexing="ij")
    z = ground_height(x, y)
    # The edge follows the coarse grid's straight edges outside.
    for index in ((0, slice(None)), (-1, slice(None)), (slice(None), 0), (slice(None), -1)):
        ruler = ys if isinstance(index[1], slice) else xs
        coarse = slice(None, None, int(FAR_STEP / NEAR_STEP))
        z[index] = np.interp(ruler, ruler[coarse], z[index][coarse])
    inside = np.stack([corridor_depth(x[k], y[k]) for k in range(len(xs))])
    z = z - 1.1 * smooth(inside, 0.4, 4.0)
    normals, tint = grid_normals(x, y, 2.0), landscape_tint(x, y)

    size = int(NEAR_CHUNK / NEAR_STEP)
    number = 0
    for i in range(0, len(xs) - 1, size):
        for j in range(0, len(ys) - 1, size):
            part = (slice(i, i + size + 1), slice(j, j + size + 1))
            add_ground(m, f"Ground_Near_{number:02d}", x[part], y[part], z[part],
                       normals[part], tint[part], inside[part])
            number += 1

    ruler = np.arange(-FAR_REACH, FAR_REACH + 1, FAR_STEP)
    x, y = np.meshgrid(ruler + MIDDLE[0] - (MIDDLE[0] - x0) % FAR_STEP,
                       ruler + MIDDLE[1] - (MIDDLE[1] - y0) % FAR_STEP, indexing="ij")
    z = ground_height(x, y)
    normals, tint = grid_normals(x, y, 8.0), land_colour(x, y)
    hidden = (x[:-1, :-1] >= x0) & (x[1:, 1:] <= x1) & (y[:-1, :-1] >= y0) & (y[1:, 1:] <= y1)
    size = 48
    number = 0
    for i in range(0, len(ruler) - 1, size):
        for j in range(0, len(ruler) - 1, size):
            part = (slice(i, i + size + 1), slice(j, j + size + 1))
            cells = (slice(i, i + size), slice(j, j + size))
            add_ground(m, f"Ground_Far_{number:02d}", x[part], y[part], z[part],
                       normals[part], tint[part], hide=hidden[cells], material=m.land)
            number += 1


def add_ground(m, name, x, y, z, normals, tint, inside=None, hide=None,
               material=None) -> None:
    rows, columns = x.shape
    k = np.arange(rows * columns).reshape(rows, columns)
    quads = np.stack([k[:-1, :-1], k[1:, :-1], k[1:, 1:], k[:-1, 1:]], -1)
    if inside is not None:
        deep = inside > 6.0
        hide = deep[:-1, :-1] & deep[1:, :-1] & deep[1:, 1:] & deep[:-1, 1:]
    quads = quads[~hide]
    if not len(quads):
        return
    used = np.unique(quads)
    renumber = np.zeros(rows * columns, int)
    renumber[used] = np.arange(len(used))
    points = np.stack([x, y, z], -1).reshape(-1, 3)[used]
    origin = np.floor(points[:, :2].min(0) / UV_TILE)
    soup = Soup()
    soup.add(material or m.grass, points, renumber[quads], normals.reshape(-1, 3)[used],
             points[:, :2] / UV_TILE - origin, tint.reshape(-1, 3)[used])
    place(name, make_mesh(name, soup))


def build_paddock(m) -> None:
    """Asphalt over the paddock and beneath the pit building."""
    xs = np.linspace(-168.0, 82.0, 42)
    ys = np.linspace(-78.0, -26.8, 11)
    x, y = np.meshgrid(xs, ys, indexing="ij")
    points = np.stack([x, y, np.full(x.shape, 0.03)], -1)
    tone = 0.80 + 0.10 * world_noise(x, y, 30.0, "paddock", 3)
    soup = Soup()
    soup.grid(m.asphalt, points, np.broadcast_to((0.0, 0.0, 1.0), points.shape),
              points[..., :2] / UV_TILE + 60.0, np.stack([tone] * 3, -1), np.ones(x.shape))
    place("Pit_Paddock", make_mesh("Pit_Paddock", soup))


# --- Plants -----------------------------------------------------------------


def add_cards(soup: Soup, m, centres, normals, size, region: str, colours, rng,
              shading=None) -> None:
    """A leaf card at each centre facing about its normal, turned at random;
    shading: the normals it is lit by."""
    n = len(centres)
    normals = normals + rng.normal(0.0, 0.45, (n, 3))
    normals /= np.linalg.norm(normals, axis=1, keepdims=True)
    side = np.cross(normals, rng.normal(0.0, 1.0, (n, 3)))
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    up = np.cross(normals, side)
    half = 0.5 * np.broadcast_to(size, (n,))[:, None]
    corners = np.stack([centres - (side + up) * half, centres + (side - up) * half,
                        centres + (side + up) * half, centres - (side - up) * half], 1)
    cu, cv = FOLIAGE[region]
    uv = (np.array([(0, 0), (1, 0), (1, 1), (0, 1)]) * 0.99 + 0.005 + (cu, cv)) / 2.0
    lit = normals if shading is None else shading
    soup.add(m.leaves, corners, np.arange(4 * n).reshape(n, 4), np.repeat(lit, 4, 0),
             np.tile(uv, (n, 1)), np.repeat(np.clip(colours, 0, 1), 4, 0))


def crown(soup: Soup, m, rng, blobs, cards: int, size: float, region: str, tone,
          hollow: float = 0.55) -> None:
    """Leaves over ellipsoids (centre, radii), darker inside and below."""
    blobs = [(np.asarray(c, float), np.asarray(r, float)) for c, r in blobs]
    volume = np.array([r.prod() ** (2 / 3) for _, r in blobs])
    pick = rng.choice(len(blobs), cards, p=volume / volume.sum())
    way = rng.normal(0.0, 1.0, (cards, 3))
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    away = rng.uniform(hollow, 1.0, cards)
    centres = np.array([c for c, _ in blobs])[pick]
    radii = np.array([r for _, r in blobs])[pick]
    points = centres + way * radii * away[:, None]
    middle = np.average([c for c, _ in blobs], axis=0, weights=volume)
    whole = points - middle
    whole /= np.maximum(np.linalg.norm(whole, axis=1, keepdims=True), 1e-6)
    shading = way * 0.55 + whole * 0.6 + (0.0, 0.0, 0.25)
    shading /= np.linalg.norm(shading, axis=1, keepdims=True)
    low, high = points[:, 2].min(), points[:, 2].max()
    lift = (points[:, 2] - low) / max(high - low, 0.1)
    shade = (0.50 + 0.50 * smooth(away, hollow, 1.0)) * (0.72 + 0.28 * lift)
    shade = shade * rng.uniform(0.85, 1.1, cards)
    tones = np.broadcast_to(np.asarray(tone, float), (len(blobs), 3))[pick]
    # Outer sprays of some boughs have yellowed.
    turned = 0.30 * rng.random(cards) ** 2 + 0.16 * rng.random(len(blobs))[pick]
    tones = mix(tones, tones * (1.45, 1.10, 0.85), turned)
    add_cards(soup, m, points, way, size * rng.uniform(0.8, 1.25, cards), region,
              tones * shade[:, None], rng, shading)


def limbs(soup: Soup, m, rng, height: float, radius: float, blobs, tone, sides=7) -> None:
    lean = rng.normal(0.0, 0.03, 2) * height
    ways = np.linspace(0.0, 1.0, 6)
    trunk = np.stack([lean[0] * ways ** 2, lean[1] * ways ** 2, height * ways - 0.25], 1)
    thick = radius * (1.0 - 0.72 * ways) * (1.0 + 0.5 * np.exp(-ways * 14.0))
    add_tube(soup, m.bark, trunk, thick, sides, tone)
    for centre, _ in blobs:
        share = rng.uniform(0.35, 0.75)
        start = np.array([np.interp(share, ways, trunk[:, k]) for k in range(3)])
        end = np.asarray(centre, float)
        if np.linalg.norm(end[:2] - start[:2]) < 0.7:
            continue
        bow = 0.5 * (start + end) - (0.0, 0.0, 0.10 * np.linalg.norm(end - start))
        add_tube(soup, m.bark, [start, bow, end], np.array([0.42, 0.28, 0.10]) * radius,
                 5, tone)


def oak(m, name: str, detail: float, low: bool):
    return broadleaf(m, name, detail, low, SUMMER if name.endswith("0") else OLIVE)


# Leaf colours, over the atlas's pale leaves.
SUMMER, OLIVE = (0.40, 0.55, 0.44), (0.52, 0.58, 0.42)
GOLD, RUST = (0.98, 0.72, 0.36), (0.86, 0.42, 0.30)
BIRCH_LEAF, BIRCH_GOLD = (0.58, 0.68, 0.46), (0.95, 0.80, 0.38)


def autumn_oak(m, name: str, detail: float, low: bool):
    return broadleaf(m, name, detail, low, GOLD if name.endswith("0") else RUST)


def broadleaf(m, name: str, detail: float, low: bool, tone):
    """A broad crown of many boughs, low on its trunk and never round."""
    rng, soup = array_rng(name), Soup()
    blobs, boughs = [], 17
    skew = rng.normal(0.0, 0.7, 2)
    for k in range(boughs):
        turn = k * 2.39996 + rng.normal(0, 0.35)
        rise = (k + 0.5) / boughs
        reach = 3.6 * math.sqrt(max(1.0 - (1.55 * rise - 0.45) ** 2, 0.05)) * rng.uniform(0.6, 1.1)
        r = rng.uniform(1.05, 1.95) * (1.15 - 0.35 * rise)
        blobs.append(((math.cos(turn) * reach + skew[0] * rise,
                       math.sin(turn) * reach + skew[1] * rise,
                       3.0 + 6.9 * rise + rng.normal(0.0, 0.45)), (r, r, r * 0.80)))
    blobs.append(((0.0, 0.0, 5.8), (2.5, 2.5, 2.6)))
    limbs(soup, m, rng, 7.0, 0.34, [] if low else blobs[::2], (0.85, 0.82, 0.78),
          4 if low else 8)
    crown(soup, m, rng, blobs, int(1900 * detail), 0.98 / detail ** 0.42, "broad", tone, 0.45)
    return make_mesh(name, soup)


def birch(m, name: str, detail: float, low: bool):
    """A slender, light-leaved tree, pale of bark."""
    rng, soup = array_rng(name), Soup()
    blobs = []
    for k in range(13):
        turn, rise = k * 2.39996 + rng.normal(0, 0.4), (k + 0.5) / 13
        reach = (0.35 + 1.75 * math.sin(math.pi * rise ** 0.7)) * rng.uniform(0.5, 1.1)
        r = rng.uniform(1.0, 1.55) * (1.2 - 0.5 * rise)
        blobs.append(((math.cos(turn) * reach, math.sin(turn) * reach, 2.8 + 9.0 * rise),
                      (r, r, r * 1.25)))
    limbs(soup, m, rng, 11.6, 0.17, [] if low else blobs[::2], (1.0, 1.0, 1.0),
          4 if low else 7)
    crown(soup, m, rng, blobs, int(1000 * detail), 0.85 / detail ** 0.42, "fine",
          BIRCH_LEAF if name.endswith("0") else BIRCH_GOLD, 0.3)
    return make_mesh(name, soup)


def pine(m, name: str, detail: float, low: bool):
    """A bare lower trunk under an uneven, open crown of layered boughs."""
    rng, soup = array_rng(name), Soup()
    blobs = [((0.0, 0.0, 13.3), (1.3, 1.3, 1.0))]
    for k in range(13):
        turn, rise = k * 2.39996 + rng.normal(0, 0.4), (k + 0.5) / 13
        reach = (2.9 - 1.9 * rise ** 1.6) * rng.uniform(0.45, 1.1)
        r = rng.uniform(1.0, 1.75) * (1.1 - 0.3 * rise)
        blobs.append(((math.cos(turn) * reach, math.sin(turn) * reach,
                       5.4 + 7.4 * rise + rng.normal(0.0, 0.3)), (r, r, r * 0.55)))
    limbs(soup, m, rng, 12.8, 0.25, [] if low else blobs[::2], (0.80, 0.62, 0.48),
          4 if low else 8)
    crown(soup, m, rng, blobs, int(1000 * detail), 1.05 / detail ** 0.42, "needles",
          (0.92, 0.92, 0.86), 0.3)
    return make_mesh(name, soup)


def spruce(m, name: str, detail: float, low: bool):
    """A cone of drooping boughs."""
    rng, soup = array_rng(name), Soup()
    limbs(soup, m, rng, 14.2, 0.24, [], (0.75, 0.68, 0.6), 4 if low else 7)
    n = int(760 * detail)
    way = 1.0 - np.sqrt(rng.random(n))
    turn = rng.random(n) * TAU
    layer = 0.10 * np.abs(np.sin(way * 34.0))
    reach = (3.1 * (1.0 - way) ** 0.85 + 0.12) * (rng.uniform(0.45, 1.0, n) + layer)
    out = np.stack([np.cos(turn), np.sin(turn), np.zeros(n)], 1)
    points = out * reach[:, None] + np.stack([0 * way, 0 * way, 1.2 + 13.4 * way
                                              - 0.18 * reach], 1)
    lit = out + (0.0, 0.0, 0.45)
    lit /= np.linalg.norm(lit, axis=1, keepdims=True)
    inner = np.clip(reach / (3.1 * (1.0 - way) ** 0.85 + 0.12), 0, 1)
    shade = (0.35 + 0.65 * inner ** 2) * (0.7 + 0.3 * way) * rng.uniform(0.85, 1.1, n)
    facing = out * 0.45 + (0.0, 0.0, 1.0)
    size = (0.75 + 0.65 * (1.0 - way)) / detail ** 0.42
    add_cards(soup, m, points, facing, size, "needles",
              np.array((0.80, 0.92, 0.88)) * shade[:, None], rng, lit)
    return make_mesh(name, soup)


def bush(m, name: str):
    rng, soup = array_rng(name), Soup()
    blobs = [((rng.normal(0, 0.7), rng.normal(0, 0.7), rng.uniform(0.4, 0.9)),
              (rng.uniform(0.7, 1.1),) * 2 + (0.75,)) for _ in range(4)]
    tones = ((0.50, 0.60, 0.40), (0.62, 0.62, 0.38), (0.78, 0.56, 0.34))
    crown(soup, m, rng, blobs, 150, 0.66, "fine", tones[int(name[-1]) % 3], 0.45)
    return make_mesh(name, soup)


def grove(m, name: str, firs: float, trees: int, cards: int, autumn: float = 0.16):
    """A stand of far trees as one mesh, 30 m across; firs: how many of them
    are."""
    rng, soup = array_rng(name), Soup()
    greens = ((0.36, 0.50, 0.42), (0.46, 0.56, 0.42), (0.56, 0.60, 0.40), (0.42, 0.50, 0.36))
    for k in range(trees):
        turn, away = k * 2.39996, 15.0 * math.sqrt((k + 0.5) / trees)
        x, y = np.array((math.cos(turn), math.sin(turn))) * away + rng.normal(0.0, 1.6, 2)
        if rng.random() < firs:
            tall = rng.uniform(12.0, 23.0)
            blobs = [((x, y, tall * share), (r, r, tall * 0.17))
                     for share, r in ((0.25, 3.2), (0.48, 2.3), (0.70, 1.4), (0.88, 0.6))]
            tone = np.array((0.80, 0.92, 0.88)) * rng.uniform(0.75, 1.1)
            crown(soup, m, rng, blobs, cards, 15.5 / math.sqrt(cards), "needles", tone, 0.35)
            continue
        tall, r = rng.uniform(8.5, 19.0), rng.uniform(2.8, 5.6)
        blobs = [((x, y, tall * 0.70), (r * 0.8, r * 0.8, tall * 0.28)),
                 ((x + rng.normal(0, 1.4), y + rng.normal(0, 1.4), tall * 0.42),
                  (r, r, tall * 0.30))]
        tone = greens[int(rng.integers(len(greens)))]
        if rng.random() < autumn:
            tone = GOLD if rng.random() < 0.65 else RUST
        tone = np.asarray(tone) * rng.uniform(0.8, 1.15)
        crown(soup, m, rng, blobs, cards, 18.0 / math.sqrt(cards), "broad", tone, 0.5)
    return make_mesh(name, soup)


def hedge(m, name: str):
    """26 m of hedgerow along x, with a tree or two standing in it."""
    rng, soup = array_rng(name), Soup()
    bank = [((x, rng.normal(0.0, 0.3), 1.1), (2.4, 1.3, rng.uniform(1.0, 1.9)))
            for x in np.arange(-12.0, 12.1, 3.0)]
    crown(soup, m, rng, bank, 46, 2.5, "fine", (0.42, 0.48, 0.34), 0.4)
    for _ in range(2):
        x, tall = rng.uniform(-11.0, 11.0), rng.uniform(6.0, 12.0)
        tone = (0.48, 0.56, 0.40) if rng.random() < 0.7 else GOLD
        crown(soup, m, rng, [((x, 0.0, tall * 0.6), (3.0, 3.0, tall * 0.38))], 22, 3.0,
              "broad", tone, 0.5)
    return make_mesh(name, soup)


def tuft_patch(m, name: str, blades: int, height: float, tone, reach=(0.62, 0.36)):
    """Standing grass over reach metres either way. It is lit from above and
    coloured as the ground is, so that it melts into the turf."""
    rng, soup = array_rng(name), Soup()
    cu, cv = FOLIAGE["grass"]
    tone = np.asarray(tone) * mean_colour("Grass") / mean_colour("Foliage", "grass")
    for _ in range(blades):
        x, y = rng.uniform(-reach[0], reach[0]), rng.uniform(-reach[1], reach[1])
        turn = rng.random() * TAU
        wide, tall = height * rng.uniform(2.4, 3.6), height * rng.uniform(0.55, 1.25)
        way = np.array((math.cos(turn), math.sin(turn), 0.0)) * wide / 2
        lean = np.array((*rng.normal(0.0, 0.35, 2) * tall, tall))
        foot = np.array((x, y, -0.012))
        points = [foot - way, foot + way, foot + way + lean, foot - way + lean]
        uv = (np.array([(0.02, 0.004), (0.98, 0.004), (0.98, 0.99), (0.02, 0.99)])
              + (cu, cv)) / 2.0
        colour = tone * rng.uniform(0.82, 1.12)
        shades = [colour * 0.72] * 2 + [colour * 1.12] * 2
        # Both faces, each lit from above: a two-sided material would light its
        # backs from below.
        for winding in ([0, 1, 2, 3], [3, 2, 1, 0]):
            soup.add(m.blades, points, winding, (0.0, 0.0, 1.0), uv, shades)
    return make_mesh(name, soup)


def clear_of_lap(x, y, margin: float):
    """Off the lap's corridor, the pads and what the stadium builds beside the
    road, and out of the stadium, where trees would stand before the stands."""
    stadium = (x > -240.0) & (x < 310.0) & (y > 0.0) & (y < 105.0)
    return ((corridor_depth(x, y) < -margin) & (off_pads(x, y) > margin * 0.7) & ~stadium
            & ~RacewayStadium.built_on(types.SimpleNamespace(**globals()), x, y))


def sown(key: str, box, spacing: float):
    """Jittered places over a box, a spacing apart."""
    rng = array_rng("sown", key)
    x0, x1, y0, y1 = box
    x, y = np.meshgrid(np.arange(x0, x1, spacing), np.arange(y0, y1, spacing), indexing="ij")
    x = (x + rng.uniform(0.0, 0.95, x.shape) * spacing).ravel()
    y = (y + rng.uniform(0.0, 0.95, y.shape) * spacing).ravel()
    return x, y, rng


def plant_trees(m) -> None:
    makers = {"Birch": birch, "Oak": oak, "Spruce": spruce, "Pine": pine,
              "Autumn": autumn_oak}
    near = {kind: [make(m, f"Tree_{kind}_{k}", 1.0, False) for k in range(2)]
            for kind, make in makers.items()}
    far = {kind: [make(m, f"Tree_{kind}_Low_{k}", 0.17, True) for k in range(2)]
           for kind, make in makers.items()}
    kinds = list(makers)

    x, y, rng = sown("trees", (NEAR_BOX[0], NEAR_BOX[1], NEAR_BOX[2], NEAR_BOX[3]), 7.0)
    away = track_distance(x, y)
    woods = forest_share(x, y, away)
    species = world_noise(x, y, 75.0, "species", 2)
    groups = tree_groups(x, y)
    lining = 0.42 * groups * smooth(away, 95.0, 45.0)
    keep = (rng.random(len(x)) < 0.004 + lining + 0.70 * woods) & (away > 18.0)
    keep[keep] = clear_of_lap(x[keep], y[keep], 5.0)
    x, y, away, species = x[keep], y[keep], away[keep], species[keep]
    z = ground_height(x, y)
    counts = [0, 0]
    for k in range(len(x)):
        mean = 1.35 + 2.7 * species[k] + rng.normal(0.0, 0.55)
        kind = kinds[int(np.clip(mean, 0, 3))]
        if kind != "Spruce" and rng.random() < 0.16:
            kind = "Autumn"
        close = away[k] < 80.0
        mesh = (near if close else far)[kind][int(rng.integers(2))]
        size = rng.uniform(0.62, 1.25)
        counts[int(close)] += 1
        place("Tree", mesh, standing(x[k], y[k], z[k] - 0.1, rng.random() * TAU,
                                     (size, size, size * rng.uniform(0.9, 1.12))))

    bushes = [bush(m, f"Tree_Bush_{k}") for k in range(3)]
    x, y, rng = sown("bushes", NEAR_BOX, 6.5)
    away = track_distance(x, y)
    keep = (away < 100.0) & (rng.random(len(x)) < 0.01 + 0.34 * tree_groups(x, y)
                             + 0.22 * forest_share(x, y, away))
    keep[keep] = clear_of_lap(x[keep], y[keep], 2.0)
    for px, py, pz in zip(x[keep], y[keep], ground_height(x[keep], y[keep])):
        place("Tree", bushes[int(rng.integers(3))],
              standing(px, py, pz - 0.1, rng.random() * TAU, rng.uniform(0.7, 1.6)))

    print(f"planted {counts[1]} near and {counts[0]} low trees")
    plant_far_woods(m)


def tree_groups(x, y):
    """Where the trees that line the circuit stand together, 0 to 1."""
    return smooth(world_noise(x, y, 62.0, "tree groups", 2), 0.10, 0.42)


@cache
def canopy():
    """The far land's height, with what hides the view over it, on a grid."""
    ruler = np.arange(-FAR_REACH, FAR_REACH + 1, 16.0)
    x, y = np.meshgrid(ruler + MIDDLE[0], ruler + MIDDLE[1], indexing="ij")
    away = track_distance(x, y)
    wooded = forest_share(x, y, away) > 0.8
    return ground_height(x, y) + 7.0 * wooded * (away > 60.0)


def seen_from_lap(x, y, top):
    """Whether a height top over the ground shows from anywhere on the lap, to
    a camera up to 14 m above the road."""
    heights = canopy()
    z = ground_height(x, y) + top
    seen = np.zeros(len(x), bool)
    ways = np.linspace(0.02, 0.95, 90)[:, None]
    for k in range(0, track.count, track.count // 18):
        eye = (*track.centre[k], track.z[k] + 14.0)
        i = (eye[0] + (x - eye[0]) * ways - MIDDLE[0] + FAR_REACH) / 16.0
        j = (eye[1] + (y - eye[1]) * ways - MIDDLE[1] + FAR_REACH) / 16.0
        limit = heights.shape[0] - 1
        ground = heights[np.clip(np.rint(i).astype(int), 0, limit),
                         np.clip(np.rint(j).astype(int), 0, limit)]
        seen |= np.all(eye[2] + (z - eye[2]) * ways > ground, axis=0)
    return seen


def plant_far_woods(m) -> None:
    """Woods, hedges, farms, a village and a mast over the far hills: only what
    the lap can see."""
    close = [grove(m, f"Tree_Grove_{k}", firs, 11, 22) for k, firs in
             enumerate((0.05, 0.85, 0.15, 0.5))]
    distant = [grove(m, f"Tree_FarGrove_{k}", firs, 11, 11) for k, firs in
               enumerate((0.05, 0.9, 0.2, 0.55, 0.0, 0.75))]
    reach = 1490.0
    x, y, rng = sown("groves", (MIDDLE[0] - reach, MIDDLE[0] + reach, MIDDLE[1] - reach,
                                MIDDLE[1] + reach), 27.0)
    outside = ~in_near_box(x, y, -6.0)
    away = track_distance(x, y)
    keep = outside & (rng.random(len(x)) < 0.92 * forest_share(x, y, away))
    keep[keep] = seen_from_lap(x[keep], y[keep], 20.0)
    x, y, away = x[keep], y[keep], away[keep]
    firs = world_noise(x, y, 300.0, "firs", 3) > 0.05
    for px, py, pz, fir, far_off in zip(x, y, ground_height(x, y), firs, away):
        meshes = distant if far_off > 480.0 else close
        size = rng.uniform(0.85, 1.35)
        place("Tree", meshes[2 * int(rng.integers(len(meshes) // 2)) + int(fir)],
              standing(px, py, pz - 1.0, rng.random() * TAU,
                       (size, size, size * rng.uniform(0.85, 1.2))))
    print(f"planted {len(x)} groves, {plant_hedges(m)} hedges")
    build_far_places(m)


def in_near_box(x, y, margin: float):
    x0, x1, y0, y1 = NEAR_BOX
    return (x > x0 - margin) & (x < x1 + margin) & (y > y0 - margin) & (y < y1 + margin)


def plant_hedges(m) -> int:
    """Hedgerows along the fields' edges."""
    hedges = [hedge(m, f"Tree_Hedge_{k}") for k in range(3)]
    rng = array_rng("hedges")
    axes, count = field_axes(), 0
    for way in (0, 1):
        along, across = axes[way], axes[1 - way]
        places = [along * (a + 13.0) + across * b
                  for b in np.arange(-10, 11) * FIELD_SIZE[1 - way]
                  for a in np.arange(-1500.0, 1500.0, 25.0)]
        x, y = np.array(places).T
        away = track_distance(x, y)
        keep = ((away > FARMED_FROM + 20.0) & (away < 1000.0) & (rng.random(len(x)) < 0.80)
                & ~in_near_box(x, y, 20.0) & (forest_share(x, y, away) < 0.5))
        keep[keep] = seen_from_lap(x[keep], y[keep], 5.0)
        yaw = math.atan2(along[1], along[0])
        for px, py, pz in zip(x[keep], y[keep], ground_height(x[keep], y[keep])):
            place("Tree", hedges[int(rng.integers(3))],
                  standing(px, py, pz - 0.3, yaw + math.pi * rng.integers(2),
                           (1.0, 1.0, rng.uniform(0.8, 1.3))))
            count += 1
    return count


def house_mesh(m, name: str, size, walls, roof):
    """A plain gabled house; x is along its ridge."""
    soup = Soup()
    a, b, h = size[0] / 2, size[1] / 2, size[2]
    top = h + b * 0.9
    add_box(soup, m.land, (-a, -b, -2.0), (a, b, h), walls, skip=("-z", "+z"))
    for end in (-1, 1):
        x = end * a
        gable = [(x, -b, h), (x, b, h), (x, 0.0, top), (x, 0.0, top)]
        soup.add(m.land, gable, [0, 1, 2, 3] if end > 0 else [3, 2, 1, 0],
                 (end, 0.0, 0.0), np.zeros((4, 2)), walls)
    for side in (-1, 1):
        eave, x = side * (b + 0.35), a + 0.3
        sheet = [(-x, eave, h - 0.3), (x, eave, h - 0.3), (x, 0.0, top + 0.05),
                 (-x, 0.0, top + 0.05)]
        soup.add(m.land, sheet, [0, 1, 2, 3] if side < 0 else [3, 2, 1, 0],
                 (0.0, side * 0.67, 0.74), np.zeros((4, 2)), roof)
        for k in range(max(int(size[0] / 3.2), 1)):
            at = -a + (k + 0.5) * size[0] / max(int(size[0] / 3.2), 1)
            y = side * (b + 0.03)
            pane = [(at - 0.55, y, 1.0), (at + 0.55, y, 1.0), (at + 0.55, y, 2.3),
                    (at - 0.55, y, 2.3)]
            soup.add(m.land, pane, [0, 1, 2, 3] if side < 0 else [3, 2, 1, 0],
                     (0.0, side, 0.0), np.zeros((4, 2)), (0.035, 0.040, 0.050))
    return make_mesh(name, soup)


def mast_mesh(m, tall: float = 78.0):
    """A radio mast: a red and white lattice tower with dishes."""
    soup, bands = Soup(), 9
    red, white = (0.50, 0.045, 0.035), (0.80, 0.80, 0.78)
    corners = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)], float)

    def ring(share):
        return np.concatenate([corners * (3.6 * (1.0 - share) ** 1.4 + 0.75),
                               np.full((4, 1), tall * share - 1.0)], 1)

    for band in range(bands):
        low, high = ring(band / bands), ring((band + 1) / bands)
        colour = white if band % 2 else red
        for k in range(4):
            after = (k + 1) % 4
            for a, b, thick in ((low[k], high[k], 0.30), (low[k], high[after], 0.15),
                                (low[after], high[k], 0.15), (high[k], high[after], 0.15)):
                add_tube(soup, m.steel, [a, b], thick, 4, colour)
    add_tube(soup, m.steel, [(0, 0, tall - 1.0), (0, 0, tall + 12.0)], [0.35, 0.18], 5, white)
    for z, x in ((0.62, 2.0), (0.70, -2.0), (0.80, 1.7)):
        add_tube(soup, m.land, [(x, -1.6, tall * z), (x, -2.4, tall * z)], [1.5, 1.7], 12, white)
    return make_mesh("Prop_Mast", soup)


def build_far_places(m) -> None:
    """A mast on the skyline, a village with its church, and farms."""
    rng = array_rng("far places")
    x, y, _ = sown("far places", (MIDDLE[0] - 1150, MIDDLE[0] + 1150, MIDDLE[1] - 1150,
                                  MIDDLE[1] + 1150), 34.0)
    away = track_distance(x, y)
    outside = ~in_near_box(x, y, 25.0)
    z = ground_height(x, y)
    ridge = outside & (away > 420.0) & (away < 820.0)
    best = np.where(ridge, z, -1e9)
    peak = int(np.argmax(best))
    peaks = [peak]
    apart = np.hypot(x - x[peak], y - y[peak]) > 900.0
    peaks.append(int(np.argmax(np.where(apart, best, -1e9))))
    mast = mast_mesh(m)
    place("Prop_Mast", mast, standing(x[peaks[0]], y[peaks[0]], z[peaks[0]], 0.4))
    place("Prop_Mast", mast, standing(x[peaks[1]], y[peaks[1]], z[peaks[1]], 0.9, 0.62))

    walls = ((0.68, 0.64, 0.56), (0.56, 0.47, 0.36), (0.74, 0.72, 0.68))
    roofs = ((0.30, 0.105, 0.060), (0.120, 0.115, 0.120), (0.36, 0.150, 0.085))
    houses = [house_mesh(m, f"Prop_House_{k}", (9.0 + 2.0 * k, 7.0, 4.8 + 0.7 * (k % 2)),
                         walls[k], roofs[k]) for k in range(3)]
    barn = house_mesh(m, "Prop_Barn", (26.0, 13.0, 5.5), (0.30, 0.31, 0.30), (0.42, 0.43, 0.43))
    nave = house_mesh(m, "Prop_Nave", (20.0, 8.5, 8.0), walls[1], roofs[1])
    spire = Soup()
    add_box(spire, m.land, (-2.4, -2.4, -2.0), (2.4, 2.4, 17.0), walls[1], skip=("-z",))
    add_tube(spire, m.land, [(0, 0, 17.0), (0, 0, 31.0)], [3.4, 0.05], 4, roofs[1])
    spire = make_mesh("Prop_Spire", spire)

    open_land = (outside & (away > 240.0) & (away < 640.0)
                 & (forest_share(x, y, away) < 0.05))
    open_land[open_land] = seen_from_lap(x[open_land], y[open_land], 5.0)
    spots = np.where(open_land)[0]
    if not len(spots):
        return
    order = spots[np.argsort(-z[spots] + rng.uniform(0.0, 30.0, len(spots)))]
    chosen = []
    for k in order:
        if all(math.hypot(x[k] - x[j], y[k] - y[j]) > 330.0 for j in chosen):
            chosen.append(k)
        if len(chosen) == 6:
            break

    def put(name, mesh, px, py, yaw, scale=1.0):
        place(name, mesh, standing(px, py, float(ground_height(px, py)), yaw, scale))

    for number, k in enumerate(chosen):
        village = number in (0, 3)
        turn = FIELD_TURN + rng.integers(4) * math.pi / 2
        if village:
            put("Prop_Nave", nave, x[k], y[k], turn)
            put("Prop_Spire", spire, x[k] - 12.0 * math.cos(turn), y[k] - 12.0 * math.sin(turn),
                turn)
        else:
            put("Prop_Barn", barn, x[k], y[k], turn)
        for j in range(17 if village else 3):
            way, reach = j * 2.39996 + rng.normal(0, 0.2), 21.0 + 13.0 * math.sqrt(j)
            put("Prop_House", houses[int(rng.integers(3))], x[k] + math.cos(way) * reach,
                y[k] + math.sin(way) * reach, turn + rng.integers(2) * math.pi / 2
                + rng.normal(0, 0.12), rng.uniform(0.9, 1.2))
    print(f"far places at {[(round(x[k]), round(y[k])) for k in [*peaks, *chosen]]}")


# --- Behind the main grandstand ----------------------------------------------


def parked_car_mesh(m, name: str, paint, estate: bool):
    """A plain road car, for a car park seen from afar; x is its length."""
    soup = Soup()
    glass, tyre = (0.03, 0.035, 0.04), (0.03, 0.03, 0.03)
    back = -1.95 if estate else -1.45
    lower = [(-2.15, 0.35), (-2.12, 0.92), (2.05, 0.80), (2.18, 0.35)]
    upper = [(back, 0.90), (back + 0.35, 1.42), (0.35, 1.44), (1.15, 0.84)]

    def shell(section, wide, narrow, sides, top):
        points = np.array(section)
        for side in (-1, 1):
            y = side * np.array([wide, narrow, narrow, wide])
            soup.add(m.car_paint, np.column_stack([points[:, 0], y, points[:, 1]]),
                     [3, 2, 1, 0] if side > 0 else [0, 1, 2, 3], (0.0, side, 0.15),
                     np.zeros((4, 2)), sides)
        for k, colour in ((0, sides if top is None else glass), (1, paint),
                          (2, sides if top is None else glass)):
            (x0, z0), (x1, z1) = points[k], points[k + 1]
            w0, w1 = (narrow if j in (1, 2) else wide for j in (k, k + 1))
            soup.add(m.car_paint, [(x0, -w0, z0), (x0, w0, z0), (x1, w1, z1), (x1, -w1, z1)],
                     [3, 2, 1, 0], (z0 - z1, 0.0, x1 - x0), np.zeros((4, 2)), colour)

    shell(lower, 0.90, 0.88, paint, None)
    shell(upper, 0.82, 0.62, glass, glass)
    for x in (-1.35, 1.35):
        for y in (-0.80, 0.80):
            add_box(soup, m.tyre, (x - 0.31, y - 0.11, 0.0), (x + 0.31, y + 0.11, 0.62), tyre,
                    skip=("-z",))
    return make_mesh(name, soup)


def tent_mesh(m, name: str, cloth, half: float = 3.0):
    """A square pagoda tent."""
    soup = Soup()
    corners = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)], float) * half
    levels = [(1.0, 2.5), (0.42, 3.5), (0.05, 5.4)]
    for k in range(4):
        a, b = corners[k], corners[(k + 1) % 4]
        out = (a + b) / (2.0 * half)
        for (r0, z0), (r1, z1) in zip(levels, levels[1:]):
            soup.add(m.belt, [(*a * r0, z0), (*b * r0, z0), (*b * r1, z1), (*a * r1, z1)],
                     [0, 1, 2, 3], (*out, 0.9), np.zeros((4, 2)), cloth)
        soup.add(m.belt, [(*a, 2.15), (*b, 2.15), (*b, 2.5), (*a, 2.5)], [0, 1, 2, 3],
                 (*out, 0.0), np.zeros((4, 2)), np.asarray(cloth) * 0.9)
        add_tube(soup, m.steel, [(*a * 0.98, 0.0), (*a * 0.98, 2.4)], 0.05, 5)
    return make_mesh(name, soup)


def build_car_park(m) -> None:
    """The access road behind the main grandstand, tents, parked cars and the
    fence round it all."""
    x0, x1 = -226.0, 94.0
    xs = np.linspace(x0, x1, 41)
    x, y = np.meshgrid(xs, (64.5, 67.5, 70.5), indexing="ij")
    tone = 0.62 + 0.10 * world_noise(x, y, 22.0, "access road", 3)
    soup = Soup()
    soup.grid(m.asphalt, np.stack([x, y, np.full(x.shape, 0.04)], -1),
              np.broadcast_to((0.0, 0.0, 1.0), (*x.shape, 3)),
              np.stack([x, y], -1) / UV_TILE + 90.0, np.stack([tone] * 3, -1),
              np.ones(x.shape))
    place("Prop_AccessRoad", make_mesh("Prop_AccessRoad", soup))

    paints = ((0.62, 0.62, 0.60), (0.05, 0.05, 0.055), (0.25, 0.26, 0.27), (0.05, 0.10, 0.26),
              (0.36, 0.035, 0.03), (0.40, 0.40, 0.38))
    cars = [parked_car_mesh(m, f"Prop_ParkedCar_{k}", paint, k % 2 == 1)
            for k, paint in enumerate(paints)]
    rng = array_rng("car park")
    others = [pad for pad in PADS if pad.name != "CarPark"]
    count = 0
    for row, y in enumerate((80.0, 85.6, 94.0, 99.6)):
        for x in np.arange(x0 + 5.0, x1 - 3.0, 2.75):
            if rng.random() < 0.13 or min(float(pad.outside(x, y)) for pad in others) < 4.0:
                continue
            nose = math.pi / 2 if row % 2 else -math.pi / 2
            place("Prop_ParkedCar", cars[int(rng.integers(len(cars)))],
                  standing(x + rng.normal(0, 0.08), y + rng.normal(0, 0.2), 0.0,
                           nose + rng.normal(0, 0.02)))
            count += 1
    tents = [tent_mesh(m, "Prop_TentWhite", (0.78, 0.78, 0.75)),
             tent_mesh(m, "Prop_TentBlue", (0.06, 0.17, 0.42)),
             tent_mesh(m, "Prop_TentRed", (0.52, 0.05, 0.04))]
    for k, x in enumerate(np.arange(x0 + 12.0, x1 - 8.0, 9.5)):
        if rng.random() < 0.72:
            place("Prop_Tent", tents[int(rng.choice(3, p=(0.6, 0.2, 0.2)))],
                  standing(x, 74.6, 0.0, rng.normal(0, 0.02)))
    panel = Soup()
    for x in (0.0, 1.5):
        add_tube(panel, m.steel, [(x, 0, 0), (x, 0, 2.0)], 0.025, 5, (0.45, 0.46, 0.47))
    for z in (0.15, 1.95):
        add_tube(panel, m.steel, [(0, 0, z), (3.0, 0, z)], 0.018, 4, (0.45, 0.46, 0.47))
    panel.add(m.fence, [(0, 0, 0.15), (3, 0, 0.15), (3, 0, 1.95), (0, 0, 1.95)], [0, 1, 2, 3],
              (0.0, -1.0, 0.0), np.array([(0, 0), (3, 0), (3, 1.8), (0, 1.8)]) / 0.7)
    panel = make_mesh("Prop_FencePanel", panel)
    for x in np.arange(x0, x1, 3.0):
        place("Prop_Fence", panel, standing(x, 104.0, 0.0, 0.0))
    print(f"parked {count} cars")


# --- Grass by the road -------------------------------------------------------


def plant_verges(m) -> None:
    """Short, dense grass in a band along the turf's edges, thinning into the
    mown ground, and longer grass the mower misses at the barriers' feet. Each
    patch has the ground's own colour there."""
    shades = [mix(LUSH, DRY, share) * 0.84 for share in (0.12, 0.42, 0.75)]
    dense, thin, long = ([[tuft_patch(m, f"Ground_{name}_{tone}_{k}", blades, height,
                                      np.asarray(shade) * warm, reach) for k in range(2)]
                          for tone, shade in enumerate(shades)]
                         for name, blades, height, warm, reach in (
                             ("Tufts", 62, 0.074, 1.12, (0.62, 0.42)),
                             ("ThinTufts", 38, 0.054, 1.06, (0.66, 0.60)),
                             ("LongTufts", 24, 0.15, (1.12, 0.94, 0.88), (0.66, 0.24))))
    rng = array_rng("verges")
    count = 0
    for side in (LEFT, RIGHT):
        zones = ZONES[side]
        turf_from = turf_edge(zones)
        for s in np.arange(0.0, track.length, 1.15):
            edge = float(track.along(turf_from, s))
            fence = float(barrier_offset(s, side))
            unfenced = zones.kind[int(s / track.step) % track.count] == "none"
            if fence - edge < 1.0 or unfenced:
                continue
            spots = [(edge + 0.56 + rng.uniform(0.0, 0.12), dense),
                     (edge + 1.35 + rng.uniform(-0.1, 0.2), thin), (fence - 0.12, long)]
            for u, meshes in spots:
                if u > fence:
                    continue
                p = track.surface(s + rng.uniform(-0.2, 0.2), side * u)
                dryness = float(grass_dryness(p[0], p[1])) + rng.normal(0.0, 0.12)
                shade = 0 if dryness < 0.27 else 1 if dryness < 0.58 else 2
                ahead = track.along(track.forward, s)
                yaw = math.atan2(ahead[1], ahead[0]) + math.pi * rng.integers(2)
                place("Ground_Tuft", meshes[shade][int(rng.integers(2))],
                      standing(*p, yaw + rng.normal(0.0, 0.05),
                               (1.0, 1.0, rng.uniform(0.75, 1.25))))
                count += 1
    print(f"planted {count} patches of grass")


# --- Export hooks -------------------------------------------------------------

INSTANCING = "EXT_mesh_gpu_instancing"
DIFFUSE_TRANSMISSION = "KHR_materials_diffuse_transmission"
LEAF_TRANSMISSION = (0.40, (0.62, 0.66, 0.36))
FLOAT_COMPONENT = 5126


def read_glb(path: Path) -> tuple[dict, bytes]:
    data = path.read_bytes()
    json_length = struct.unpack_from("<I", data, 12)[0]
    binary_at = 20 + json_length
    binary_length = struct.unpack_from("<I", data, binary_at)[0]
    return (json.loads(data[20:binary_at]),
            data[binary_at + 8:binary_at + 8 + binary_length])


def write_glb(path: Path, document: dict, binary: bytes) -> None:
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary += b"\0" * (-len(binary) % 4)
    length = 12 + 8 + len(text) + 8 + len(binary)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, length)
                     + struct.pack("<II", len(text), 0x4E4F534A) + text
                     + struct.pack("<II", len(binary), 0x004E4942) + binary)


def add_view(document: dict, binary: bytearray, data: bytes) -> int:
    binary.extend(b"\0" * (-len(binary) % 4))
    views = document["bufferViews"]
    views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
    binary.extend(data)
    return len(views) - 1


def use_extension(document: dict, name: str, required: bool = False) -> None:
    for key in ["extensionsUsed"] + ["extensionsRequired"] * required:
        names = document.setdefault(key, [])
        if name not in names:
            names.append(name)


def gather_instances(document: dict, binary: bytearray) -> None:
    """Root nodes that share a mesh become one instanced node, named after the
    mesh."""
    nodes, scene = document["nodes"], document["scenes"][document.get("scene", 0)]
    showing = {}
    for index in scene["nodes"]:
        node = nodes[index]
        if "mesh" in node and set(node) <= {"mesh", "name", "translation", "rotation", "scale"}:
            showing.setdefault(node["mesh"], []).append(index)

    gathered, removed = [], set()
    for mesh, members in showing.items():
        if len(members) < 2:
            continue
        attributes = {}
        for key, kind, default in (("translation", "VEC3", (0, 0, 0)),
                                   ("rotation", "VEC4", (0, 0, 0, 1)),
                                   ("scale", "VEC3", (1, 1, 1))):
            values = np.array([nodes[k].get(key, default) for k in members], np.float32)
            document["accessors"].append({
                "bufferView": add_view(document, binary, values.tobytes()),
                "componentType": FLOAT_COMPONENT, "count": len(members), "type": kind})
            attributes[key.upper()] = len(document["accessors"]) - 1
        gathered.append({"name": document["meshes"][mesh]["name"], "mesh": mesh,
                         "extensions": {INSTANCING: {"attributes": attributes}}})
        removed.update(members)
        print(f"instanced {gathered[-1]['name']} x {len(members)}")

    kept = [k for k in range(len(nodes)) if k not in removed]
    renumbered = {old: new for new, old in enumerate(kept)}
    document["nodes"] = [nodes[k] for k in kept] + gathered
    for node in document["nodes"]:
        if "children" in node:
            node["children"] = [renumbered[k] for k in node["children"]]
    scene["nodes"] = ([renumbered[k] for k in scene["nodes"] if k in renumbered]
                      + [len(kept) + k for k in range(len(gathered))])
    if gathered:
        use_extension(document, INSTANCING, required=True)


def replace_images_with_ktx2(document: dict, binary: bytearray) -> set:
    images = document["images"]
    names = [image["name"] for image in images]
    if sorted(names) != sorted(KTX2_SOURCES):
        raise RuntimeError(f"exported images {names}, baked {list(KTX2_SOURCES)}")
    with ThreadPoolExecutor(4) as pool:
        encoded = list(pool.map(lambda name: encode_ktx2(*KTX2_SOURCES[name]), names))
    dropped = {image["bufferView"] for image in images if "bufferView" in image}
    for index, (name, data) in enumerate(zip(names, encoded)):
        images[index] = {"name": name, "mimeType": "image/ktx2",
                         "bufferView": add_view(document, binary, data)}
        print(f"encoded {name}: {len(data)} bytes")
    for texture in document["textures"]:
        texture["extensions"] = {BASISU_EXTENSION: {"source": texture.pop("source")}}
    use_extension(document, BASISU_EXTENSION, required=True)
    return dropped


def compact_buffer(document: dict, binary: bytes, dropped: set) -> bytes:
    kept, renumbered, compacted = [], {}, bytearray()
    for index, view in enumerate(document["bufferViews"]):
        if index in dropped:
            continue
        start = view.get("byteOffset", 0)
        compacted.extend(b"\0" * (-len(compacted) % 4))
        renumbered[index] = len(kept)
        kept.append(dict(view, byteOffset=len(compacted)))
        compacted.extend(binary[start:start + view["byteLength"]])
    document["bufferViews"] = kept
    for holder in document["accessors"] + document["images"]:
        if "bufferView" in holder:
            holder["bufferView"] = renumbered[holder["bufferView"]]
    return bytes(compacted)


def let_light_through_leaves(document: dict) -> None:
    for material in document["materials"]:
        if material["name"] != "Foliage":
            continue
        factor, colour = LEAF_TRANSMISSION
        base = material["pbrMetallicRoughness"]["baseColorTexture"]
        material.setdefault("extensions", {})[DIFFUSE_TRANSMISSION] = {
            "diffuseTransmissionFactor": factor,
            "diffuseTransmissionColorFactor": list(colour),
            "diffuseTransmissionColorTexture": dict(base)}
        use_extension(document, DIFFUSE_TRANSMISSION)


def finish_export(path: Path) -> None:
    document, binary = read_glb(path)
    binary = bytearray(binary)
    node = next(node for node in document["nodes"] if node.get("name") == "Track")
    node["extras"] = {"racewayLayout": track.layout()}
    let_light_through_leaves(document)
    gather_instances(document, binary)
    dropped = replace_images_with_ktx2(document, binary)
    binary = compact_buffer(document, bytes(binary), dropped)
    document["buffers"][0]["byteLength"] = len(binary)
    write_glb(path, document, binary)


class RacewayExportHooks:
    ran = False

    def post_export_hook(self, export_settings):
        try:
            finish_export(Path(export_settings["gltf_filepath"]))
            RacewayExportHooks.ran = True
        except Exception:
            # The exporter would only log it, leaving an unfinished .glb.
            traceback.print_exc()
            sys.stdout.flush()
            sys.stderr.flush()
            os._exit(1)


def exporting_in_this_run() -> bool:
    return "--" in sys.argv and any(
        argument.endswith(".glb") for argument in sys.argv[sys.argv.index("--"):])


def check_hooks_ran() -> None:
    if exporting_in_this_run() and not RacewayExportHooks.ran:
        print("RacewayCircuit.py: the glTF exporter never ran its hook, so the .glb has "
              "no layout, instances or KTX2 images", file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module: this
    script's hooks join them as a module of their own."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = RacewayExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


def describe() -> None:
    print(f"lap {track.length:.1f} m, heights {track.z.min():.1f} to {track.z.max():.1f}, "
          f"steepest {np.abs(np.gradient(track.z, track.step)).max():.3f}, "
          f"tightest {1.0 / np.abs(track.curvature).max():.1f} m")
    for c in track.corners:
        print(f"corner {c.name}: {c.s0:.0f} to {c.s1:.0f} m, radius {c.radius:.0f}, "
              f"{math.degrees(c.turn):.0f} degrees, centre {c.centre[0]:.1f} {c.centre[1]:.1f}")
    triangles = 2 * sum(len(o.data.polygons) for o in bpy.data.objects if o.type == "MESH")
    stored = 2 * sum(len(mesh.polygons) for mesh in bpy.data.meshes)
    print(f"{triangles} triangles drawn, {stored} stored, {len(bpy.data.objects)} objects")


def main() -> None:
    if exporting_in_this_run():
        basisu_executable()
    register_export_hooks()
    m = Materials(bake_texture_sets())
    place("Track", None)
    build_road(m)
    build_verges(m)
    build_kerbs(m)
    overlays = Overlays(m)
    lay_rubber(overlays)
    wear_verges(overlays)
    paint_lines(overlays)
    scatter_stains(overlays)
    overlays.place()
    build_barriers(m)
    build_landscape(m)
    build_paddock(m)
    build_car_park(m)
    plant_trees(m)
    plant_verges(m)
    RacewayStadium.build(types.SimpleNamespace(**globals()), m)
    describe()


if __name__ == "__main__":
    main()
