"""Grow the realistic human's hair: textured cards along guides from her scalp.

Dark brown and slightly wavy, to between the chin and the shoulders, parted on her
left and tucked behind her left ear. All of it is made here: the guides, the cards
and, in HumanHairAtlas.py, the strand textures.

On a file:

  blender --background --factory-startup --python-exit-code 1 \\
      --python HumanHair.py -- <input.glb> <output.glb> [full | light]

Or from a script that has the body and its skeleton in the scene, once the other
parts have their materials:

  parts["Hair"] = grow_scalp_hair(parts["Body"], rig, "full")

which also adds the bones hair_01_01 to hair_08_03 below the head joint: eight
chains of three, around the head from her right temple to her left ear, for
Physics::HangingChains. Export it with export_tangents and export_extras on: the
strand's direction is the tangent, and the hair's settings are extras.
"""

import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))

from HumanHairAtlas import draw_atlas, smoothstep

SEED = 7
STEP = 0.006
CHAINS, CHAIN_JOINTS = 8, 3
CUTOUT = 0.35
CLOTH_GAP = 0.002

# How many cards of each layer, how many rows of points a long card has at most, how
# far apart rows are where hair is straight (metres), how far hair bends between two
# (degrees), and how much wider each card is.
DETAIL = {
    "full": dict(under=128, over=100, sparse=54, parting=60, crown=34, whorl=14, front=56,
                 edge=92, over_ear=46, ear_cover=16, wisps=44, frame=7, fine=170, crossing=70,
                 flyaways=90,
                 rows=26, apart=0.034, bend=14, wider=1.0),
    "light": dict(under=58, over=50, sparse=22, parting=34, crown=20, whorl=12, front=36,
                  edge=52, over_ear=26, ear_cover=10, wisps=18, frame=5, fine=80, crossing=30,
                  flyaways=30,
                  rows=20, apart=0.045, bend=13, wider=1.35),
}
# How many points wide a card is: a wide one bows round the head.
ACROSS = {"dense": 3, "medium": 2, "sparse": 2, "wisp": 2, "fine": 2, "stray": 2}
# What moves with the head alone
STILL = ("fine", "stray", "scalp")

# The hairline: degrees round from the front, and height over the eyes in metres
# for a head whose top is HEAD_RISE over them.
HEAD_RISE = 0.114
HAIRLINE = np.array([
    (0, 0.053), (12, 0.054), (25, 0.055), (37, 0.053), (47, 0.045), (56, 0.030),
    (63, 0.012),(69, -0.006), (78, -0.008), (86, 0.010), (100, 0.012),
    (112, -0.004), (125, -0.034), (145, -0.062), (165, -0.072), (180, -0.074)])


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def mixed(a, b, t):
    return a + (b - a) * t


class Head:
    """Her head as hair meets it: the surface, the landmarks and the parting."""

    def __init__(self, body, rig):
        body.data.calc_loop_triangles()
        place = body.matrix_world
        self.points = np.array([place @ v.co for v in body.data.vertices])
        self.triangles = np.array([t.vertices[:] for t in body.data.loop_triangles])
        self.normals = self.vertex_normals()
        self.make_solid(self.points, self.triangles, self.normals)
        eyes = [np.array(rig.matrix_world @ rig.data.bones[n].head_local)
                for n in ("eye_l", "eye_r")]
        self.eye = eyes[0][2]
        self.top = self.points[:, 2].max()
        self.scale = (self.top - self.eye) / HEAD_RISE
        self.find_ears()
        k = self.scale
        self.middle = np.array([0, self.ear[1], self.eye + 0.030 * k])
        self.chin = self.find_chin()
        self.whorl_y = self.ear[1] + 0.045 * k
        self.back = self.points[abs(self.points[:, 2] - self.eye) < 0.02][:, 1].max()

    def make_solid(self, points, triangles, normals):
        """What hair stays out of."""
        self.solid = points, triangles, normals
        self.tree = BVHTree.FromPolygons(points.tolist(), triangles.tolist())

    def wear(self, garment):
        """Keeps hair out of a garment too: of its outside, as its lining faces her."""
        mesh, place = garment.data, garment.matrix_world
        mesh.calc_loop_triangles()
        points = np.array([place @ v.co for v in mesh.vertices])
        normals = np.array([v.normal[:] for v in mesh.vertices])
        triangles = np.array([t.vertices[:] for t in mesh.loop_triangles])
        middles = points[triangles].mean(axis=1)
        facing = np.array([t.normal[:] for t in mesh.loop_triangles])
        out = np.array([self.outward(p) for p in middles])
        near = middles[:, 2] > self.chin - 0.15 * self.scale
        outside = near & ((facing * out).sum(axis=1) > 0)
        whole, faces, around = self.solid
        self.make_solid(np.concatenate([whole, points + normals * CLOTH_GAP]),
                        np.concatenate([faces, triangles[outside] + len(whole)]),
                        np.concatenate([around, normals]))

    def vertex_normals(self):
        """Joined across uv seams, where an imported mesh has each point twice."""
        _, same = np.unique(self.points.round(6), axis=0, return_inverse=True)
        same = same.ravel()
        a, b, c = (self.points[self.triangles[:, i]] for i in range(3))
        total = np.zeros_like(self.points)

        for i in range(3):
            np.add.at(total, same[self.triangles[:, i]], np.cross(b - a, c - a))

        return unit(total)[same]

    def find_ears(self):
        k, p = self.scale, self.points
        near = p[(abs(p[:, 2] - self.eye + 0.03 * k) < 0.05 * k) & (p[:, 0] > 0)]
        tip = near[near[:, 0].argmax()]
        ear = near[(near[:, 0] > tip[0] - 0.012 * k)
                   & (np.linalg.norm(near - tip, axis=1) < 0.05 * k)]
        self.ear = np.array([tip[0], ear[:, 1].mean(), ear[:, 2].mean()])
        self.ear_top, self.ear_low = ear[:, 2].max(), ear[:, 2].min()
        self.ear_back, self.ear_front = ear[:, 1].max(), ear[:, 1].min()

    def find_chin(self):
        front = self.points[(abs(self.points[:, 0]) < 0.004)
                            & (self.points[:, 2] > self.eye - 0.15 * self.scale)
                            & (self.points[:, 1] < self.ear[1] - 0.05 * self.scale)]
        return front[:, 2].min()

    def surface(self, point):
        """The nearest normal, and how far out of the body the point is."""
        place, _, triangle, _ = self.tree.find_nearest(Vector(point))
        normal = self.smooth_normal(triangle, np.array(place))
        apart = point - np.array(place)
        distance = np.linalg.norm(apart)
        return normal, distance if apart @ normal >= 0 else -distance

    def smooth_normal(self, triangle, point):
        """From the corners: a face's own normal is wrong round the ear's rim."""
        points, triangles, normals = self.solid
        corners = triangles[triangle]
        a, b, c = points[corners]
        whole = np.cross(b - a, c - a)
        size = max(whole @ whole, 1e-18)
        u = np.cross(c - b, point - b) @ whole / size
        v = np.cross(a - c, point - c) @ whole / size
        return unit(np.array([u, v, 1 - u - v]) @ normals[corners])

    def outward(self, point):
        """Away from the middle of the head, and from the neck below it."""
        height = min(point[2], self.middle[2])
        y = self.middle[1] + 0.015 * smoothstep(0, 0.08, self.middle[2] - height)
        return unit(point - np.array([0, y, height]))

    def round(self, point):
        return np.degrees(np.arctan2(abs(point[0]), self.middle[1] - point[1]))

    def over_even_hairline(self, point):
        line = np.interp(self.round(point), HAIRLINE[:, 0], HAIRLINE[:, 1])
        return point[2] - self.eye - line * self.scale

    def inside_hairline(self, point):
        """Height over the hairline, in metres; less than 0 is bare skin."""
        turn = np.radians(self.round(point)) * (1 if point[0] > 0 else -1)
        uneven = np.sin(turn * 9 + 1) + 0.7 * np.sin(turn * 21) + 0.5 * np.sin(turn * 47)
        return self.over_even_hairline(point) - 0.0013 * uneven * self.scale

    def from_hairline(self, point, normal):
        """Along the skin, straight away from the hairline."""
        step = 0.012
        slope = np.array([self.over_even_hairline(point + step * axis)
                          - self.over_even_hairline(point - step * axis)
                          for axis in np.eye(3)])
        return unit(slope - normal * (slope @ normal))

    def parting(self, y):
        back = smoothstep(self.middle[1] - 0.08, self.whorl_y, y)
        uneven = 0.0011 * np.sin(y * 150) + 0.0007 * np.sin(y * 370 + 1)
        return self.scale * (mixed(0.027, 0.010, back) + uneven)

    def from_parting(self, point):
        """Signed: her left is more than 0."""
        return point[0] - self.parting(point[1])

    def side(self, point):
        return 1.0 if self.from_parting(point) >= 0 else -1.0


# ---- guides ------------------------------------------------------------------


def scalp(head, random, count, low, high):
    """Points on the scalp, evenly by area, and the normal at each."""
    a, b, c = (head.points[head.triangles[:, i]] for i in range(3))
    chosen = ((a + b + c)[:, 2] / 3 > head.eye - 0.1 * head.scale)
    a, b, c = a[chosen], b[chosen], c[chosen]
    normal = np.cross(b - a, c - a)
    area = np.linalg.norm(normal, axis=1)
    which = random.choice(len(a), count, p=area / area.sum())
    u, v = random.random((2, count))
    over = u + v > 1
    u[over], v[over] = 1 - u[over], 1 - v[over]
    points = a[which] + (b - a)[which] * u[:, None] + (c - a)[which] * v[:, None]
    normals = unit(normal)[which]
    keep = []

    for i, (point, n) in enumerate(zip(points, normals)):
        inside = head.inside_hairline(point)
        keep.append(low < inside < high and n @ head.outward(point) > 0.72
                    and abs(point[0]) < head.ear[0] - 0.004)

    return points[keep], normals[keep]


def spaced(points, count, first=0):
    """The indices of points that keep as far from each other as they can."""
    chosen = [first]
    nearest = np.linalg.norm(points - points[first], axis=1)

    while len(chosen) < min(count, len(points)):
        chosen.append(int(nearest.argmax()))
        nearest = np.minimum(nearest, np.linalg.norm(points - points[chosen[-1]], axis=1))

    return chosen


def combed(head, point, normal, tucked, aim):
    """Which way hair lies on the head at a point."""
    k, side = head.scale, head.side(point)
    fall = np.array([0, 0, -1.0])

    if tucked:
        way = aim - point
        return unit(way - normal * (way @ normal) * 0.8)

    behind = smoothstep(head.whorl_y - 0.060 * k, head.whorl_y + 0.015 * k, point[1])
    rising = (smoothstep(0.060 * k, 0.008 * k, head.inside_hairline(point))
              * smoothstep(82, 52, head.round(point)))
    front = np.array([side, mixed(0.42 if side < 0 else 0.55, 1.5, rising), 0])
    whorl = np.array([head.parting(head.whorl_y), head.whorl_y, head.top])
    away = unit(np.array([point[0] - whorl[0] + side * 0.005,
                          max(point[1] - whorl[1], 0.6 * abs(point[0] - whorl[0])), 0]))
    low = smoothstep(head.eye + 0.095 * k, head.eye + 0.015 * k, point[2])
    way = mixed(unit(front), away, behind) * (1 - 0.88 * low) + fall * (
        0.35 * (1 - rising) + low)
    return unit(way - normal * (way @ normal))


def keep_out(head, point, clearance, hugging=0.0):
    """Moves a point that far out of the body, or back to it when it strays."""
    for _ in range(3):
        normal, distance = head.surface(point)

        if distance < clearance:
            out = unit(normal + head.outward(point) * 0.7)
            point = point + out * (clearance - distance) / max(out @ normal, 0.5)
        elif hugging and distance < 0.05:
            return point - normal * (distance - clearance) * hugging
        else:
            break

    return point


def keep_face_clear(head, point, edge):
    """Moves hair beside the face out of it."""
    k = head.scale
    if point[1] > head.ear_front - 0.012 * k or point[2] < head.chin - 0.05 * k:
        return point

    low = smoothstep(head.eye, head.chin, point[2])
    below = smoothstep(0, 0.025 * k, -head.inside_hairline(point))
    needed = k * mixed(0.070, 0.060, low) * edge * below
    side = -1.0 if point[0] < 0 else 1.0
    return np.array([side * max(abs(point[0]), needed), point[1], point[2]])


def over_ear(head, point, clearance):
    """Lays hair in one wide curve over her right ear, which would crumple it."""
    if point[0] > 0 or point[2] < head.ear_low - 0.05 * head.scale:
        return point

    k = head.scale
    apart = (((point[1] - head.ear[1]) / 0.050) ** 2
             + ((point[2] - head.ear[2] - 0.004 * k) / 0.055) ** 2) / k ** 2
    needed = head.ear[0] + 0.0015 + clearance - 0.020 * k * apart
    return np.array([min(point[0], -needed), point[1], point[2]]) if apart < 1.4 else point


def behind_ear(head, point):
    """Keeps hair on her left from lying over the ear."""
    k = head.scale

    if point[0] < 0.05 * k or point[2] < head.ear_low - 0.012 * k:
        return point

    low = smoothstep(head.ear_top + 0.016 * k, head.ear_top - 0.002 * k, point[2])
    back = mixed(head.ear_front - 0.02 * k, head.ear_back + 0.004 * k, low)
    return np.array([point[0], max(point[1], back), point[2]]) if low > 0 else point


class Growth:
    """How one hair grows: where it ends, how far off the head it lies."""

    def __init__(self, offset, end, lift=0.35, edge=1.0, tuck=True, aim=(0, 0),
                 length=0.6):
        self.offset, self.end, self.lift, self.edge = offset, end, lift, edge
        self.tuck, self.aim, self.length = tuck, aim, length


def grow(head, root, normal, growth):
    k = head.scale
    side = head.side(root)
    tucked = (growth.tuck and side > 0
              and root[1] < head.ear_back + (0.002 + 2 * growth.aim[0]) * k)
    high = height_over_hairline(head, root)
    aim = np.array([head.ear[0], head.ear_back
                    + (0.005 + growth.aim[0] + 0.030 * high) * k,
                    head.ear_top + (0.004 + growth.aim[1]) * k])
    aim = np.array(head.tree.find_nearest(Vector(aim + [0.02, 0.02, 0.03]))[0])
    aim[0] += growth.offset
    edge = (smoothstep(0.035, 0.004, head.inside_hairline(root))
            * smoothstep(68, 40, head.round(root)))
    start = head.from_hairline(root, normal)
    comb = combed(head, root, normal, tucked, aim)
    heading = unit(mixed(comb, start, 0.72 * edge) + normal * growth.lift)
    point, points, run = root - normal * 0.0008, [root - normal * 0.0008], 0.0
    past = False

    while run < growth.length and point[2] > growth.end:
        normal, distance = head.surface(point)
        low = smoothstep(head.ear_top + 0.01 * k, head.ear_low, point[2])

        if tucked and not past:
            past = point[1] > aim[1] - 0.006 * k and point[2] < aim[2] + 0.02 * k

        if tucked and past:
            wanted = np.array([-0.10, 0.10 * (1 - low), -1.0])
        elif distance < 0.04 and low < 0.99:
            wanted = mixed(combed(head, point, normal, tucked, aim),
                           np.array([0, 0, -1.0]), low)
        else:
            inward = -head.outward(point) * np.array([1, 1, 0])
            curl = smoothstep(growth.end + 0.06, growth.end, point[2])
            wanted = np.array([0, 0, -1.0]) + inward * (0.06 + 0.35 * curl)

        early = edge * smoothstep(0.045, 0.0, run) * 0.6
        wanted = mixed(unit(wanted), start, early)
        heading = unit(mixed(heading, wanted, 0.16 if run < 0.03 else 0.26))
        point = point + heading * STEP
        run += STEP
        clearance = 0.0012 + growth.offset * smoothstep(0.0, 0.045 + 0.035 * high, run)
        hugging = 0.18 * (1 - low) * smoothstep(0.02, 0.06, run)
        before = point[1]
        point = keep_out(head, point, clearance, hugging)

        if point[1] < head.ear_front and head.inside_hairline(point) < 0.01 * k:
            point[1] = max(point[1], min(before, points[-1][1]))
        point = keep_face_clear(head, point, growth.edge)
        point = mixed(point, over_ear(head, point, clearance), smoothstep(0, 0.05, run))

        if growth.tuck:
            point = behind_ear(head, point)

        if point[2] < head.chin and distance < 0.012 and normal[2] > 0.45:
            break

        points.append(point)

    return np.array(points)


def smoothed(line, shortest):
    """The smoothing spline of evenly spaced points, with its root held: waves much
    shorter than `shortest`, in metres, go."""
    count = len(line)
    step = np.linalg.norm(np.diff(line, axis=0), axis=1).mean()
    bends = np.diff(np.eye(count), 2, axis=0)
    held = np.ones(count)
    held[0] = 1e6
    stiff = (shortest / (2 * np.pi * step)) ** 4
    return np.linalg.solve(np.diag(held) + stiff * bends.T @ bends, line * held[:, None])


def spread_along(values, reach):
    """The values' upper envelope along a line, without corners."""
    for _ in range(2):
        padded = np.pad(values, reach, "edge")
        highest = np.max([padded[i:i + len(values)] for i in range(2 * reach + 1)], axis=0)
        padded = np.pad(highest, reach, "edge")
        values = np.mean([padded[i:i + len(values)] for i in range(2 * reach + 1)], axis=0)

    return values


def off_shoulders(head, line):
    """The part of a guide before it lies down on them, or turns up again."""
    for i in range(6, len(line)):
        if line[i][2] > head.chin + 0.01 * head.scale:
            continue

        normal, distance = head.surface(line[i])
        falling = unit(line[i] - line[i - 1])[2] < -0.72

        if not falling or (distance < 0.010 and normal[2] > 0.2):
            return line[:i]

    return line


def eased(head, line, clearance, shortest=0.060):
    """A guide as a smooth curve of 100 points that stays out of the body."""
    line, length = resampled(line, 100)
    along = np.linspace(0, length, 100)
    wanted = mixed(0.0002, clearance, smoothstep(0, 0.020, along))

    for _ in range(5):
        line = smoothed(line, shortest)
        out = np.array([head.outward(p) for p in line])
        apart = np.array([keep_out(head, p, w) for p, w in zip(line, wanted)]) - line
        needed = spread_along(np.maximum((apart * out).sum(axis=1), 0), 4)
        needed[0] = 0
        line = line + out * needed[:, None]

    return line


def resampled(line, count):
    along = lengths_along(line)
    wanted = np.linspace(0, along[-1], count)
    return (np.stack([np.interp(wanted, along, line[:, i]) for i in range(3)], axis=1),
            along[-1])


def lengths_along(line):
    return np.append(0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1)))


def rows_where_bent(line, detail):
    """As many points as the guide's length and bends need, and how far along each
    one is."""
    count = len(line)
    even = np.linspace(0, 1, count)
    ahead = unit(np.diff(line, axis=0))
    bend = np.degrees(np.arccos(np.clip((ahead[1:] * ahead[:-1]).sum(axis=1), -1, 1)))
    bend = np.append(bend[0], bend)
    bend = np.convolve(np.pad(bend, 3, "edge"), np.ones(7) / 7, "valid")
    steps = np.linalg.norm(np.diff(line, axis=0), axis=1)
    cost = np.append(0, np.cumsum(steps / detail["apart"] + bend / detail["bend"]))
    rows = int(np.clip(np.ceil(cost[-1]) + 1, 4, detail["rows"]))
    s = np.interp(np.linspace(0, cost[-1], rows), cost, even)
    return np.stack([np.interp(s, even, line[:, i]) for i in range(3)], axis=1), s


# ---- cards -------------------------------------------------------------------


class Cards:
    """The mesh as it is gathered: points, faces, normals, uvs and whose lock."""

    def __init__(self, head, places):
        self.head, self.places = head, places
        self.points, self.normals, self.uvs, self.faces = [], [], [], []
        self.cards, self.kinds, self.size = [], [], 0

    def add(self, line, kind, width, roll, random, clear=0.0012, taper=0.72):
        """line: the points of the guide, and how far along it each one is."""
        line, s = line

        if kind in ("wisp", "stray", "fine", "sparse") and self.crosses_ear(line):
            return

        rows, across = len(line), ACROSS[kind]
        ahead = unit(np.gradient(line, s, axis=0))
        side = np.cross([self.head.outward(p) for p in line], ahead)

        for _ in range(2):
            padded = np.pad(side, ((1, 1), (0, 0)), "edge")
            side = (padded[:-2] + 2 * padded[1:-1] + padded[2:]) / 4

        side = unit(side - ahead * (side * ahead).sum(axis=1, keepdims=True))
        out = unit(np.cross(ahead, side))
        turn = (roll * mixed(0.25, 1, smoothstep(0.1, 0.6, s))
                + random.normal(0, 0.16) * s)[:, None]
        side, out = (side * np.cos(turn) + out * np.sin(turn),
                     out * np.cos(turn) - side * np.sin(turn))
        wide = width * mixed(0.82, 1, smoothstep(0, 0.22, s)) * mixed(
            1, taper, smoothstep(0.45, 1, s))
        places = self.places[kind][1:] if kind == "fine" else self.places[kind]
        u0, u1, v0, v1 = places[random.integers(len(places))]

        if random.random() < 0.5:
            v0, v1 = v1, v0

        steps = np.linspace(-1, 1, across)
        first = self.size
        rails = [self.rail(line + side * (a * wide / 2)[:, None]
                           - out * (a * a * wide * 0.16 * smoothstep(0, 0.15, s))[:, None],
                           out, clear) for a in steps]

        for r in range(rows):
            for a, rail in zip(steps, rails):
                normal = unit(out[r] + side[r] * a * 0.40)
                smooth = self.head.outward(rail[r])
                smooth = unit(smooth + [0, -0.7 * self.beside_face(rail[r]), 0])
                self.points.append(rail[r])
                self.normals.append(unit(normal * 0.45 + smooth * 0.55))
                self.uvs.append((mixed(u0, u1, s[r]), mixed(v0, v1, (a + 1) / 2)))

        for r in range(rows - 1):
            for a in range(across - 1):
                i = first + r * across + a
                self.faces.append((i, i + across, i + across + 1, i + 1))

        self.size += rows * across
        self.cards.append((first, self.size))
        self.kinds.append(kind)

    def crosses_ear(self, line):
        """Whether thin hair would lie like scratches on her left ear, which shows."""
        head, k = self.head, self.head.scale
        line, _ = resampled(line, 60)
        return bool(((line[:, 0] > head.ear[0] - 0.022 * k)
                     & (line[:, 1] > head.ear_front - 0.012 * k)
                     & (line[:, 1] < head.ear_back - 0.002 * k)
                     & (line[:, 2] > head.ear_low - 0.004 * k)
                     & (line[:, 2] < head.ear_top - 0.003 * k)).any())

    def beside_face(self, point):
        """1 where hair hangs beside the face, whose light it has to share."""
        k, head = self.head.scale, self.head
        return (smoothstep(head.ear_back + 0.01 * k, head.ear_front - 0.02 * k, point[1])
                * smoothstep(head.eye + 0.08 * k, head.eye + 0.03 * k, point[2]))

    def rail(self, line, out, clear):
        """One long edge of a card, out of the body without getting a corner."""
        wanted = np.full(len(line), clear)
        wanted[0] = 0.0002
        apart = np.array([keep_out(self.head, p, w) for p, w in zip(line, wanted)]) - line
        needed = np.maximum((apart * out).sum(axis=1), 0)
        line = line + out * spread_along(needed, 1)[:, None]
        return [keep_out(self.head, p, w) for p, w in zip(line, wanted)]

    def clear_body(self):
        """Lifts the few quads whose corners are out of the body but middles in it."""
        for _ in range(3):
            for face in self.faces:
                middle = np.mean([self.points[i] for i in face], axis=0)
                normal, distance = self.head.surface(middle)

                if distance < -0.0001:
                    for i in face:
                        self.points[i] = self.points[i] - normal * (distance - 0.0001)

    def add_scalp(self):
        """A dark skin with the roots of hair in it, just over her own."""
        head, k = self.head, self.head.scale
        u0, u1, v0, v1 = self.places["scalp"][0]
        high = np.array([head.inside_hairline(p) for p in head.points])
        turn = np.array([head.round(p) for p in head.points])
        sideburn = head.points[:, 2] - head.eye - 0.012 * k
        high = np.where(turn < 88, np.minimum(high, sideburn), high)
        facing = (head.normals * [head.outward(p) for p in head.points]).sum(axis=1)
        good = ((high > -0.014) & (facing > 0.6)
                & (abs(head.points[:, 0]) < head.ear[0] - 0.003))
        triangles = head.triangles[good[head.triangles].all(axis=1)]
        triangles = triangles[(high[triangles] > 0).any(axis=1)]
        used, places = np.unique(triangles, return_inverse=True)
        first = self.size

        for i in used:
            self.points.append(head.points[i] + head.normals[i] * 0.0005)
            self.normals.append(head.normals[i])
            self.uvs.append((mixed(u0, u1, turn[i] / 180),
                             mixed(v0, v1, np.clip((high[i] + 0.014) / 0.125, 0, 1))))

        self.faces += [tuple(int(i) + first for i in face)
                       for face in places.reshape(-1, 3)]
        self.size += len(used)
        self.cards.append((first, self.size))
        self.kinds.append("scalp")


class Clumps:
    """Locks of different sizes, which the cards around them gather into."""

    def __init__(self, head, random):
        self.head = head
        points, normals = scalp(head, random, 9000, 0.004, 1)
        chosen = spaced(points, 84)
        self.roots = points[chosen]
        self.sizes = random.uniform(0.6, 1.6, len(chosen))
        turns = np.arctan2(self.roots[:, 0], head.middle[1] - self.roots[:, 1])
        self.phases = 1.3 * np.sin(2 * turns) + random.normal(0, 0.38, len(chosen))
        self.waves = random.uniform(0.105, 0.135, len(chosen))
        self.swings = random.uniform(0.7, 1.25, len(chosen))
        self.ends = random.normal(0, 0.014, len(chosen))
        self.rolls = random.normal(0, 0.09, len(chosen))
        self.lines = []

        for i, point in enumerate(self.roots):
            high = height_over_hairline(head, point)
            growth = Growth(0.006 + 0.010 * high, hem(head, point) + self.ends[i],
                            aim=random.uniform(0, 1, 2) * (0.012, 0.016))
            self.lines.append(grow(head, point, normals[chosen[i]], growth))

    def of(self, root):
        apart = np.linalg.norm(self.roots - root, axis=1) / self.sizes
        sides = np.array([self.head.side(p) for p in self.roots])
        return int((apart + 0.2 * (sides != self.head.side(root))).argmin())


def height_over_hairline(head, point):
    """0 at the hairline and 1 at the parting."""
    return float(np.clip(head.inside_hairline(point) / (0.1 * head.scale), 0, 1))


def hem(head, root):
    """Where hair from a root ends: longest in front, a little under the chin."""
    front = smoothstep(120, 40, head.round(root))
    return head.chin - head.scale * mixed(0.022, 0.044, front)


def waved(head, line, phase, wave, swing, size):
    """Bends a guide from side to side, more towards the tip."""
    along = np.append(0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1)))
    ahead = unit(np.gradient(line, axis=0))
    out = np.array([head.outward(p) for p in line])
    side = unit(np.cross(out, ahead))
    grown = swing * size * smoothstep(0.05, 0.20, along)
    turn = 2 * np.pi * along / wave + phase
    return line + (side * (np.sin(turn) * grown)[:, None]
                   + out * ((np.cos(turn) + 0.4) * grown * 0.55)[:, None])


def gathered(line, lock, share):
    """Pulls a guide towards its lock's, more towards the tip."""
    count = len(line)
    other, _ = resampled(lock, count)
    s = np.linspace(0, 1, count)[:, None]
    return line + (other - line) * share * smoothstep(0.25, 1.0, s)


def anywhere(head, point):
    sideburn = head.round(point) < 84 and point[2] < head.eye + 0.018 * head.scale
    parted = abs(head.from_parting(point)) < 0.002 and point[1] < head.whorl_y
    on_ear = (point[0] < 0 and 80 < head.round(point) < 112
              and head.inside_hairline(point) < 0.014 * head.scale)
    return not sideburn and not parted and not on_ear


def by_parting(head, point):
    return 0.0003 < abs(head.from_parting(point)) < 0.0026 and point[1] < head.whorl_y


def by_crown(head, point):
    whorl = np.array([head.parting(head.whorl_y), head.whorl_y])
    return np.linalg.norm(point[:2] - whorl) < 0.032 and point[2] > head.eye


def on_whorl(head, point):
    whorl = np.array([head.parting(head.whorl_y), head.whorl_y - 0.003])
    return np.linalg.norm(point[:2] - whorl) < 0.011 and point[2] > head.eye


def by_face(head, point):
    """Some locks start further up than others, so that no line shows where they do."""
    lowest = head.ear_top + 0.010 * head.scale
    around = np.arctan2(point[0], head.middle[1] - point[1])
    later = 0.5 + 0.25 * (np.sin(around * 37 + 2) + np.sin(around * 83))
    return (head.round(point) < 84 and point[2] > lowest
            and head.inside_hairline(point) > 0.010 * later * head.scale)


def by_tucked_ear(head, point):
    return point[0] > 0 and 66 < head.round(point) < 122


def by_forehead(head, point):
    return head.round(point) < 84 and anywhere(head, point)


def add_layer(cards, clumps, random, detail, kind, count, offset, width, low,
              share, shorter, where=anywhere, high=1):
    """Cards of one kind, rooted between two heights over the hairline."""
    head = cards.head
    points, normals = scalp(head, random, 9000 if where is anywhere else 60000,
                            low, high)
    wanted = [where(head, p) for p in points]
    points, normals = points[wanted], normals[wanted]

    for i in spaced(points, count, int(random.integers(len(points)))):
        root, normal = points[i], normals[i]
        c = clumps.of(root)
        high = height_over_hairline(head, root)
        cut = random.uniform(0.012, 0.055) * (random.random() < shorter)
        end = hem(head, root) + clumps.ends[c] + random.normal(0, 0.008) + cut
        clear = offset * random.uniform(0.75, 1.25) + 0.013 * high
        line = grow(head, root, normal, Growth(
            clear, end, 0.30 + 0.25 * high, aim=random.uniform(0, 1, 2) * (0.009, 0.012)))

        if len(line) < 7:
            continue

        line = gathered(line, clumps.lines[c], share * random.uniform(0.6, 1.3))
        line = waved(head, line, clumps.phases[c] + random.normal(0, 0.30),
                     clumps.waves[c], clumps.swings[c], 0.0155)
        line = eased(head, off_shoulders(head, line), min(clear, 0.004))
        cards.add(rows_where_bent(line, detail), kind,
                  width * random.uniform(0.8, 1.2) * detail["wider"],
                  clumps.rolls[c] + random.normal(0, 0.09), random)


def add_wisps(cards, clumps, random, detail):
    """Thin locks that leave the rest: over it all, and beside the face."""
    head = cards.head
    points, normals = scalp(head, random, 5000, 0.006, 1)
    k = head.scale

    for i in spaced(points, detail["wisps"]):
        high = height_over_hairline(head, points[i])
        end = hem(head, points[i]) + random.uniform(-0.012, 0.05)
        line = grow(head, points[i], normals[i], Growth(
            random.uniform(0.009, 0.014) + 0.010 * high, end, 0.6,
            aim=random.uniform(0, 1, 2) * (0.012, 0.018)))
        line = waved(head, line, random.uniform(0, 7), random.uniform(0.06, 0.11),
                     random.uniform(0.8, 1.6), 0.005)
        place_wisp(cards, line, random, detail, 0.011)

    front = np.array([p[0] < 0 and abs(head.round(p) - 52) < 14
                      and head.inside_hairline(p) < 0.016 * k
                      for p in points])
    points, normals = points[front], normals[front]

    for i in spaced(points, detail["frame"]):
        end = head.chin + random.uniform(-0.02, 0.05)
        line = grow(head, points[i], normals[i], Growth(
            random.uniform(0.003, 0.008), end, 0.5, 0.97, False))
        line = waved(head, line, random.uniform(0, 7), random.uniform(0.07, 0.10),
                     random.uniform(0.9, 1.5), 0.005)
        place_wisp(cards, line, random, detail, 0.007)


def add_ear_cover(cards, clumps, random, detail):
    """Locks from her right temple that hang in front of that ear, lobe and all."""
    head, k = cards.head, cards.head.scale
    points, normals = scalp(head, random, 20000, 0.004, 0.026)
    temple = np.array([p[0] < 0 and 56 < head.round(p) < 80
                       and p[2] > head.eye + 0.020 * k for p in points])
    points, normals = points[temple], normals[temple]

    for i in spaced(points, detail["ear_cover"]):
        c = clumps.of(points[i])
        line = grow(head, points[i], normals[i], Growth(
            random.uniform(0.004, 0.008), hem(head, points[i]) + random.normal(0, 0.012),
            0.4, 0.96, False))

        if len(line) < 7:
            continue

        before = head.ear_front - random.uniform(0.002, 0.016) * k
        low = smoothstep(head.ear_top + 0.01 * k, head.ear[2], line[:, 2])
        line[:, 1] += (np.minimum(line[:, 1], before) - line[:, 1]) * low
        inner = random.uniform(0.004, 0.015) * k - head.ear[0]
        line[:, 0] += (np.maximum(line[:, 0], inner) - line[:, 0]) * low
        line = waved(head, line, clumps.phases[c], clumps.waves[c], clumps.swings[c],
                     0.006)
        line = eased(head, off_shoulders(head, line), 0.003)
        cards.add(rows_where_bent(line, detail), "medium",
                  random.uniform(0.012, 0.017) * detail["wider"],
                  random.normal(0, 0.15), random)


def place_wisp(cards, line, random, detail, width):
    if len(line) < 7:
        return

    line = eased(cards.head, off_shoulders(cards.head, line), 0.003, 0.040)
    cards.add(rows_where_bent(line, detail), "wisp", width * random.uniform(0.8, 1.3),
              random.normal(0, 0.3), random)


def how_thick(head, point):
    """How many of the hairline's short hairs grow at a point: few at its edge and at
    the temples."""
    turn = head.round(point)

    if 84 < turn < 118:
        return 0.0

    around = np.radians(turn) * np.sign(point[0])
    patchy = sum(np.sin(around * k + s) for k, s in ((13, 0.4), (29, 2.1), (53, 4.0))) / 3
    high = head.inside_hairline(point) + 0.0030 * patchy
    temple = smoothstep(40, 52, turn) * smoothstep(84, 70, turn)
    return smoothstep(-0.008, 0.012, high) ** 1.5 * (1 - 0.35 * temple)


def add_fine(cards, random, detail):
    """Short soft hairs along the hairline, and a few that stand off the crown. Few:
    where many of their cards lie over each other, a dark edge shows."""
    head = cards.head
    points, normals = scalp(head, random, 60000, -0.006, 0.017)
    shown = [random.random() < how_thick(head, p) for p in points]
    points, normals = points[shown], normals[shown]
    swirls = random.uniform(0, 2 * np.pi, 3)

    for i in spaced(points, detail["fine"]):
        point = points[i]
        turn, deep = head.round(point), smoothstep(-0.005, 0.014, head.inside_hairline(point))
        front = turn < 84
        length = (mixed(0.007, 0.030, deep) if front else 0.014) * random.uniform(0.6, 1.5)
        around = np.radians(turn) * np.sign(point[0])
        swirl = sum(np.sin(around * k + s) for k, s in zip((7, 17, 31), swirls)) / 3
        add_short(cards, random, point, normals[i], length, 0.0002,
                  (0.30 * swirl + random.normal(0, 0.20)) * mixed(1, 0.5, deep),
                  random.uniform(0.01, 0.06), mixed(0.0036, 0.0065, deep) * detail["wider"],
                  3 if length < 0.014 else 4)

    points, normals = scalp(head, random, 60000, 0.01, 1)
    near = [abs(head.from_parting(p)) < 0.006 and p[1] < head.whorl_y + 0.012
            for p in points]
    points, normals = points[near], normals[near]

    for i in spaced(points, detail["crossing"]):
        across = -np.sign(head.from_parting(points[i])) * (random.random() < 0.5)
        add_short(cards, random, points[i], normals[i], random.uniform(0.020, 0.045),
                  random.uniform(0.002, 0.006), across * random.uniform(0.5, 2.2)
                  + random.normal(0, 0.3), 0.30, 0.006 * detail["wider"], 6, "stray")

    points, normals = scalp(head, random, 6000, 0.03, 1)

    for i in spaced(points, detail["flyaways"]):
        add_short(cards, random, points[i], normals[i], random.uniform(0.07, 0.13),
                  random.uniform(0.012, 0.021), random.normal(0, 0.35), 0.22, 0.008, 8,
                  "stray")


def add_short(cards, random, root, normal, length, offset, turn, lift, width, rows=4,
              kind="fine"):
    head = cards.head
    tucked = head.side(root) > 0 and root[1] < head.ear[1]
    aim = np.array([head.ear[0] - 0.013, head.ear_back, head.ear_top + 0.01])
    comb = combed(head, root, normal, tucked, aim)
    edge = (smoothstep(0.03, 0.005, head.inside_hairline(root))
            * smoothstep(76, 46, head.round(root)))
    way = unit(mixed(comb, head.from_hairline(root, normal), 0.80 * edge))
    way = way * np.cos(turn) + np.cross(normal, way) * np.sin(turn)
    point, line = root - normal * 0.0004, [root - normal * 0.0004]
    steps = 12

    for i in range(steps):
        normal, _ = head.surface(point)
        comb = combed(head, point, normal, tucked, aim)
        way = unit(mixed(way, comb, 0.07 * (1 - 0.7 * edge)))
        way = unit(way - normal * (way @ normal))
        point = point + (way + normal * lift * (1 - i / steps)) * length / steps
        point = keep_out(head, point, 0.0009 + offset * (i + 1) / steps, 0.1)
        line.append(point)

    line, _ = resampled(np.array(line), 24)
    line, _ = resampled(smoothed(line, length * 0.5), rows)
    cards.add((line, np.linspace(0, 1, rows)), kind, width * random.uniform(0.7, 1.2),
              random.normal(0, 0.1), random, 0.0007, 1)


# ---- bones -------------------------------------------------------------------


def hanging(head, points):
    """Where round the neck a card hangs: from her right temple over the back."""
    low = points[points[:, 2] < head.ear[2]]
    low = points[-3:] if len(low) < 3 else low
    place = low.mean(axis=0)
    return np.degrees(np.arctan2(place[1] - head.middle[1], -place[0])) % 360


def chain_places(head, cards):
    """The joints of each chain, in the middle of the hair it carries."""
    places, angles = [], []
    points = np.array(cards.points)
    long = [(hanging(head, points[a:b]), points[a:b])
            for (a, b), kind in zip(cards.cards, cards.kinds)
            if kind in ("dense", "medium") and points[a:b, 2].min() < head.ear_low]
    turns = np.array([((angle + 90) % 360) - 90 for angle, _ in long])
    edges = np.quantile(turns, np.linspace(0, 1, CHAINS + 1))
    top, low = head.ear[2] + 0.004, np.median([p[:, 2].min() for _, p in long])
    heights = np.linspace(top, low, CHAIN_JOINTS + 1)

    for i in range(CHAINS):
        mine = np.concatenate([p for t, (_, p) in zip(turns, long)
                               if edges[i] <= t <= edges[i + 1]])
        joints = []

        for height in heights:
            near = np.exp(-((mine[:, 2] - height) / 0.012) ** 2)
            place = (mine * near[:, None]).sum(axis=0) / near.sum()
            joints.append(np.array([place[0], place[1], height]))

        places.append(joints)
        angles.append((edges[i] + edges[i + 1]) / 2)

    return places, np.array(angles), heights


def add_bones(rig, places):
    bpy.ops.object.select_all(action="DESELECT")
    rig.hide_set(False)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    bones, inverse = rig.data.edit_bones, rig.matrix_world.inverted()

    for c, joints in enumerate(places):
        above = bones["head"]

        for j in range(CHAIN_JOINTS):
            bone = bones.new(f"hair_{c + 1:02}_{j + 1:02}")
            bone.head = inverse @ Vector(joints[j])
            bone.tail = inverse @ Vector(joints[j + 1])
            bone.parent = above
            bone.use_deform = True
            above = bone

    bpy.ops.object.mode_set(mode="OBJECT")


def weigh(head, cards, thing, angles, heights):
    """Hair on the head turns with it; below, it goes over from joint to joint."""
    groups = {"head": thing.vertex_groups.new(name="head")}
    points = np.array(cards.points)
    step = heights[0] - heights[1]

    for c in range(CHAINS):
        for j in range(CHAIN_JOINTS):
            name = f"hair_{c + 1:02}_{j + 1:02}"
            groups[name] = thing.vertex_groups.new(name=name)

    for (first, end), kind in zip(cards.cards, cards.kinds):
        turn = ((hanging(head, points[first:end]) + 90) % 360) - 90
        place = np.interp(turn, angles, np.arange(CHAINS))
        chain = min(int(place), CHAINS - 2)
        shares = ((chain, 1 - (place - chain)), (chain + 1, place - chain))

        for v in range(first, end):
            deep = np.clip((heights[0] - points[v, 2]) / step + 0.5, 0, CHAIN_JOINTS)
            joint = min(int(deep), CHAIN_JOINTS - 1)
            part = float(smoothstep(0, 1, deep - joint))

            for name, share in ((joint - 1, 1 - part), (joint, part)):
                if share < 1e-3 or kind in STILL:
                    continue

                if name < 0:
                    groups["head"].add([v], share, "ADD")
                    continue

                for c, much in shares:
                    if much * share > 1e-3:
                        groups[f"hair_{c + 1:02}_{name + 1:02}"].add(
                            [v], share * much, "ADD")

            if kind in STILL:
                groups["head"].add([v], 1, "REPLACE")


# ---- the object --------------------------------------------------------------


def hair_surface(images):
    material = bpy.data.materials.new("Hair")
    material.use_nodes = True
    material.use_backface_culling = False
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes["Principled BSDF"]
    pictures = {}

    for name, image in images.items():
        pictures[name] = nodes.new("ShaderNodeTexImage")
        pictures[name].name = name
        pictures[name].image = image

    links.new(pictures["colour"].outputs["Color"], shader.inputs["Base Color"])
    over = nodes.new("ShaderNodeMath")
    over.operation = "GREATER_THAN"
    over.inputs[1].default_value = CUTOUT
    links.new(pictures["colour"].outputs["Alpha"], over.inputs[0])
    links.new(over.outputs[0], shader.inputs["Alpha"])

    bumps = nodes.new("ShaderNodeNormalMap")
    bumps.uv_map = "UVMap"
    links.new(pictures["normal"].outputs["Color"], bumps.inputs["Color"])
    links.new(bumps.outputs["Normal"], shader.inputs["Normal"])

    apart = nodes.new("ShaderNodeSeparateColor")
    links.new(pictures["orm"].outputs["Color"], apart.inputs["Color"])
    links.new(apart.outputs["Green"], shader.inputs["Roughness"])
    links.new(apart.outputs["Blue"], shader.inputs["Metallic"])
    occlusion = nodes.new("ShaderNodeGroup")
    occlusion.node_tree = occlusion_group()
    links.new(apart.outputs["Red"], occlusion.inputs["Occlusion"])

    tangent = nodes.new("ShaderNodeTangent")
    tangent.direction_type = "UV_MAP"
    tangent.uv_map = "UVMap"
    links.new(tangent.outputs["Tangent"], shader.inputs["Tangent"])
    shader.inputs["Anisotropic"].default_value = 0.7

    material["surfaceModel"] = "hair"
    material["hairShift"] = 0.05
    material["hairAlpha"] = "hashed"
    return material


def occlusion_group():
    """The group that Blender's glTF exporter reads occlusion from."""
    name = "glTF Material Output"
    group = bpy.data.node_groups.get(name)

    if group is None:
        group = bpy.data.node_groups.new(name, "ShaderNodeTree")
        group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")

    return group


def build(cards, name):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(p) for p in cards.points], [], cards.faces)
    layer = mesh.uv_layers.new(name="UVMap")
    corners = np.array([loop.vertex_index for loop in mesh.loops])
    layer.data.foreach_set("uv", np.array(cards.uvs, np.float32)[corners].ravel())
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.normals_split_custom_set_from_vertices([tuple(n) for n in cards.normals])
    thing = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(thing)
    return thing


def grow_scalp_hair(body, rig, detail="full", seed=SEED, garment=None):
    """Adds the hair, its material and its bones to the scene: gives the object. It
    falls over the garment, if there is one, and not into it."""
    random = np.random.default_rng(seed)
    amounts = DETAIL[detail]
    head = Head(body, rig)

    if garment:
        head.wear(garment)

    images, places = draw_atlas(seed)
    cards, clumps = Cards(head, places), Clumps(head, random)
    cards.add_scalp()
    add_layer(cards, clumps, random, amounts, "dense", amounts["under"], 0.0035, 0.030,
              0.014, 0.10, 0.10)
    add_layer(cards, clumps, random, amounts, "medium", amounts["over"], 0.0070, 0.023,
              0.011, 0.32, 0.30)
    add_layer(cards, clumps, random, amounts, "sparse", amounts["sparse"], 0.0095, 0.020,
              0.007, 0.28, 0.35)
    add_layer(cards, clumps, random, amounts, "medium", amounts["parting"], 0.0060, 0.020,
              0.004, 0.22, 0.15, by_parting)
    add_layer(cards, clumps, random, amounts, "medium", amounts["crown"], 0.0050, 0.020,
              0.02, 0.22, 0.15, by_crown)
    add_layer(cards, clumps, random, amounts, "medium", amounts["whorl"], 0.0045, 0.015,
              0.02, 0.15, 0.15, on_whorl)
    add_layer(cards, clumps, random, amounts, "medium", amounts["front"], 0.0040, 0.017,
              0.011, 0.15, 0.2, by_forehead, 0.020)
    add_layer(cards, clumps, random, amounts, "sparse", amounts["edge"], 0.0030, 0.012,
              0.000, 0.12, 0.3, by_face, 0.014)
    add_layer(cards, clumps, random, amounts, "medium", amounts["over_ear"], 0.0025, 0.015,
              0.000, 0.05, 0.3, by_tucked_ear, 0.030)
    add_ear_cover(cards, clumps, random, amounts)
    add_wisps(cards, clumps, random, amounts)
    add_fine(cards, random, amounts)
    cards.clear_body()

    thing = build(cards, "Hair")
    thing.data.materials.append(hair_surface(images))
    joints, angles, heights = chain_places(head, cards)
    add_bones(rig, joints)
    weigh(head, cards, thing, angles, heights)
    thing.parent = rig
    thing.matrix_parent_inverse = rig.matrix_world.inverted()
    thing.modifiers.new("Armature", "ARMATURE").object = rig
    report(head, cards)
    return thing


def report(head, cards):
    """Prints the counts, and how much of the hair is inside her."""
    points = np.array(cards.points)
    middles = np.array([points[list(f)].mean(axis=0) for f in cards.faces])
    depths = np.array([head.surface(p)[1] for p in middles])
    bare = np.array([head.inside_hairline(p) < 0 for p in middles])
    k = head.scale
    sides = abs(middles[:, 0])
    ears = (sides > head.ear[0] - 0.016 * k) & (abs(middles[:, 2] - head.ear[2]) < 0.035)
    face = (bare & (middles[:, 1] < head.ear_front) & (sides < 0.055 * k)
            & (middles[:, 2] > head.chin))
    kinds = {kind: cards.kinds.count(kind) for kind in cards.places}
    print("HAIR landmarks", "eye", round(head.eye, 4), "top", round(head.top, 4),
          "chin", round(head.chin, 4), "ear", head.ear.round(4).tolist(),
          "ear y", round(head.ear_front, 4), round(head.ear_back, 4),
          "ear z", round(head.ear_low, 4), round(head.ear_top, 4))
    print("HAIR triangles", sum(len(f) - 2 for f in cards.faces), "vertices", len(points),
          "cards", len(cards.cards), kinds)
    print("HAIR quads inside by 0.5 mm: all", int((depths < -0.0005).sum()),
          "ears", int((ears & (depths < -0.0005)).sum()),
          "below hairline", int((bare & (depths < -0.0005)).sum()),
          "deepest mm", round(float(-depths.min() * 1000), 2),
          "| quads over the face", int(face.sum()))
    owner = np.searchsorted([end for _, end in cards.cards],
                            [f[0] for f in cards.faces], side="right")

    for i in np.argsort(depths)[:5]:
        print("HAIR deep", cards.kinds[owner[i]], middles[i].round(3).tolist(),
              round(float(depths[i]) * 1000, 2))


def main():
    source, output, *rest = sys.argv[sys.argv.index("--") + 1:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(Path(source).resolve()))
    rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    grow_scalp_hair(bpy.data.objects["Body"], rig, *rest[:1])
    path = Path(output).resolve()
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", export_yup=True,
        export_animations=False, export_skins=True, export_influence_nb=4,
        export_morph=True, export_morph_normal=True, export_tangents=True,
        export_morph_tangent=False, export_try_sparse_sk=True, export_extras=True,
        export_image_format="AUTO")


if __name__ == "__main__":
    main()
