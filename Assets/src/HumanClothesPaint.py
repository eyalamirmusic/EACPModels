"""The maps of HumanClothes.py: folds, seams, stitching, weave and wear.

  Jumper, Jeans   2048 x 2048 base colour and normals, and 1024 x 1024 occlusion,
                  roughness and metalness in one. The normals hold the folds of the
                  finer cloth that the simulation draped.
  Shoes           1024 x 1024 of each, shared by both shoes.
  knit, denim     1024 x 1024, tiling: the stitches and the twill, for
                  EACP_materials_detail. Each garment's map has one scale all over and
                  lies upright, so both tile over the same texture coordinates.

Colours are in linear light and lengths in metres.
"""

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from HumanClothesDrape import islands, normals_of
from HumanClothesPatterns import LACE_CORNER, edge_pairs, smoothstep, unit
from HumanSkin import Glb, as_srgb, blurred, encoded, spread_directions

SIZE = 2048
FINISH_SIZE = 1024
SHOE_SIZE = 1024
TILE_SIZE = 1024
SEED = 31

KNIT_TILE, WALES, COURSES = 0.084, 24, 30
DENIM_TILE, THREADS = 0.036, 64

JUMPER = np.array((0.225, 0.066, 0.036))
INDIGO = np.array((0.050, 0.088, 0.175))
FADED = np.array((0.300, 0.385, 0.500))
THREAD = np.array((0.430, 0.230, 0.075))

DETAIL = "EACP_materials_detail"
DETAILS = {"Jumper": ("knit", KNIT_TILE, 1.0), "Jeans": ("denim", DENIM_TILE, 0.7)}
SHEEN = {"Jumper": ([0.070, 0.038, 0.027], 0.5), "Jeans": ([0.012, 0.014, 0.018], 0.6)}


def mix(a, b, t):
    return a + (b - a) * np.asarray(t)[..., None]


# ---- pixels ------------------------------------------------------------------


class Sheet:
    """Which part of a mesh each pixel of its map shows."""

    def __init__(self, flat, size):
        self.size, self.flat = size, flat
        self.triangle = np.full((size, size), -1, np.int32)
        self.parts = np.zeros((size, size, 3), np.float32)
        turned = np.concatenate([flat[:, [0, 1, 2]], flat[:, [0, 2, 3]]]) * size - 0.5

        for index, (a, b, c) in enumerate(turned):
            low = np.maximum(np.ceil(np.minimum(np.minimum(a, b), c) - 1e-4), 0)
            high = np.minimum(np.floor(np.maximum(np.maximum(a, b), c) + 1e-4), size - 1)
            x0, y0, x1, y1 = int(low[0]), int(low[1]), int(high[0]), int(high[1])
            area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

            if x1 < x0 or y1 < y0 or abs(area) < 1e-9:
                continue

            x = np.arange(x0, x1 + 1)[None, :]
            y = np.arange(y0, y1 + 1)[:, None]
            second = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / area
            third = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / area
            first = 1 - second - third
            inside = (first > -1e-4) & (second > -1e-4) & (third > -1e-4)
            self.triangle[y0:y1 + 1, x0:x1 + 1][inside] = index
            self.parts[y0:y1 + 1, x0:x1 + 1][inside] = np.stack(
                [first, second, third], axis=2)[inside]

        self.used = self.triangle >= 0
        self.chosen = self.triangle[self.used]
        self.shares = self.parts[self.used]
        self.quad = self.chosen % len(flat)
        self.at = self.corners(flat)

    def corners(self, values):
        """Values given at the corners of quads, at every used pixel."""
        values = np.asarray(values, np.float32)
        triangles = np.concatenate([values[:, [0, 1, 2]], values[:, [0, 2, 3]]])
        return np.einsum("nk,nk...->n...", self.shares, triangles[self.chosen])

    def image(self, values, rounds=10):
        """Used pixels as a picture, spread a little over the edges of the pieces."""
        values = np.asarray(values, np.float32)
        picture = np.zeros((self.size, self.size, values.shape[1]), np.float32)
        picture[self.used] = values
        known = self.used.copy()

        for _ in range(rounds):
            total, count = np.zeros_like(picture), np.zeros(known.shape, np.float32)

            for axis in (0, 1):
                for way in (1, -1):
                    beside = np.roll(known, way, axis)
                    total += np.roll(picture, way, axis) * beside[..., None]
                    count += beside

            new = ~known & (count > 0)
            picture[new] = total[new] / count[new][:, None]
            known |= new

        picture[~known] = values.mean(axis=0)
        return picture

    def slopes(self, height, metres):
        """How fast a height changes along the map, from pixels to either side."""
        picture = self.image(height[:, None], 3)[..., 0]
        pixel = metres / self.size
        return np.stack([(np.roll(picture, -1, a) - np.roll(picture, 1, a))[self.used]
                         / (2 * pixel) for a in (1, 0)], axis=1)

    def noise(self, metres, width, stretch=1.0, seed=0):
        """Soft random patches about `width` metres wide, longer upright."""
        random = np.random.default_rng(SEED + seed)
        steps = [max(2, int(metres / w)) for w in (width, width * stretch)]
        grid = random.normal(size=(steps[1] + 3, steps[0] + 3))
        x, y = self.at[:, 0] * steps[0], self.at[:, 1] * steps[1]
        i, j = np.floor(x).astype(int), np.floor(y).astype(int)
        u, v = smoothstep(0, 1, x - i), smoothstep(0, 1, y - j)
        return ((grid[j, i] * (1 - u) + grid[j, i + 1] * u) * (1 - v)
                + (grid[j + 1, i] * (1 - u) + grid[j + 1, i + 1] * u) * v)


def small(picture, size):
    step = picture.shape[0] // size
    return picture.reshape(size, step, size, step, -1).mean(axis=(1, 3))


def openness(points, normals, quads):
    """How much of the light around each point the folds let in."""
    tree = BVHTree.FromPolygons([Vector(p) for p in points], quads.tolist())
    rays, reach = spread_directions(28), 0.05
    result = np.empty(len(points))

    for i, (point, normal) in enumerate(zip(points, normals)):
        side = unit(np.cross(normal, (0.31, 0.87, 0.38)))
        turned = rays @ np.stack([side, np.cross(normal, side), normal])
        start, light = Vector(point + normal * 5e-4), 0.0

        for ray in turned:
            away = tree.ray_cast(start, Vector(ray), reach)[3]
            light += 1.0 if away is None else (away / reach) ** 0.7

        result[i] = light / len(rays)

    return result


def ridges(points, normals, quads, rounds):
    """Above zero on top of folds and below it in them, in metres."""
    pairs = edge_pairs(quads)
    amounts = np.bincount(pairs.ravel(), minlength=len(points))[:, None]
    even = points.copy()

    for _ in range(rounds):
        total = np.zeros_like(even)
        np.add.at(total, pairs[:, 0], even[pairs[:, 1]])
        np.add.at(total, pairs[:, 1], even[pairs[:, 0]])
        even = even * 0.5 + total / amounts * 0.5

    return ((points - even) * normals).sum(axis=1)


class Basis:
    """The directions that normals are measured in, as Blender writes them out."""

    def __init__(self, sheet, thing):
        mesh = thing.data
        mesh.calc_tangents()
        count = len(mesh.loops)
        normals, tangents, signs = (np.empty(count * n, np.float32) for n in (3, 3, 1))
        mesh.loops.foreach_get("normal", normals)
        mesh.loops.foreach_get("tangent", tangents)
        mesh.loops.foreach_get("bitangent_sign", signs)
        outside = len(sheet.flat)
        self.normal = sheet.corners(normals.reshape(-1, 4, 3)[:outside])
        self.along = sheet.corners(tangents.reshape(-1, 4, 3)[:outside])
        sign = sheet.corners(signs.reshape(-1, 4, 1)[:outside])
        self.up = np.cross(self.normal, self.along) * np.sign(sign)
        mesh.free_tangents()

    def measured(self, normals):
        """Solves for n = x * along + y * up + z * normal."""
        frame = np.stack([self.along, self.up, self.normal], axis=2).astype(np.float64)
        return unit(np.linalg.solve(frame + np.eye(3) * 1e-9, normals[..., None])[..., 0])


def bumped(normals, slopes):
    steep = normals / np.maximum(normals[:, 2:], 0.15)
    steep[:, :2] -= slopes
    return unit(steep) * 0.5 + 0.5


# ---- seams and stitches ------------------------------------------------------


class Seams:
    """How far every pixel is from the nearest seam, and how far along it."""

    def __init__(self, sheet, garment, metres, chosen=None, reach=0.016):
        self.away = np.full(sheet.used.shape, 1.0, np.float32)
        self.along = np.zeros(sheet.used.shape, np.float32)
        pixel, pad = metres / sheet.size, int(np.ceil(reach / metres * sheet.size))
        quads = garment.pattern.quads
        flat = garment.flat[:len(quads)] * sheet.size - 0.5

        for quad, corners in zip(quads.tolist(), flat):
            for k in range(4):
                pair = tuple(sorted((quad[k], quad[(k + 1) % 4])))

                if pair in garment.pattern.seams and (chosen is None or chosen(pair)):
                    self.draw(corners[k], corners[(k + 1) % 4], pixel, pad)

        self.away, self.along = self.away[sheet.used], self.along[sheet.used]

    def draw(self, a, b, pixel, pad):
        size = len(self.away)
        x0, y0 = np.maximum(np.floor(np.minimum(a, b)).astype(int) - pad, 0)
        x1, y1 = np.minimum(np.ceil(np.maximum(a, b)).astype(int) + pad, size - 1)
        x, y = np.arange(x0, x1 + 1)[None, :], np.arange(y0, y1 + 1)[:, None]
        way = b - a
        t = np.clip(((x - a[0]) * way[0] + (y - a[1]) * way[1]) / (way @ way), 0, 1)
        away = np.hypot(x - a[0] - t * way[0], y - a[1] - t * way[1]) * pixel
        upright = abs(way[1]) > abs(way[0])
        along = (y if upright else x) * pixel
        window = np.s_[y0:y1 + 1, x0:x1 + 1]
        closer = away < self.away[window]
        self.away[window][closer] = away[closer]
        self.along[window][closer] = np.broadcast_to(along, away.shape)[closer]


def stitched(away, along, at, length=0.0032, width=0.0010):
    """1 on the stitches of a line `at` metres from something."""
    dash = smoothstep(0.10, 0.22, abs((along / length) % 1 - 0.5) * -1 + 0.5)
    return smoothstep(width * 0.75, width * 0.25, abs(away - at)) * dash


def step(distance, width=0.0012):
    """0 on one side of a line and 1 on the other, with a soft edge."""
    return smoothstep(-width / 2, width / 2, distance)


# ---- the jumper --------------------------------------------------------------


def paint_jumper(sheet, garment, metres, place, normal, ridge, open_):
    numbers = {k: sheet.corners(v[garment.pattern.quads])
               for k, v in garment.pattern.numbers.items()}
    seams = Seams(sheet, garment, metres)
    rib = smoothstep(0.35, 0.65, numbers["rib"])
    across = sheet.at[:, 0] * metres
    wave = np.cos(across * 2 * np.pi / 0.0046)
    height = rib * 0.00055 * (wave * 0.5 + 0.5) ** 0.6
    height += 0.0010 * smoothstep(0.0, 0.0035, seams.away)
    height += 0.0004 * np.exp(-((seams.away - 0.006) / 0.0016) ** 2)
    height += 0.0005 * smoothstep(0.30, 0.5, numbers["rib"]) * (1 - rib)
    height += 0.00022 * sheet.noise(metres, 0.006, 1.5, 1)
    height += 0.0005 * sheet.noise(metres, 0.022, 1.3, 2)

    fibre = (sheet.noise(metres, 0.0016, 1.4, 3) * 0.060
             + sheet.noise(metres, 0.005, 1.2, 4) * 0.028
             + sheet.noise(metres, 0.09, 1, 5) * 0.025)
    shade = 1 + fibre + np.clip(ridge / 0.006, -1, 1) * 0.06
    shade *= 1 - 0.16 * rib * (1 - (wave * 0.5 + 0.5))
    shade *= 1 - 0.25 * np.exp(-(seams.away / 0.0016) ** 2)
    shade *= 0.72 + 0.28 * open_
    colour = JUMPER * shade[:, None]
    grey = colour.mean(axis=1, keepdims=True)
    colour = mix(colour, grey * 1.05, 0.10 + 0.05 * np.clip(fibre / 0.08, -1, 1))
    return colour, height, np.full(len(colour), 0.9)


# ---- the jeans ---------------------------------------------------------------


class Pieces:
    """Where each pixel is on its piece of the jeans: how far from the middle of the
    front or the back, and how high."""

    def __init__(self, sheet, garment, metres, normal):
        pattern = garment.pattern
        owner = islands(pattern)
        mine = owner[sheet.quad]
        flat = garment.flat[:len(pattern.quads)]
        place = pattern.slack
        count = len(sheet.at)
        self.back = np.zeros(count, bool)
        self.front = np.zeros(count, bool)
        self.left = np.zeros(count, bool)
        self.across = np.full(count, 9.0)
        self.high = np.zeros(count)
        faces = normals_of(place, pattern.quads)[pattern.quads].mean(axis=1)

        for island in np.unique(owner):
            rows = np.flatnonzero(owner == island)
            here = mine == island
            middle = place[pattern.quads[rows]].mean(axis=(0, 1))

            if middle[2] > 0.9:
                continue

            corners = pattern.quads[rows]
            far = abs(place[corners][..., 0]) * 8 + abs(place[corners][..., 2] - 0.90)
            far += np.where(pattern.parts[corners] == "hips", 0, 9)
            row, k = np.unravel_index(far.argmin(), far.shape)
            start, high = flat[rows[row], k], place[corners[row, k], 2]
            inwards = np.sign(flat[rows][..., 0].mean() - start[0])
            self.across[here] = (sheet.at[here, 0] - start[0]) * metres * inwards
            self.high[here] = high + (sheet.at[here, 1] - start[1]) * metres
            behind = faces[rows, 1].mean() > 0
            self.back[here], self.front[here] = behind, not behind
            self.left[here] = middle[0] > 0


def pocket_shape(across, high):
    """How far inside the patch pocket: a square top and a pointed bottom."""
    sides = 0.067 - abs(across - 0.112)
    bottom = (high - 0.768 - abs(across - 0.112) * 0.24) * 0.97
    return np.minimum(np.minimum(sides, 0.908 - high), bottom)


def paint_jeans(sheet, garment, metres, place, normal, ridge, open_):
    pattern = garment.pattern
    numbers = {k: sheet.corners(v[pattern.quads]) for k, v in pattern.numbers.items()}
    at = Pieces(sheet, garment, metres, normal)
    seams = Seams(sheet, garment, metres)
    hips = place[:, 2] > 0.79
    leg = ~hips & (place[:, 2] < 0.78)
    height, threads = np.zeros(len(place)), np.zeros(len(place))
    edges = np.zeros(len(place))

    def sewn(distance, along, lines, raised, where=1.0):
        """A piece that lies on top where the distance is above zero."""
        nonlocal height, threads, edges
        height = height + raised * step(distance) * where
        edges = np.maximum(edges, np.exp(-((distance - 0.0008) / 0.0013) ** 2) * where)

        for line in lines:
            threads = np.maximum(threads, stitched(distance, along, line) * where)

    felled = at.back
    height += 0.0007 * felled * smoothstep(0.0112, 0.0098, seams.away)
    height -= 0.0008 * np.exp(-(seams.away / 0.0009) ** 2)
    edges = np.maximum(edges, felled * np.exp(-((seams.away - 0.0095) / 0.0014) ** 2))
    edges = np.maximum(edges, 0.8 * np.exp(-((seams.away - 0.0012) / 0.0012) ** 2))

    for line in (0.0022, 0.0080):
        threads = np.maximum(threads, felled * stitched(seams.away, seams.along, line))

    along = seams.along * 2 * np.pi
    rope = np.sin(along / 0.0125 + 2.2 * np.sin(along / 0.047)) * np.exp(-seams.away / 0.006)
    height += 0.00042 * rope

    pocket = np.where(at.back, pocket_shape(at.across, at.high), -1)
    sewn(pocket, at.across + at.high, (0.0025, 0.0085), 0.0010)
    top = np.exp(-((0.908 - at.high - 0.013) / 0.0006) ** 2) * (pocket > 0)
    threads = np.maximum(threads, top * step(np.sin(at.across * 2 * np.pi / 0.0032), 0.8))

    yoke = at.high - 0.925 + at.across * 0.12
    sewn(np.where(at.back, yoke, -1), at.across, (0.0022, 0.0080), 0.0007)

    curve = (np.hypot((at.across - 0.245) / 0.115, (at.high - 0.950) / 0.098) - 1) * 0.10
    curve = np.where(at.front & hips, curve, 1)
    sewn(curve, at.across - at.high, (0.0025, 0.0085), 0.0012)

    fly = np.where(at.front & at.left, np.minimum(0.036 - at.across, at.high - 0.838), -1)
    corner = np.hypot(np.maximum(at.across - 0.016, 0), np.maximum(0.858 - at.high, 0))
    fly = np.minimum(fly, np.where(at.front & at.left, 0.020 - corner * 1.0, -1) + 0.004)
    threads = np.maximum(threads, stitched(fly, at.across + at.high, 0.001))
    threads = np.maximum(threads, stitched(fly, at.across + at.high, 0.0065))

    hem = numbers["edge"]
    hemmed = leg & (hem < 0.08)
    threads = np.maximum(threads, hemmed * stitched(hem, sheet.at[:, 0] * metres, 0.013))
    height += 0.0008 * hemmed * smoothstep(0.0155, 0.0142, hem)
    edges = np.maximum(edges, hemmed * np.exp(-(hem / 0.0022) ** 2))
    height += 0.0004 * hemmed * np.exp(-((hem - 0.007) / 0.006) ** 2) * np.sin(
        sheet.at[:, 0] * metres * 2 * np.pi / 0.014 + hem * 380)

    band = numbers["rib"] > 0.5
    threads = np.maximum(threads, band * stitched(seams.away, seams.along, 0.0025))
    height += 0.0007 * threads

    facing = np.clip(-normal[:, 1], 0, 1) ** 1.5
    behind = np.clip(normal[:, 1], 0, 1) ** 1.5
    blotches = 0.75 + 0.22 * sheet.noise(metres, 0.05, 1.8, 11)
    wear = 0.62 * facing * np.exp(-((place[:, 2] - 0.64) / 0.13) ** 2)
    wear += 0.52 * facing * np.exp(-((place[:, 2] - 0.465) / 0.065) ** 2)
    wear += 0.45 * behind * np.exp(-((place[:, 2] - 0.80) / 0.075) ** 2)
    wear += 0.20 * behind * np.exp(-((place[:, 2] - 0.43) / 0.07) ** 2)
    wear = wear * blotches * 0.66 + 0.05
    wear += 0.20 * np.clip(ridge / 0.005, -0.8, 1.2)
    wear += 0.33 * edges * (0.65 + 0.4 * rope) + 0.16 * rope * smoothstep(0.014, 0, seams.away)
    wear += 0.022 * sheet.noise(metres, 0.0018, 6, 12) + 0.016 * sheet.noise(
        metres, 0.0045, 9, 13) + 0.030 * sheet.noise(metres, 0.0012, 1, 14)
    colour = mix(INDIGO, FADED, np.clip(wear, 0, 0.95))
    colour *= (0.70 + 0.30 * open_)[:, None]
    colour *= (1 - 0.22 * np.exp(-(seams.away / 0.0010) ** 2))[:, None]
    colour = mix(colour, THREAD * (0.9 + 0.1 * rope[:, None]), np.clip(threads, 0, 1) * 0.9)
    return colour, height, 0.86 - 0.14 * threads


PAINTERS = {"Jumper": paint_jumper, "Jeans": paint_jeans}


def paint_cloth(garment, thing, places, fine, fine_flat, metres, folder):
    """The maps of a draped garment as files. `places` are the draped points of the
    pattern `fine`, whose folds the garment's own mesh is too coarse for."""
    name = garment.pattern.name
    outside = len(garment.pattern.quads)
    sheet = Sheet(garment.flat[:outside], SIZE)
    dense = Sheet(fine_flat, SIZE)
    both = dense.used & sheet.used
    normals = normals_of(places, fine.quads)

    def from_fine(values):
        picture = np.zeros((SIZE, SIZE, values.shape[1]), np.float32)
        picture[dense.used] = dense.corners(values[fine.quads])
        missing = sheet.used & ~both

        if missing.any():
            picture = dense.image(picture[dense.used], 3)

        return picture[sheet.used]

    light = openness(places, normals, fine.quads)
    fold = ridges(places, normals, fine.quads, 40)
    values = from_fine(np.column_stack([normals, light, fold, places]))
    normal, open_, ridge = unit(values[:, :3]), values[:, 3], values[:, 4]
    rest = sheet.corners(garment.pattern.slack[garment.pattern.quads])
    colour, height, rough = PAINTERS[name](
        sheet, garment, metres, values[:, 5:8], normal, ridge, open_)
    relief = bumped(Basis(sheet, thing).measured(normal), sheet.slopes(height, metres))
    finish = np.column_stack([0.25 + 0.75 * open_, rough, np.zeros(len(rough))])
    key = name.lower()
    maps = {f"{key}_colour": encoded(f"{key}_colour", sheet.image(as_srgb(colour)),
                                     folder, 86),
            f"{key}_normal": encoded(f"{key}_normal", sheet.image(relief), folder, 88),
            f"{key}_finish": encoded(f"{key}_finish", small(
                sheet.image(finish), FINISH_SIZE), folder, 82)}
    weave, tile, _ = DETAILS[name]
    maps[weave] = encoded(weave, TILES[weave](), folder, 88)
    maps[f"{key}_tiling"] = metres / tile
    return maps


# ---- shoes -------------------------------------------------------------------

LEATHER = np.array((0.640, 0.610, 0.545))
RUBBER = np.array((0.700, 0.675, 0.610))
TREAD = np.array((0.440, 0.400, 0.330))
LINING = np.array((0.400, 0.330, 0.250))
PATCH = np.array((0.060, 0.105, 0.110))
LACE = np.array((0.740, 0.715, 0.660))


def paint_shoes(garment, thing, figure, metres, folder):
    pattern = garment.pattern
    sheet = Sheet(garment.flat, SHOE_SIZE)
    place = sheet.corners(pattern.points[pattern.quads])
    light = openness(pattern.points, normals_of(pattern.points, pattern.quads),
                     pattern.quads)
    open_ = sheet.corners(light[pattern.quads])
    names = ("under", "wall", "welt", "upper", "lining")
    order = {n: i for i, n in enumerate(names)}
    rank = np.array([order[p] for p in pattern.parts])[pattern.quads].max(axis=1)
    kind = rank[sheet.quad]
    upper, wall, lining, under = (kind == order[n] for n in ("upper", "wall", "lining",
                                                            "under"))
    ball, ankle = figure.joints["ball_l"], figure.joints["foot_l"]
    x, y, z = place.T
    middle = np.interp(y, (ball[1], ankle[1]), (ball[0], ankle[0]))
    side = abs(x - middle)
    ahead = y - (ball[1] + 0.018)
    height = np.zeros(len(x))

    half = 0.0125 + 0.055 * np.clip(ahead, 0, 0.1)
    throat = np.where(upper & (y < ankle[1] - 0.012) & (z > 0.03),
                      np.minimum(half - side, ahead), -1)
    stay = np.where(upper, np.minimum(half + 0.021 - side, ahead + 0.016), -1)
    stay = np.where(y < ankle[1] - 0.005, stay, -1)
    heel = np.where(upper, np.minimum(y - ankle[1] - 0.016, z - 0.030), -1)
    height -= 0.0014 * step(throat)
    height += 0.0007 * step(stay) * (1 - step(throat)) + 0.0006 * step(heel)
    along = y + z
    threads = np.zeros(len(x))

    for shape, lines in ((stay, (0.0020, 0.0042)), (heel, (0.0020,)), (-throat, (0.0022,))):
        for line in lines:
            sewn = stitched(shape, along, line, 0.0026, 0.0009) * upper
            sewn *= (throat < 0)
            threads = np.maximum(threads, sewn)

    eyelets = np.zeros(len(x))

    for centre in np.linspace(ball[1] + 0.030, ankle[1] - 0.064, 5):
        away = np.hypot(y - centre, side - half - 0.0060)
        eyelets = np.maximum(eyelets, smoothstep(0.0022, 0.0015, away) * (stay > 0))

    creases = np.exp(-((y - ball[1] - 0.006) / 0.014) ** 2) * upper * (throat < 0)
    height += 0.00035 * creases * np.sin((y + side * 0.35) * 2 * np.pi / 0.0065
                                         + sheet.noise(metres, 0.02, 1, 21))
    height += 0.0004 * threads - 0.0012 * eyelets
    height += 0.00005 * sheet.noise(metres, 0.0014, 1, 22) * upper
    groove = np.exp(-((z - 0.0045) / 0.0007) ** 2) * wall
    ribs = step(np.sin(y * 2 * np.pi / 0.005), 0.6) * under
    height += -0.0007 * groove + 0.0012 * ribs
    height += 0.00025 * np.sin(z * 2 * np.pi / 0.0021) * wall * (z < 0.002)

    colour = np.broadcast_to(LEATHER, place.shape).copy()
    colour[wall | (kind == order["welt"])] = RUBBER
    colour[under], colour[lining] = TREAD, LINING
    colour = mix(colour, PATCH, step(heel))
    colour *= (1 + 0.03 * sheet.noise(metres, 0.02, 1, 23))[:, None]
    dirt = wall * (0.22 * smoothstep(0.0, -0.019, z) + 0.05 * sheet.noise(
        metres, 0.006, 1, 24)) + 0.10 * creases + 0.3 * groove
    colour = mix(colour, np.array((0.20, 0.165, 0.12)), np.clip(dirt, 0, 1))
    colour = mix(colour, LACE, threads * 0.7)
    colour *= (1 - 0.75 * eyelets)[:, None]
    colour *= (0.55 + 0.45 * open_)[:, None]
    rough = np.where(upper, 0.57, np.where(wall, 0.6, 0.85)) + 0.2 * step(throat)
    relief = bumped(np.broadcast_to((0.0, 0.0, 1.0), place.shape).copy(),
                    sheet.slopes(height, metres))
    finish = np.column_stack([0.3 + 0.7 * open_, rough, np.zeros(len(x))])
    pictures = {"colour": sheet.image(as_srgb(colour)), "normal": sheet.image(relief),
                "finish": sheet.image(finish)}
    corner = int(LACE_CORNER * SHOE_SIZE) + 1

    for key, value in (("colour", as_srgb(LACE)), ("normal", (0.5, 0.5, 1)),
                       ("finish", (0.8, 0.9, 0))):
        pictures[key][:corner, :corner] = value

    return {f"shoes_{key}": encoded(f"shoes_{key}", picture, folder, 88)
            for key, picture in pictures.items()}


# ---- weaves ------------------------------------------------------------------


def relief_of(height, metres):
    pixel = metres / TILE_SIZE
    across = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * pixel)
    up = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2 * pixel)
    return unit(np.stack([-across, -up, np.ones_like(up)], axis=2)) * 0.5 + 0.5


def wrapped_noise(random, radius):
    noise = blurred(random.normal(size=(TILE_SIZE, TILE_SIZE)), radius)
    return noise / noise.std()


def knit():
    """Plain stitches: columns of Vs, each tucked into the one below it."""
    random = np.random.default_rng(SEED + 1)
    y, x = np.mgrid[0:TILE_SIZE, 0:TILE_SIZE] / TILE_SIZE
    x = x * WALES + 0.045 * wrapped_noise(random, 9)
    y = y * COURSES + 0.055 * wrapped_noise(random, 9)
    wide = KNIT_TILE / WALES
    column = x - np.floor(x) - 0.5
    height = np.zeros(x.shape)

    for side in (-1, 1):
        for shift in (-1, 0, 1):
            t = y - np.floor(y) + shift
            s = (t + 0.25) / 1.5
            inside = (s > 0) & (s < 1)
            middle = side * (0.06 + 0.37 * np.clip(s, 0, 1) ** 0.85)
            slant = 0.80
            away = abs(column - middle) * wide * slant / 0.00088
            yarn = np.sqrt(np.clip(1 - away ** 2, 0, 1)) * 0.00075
            twist = 0.00006 * np.cos((s * 3.2 + side * (column - middle) * 3.5) * 2 * np.pi)
            lift = np.sin(np.pi * np.clip(s, 0, 1)) ** 0.5 * 0.00045 - 0.00018 * shift
            height = np.maximum(height, np.where(inside & (away < 1), yarn + twist + lift, 0))

    height += 0.000018 * wrapped_noise(random, 1.2)
    return relief_of(blurred(height, 1.3) * 0.75, KNIT_TILE)


def denim():
    """Right-hand twill: each thread lies over three and under one."""
    random = np.random.default_rng(SEED + 2)
    y, x = np.mgrid[0:TILE_SIZE, 0:TILE_SIZE] / TILE_SIZE * THREADS
    x = x + 0.10 * wrapped_noise(random, 14)
    y = y + 0.10 * wrapped_noise(random, 14)
    i = np.floor(x).astype(int) % THREADS
    thick = random.uniform(0.75, 1.15, THREADS)[i]
    u, v = x - np.floor(x) - 0.5, y - np.floor(y) - 0.5
    phase = (y + i) % 4
    over = smoothstep(0.0, 0.7, phase) * smoothstep(4.0, 3.3, phase)
    warp = np.sqrt(np.clip(1 - (u / 0.52) ** 2, 0, 1)) * thick * over
    weft = np.sqrt(np.clip(1 - (v / 0.50) ** 2, 0, 1)) * 0.55 * (1 - over)
    height = (warp + weft) * 0.00016 + 0.000012 * wrapped_noise(random, 1.5)
    return relief_of(blurred(height, 1.2), DENIM_TILE)


TILES = {"knit": knit, "denim": denim}


# ---- the file ----------------------------------------------------------------


def finish_clothes(path, maps):
    """Puts the maps and everything Blender cannot write on the clothes."""
    file = Glb(path)
    textures = {name: file.texture(f"clothes_{name}", data)
                for name, data in maps.items() if isinstance(data, bytes)}
    surfaces = {m["name"]: m for m in file.document["materials"]}

    for name in ("Jumper", "Jeans", "Shoes"):
        material, key = surfaces[name], name.lower()
        finish = {"index": textures[f"{key}_finish"]}
        material["pbrMetallicRoughness"] = {
            "baseColorTexture": {"index": textures[f"{key}_colour"]},
            "metallicRoughnessTexture": finish, "metallicFactor": 0}
        material["normalTexture"] = {"index": textures[f"{key}_normal"]}
        material["occlusionTexture"] = finish

        if name not in DETAILS:
            continue

        weave, _, strength = DETAILS[name]
        file.extend(material, DETAIL, {
            "detailNormalTexture": {"index": textures[weave], "texCoord": 0},
            "detailTiling": maps[f"{key}_tiling"], "detailStrength": strength})
        colour, rough = SHEEN[name]
        file.extend(material, "KHR_materials_sheen", {
            "sheenColorFactor": colour, "sheenRoughnessFactor": rough})

    file.write()
