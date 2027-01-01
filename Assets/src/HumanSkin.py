"""The skin of HumanBase.py: two surfaces, Head and Body, and the maps they wear.

Colour, relief and oiliness are painted as functions of the place on the body, not
of the texture, so nothing breaks where the texture's islands meet. Each map then
samples them at its own pixels. MakeHuman's texture (CC0) only says where the hairline
is, and lends the hands and feet their nails and creases.

  head, body    2048 x 2048 each: base colour, normals, and occlusion, roughness
                and metalness in one. The head has its own, in which the face takes
                up most of the room.
  pores         1024 x 1024, tiling: the fine relief, for EACP_materials_detail. It
                lies on the second UV set, where both surfaces have the same scale.
  thin          512 x 512, the head's: how far through the ears and the wings of the
                nose light gets, and how thick they are.

Lengths are in metres, except in the painters, which count in millimetres.
"""

import json
import struct
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from HumanHead import BROW

SIZE = 2048
THIN_SIZE = 512
PORES_SIZE = 1024
PORES_ACROSS = 40.0
PORES_TILING = 29.0
PORES_STRENGTH = 1.8
RELIEF = 2.5
THICKEST = 0.01
SEED = 41

STOCK = "skins/middleage_caucasian_female/middleage_lightskinned_female_diffuse.png"

# Linear light. Melanin and blood each take their own part of it away.
TONE = np.array((0.595, 0.350, 0.245))
MELANIN = np.array((0.35, 0.62, 0.95))
BLOOD = np.array((0.14, 0.78, 0.56))
NAIL = np.array((0.62, 0.37, 0.30))
MOUTH = np.array((0.30, 0.085, 0.075))

# The height of the red of her lips at the middle, in millimetres.
UPPER_LIP = 6.2
LOWER_LIP = 8.4

EXTRAS = {
    "surfaceModel": "skin",
    "skinScatterRadius": [0.001835, 0.000685, 0.00034],
    "skinSecondRoughnessScale": 1.3,
}
DETAIL = "EACP_materials_detail"
TRANSMISSION = "KHR_materials_diffuse_transmission"
VOLUME = "KHR_materials_volume"


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def mix(a, b, t):
    return a + (b - a) * (t[:, None] if np.ndim(a) > 1 else t)


# ---- noise -------------------------------------------------------------------


class Noise:
    """Noise over space. Every name of a pattern gives its own, always the same."""

    def __init__(self):
        random = np.random.default_rng(SEED)
        self.order = random.permutation(256)
        self.slopes = unit(random.normal(size=(256, 3))).astype(np.float32)
        self.random = random.uniform(size=(256, 4)).astype(np.float32)

    def at(self, cell, name):
        x, y, z = ((cell[:, i] + name * (37, 101, 59)[i]) & 255 for i in range(3))
        return self.order[(self.order[(self.order[x] + y) & 255] + z) & 255]

    def smooth(self, points, length, name):
        """About -1 to 1, with bumps about a length apart."""
        p = points / length
        cell = np.floor(p).astype(np.int32)
        part = (p - cell).astype(np.float32)
        ease = part ** 3 * (part * (part * 6 - 15) + 10)
        total = np.zeros(len(p), np.float32)

        for corner in np.ndindex(2, 2, 2):
            share = np.prod(np.where(corner, ease, 1 - ease), axis=1)
            slope = self.slopes[self.at(cell + corner, name)]
            total += share * ((part - corner) * slope).sum(axis=1)

        return total * 1.7

    def rough(self, points, length, name, octaves=3):
        return sum(self.smooth(points, length / 2 ** i, name + 7 * i) / 1.7 ** i
                   for i in range(octaves))

    def spots(self, points, spacing, name):
        """The distance to the closest of many scattered points, in millimetres, and
        four random numbers of that point."""
        p = points / spacing - 0.5
        base = np.floor(p).astype(np.int32)
        best, owner = np.full(len(p), 9.0), np.zeros(len(p), int)

        for corner in np.ndindex(2, 2, 2):
            cell = base + corner
            index = self.at(cell, name)
            away = ((p - cell - (self.random[index, :3] - 0.5) * 0.7) ** 2).sum(axis=1)
            closer = away < best
            best[closer], owner[closer] = away[closer], index[closer]

        return np.sqrt(best) * spacing, self.random[self.order[owner]]


# ---- the two surfaces --------------------------------------------------------


def islands(mesh, uvs):
    """The number of the texture island each face is on."""
    corner = np.array([loop.vertex_index for loop in mesh.loops])
    keys = np.concatenate([corner[:, None], np.round(uvs * 1e5)], axis=1).astype(int)
    _, place = np.unique(keys, axis=0, return_inverse=True)
    place = place.ravel()
    parent = np.arange(place.max() + 1)

    def top(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    for face in mesh.polygons:
        first, *others = place[list(face.loop_indices)]

        for other in others:
            parent[top(other)] = top(first)

    return np.array([top(place[f.loop_start]) for f in mesh.polygons])


def face_room(uvs):
    """Moves the head's island so that the face gets two and a half times the room
    it had, and the back of the head somewhat less."""
    u, v = uvs.T
    steps = np.linspace(0.12, 0.88, 2001)
    away = abs(steps - 0.517)
    scale = 2.5 + (0.72 - 2.5) * smoothstep(0.105, 0.215, away)
    reach = np.cumsum(scale) * (steps[1] - steps[0])
    place = np.interp(v, steps, reach)
    low, high = place.min(), place.max()
    fit = min(1.0, 0.98 / (high - low))
    return np.stack([0.99 - (u.max() - u) * 2.5 * fit,
                     0.5 + (place - (low + high) / 2) * fit], axis=1)


def split_head(body):
    """Gives the head its own surface and UVs, and keeps the old UVs as a second
    set. Returns which faces are the head's and which line its mouth and eye
    sockets."""
    mesh = body.data
    flat = np.empty(len(mesh.loops) * 2, np.float32)
    mesh.uv_layers.active.data.foreach_get("uv", flat)
    uvs = flat.reshape(-1, 2).astype(float)
    numbers = islands(mesh, uvs)
    front = min(mesh.polygons, key=lambda f: f.center.y if f.center.z > 1.4 else 9)
    head = numbers == numbers[front.index]
    low = min(f.center.z for f, own in zip(mesh.polygons, head) if own)
    heights = np.array([f.center.z for f in mesh.polygons])
    lining = np.isin(numbers, [n for n in np.unique(numbers[~head])
                               if heights[numbers == n].min() > low])

    sides = np.repeat(head, [len(f.vertices) for f in mesh.polygons])
    fitted = uvs.copy()
    fitted[sides] = face_room(uvs[sides])
    mesh.uv_layers.active.data.foreach_set("uv", fitted.astype(np.float32).ravel())
    mesh.uv_layers.new(name="Pores", do_init=False).data.foreach_set(
        "uv", uvs.astype(np.float32).ravel())
    mesh.uv_layers.active_index = 0
    mesh.polygons.foreach_set("material_index", np.where(head, 0, 1).tolist())
    mesh.update()
    return head, lining


def lip_line(body, head, lining):
    """The points, in millimetres, where the lips turn into the mouth's lining."""
    def corners(chosen):
        return {v for f, own in zip(body.data.polygons, chosen) if own
                for v in f.vertices}

    edge = corners(head) & corners(lining)
    points = np.array([body.data.vertices[v].co[:] for v in sorted(edge)]) * 1000
    return points[points[:, 2] < points[:, 2].min() + 20]


# ---- what light meets --------------------------------------------------------


def spread_directions(count):
    """Directions around +Z, as many as light from there counts."""
    i = np.arange(count) + 0.5
    turn, radius = np.pi * (1 + 5 ** 0.5) * i, np.sqrt(i / count)
    return np.stack([radius * np.cos(turn), radius * np.sin(turn),
                     np.sqrt(1 - radius ** 2)], axis=1)


def openness(points, normals, things):
    """How much of the light around each point the body's own folds let in."""
    places, faces = [], []

    for thing in things:
        first = len(places)
        places += [v.co[:] for v in thing.data.vertices]
        faces += [[first + v for v in p.vertices] for p in thing.data.polygons]

    tree = BVHTree.FromPolygons(places, faces)
    rays, reach = spread_directions(72), 0.045
    result = np.empty(len(points))

    for i, (point, normal) in enumerate(zip(points, normals)):
        side = unit(np.cross(normal, (0.31, 0.87, 0.38)))
        turned = rays @ np.stack([side, np.cross(normal, side), normal])
        start, light = Vector(point + normal * 2e-4), 0.0

        for ray in turned:
            away = tree.ray_cast(start, Vector(ray), reach)[3]
            light += 1.0 if away is None else (away / reach) ** 0.7

        result[i] = light / len(rays)

    return result


def thickness(points, normals, body):
    tree = BVHTree.FromPolygons([v.co[:] for v in body.data.vertices],
                                [p.vertices[:] for p in body.data.polygons])
    rays = spread_directions(9)
    result = np.empty(len(points))

    for i, (point, normal) in enumerate(zip(points, -normals)):
        side = unit(np.cross(normal, (0.31, 0.87, 0.38)))
        turned = rays @ np.stack([side, np.cross(normal, side), normal])
        start = Vector(point + normal * 1e-4)
        found = [tree.ray_cast(start, Vector(ray), 0.03)[3] or 0.03 for ray in turned]
        result[i] = np.median(found)

    return result


# ---- pixels ------------------------------------------------------------------


class Sheet:
    """The pixels of one surface's maps that skin covers, and what is under each."""

    def __init__(self, body, chosen, values, size):
        mesh = body.data
        mesh.calc_loop_triangles()
        chosen = np.flatnonzero(chosen)
        kept = np.isin([t.polygon_index for t in mesh.loop_triangles], chosen)
        loops = np.array([t.loops[:] for t in mesh.loop_triangles])[kept]
        corner = np.array([loop.vertex_index for loop in mesh.loops])[loops]
        self.size = size
        points = np.array([v.co[:] for v in mesh.vertices])
        normals = np.array([v.normal[:] for v in mesh.vertices])
        uvs, old_uvs = (self.layer(layer)[loops] for layer in mesh.uv_layers[:2])

        along, up = self.tangents(points[corner], uvs)
        keys = np.concatenate([corner.reshape(-1, 1),
                               np.round(uvs.reshape(-1, 2) * 1e5)], axis=1).astype(int)
        _, place = np.unique(keys, axis=0, return_inverse=True)
        place = place.reshape(-1, 3)
        along, up = self.shared(place, along), self.shared(place, up)

        owner, shares = self.cover(uvs)
        self.rows, self.columns = np.nonzero(owner >= 0)
        owner, shares = owner[owner >= 0], shares[owner >= 0]
        self.faces = np.array([t.polygon_index for t in mesh.loop_triangles])[
            kept][owner]

        def under(corners):
            return np.einsum("pc,pc...->p...", shares, corners[owner])

        self.points = under(points[corner])
        self.normals = unit(under(normals[corner]))
        self.old_uvs = under(old_uvs)
        along, up = under(along), under(up)
        self.along = unit(along - self.normals
                          * (along * self.normals).sum(axis=1, keepdims=True))
        across = np.cross(self.normals, self.along)
        self.up = across * np.where((across * up).sum(axis=1) < 0, -1, 1)[:, None]
        self.values = {name: under(v[corner]) for name, v in values.items()}

    def layer(self, layer):
        flat = np.empty(len(layer.data) * 2, np.float32)
        layer.data.foreach_get("uv", flat)
        return flat.reshape(-1, 2).astype(float)

    def tangents(self, corners, uvs):
        a, b = corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]
        s, t = uvs[:, 1] - uvs[:, 0], uvs[:, 2] - uvs[:, 0]
        area = s[:, 0] * t[:, 1] - s[:, 1] * t[:, 0]
        sign = np.sign(area)[:, None]
        return (unit((a * t[:, 1:] - b * s[:, 1:]) * sign),
                unit((b * s[:, :1] - a * t[:, :1]) * sign))

    def shared(self, place, directions):
        total = np.zeros((place.max() + 1, 3))

        for i in range(3):
            np.add.at(total, place[:, i], directions)

        return unit(total)[place]

    def cover(self, uvs):
        """Which triangle each pixel is in, and its shares of that one's corners."""
        size = self.size
        owner = np.full((size, size), -1, np.int32)
        shares = np.zeros((size, size, 3), np.float32)
        spots = uvs * size - 0.5

        for i, (a, b, c) in enumerate(spots):
            low = np.maximum(np.ceil(np.minimum(np.minimum(a, b), c) - 0.01), 0)
            high = np.minimum(np.maximum(np.maximum(a, b), c) + 0.01, size - 1)
            (x0, y0), (x1, y1) = low.astype(int), np.floor(high).astype(int)
            area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

            if x1 < x0 or y1 < y0 or abs(area) < 1e-9:
                continue

            x, y = np.arange(x0, x1 + 1)[None], np.arange(y0, y1 + 1)[:, None]
            second = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / area
            third = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / area
            first = 1 - second - third
            inside = (first > -1e-4) & (second > -1e-4) & (third > -1e-4)
            part = slice(y0, y1 + 1), slice(x0, x1 + 1)
            owner[part][inside] = i
            shares[part][inside] = np.stack([first, second, third], axis=2)[inside]

        return owner, shares

    def image(self, values):
        """A picture of the values, spread past the islands' edges. Its first row is
        the lowest."""
        size, channels = self.size, values.shape[1]
        picture = np.zeros((size, size, channels), np.float32)
        filled = np.zeros((size, size), bool)
        picture[self.rows, self.columns] = values
        filled[self.rows, self.columns] = True

        for _ in range(12):
            total = np.zeros_like(picture)
            count = np.zeros((size, size), np.float32)

            for step, axis in ((1, 0), (-1, 0), (1, 1), (-1, 1)):
                beside = np.roll(filled, step, axis)
                total += np.roll(picture, step, axis) * beside[..., None]
                count += beside

            edge = ~filled & (count > 0)
            picture[edge] = total[edge] / count[edge][:, None]
            filled |= edge

        picture[~filled] = values.mean(axis=0)
        return picture


# ---- where things are on her -------------------------------------------------


def read_picture(path):
    image = bpy.data.images.load(str(path))
    width, height = image.size
    flat = np.empty(width * height * 4, np.float32)
    image.pixels.foreach_get(flat)
    bpy.data.images.remove(image)
    return flat.reshape(height, width, 4)[..., :3]


def blurred(picture, radius):
    """Softens a picture that wraps around, by a radius in pixels."""
    rows, columns = (np.fft.fftfreq(n) for n in picture.shape[:2])
    fade = np.exp(-2 * (np.pi * radius) ** 2 * (rows[:, None] ** 2 + columns ** 2))
    fade = fade if picture.ndim == 2 else fade[..., None]
    return np.fft.ifft2(np.fft.fft2(picture, axes=(0, 1)) * fade, axes=(0, 1)).real


def sampled(picture, uvs):
    height, width = picture.shape[:2]
    x, y = uvs[:, 0] * width - 0.5, uvs[:, 1] * height - 0.5
    left, low = np.floor(x).astype(int), np.floor(y).astype(int)
    s, t = x - left, y - low
    s, t = (s, t) if picture.ndim == 2 else (s[:, None], t[:, None])

    def at(i, j):
        return picture[np.clip(low + j, 0, height - 1), np.clip(left + i, 0, width - 1)]

    return ((at(0, 0) * (1 - s) + at(1, 0) * s) * (1 - t)
            + (at(0, 1) * (1 - s) + at(1, 1) * s) * t)


class Stock:
    """What MakeHuman's textures tell about a place."""

    def __init__(self, assets):
        picture = read_picture(assets / STOCK)
        light = picture.mean(axis=2)
        self.grain = light / np.maximum(blurred(light, 22), 0.05)
        self.light = blurred(light, 9)


class Landmarks:
    """Points of her body, in millimetres."""

    def __init__(self, rig, points, lips, lining):
        self.rig, self.lining = rig, lining
        self.lips = lips[np.argsort(lips[:, 0])]
        self.mouth_half = np.ptp(lips[:, 0]) / 2
        self.mouth_middle = (lips[:, 0].min() + lips[:, 0].max()) / 2
        self.eyes = {side: self.bone(f"eye_{name}")
                     for side, name in ((1, "l"), (-1, "r"))}
        eye = self.eyes[1]
        points = points * 1000
        across = abs(points[:, 0])
        face = points[(across < 8) & (points[:, 2] < eye[2] - 15)
                      & (points[:, 2] > eye[2] - 55)]
        self.nose = face[face[:, 1].argmin()]
        level = points[abs(points[:, 2] - eye[2] + 8) < 35]
        self.ears = {side: level[(level[:, 0] * side).argmax()] for side in (1, -1)}
        self.neck, self.head = self.bone("neck_01"), self.bone("head")

    def bone(self, name, end="head_local"):
        return np.array(getattr(self.rig.data.bones[name], end)) * 1000

    def lip_height(self, x):
        """How high the line between the lips is, across the mouth."""
        steps = np.linspace(self.lips[0, 0], self.lips[-1, 0], 25)
        near_by = np.exp(-((steps[:, None] - self.lips[:, 0]) / 2.0) ** 2)
        return np.interp(x, steps, near_by @ self.lips[:, 2] / near_by.sum(axis=1))

    def finger_joints(self, side):
        """The joints of a hand with the way each finger goes, and the back of the
        hand's direction."""
        name = "l" if side > 0 else "r"
        index, pinky, wrist = (self.bone(f"{b}_{name}")
                               for b in ("index_01", "pinky_01", "hand"))
        back = unit(np.cross(index - wrist, pinky - wrist))
        back = back if back[0] * side > 0 else -back
        joints = []

        for finger in ("thumb", "index", "middle", "ring", "pinky"):
            for i in (1, 2, 3):
                bone = f"{finger}_0{i}_{name}"
                start, end = self.bone(bone), self.bone(bone, "tail_local")
                joints.append((finger, i, start, unit(end - start),
                               np.linalg.norm(end - start)))

        return joints, back


def near(points, centre, *radii):
    """1 at the centre, fading out over the radii across, deep and high."""
    return np.exp(-(((points - centre) / np.array(radii)) ** 2).sum(axis=1))


# ---- painting ----------------------------------------------------------------


class Regions:
    """How much each place is lips, scalp, ear and so on, from 0 to 1."""

    def __init__(self, sheet, marks, stock, noise, head):
        self.count = len(sheet.points)
        p = self.points = sheet.points * 1000
        self.normals, self.open = sheet.normals, sheet.values["open"]
        self.marks, self.noise, self.head = marks, noise, head
        nose = marks.nose
        none = np.zeros(self.count)
        self.cheeks = self.brow = self.chin = self.lids = none
        self.lips = self.scalp = self.ears = self.wings = none
        self.mouth = none
        self.nose = near(p, nose + (0, 9, 1), 15, 17, 14)

        if head:
            self.find_face(sheet, stock)
        else:
            self.mouth = marks.lining[sheet.faces].astype(float)

        self.find_limbs()
        self.grain = np.clip(sampled(stock.grain, sheet.old_uvs), 0.72, 1.2)
        self.far = self.hands + self.feet

    def find_face(self, sheet, stock):
        p, marks, noise = self.points, self.marks, self.noise
        nose, eye = marks.nose, marks.eyes[1]
        front = smoothstep(0.0, -0.45, self.normals[:, 1])
        self.cheeks = sum(near(p, (side * 37, nose[1] + 34, nose[2] + 5), 19, 32, 17)
                          for side in (1, -1)) * front
        self.brow = near(p, (0, nose[1] + 20, eye[2] + 42), 42, 50, 22) * front
        self.chin = near(p, (0, nose[1] + 14, nose[2] - 52), 17, 26, 13)
        self.ears = sum(
            smoothstep(35, 24, np.linalg.norm(
                (p - centre) * (1.4, 0.8, 0.75) - (-side * 4, 0, 0), axis=1))
            for side, centre in marks.ears.items())
        self.ears *= smoothstep(0.019, 0.009, sheet.values["thick"])
        self.wings = near(p, nose + (0, 12, -1), 21, 15, 11)
        self.lids = sum(near(p, centre + (side * 1, -12, -3), 20, 22, 14)
                        for side, centre in marks.eyes.items())

        self.lips = self.find_lips(p)

        dark = sampled(stock.light, sheet.old_uvs)
        edge = noise.rough(p, 9, 5) * 0.03
        self.scalp = smoothstep(0.67, 0.46, dark + edge) * smoothstep(
            eye[2] - 45, eye[2] + 5, p[:, 2]) * (1 - self.ears) * (1 - self.lids)

    def find_lips(self, p):
        """The red of the lips, measured from the line between them: the upper lip
        with its bow, and the fuller lower one."""
        marks, noise = self.marks, self.noise
        across = p[:, 0] - marks.mouth_middle
        part = np.clip(abs(across) / (marks.mouth_half + 1.0), 0, 1)
        above = p[:, 2] - marks.lip_height(p[:, 0])
        bow = 1 + 0.10 * np.exp(-((abs(across) - 5) / 3.5) ** 2) - 0.10 * np.exp(
            -(across / 2.6) ** 2)
        upper = UPPER_LIP * bow * (1 - part ** 1.7) ** 0.9
        lower = LOWER_LIP * (1 - part ** 2.3) ** 0.9
        inside = np.where(above > 0, upper - above, lower + above)
        inside += noise.smooth(p, 2.4, 3) * 0.35 + noise.smooth(p, 0.9, 4) * 0.2
        deep = p[:, 1] < marks.nose[1] + 50
        return smoothstep(-0.7, 1.0, inside) * (part < 1) * deep

    def find_limbs(self):
        p, marks = self.points, self.marks
        self.hands, self.feet, self.nails = (np.zeros(self.count) for _ in range(3))
        self.knuckles, self.folds = np.zeros(self.count), np.zeros(self.count)
        self.knees = np.zeros(self.count)
        self.finger_line, self.ways = np.zeros(self.count), np.zeros((self.count, 3))
        self.tips, self.palms = np.zeros(self.count), np.zeros(self.count)

        if self.head:
            return

        for side, name in ((1, "l"), (-1, "r")):
            self.find_hand(side)
            wrist, ankle = marks.bone(f"hand_{name}"), marks.bone(f"foot_{name}")
            own = p[:, 0] * side > 0
            way = unit(marks.bone(f"middle_01_{name}") - wrist)
            self.hands += own * smoothstep(-14, 12, (p - wrist) @ way) * (
                np.linalg.norm(p - wrist, axis=1) < 240)
            self.feet += own * smoothstep(ankle[2] + 20, ankle[2] - 15, p[:, 2])

            for joint, upper, face in (("lowerarm", "upperarm", 1), ("calf", "thigh", -1)):
                centre = marks.bone(f"{joint}_{name}")
                way = unit(centre - marks.bone(f"{upper}_{name}"))
                away = (p - centre) @ way
                around = np.linalg.norm(p - centre - away[:, None] * way, axis=1) < 110
                out = smoothstep(0.1, 0.8, self.normals[:, 1] * face)
                part = np.exp(-(away / (21 if face > 0 else 34)) ** 2) * out * around
                self.knees += part
                self.ways[part > 0.02] = way

    def find_hand(self, side):
        p, (joints, back) = self.points, self.marks.finger_joints(side)
        closest = np.full(self.count, 15.0)

        for finger, i, start, way, length in joints:
            away = p - start
            along = away @ way
            beside = np.linalg.norm(away - along[:, None] * way, axis=1)
            outward = back if finger != "thumb" else unit(
                back - way * (back @ way) + self.thumb_lean(joints, way))
            facing = self.normals @ outward
            upper, under = smoothstep(0.1, 0.6, facing), smoothstep(0, -0.5, facing)
            reach = 17 if i == 1 else 12
            on = beside < reach
            wide = (9, 6.5, 4.0)[i - 1]
            part = np.exp(-(along / wide) ** 2) * on
            part = part * (1 if i > 1 else 0 if finger == "thumb" else 0.45)
            self.knuckles = np.maximum(self.knuckles, part * upper)
            self.folds = np.maximum(self.folds, np.exp(-((along - 1) / 0.9) ** 2)
                                    * on * under * (0.9 if i > 1 else 0.5))
            own = on & (beside < closest) & (along > -8) & (along < length + 9)
            closest[own], self.ways[own] = beside[own], way
            self.finger_line[own] = along[own]

            if i == 3:
                level = np.cross(way, outward)
                sideways = abs(away @ level)
                shape = smoothstep(length * 0.42, length * 0.50, along) * smoothstep(
                    6.3, 5.4, sideways) * smoothstep(0.35, 0.6, facing)
                self.nails = np.maximum(self.nails, shape * on)
                self.tips = np.maximum(self.tips, on * smoothstep(
                    length * 0.35, length * 0.9, along))

        self.palms = np.maximum(self.palms, smoothstep(0.2, -0.4, self.normals @ back)
                                * (p[:, 0] * side > 0))

    def thumb_lean(self, joints, way):
        """The thumb's nail looks away from the fingers, not along the hand's back."""
        thumb, index = joints[1][2], joints[4][2]
        lean = thumb - index
        return unit(lean - way * (lean @ way)) * 0.9


def paint_colour(at, noise, height):
    """Linear base colour: her tone, less what melanin and blood take."""
    p = at.points
    melanin = noise.rough(p, 42, 11) * 0.06 + noise.rough(p, 9, 12) * 0.07
    melanin += noise.smooth(p, 1.6, 13) * 0.045
    blood = noise.rough(p, 30, 14) * 0.08 + noise.rough(p, 7, 15, 4) * (
        0.12 if at.head else 0.095)
    blood += noise.smooth(p, 1.3, 16) * 0.07

    low = np.clip(-height - 0.015, 0, 0.3) * (1 - at.mouth)
    melanin += 0.9 * low
    blood += 0.9 * low
    melanin += 0.6 * at.nails * (1 - at.nails)

    blood += (0.20 * at.nose + 0.20 * at.cheeks + 0.28 * at.ears + 0.10 * at.chin
              + 0.18 * at.knuckles + 0.12 * at.tips + 0.18 * at.knees
              + 0.08 * at.hands + 0.08 * at.feet + 0.10 * at.palms * at.hands
              + 0.30 * at.lids + 0.14 * at.wings)
    blood -= 0.07 * at.brow
    melanin += (0.08 * at.lids + 0.08 * at.knuckles + 0.13 * at.knees + 0.02 * at.brow
                - 0.10 * at.palms * at.hands)

    closed = 1 - at.open
    blood += 0.22 * closed * (1 - at.mouth)
    melanin += 0.10 * closed

    sun = np.clip(0.25 + 1.2 * at.cheeks + 1.3 * at.nose + 0.4 * at.brow
                  + 0.3 * at.hands, 0, 1) * (1 - at.lips) * (1 - at.scalp)
    melanin += freckles(at, noise, sun)
    blood += blemishes(at, noise) * (1 - at.lips)

    lines = noise.smooth(p * (1, 0.25, 0.25), 0.9, 17)
    blood += at.lips * (0.66 + 0.10 * noise.rough(p, 5, 18) + 0.07 * lines)
    melanin += at.lips * (0.10 + 0.05 * lines)
    melanin += at.scalp * (0.30 + 0.06 * noise.rough(p, 3, 19))
    blood += at.scalp * 0.05

    if at.head:
        melanin += under_brows(at) * (0.34 + 0.08 * noise.rough(p, 1.5, 20))

    colour = TONE * np.exp(-melanin[:, None] * MELANIN - blood[:, None] * BLOOD)
    lent = 1 + (at.grain - 1) * np.clip(0.55 * at.far + 0.12 * (not at.head), 0, 1)
    colour *= lent[:, None]
    colour = mix(colour, NAIL, 0.75 * at.nails)
    return mix(colour, mouth_colour(at), at.mouth)


def under_brows(at):
    """The soft shade between the hairs of the brows."""
    across, height, half = np.array(BROW).T
    x = abs(at.points[:, 0])
    away = at.points[:, 2] - at.marks.eyes[1][2] - np.interp(x, across, height)
    wide = np.interp(x, across, half) + 0.6
    ends = smoothstep(8, 17, x) * smoothstep(58, 46, x)
    front = smoothstep(0.0, -0.3, at.normals[:, 1])
    return np.exp(-(away / wide) ** 2) * ends * front


def mouth_colour(at):
    """The lining of the mouth and of the eye sockets. It starts as the lips end."""
    front = smoothstep(at.marks.nose[1] + 36, at.marks.nose[1] + 16, at.points[:, 1])
    lip = TONE * np.exp(-0.2 * MELANIN - 0.95 * BLOOD)
    return mix(np.broadcast_to(MOUTH, at.points.shape), lip, front)


def freckles(at, noise, sun):
    """Brown spots, small and faint for the most part, where the sun gets to."""
    p = at.points
    away, random = noise.spots(p + noise.smooth(p, 1.3, 21)[:, None] * 0.25, 3.1, 22)
    there = random[:, 0] < 0.5 * sun
    size = 0.35 + 0.75 * random[:, 1] ** 2
    result = there * smoothstep(size * 1.25, size * 0.35, away) * (
        0.10 + 0.36 * random[:, 2] ** 2)

    away, random = noise.spots(p + noise.smooth(p, 1.3, 23)[:, None] * 0.2, 31, 24)
    size = 0.6 + 0.7 * random[:, 1]
    return result + (random[:, 0] < 0.35) * smoothstep(size * 1.2, size * 0.6, away) * (
        0.35 + 0.6 * random[:, 2]) * (1 - at.lips) * (1 - at.lids)


def blemishes(at, noise):
    p = at.points
    away, random = noise.spots(p + noise.smooth(p, 2.5, 25)[:, None] * 0.6, 17, 26)
    size = 1.1 + 1.6 * random[:, 1]
    return (random[:, 0] < 0.45) * np.exp(-(away / size) ** 2) * (
        0.10 + 0.22 * random[:, 2])


def stripes(noise, coordinate, points, length, name, run=9.0):
    """Lines across a coordinate, which wander, fork and end."""
    place = np.stack([coordinate + 0.45 * length * noise.smooth(points, run * 0.6, name),
                      noise.smooth(points, run, name + 1) * 2.0,
                      np.zeros(len(points))], axis=1)
    value = noise.smooth(place * (1, length, 1), length, name + 2)
    return -np.exp(-(value / 0.33) ** 2)


def relief(at, noise, points):
    """The height of the skin in millimetres, with the regions taken as they are at
    the pixel, so that points beside it can be asked for too."""
    p = points
    bare = (1 - at.lips) * (1 - at.nails) * (1 - at.mouth)
    smooth = 1 - 0.55 * at.ears
    height = noise.rough(p, 5.5, 31, 2) * 0.016 * bare * smooth
    height += noise.smooth(p, 1.5, 32) * 0.011 * bare * smooth

    open_pores = np.clip(0.25 + 0.9 * at.nose + 0.75 * at.cheeks + 0.45 * at.brow
                         + 0.5 * at.chin, 0, 1.2) * bare * at.head * (1 - at.ears)
    away, random = noise.spots(p, 1.45, 33)
    height -= np.exp(-(away / 0.30) ** 2) * (0.25 + random[:, 0]) * 0.055 * open_pores

    if at.head:
        height += face_relief(at, noise, p)
    else:
        height += limb_relief(at, noise, p)

    return height * RELIEF


def face_relief(at, noise, p):
    marks = at.marks
    wander = noise.smooth(p, 4, 41) * 0.5
    fan = (p[:, 0] + wander) * (1 + 0.006 * (p[:, 2] - marks.nose[2] + 27))
    furrows = stripes(noise, fan, p * (1, 0.4, 0.4), 1.25, 42, 5)
    height = at.lips * (0.050 * furrows + 0.02 * noise.smooth(p, 1.8, 45))

    for side, eye in marks.eyes.items():
        flat = (p - eye) * (side, 1, 1)
        ring = np.hypot(flat[:, 0] / 1.55, flat[:, 2])
        lid = smoothstep(4.0, 6.5, ring) * smoothstep(17, 9, ring) * (
            abs(flat[:, 1]) < 40)
        height += lid * 0.020 * stripes(noise, ring, p, 1.5, 46, 6)
        turn = np.arctan2(flat[:, 2], flat[:, 0] - 8) * 17
        corner = near(flat, (28, -5, -2), 8, 16, 9)
        height += corner * 0.018 * stripes(noise, turn, p, 3.2, 50, 8)

    rise = p[:, 2] + 0.35 * p[:, 1]
    front = smoothstep(0.4, -0.3, at.normals[:, 1])
    forehead = near(p, (0, marks.nose[1] + 25, marks.eyes[1][2] + 42), 36, 40, 17)
    height += forehead * 0.014 * stripes(noise, rise, p * (0.3, 1, 1), 6.0, 54, 14)
    return height + neck_relief(at, noise, p) * front


def neck_relief(at, noise, p):
    """Two lasting creases around the front of the neck and the fine lines between."""
    chin = at.marks.nose[2] - 62
    on = smoothstep(chin + 2, chin - 12, p[:, 2]) * smoothstep(
        chin - 118, chin - 85, p[:, 2]) * (np.hypot(p[:, 0], p[:, 1]) < 95)
    rise = p[:, 2] + 0.5 * p[:, 1] + 0.0035 * p[:, 0] ** 2
    rise += 2.2 * noise.smooth(p, 24, 58)
    height = 0.016 * stripes(noise, rise, p * (0.35, 1, 1), 2.6, 59, 10)

    for place, depth in ((46.0, 0.045), (24.0, 0.035)):
        centre = chin - 30 + 0.5 * (at.marks.nose[1] + 62) + place
        part = 0.65 + 0.5 * noise.smooth(p, 19, 62)
        height -= depth * part * np.exp(-((rise - centre) / 1.4) ** 2)

    return height * on


def limb_relief(at, noise, p):
    moved = ((p - at.points) * at.ways).sum(axis=1)
    line = np.where(at.finger_line != 0, at.finger_line,
                    (at.points * at.ways).sum(axis=1)) + moved
    height = at.knuckles * 0.10 * stripes(noise, line, p, 2.8, 66, 9)
    height += at.knees * 0.060 * stripes(noise, line, p, 3.6, 70, 12)
    height -= at.folds * 0.14
    grain = noise.rough(p, 2.4, 74, 2) * 0.016 * (at.hands + at.feet)
    return height + grain * (1 - at.nails) + neck_relief(at, noise, p) * smoothstep(
        0.4, -0.3, at.normals[:, 1])


def paint_normals(sheet, at, noise):
    """Tangent space normals, with green along the texture's up."""
    step = 0.11
    here = relief(at, noise, at.points)
    across = (relief(at, noise, at.points + sheet.along * step) - here) / step
    up = (relief(at, noise, at.points + sheet.up * step) - here) / step
    normal = unit(np.stack([-across, -up, np.ones_like(up)], axis=1))
    return normal * 0.5 + 0.5, here


def paint_finish(at, noise, height):
    """Occlusion, roughness and metalness."""
    p = at.points
    rough = np.full(at.count, 0.50 if at.head else 0.55)
    rough += 0.06 * at.cheeks - 0.10 * at.brow - 0.10 * at.nose - 0.06 * at.chin
    rough += -0.03 * at.lids + 0.03 * at.ears + 0.05 * at.knuckles + 0.07 * at.knees
    rough += noise.rough(p, 11, 81) * 0.035 + noise.smooth(p, 1.7, 82) * 0.03
    rough -= np.clip(height, -0.12, 0.12) * 0.4
    rough = mix(rough, 0.36 + 0.05 * noise.rough(p, 3, 83), at.lips)
    rough = mix(rough, np.full(at.count, 0.60), at.scalp)
    rough = mix(rough, np.full(at.count, 0.28), at.nails)
    rough = mix(rough, np.full(at.count, 0.30), at.mouth)
    return np.stack([at.open, np.clip(rough, 0.25, 0.8), np.zeros(at.count)], axis=1)


def paint_thin(sheet, at):
    """Alpha is how much light gets through, green how thick the skin is there."""
    deep = sheet.values["thick"]
    place = np.clip(at.ears + smoothstep(0.25, 0.6, at.wings), 0, 1)
    through = 0.42 * smoothstep(0.0095, 0.0025, deep) * place * (1 - at.lips)
    none = np.zeros(at.count)
    return np.stack([none, np.clip(deep / THICKEST, 0.05, 1), none, through], axis=1)


# ---- pores -------------------------------------------------------------------


def wrapped_noise(random, length):
    """Noise that tiles, with bumps about this many pixels apart."""
    white = random.normal(size=(PORES_SIZE, PORES_SIZE))
    result = blurred(white, length * 0.35) - blurred(white, length * 0.7)
    return result / result.std()


def wrapped_cells(random, count, x, y):
    """The distances to the two closest of count x count scattered points, in the
    points' own spacing, and a random number for the closest."""
    jitter = random.uniform(0.08, 0.92, size=(count, count, 2))
    own = random.uniform(size=(count, count))
    column, row = np.floor(x).astype(int), np.floor(y).astype(int)
    first, second = np.full(x.shape, 9.0), np.full(x.shape, 9.0)
    owner = np.zeros(x.shape)

    for i in range(-2, 3):
        for j in range(-2, 3):
            cell = (row + j) % count, (column + i) % count
            away = np.hypot(column + i + jitter[cell][..., 0] - x,
                            row + j + jitter[cell][..., 1] - y)
            closer = away < first
            second = np.where(closer, first, np.minimum(second, away))
            owner = np.where(closer, own[cell], owner)
            first = np.where(closer, away, first)

    return first, second, owner


def pore_normals():
    """Skin's finest relief: small plateaus between furrows, with pores where the
    furrows meet."""
    random = np.random.default_rng(SEED + 1)
    pixel = PORES_ACROSS / PORES_SIZE
    y, x = np.mgrid[0:PORES_SIZE, 0:PORES_SIZE] * pixel
    x = x + 0.07 * wrapped_noise(random, 40)
    y = y + 0.07 * wrapped_noise(random, 40)
    height = np.zeros(x.shape)

    for count, depth, sharp in ((84, 0.010, 0.40), (46, 0.013, 0.22)):
        scale = count / PORES_ACROSS
        first, second, own = wrapped_cells(random, count, x * scale, y * scale)
        height += depth * smoothstep(0, sharp, second - first) * (0.6 + 0.6 * own)

    for count, size, depth in ((34, 0.12, 0.035), (52, 0.08, 0.018)):
        first, _, own = wrapped_cells(random, count, x * count / PORES_ACROSS,
                                      y * count / PORES_ACROSS)
        away = first * PORES_ACROSS / count
        height -= depth * (0.4 + own) * np.exp(-(away / (size * (0.7 + 0.7 * own))) ** 2)

    height += 0.002 * wrapped_noise(random, 10) + 0.006 * wrapped_noise(random, 40)
    height = blurred(height, 0.9)
    across = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * pixel)
    up = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2 * pixel)
    return unit(np.stack([-across, -up, np.ones_like(up)], axis=2)) * 0.5 + 0.5


# ---- files -------------------------------------------------------------------


def encoded(name, picture, folder, quality):
    """The bytes of a picture as a JPEG, or as a PNG when there is no quality."""
    height, width, channels = picture.shape
    pixels = np.ones((height, width, 4), np.float32)
    pixels[..., :channels] = np.clip(picture, 0, 1)
    image = bpy.data.images.new(name, width, height, alpha=channels == 4)
    image.colorspace_settings.name = "Non-Color"
    image.alpha_mode = "CHANNEL_PACKED"
    image.pixels.foreach_set(pixels.ravel())
    image.file_format = "JPEG" if quality else "PNG"
    path = Path(folder) / f"{name}.{'jpg' if quality else 'png'}"
    image.save(filepath=str(path), quality=quality or 90)
    bpy.data.images.remove(image)
    return path.read_bytes()


def as_srgb(colour):
    colour = np.clip(colour, 0, 1)
    return np.where(colour < 0.0031308, colour * 12.92,
                    1.055 * colour ** (1 / 2.4) - 0.055)


def paint_skin(body, others, rig, assets, folder):
    """Splits the body into its two surfaces and returns their maps as files."""
    head, lining = split_head(body)
    points = np.array([v.co[:] for v in body.data.vertices])
    normals = np.array([v.normal[:] for v in body.data.vertices])
    values = {"open": openness(points, normals, [body, *others]),
              "thick": thickness(points, normals, body)}
    stock, noise = Stock(assets), Noise()
    marks = Landmarks(rig, points, lip_line(body, head, lining), lining)
    maps = {"pores": encoded("pores", pore_normals(), folder, 90)}

    for name, chosen in (("head", head), ("body", ~head)):
        sheet = Sheet(body, chosen, values, SIZE)
        at = Regions(sheet, marks, stock, noise, name == "head")
        normal, height = paint_normals(sheet, at, noise)
        maps[f"{name}_colour"] = encoded(f"{name}_colour", sheet.image(
            as_srgb(paint_colour(at, noise, height))), folder, 94)
        maps[f"{name}_normal"] = encoded(
            f"{name}_normal", sheet.image(normal), folder, 92)
        maps[f"{name}_finish"] = encoded(f"{name}_finish", sheet.image(
            paint_finish(at, noise, height)), folder, 86)

    sheet = Sheet(body, head, values, THIN_SIZE)
    at = Regions(sheet, marks, stock, noise, True)
    maps["thin"] = encoded("thin", sheet.image(paint_thin(sheet, at)), folder, None)

    for name, data in maps.items():
        print(f"# skin map {name}: {len(data)} bytes")

    return maps


class Glb:
    """A .glb file to add pictures and extensions to."""

    def __init__(self, path):
        data = path.read_bytes()
        length = struct.unpack_from("<I", data, 12)[0]
        self.path = path
        self.document = json.loads(data[20:20 + length])
        self.binary = bytearray(data[28 + length:])

    def texture(self, name, data):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        views, images, textures, samplers = (
            self.document.setdefault(key, [])
            for key in ("bufferViews", "images", "textures", "samplers"))
        views.append({"buffer": 0, "byteOffset": len(self.binary),
                      "byteLength": len(data)})
        self.binary.extend(data)
        images.append({"name": name, "bufferView": len(views) - 1, "mimeType":
                       "image/png" if data.startswith(b"\x89PNG") else "image/jpeg"})
        samplers.append({"magFilter": 9729, "minFilter": 9987})
        textures.append({"source": len(images) - 1, "sampler": len(samplers) - 1})
        return len(textures) - 1

    def extend(self, material, name, values):
        material.setdefault("extensions", {})[name] = values
        used = self.document.setdefault("extensionsUsed", [])

        if name not in used:
            used.append(name)

    def write(self):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        self.document["buffers"][0]["byteLength"] = len(self.binary)
        text = json.dumps(self.document, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        self.path.write_bytes(
            struct.pack("<5I", 0x46546C67, 2, 28 + len(text) + len(self.binary),
                        len(text), 0x4E4F534A) + text
            + struct.pack("<2I", len(self.binary), 0x004E4942) + self.binary)


def finish_skin(path, maps):
    """Puts the maps and everything Blender cannot write on the two surfaces."""
    file = Glb(path)
    textures = {name: file.texture(f"skin_{name}", data) for name, data in maps.items()}
    surfaces = {m["name"]: m for m in file.document["materials"]}

    for name in ("head", "body"):
        material = surfaces[name.capitalize()]
        material["pbrMetallicRoughness"] = {
            "baseColorTexture": {"index": textures[f"{name}_colour"]},
            "metallicRoughnessTexture": {"index": textures[f"{name}_finish"]},
            "metallicFactor": 0}
        material["normalTexture"] = {"index": textures[f"{name}_normal"]}
        material["occlusionTexture"] = {"index": textures[f"{name}_finish"]}
        material["extras"] = EXTRAS
        file.extend(material, DETAIL, {
            "detailNormalTexture": {"index": textures["pores"], "texCoord": 1},
            "detailTiling": PORES_TILING, "detailStrength": PORES_STRENGTH})

    thin = {"index": textures["thin"]}
    file.extend(surfaces["Head"], TRANSMISSION, {
        "diffuseTransmissionFactor": 1.0, "diffuseTransmissionTexture": thin,
        "diffuseTransmissionColorFactor": [0.95, 0.42, 0.30]})
    file.extend(surfaces["Head"], VOLUME, {
        "thicknessFactor": THICKEST, "thicknessTexture": thin,
        "attenuationDistance": 0.006, "attenuationColor": [0.85, 0.28, 0.18]})
    file.write()
