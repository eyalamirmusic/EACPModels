"""The jungle of the Sunken Temple demo (CC0): everything that grows in and
round the stone that SunkenTemple.py builds.

SunkenTemple.py calls it once its stone stands:

    add_plants(types.SimpleNamespace(**globals()), m, seed=1, quality=1.0)

The namespace lends this module the main script's layout, texture fields and
material maker, so that nothing is written twice. quality scales how many
leaves and trees there are, about in proportion to the triangles.

Materials. Foliage: every leaf, cut out of one atlas painted here, alpha
masked and double sided, tinted by COLOR_0. Bark: trunks, roots and stems.
PlantGlow: the glowing parts of the mushrooms and the night flowers, for the
app to brighten after dark.

Wind. TEXCOORD_1 of every plant's mesh is (sway, phase), both 0 to 1: sway is
how far a vertex may move, as a share of WIND_REACH metres, and 0 where it is
rooted; phase is where in the wind's cycle it moves, the same over one leaf.
Instances of one mesh should add a phase from their own position.

Nodes. The pool's plants are nodes of their own, their origins on the water,
for the app to bob: LilyPad_NN and LotusFlower_NN. The rest: Ivy and
StranglerFig, one mesh each, and VineA_NN, FernB_NN, TreeBroad_NN and so on,
sharing one mesh a kind.

Surfaces are found by casting rays at the stone, and what must stay readable
(the glyphs, the gold, the reliefs and the guardian) is kept clear.

Export. The atlas is a cutout: its mips keep the share of each region its
mask covers, and its colour runs on under the mask, so that neither thins out
nor turns dark with distance. encode_cutout_levels builds that chain and
finish_export adds KHR_materials_diffuse_transmission.
"""

import math
import random
from dataclasses import dataclass, field

import bpy
import numpy as np
from mathutils import Matrix, Vector, noise
from mathutils.bvhtree import BVHTree

TAU = 2.0 * math.pi
UP = Vector((0.0, 0.0, 1.0))
WHITE = (1.0, 1.0, 1.0)

WIND_REACH = 0.3
WIND_LAYER = "Wind"
CUTOUT = "cutout"
CUTOFF = 0.5
DIFFUSE_TRANSMISSION = "KHR_materials_diffuse_transmission"
TRANSMISSION = (0.34, (0.86, 1.0, 0.46))
GLOW_STRENGTH = 0.06

# Where the demo's camera flies (Apps/SunkenTemple/Flight.cpp's keys): nothing
# grows in its way.
FLIGHT = (
    (0.35, -18, 2), (0.2, -13.4, 1.9), (0, -7.6, 1.5), (-0.3, -4.5, 0.92),
    (-0.4, -3.2, 0.3), (-0.4, -2.2, 0), (-0.2, -0.8, -0.65), (0.3, 1, -1.15),
    (0, 2.2, -1.1), (-1.3, 1.7, -0.5), (-2.6, 1.4, 0.1), (-4.5, 1.6, 0.85),
    (-9.9, 1.3, 1.75), (-10.5, -3.9, 1.8), (-9.2, -7.3, 2), (-6.8, -8.5, 3),
    (-2.8, -4.6, 3.4), (1.4, -5.6, 3.8), (1.8, -5.6, 2.5), (3.9, -3.4, 1.9),
    (-0.5, -2.2, 1.9), (-1.5, -1, 1.4), (-1.2, -3, 2.3), (-0.8, -6, 2.6),
    (0.3, -13.6, 2))

# How far the demo's dawn sun, at 16 degrees over the gateway's east side,
# stands off along x and y for each metre up.
DAWN_SUN = (2.82, -2.05)

MATERIALS = {"Foliage", "Bark", "PlantGlow"}
ATLAS = 2048
ATLAS_NORMAL = 1024
ATLAS_ORM = 256
CELL = 256

# Region -> its corner and size in the atlas, in CELLs, v upwards. A leaf's
# base is at the bottom, a hanging strand's at the top.
REGIONS = {
    "fern": (0, 0, 2, 4), "palm": (2, 0, 2, 4), "canopy": (4, 0, 2, 2),
    "willowy": (6, 0, 2, 2), "fine": (4, 2, 2, 2), "sprig": (6, 2, 2, 2),
    "heart": (0, 4, 2, 2), "pad": (2, 4, 2, 2), "banana": (4, 4, 2, 4),
    "ivy0": (6, 4, 1, 1), "ivy1": (7, 4, 1, 1), "ivy2": (6, 5, 1, 1),
    "ivy3": (7, 5, 1, 1), "strand0": (0, 6, 1, 2), "strand1": (1, 6, 1, 2),
    "petal": (2, 6, 1, 2), "lance": (3, 6, 1, 2), "grass": (6, 6, 2, 2),
}
IVY = ("ivy0", "ivy1", "ivy2", "ivy3")


def lerp(a, b, share):
    return a + (b - a) * share


def clamp(value: float, low: float = 0.0, high: float = 1.0) -> float:
    return max(low, min(high, value))


# --- The leaf atlas ---------------------------------------------------------


def ovate(blunt: float = 0.55, sharp: float = 0.9):
    """A leaf's half width along it, 0 to 1: a low exponent makes an end
    round, a high one pointed."""
    peak = blunt / (blunt + sharp)
    top = peak ** blunt * (1.0 - peak) ** sharp
    return lambda s: s ** blunt * (1.0 - s) ** sharp / top


def toothed(outline, count: int, depth: float):
    return lambda s: outline(s) * (1.0 - depth
                                   + depth * np.sqrt(np.abs(np.sin(math.pi * count * s))))


ONE_LOBE = ((0.0, 1.0, 1.0),)
IVY_LOBES = ((0.0, 1.0, 1.0), (0.85, 0.74, 0.8), (-0.85, 0.74, 0.8),
             (1.85, 0.46, 0.7), (-1.85, 0.46, 0.7))


@dataclass
class LeafStyle:
    """lobes: (turn, length, width) of each, as shares of the leaf's. notch:
    how far up from its base the leaf is cleft."""

    outline: object = field(default_factory=ovate)
    lobes: tuple = ONE_LOBE
    veins: float = 8.0
    slant: float = 0.5
    vein_light: float = 0.55
    rough: float = 0.45
    edge: tuple = (0.75, 0.85, 0.5)
    pillow: float = 0.004
    notch: float = 0.0


class Atlas:
    """Leaves painted over one another, as arrays over the whole atlas; rows
    run up. shade is how much light reaches a texel past the leaves above."""

    def __init__(self, t):
        self.tile = tile = t.Tile("Foliage", ATLAS)
        self.smooth = t.smooth
        self.colour = np.zeros((ATLAS, ATLAS, 3), np.float32)
        self.alpha = np.zeros((ATLAS, ATLAS), np.float32)
        self.height = np.zeros((ATLAS, ATLAS), np.float32)
        self.rough = np.full((ATLAS, ATLAS), 0.6, np.float32)
        self.shade = np.ones((ATLAS, ATLAS), np.float32)
        self.lean = np.zeros((ATLAS, ATLAS, 2), np.float32)
        self.mottle = tile.noise(22, "mottle", 5, 0.6)
        self.grain = tile.noise(130, "grain", 3, 0.7)

    def window(self, region: str, points, reach: float):
        x, y, w, h = (CELL * k for k in REGIONS[region])
        xs, ys = [p[0] for p in points], [p[1] for p in points]
        x0 = int(clamp(min(xs) - reach, 3, w - 4))
        x1 = int(clamp(max(xs) + reach, x0 + 1, w - 3))
        y0 = int(clamp(min(ys) - reach, 3, h - 4))
        y1 = int(clamp(max(ys) + reach, y0 + 1, h - 3))
        index = (slice(y + y0, y + y1), slice(x + x0, x + x1))
        px, py = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        return index, px, py

    def lay(self, index, edge, colour, height, rough, lean, cast: float):
        """Everything inside edge (pixels within the outline), over what is
        there, which it shades for cast pixels round it."""
        cover = np.clip(edge / 1.6 + 0.5, 0.0, 1.0).astype(np.float32)
        if cast > 0.0:
            below = np.clip(1.0 + edge / cast, 0.0, 1.0) ** 2
            self.shade[index] *= 1.0 - 0.5 * below * (1.0 - cover)
        wide = cover[..., None]
        self.colour[index] = lerp(self.colour[index], colour, wide)
        self.lean[index] = lerp(self.lean[index], np.asarray(lean, np.float32), wide)
        self.height[index] = lerp(self.height[index], height, cover)
        self.rough[index] = lerp(self.rough[index], rough, cover)
        self.shade[index] = lerp(self.shade[index], 1.0, cover)
        self.alpha[index] = np.maximum(self.alpha[index], cover)

    def leaf(self, region: str, base, length: float, turn: float, half: float,
             colour, style: LeafStyle = LeafStyle(), bend: float = 0.0,
             lean=(0.0, 0.0), cast: float = 9.0, tears=()):
        """turn: from straight up, clockwise. bend: how far the midrib bows
        aside, a share of the length. tears: (along, side) slits."""
        tips = [base]
        for angle, reach, _ in style.lobes:
            a = turn + angle
            tips.append((base[0] + math.sin(a) * length * reach,
                         base[1] + math.cos(a) * length * reach))
        index, px, py = self.window(region, tips, half + abs(bend) * length + cast + 3)
        edge = np.full(px.shape, -1e3)
        along, across = np.zeros(px.shape), np.zeros(px.shape)

        for angle, reach, width in style.lobes:
            a, size, wide = turn + angle, length * reach, half * width
            dx, dy = px - base[0], py - base[1]
            s = (dx * math.sin(a) + dy * math.cos(a)) / size
            c = dx * math.cos(a) - dy * math.sin(a)
            inside = np.clip(s, 0.0, 1.0)
            c = c - bend * size * 4.0 * inside * (1.0 - inside)
            reach_here = wide * style.outline(inside)
            off_end = np.maximum(-s, s - 1.0) * size
            e = np.where(off_end > 0.0, -np.hypot(off_end, c), reach_here - np.abs(c))
            for at, side in tears:
                open_by = 5.0 * np.clip(np.abs(c) / wide - 0.25, 0.0, 1.0)
                slit = np.abs(s - at - 0.10 * np.abs(c) / wide) * size
                e = np.where((c * side > 0.0) & (slit < open_by), -2.0, e)
            if style.notch:
                e = np.where(s < style.notch,
                             np.minimum(e, np.abs(c) - 0.7 * (style.notch - s) * size), e)
            nearer = e > edge
            edge = np.where(nearer, e, edge)
            along = np.where(nearer, s, along)
            across = np.where(nearer, c / np.maximum(reach_here, 1.0), across)

        q = np.clip(np.abs(across), 0.0, 1.0)
        ribs = np.abs(np.mod(along * style.veins - q * style.slant * 2.0, 1.0) - 0.5) * 2
        vein = self.smooth(ribs, 0.80, 1.0) * (1.0 - 0.6 * q)
        middle = np.exp(-(q * half / max(0.045 * half, 1.1)) ** 2)
        light = np.maximum(vein * 0.55, middle)

        mottle, grain = self.mottle[index], self.grain[index]
        tone = 1.0 + 0.10 * mottle + 0.03 * grain + style.vein_light * light
        tone = tone * (0.82 + 0.30 * along)
        painted = np.asarray(colour, np.float32) * tone[..., None]
        rim = self.smooth(q + 0.1 * mottle, 0.75, 1.05)
        painted = painted * (1.0 + rim[..., None] * (np.asarray(style.edge) - 1.0))
        height = style.pillow * ((1.0 - ribs ** 3) * 0.6 * (1.0 - middle)
                                 + 0.5 * (1.0 - q ** 2) - 0.9 * middle)
        self.lay(index, edge, painted, height,
                 style.rough + 0.05 * mottle + 0.12 * rim, lean, cast)

    def stem(self, region: str, points, width: float, colour) -> None:
        index, px, py = self.window(region, points, width + 8)
        far = np.full(px.shape, 1e3)
        for (ax, ay), (bx, by) in zip(points, points[1:]):
            dx, dy = bx - ax, by - ay
            s = np.clip(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0, 1)
            far = np.minimum(far, np.hypot(px - ax - s * dx, py - ay - s * dy))
        tone = 1.25 - 0.5 * np.clip(far / width, 0, 1)
        self.lay(index, width - far, np.asarray(colour) * tone[..., None],
                 0.004 * (1.0 - np.clip(far / width, 0, 1) ** 2), 0.7, (0, 0), 4.0)

    def run_colour_under_mask(self) -> None:
        """Every uncovered texel takes the average colour of the covered ones
        near it, region by region, widening until all are filled."""
        for x, y, w, h in REGIONS.values():
            index = (slice(y * CELL, (y + h) * CELL), slice(x * CELL, (x + w) * CELL))
            cover = (self.alpha[index] > 0.5).astype(np.float32)
            colour = self.colour[index] * cover[..., None]
            levels = [(colour, cover)]
            while min(levels[-1][1].shape) > 1:
                c, a = levels[-1]
                r, k = a.shape[0] // 2, a.shape[1] // 2
                levels.append((c.reshape(r, 2, k, 2, 3).sum((1, 3)),
                               a.reshape(r, 2, k, 2).sum((1, 3))))
            c, a = levels[-1]
            filled = c.sum((0, 1), keepdims=True) / max(a.sum(), 1e-6)
            filled = np.broadcast_to(filled, c.shape)
            for c, a in reversed(levels):
                if filled.shape != c.shape:
                    filled = filled.repeat(2, 0).repeat(2, 1)
                own = np.clip(a, 0.0, 1.0)[..., None]
                filled = lerp(filled, c / np.maximum(a, 1e-6)[..., None], own)
            self.colour[index] = filled


def green(rng, tone: float = 1.0, young: float = 0.0) -> tuple:
    """A leaf's colour in linear light; young leaves are yellower."""
    warm = clamp(rng.gauss(young, 0.16), -0.3, 1.0)
    tone *= rng.uniform(0.82, 1.18)
    return (tone * lerp(0.058, 0.150, max(warm, 0.0)),
            tone * lerp(0.108, 0.180, max(warm, 0.0)),
            tone * lerp(0.036, 0.042, max(warm, 0.0)) * (1.0 - 1.2 * min(warm, 0.0)))


STEM_GREEN = (0.075, 0.095, 0.03)
STEM_BROWN = (0.085, 0.058, 0.032)


def paint_fronds(a: Atlas, rng) -> None:
    pinna = LeafStyle(toothed(ovate(0.35, 0.75), 9, 0.5), veins=18, vein_light=0.35,
                      pillow=0.003)
    count = 27
    for k in range(count):
        s = (k + 0.5) / count
        y = 60 + 900 * s
        long = 236 * math.sin(math.pi * lerp(0.17, 0.985, s)) ** 0.75
        for side in (-1, 1):
            a.leaf("fern", (256 + 3 * side, y + rng.uniform(-3, 3)), long,
                   side * lerp(1.42, 0.75, s ** 2), lerp(21, 13, s),
                   green(rng, 1.0, 0.25 + 0.45 * s), pinna, -side * 0.05,
                   (0.12 * side, rng.uniform(-0.2, 0.2)), 7)
    a.leaf("fern", (256, 930), 80, 0.0, 9, green(rng, 1.0, 0.7), pinna, cast=0)
    a.stem("fern", [(256, 4), (256, 960)], 4, (0.10, 0.085, 0.03))

    blade = LeafStyle(ovate(0.3, 0.6), veins=1, vein_light=0.35, rough=0.38)
    count = 38
    for k in range(count):
        s = (k + 0.5) / count
        long = 245 * math.sin(math.pi * lerp(0.2, 0.96, s)) ** 0.6
        for side in (-1, 1):
            a.leaf("palm", (256, 90 + 850 * s + rng.uniform(-4, 4)), long,
                   side * (lerp(1.25, 0.4, s) + rng.uniform(-0.07, 0.07)), 11,
                   green(rng, 0.95, 0.15), blade, -side * 0.06,
                   (0.2 * side, rng.uniform(-0.25, 0.25)), 6)
    a.stem("palm", [(256, 4), (256, 960)], 6, (0.12, 0.12, 0.04))


def paint_cluster(a: Atlas, rng, region: str, count: int, long: float, half: float,
                  style: LeafStyle, droop: float, tone: float) -> None:
    """A bough's end seen from outside: leaves round a middle, the outer and
    darker ones first."""
    # Leaves sit along twigs, so that the outline is ragged and gaps show
    # between them.
    twigs = [(TAU * (k + rng.uniform(-0.35, 0.35)) / 11, rng.uniform(0.62, 1.0))
             for k in range(11)]
    places = []
    for k in range(count):
        angle, reach = twigs[k % len(twigs)]
        r = reach * rng.random() ** 0.6
        places.append((r, angle + rng.gauss(0.0, 0.05 + 0.10 * (1.0 - r))))
    places.sort(reverse=True)

    for angle, reach in twigs:
        a.stem(region, [(256, 256), (256 + 190 * reach * math.sin(angle),
                                     256 + 190 * reach * math.cos(angle))], 3, STEM_BROWN)
    for r, angle in places:
        size = long * rng.uniform(0.75, 1.2)
        # The hexagon round the cluster has to stay inside the region.
        room = 226 - 0.55 * size
        x, y = 256 + room * r * math.sin(angle), 256 + room * r * math.cos(angle)
        dx = math.sin(angle) * (0.3 + r) + rng.uniform(-0.5, 0.5)
        dy = math.cos(angle) * (0.3 + r) - droop + rng.uniform(-0.5, 0.5)
        turn = math.atan2(dx, dy)
        base = (x - 0.45 * size * math.sin(turn), y - 0.45 * size * math.cos(turn))
        front = 1.0 - r
        a.leaf(region, base, size, turn, half * size / long,
               green(rng, tone * lerp(0.95, 1.6, front), 0.10 + 0.3 * rng.random()),
               style, rng.uniform(-0.08, 0.08),
               (0.5 * math.sin(angle) * r + rng.uniform(-0.3, 0.3),
                0.5 * math.cos(angle) * r + rng.uniform(-0.3, 0.3)), 11)


def paint_ivy(a: Atlas, rng) -> None:
    style = LeafStyle(ovate(0.62, 0.72), IVY_LOBES, 4, 0.4, 0.8, 0.42)
    for k, region in enumerate(IVY):
        a.leaf(region, (128, 92), 152, rng.uniform(-0.08, 0.08), 44 + 5 * (k % 3),
               green(rng, (0.72, 0.9, 1.05, 0.95)[k], (0.0, 0.1, 0.3, 0.55)[k]), style,
               rng.uniform(-0.05, 0.05), cast=0)

    path = [(256 + 34 * math.sin(0.021 * y + 0.5), y) for y in range(500, 40, -24)]
    a.stem("sprig", path, 4, STEM_BROWN)
    places = []
    for k in range(30):
        x, y = path[int(rng.random() * (len(path) - 1))]
        side = 1 if k % 2 else -1
        places.append((x + side * rng.uniform(15, 150) * math.sin(math.pi * y / 520),
                       y + rng.uniform(-10, 25), side))
    for k, (x, y, side) in enumerate(places):
        size = rng.uniform(72, 112)
        y = clamp(y, size + 12, 470)
        a.leaf("sprig", (x, y), size, math.pi - side * rng.uniform(-0.25, 0.8), 0.31 * size,
               green(rng, lerp(0.62, 1.1, k / 30), 0.12 + 0.3 * rng.random()), style,
               rng.uniform(-0.06, 0.06),
               (rng.uniform(-0.35, 0.35), rng.uniform(-0.45, 0.15)), 13)


def paint_strands(a: Atlas, rng) -> None:
    """Hanging stems: the ends meet when one is hung below another."""
    small = LeafStyle(ovate(0.5, 0.85), veins=5, rough=0.42)
    for region, count, size in (("strand0", 26, 78), ("strand1", 17, 96)):
        a.stem(region, [(128 + 9 * math.sin(TAU * y / 512), y)
                        for y in range(3, 510, 12)], 3.2, STEM_GREEN)
        for k in range(count):
            side = 1 if k % 2 else -1
            y = lerp(500, 60, k / (count - 1)) + rng.uniform(-6, 6)
            long = size * rng.uniform(0.75, 1.1)
            a.leaf(region, (128 + 9 * math.sin(TAU * y / 512), max(y, long + 8)), long,
                   math.pi - side * rng.uniform(0.25, 1.05), 0.27 * long,
                   green(rng, 0.95, 0.2 + 0.3 * rng.random()), small,
                   side * rng.uniform(0.0, 0.1), (0.3 * side, rng.uniform(-0.3, 0.1)), 8)


def paint_broad_leaves(a: Atlas, rng) -> None:
    heart = LeafStyle(ovate(0.36, 0.95), veins=7.5, slant=0.75, vein_light=0.85,
                      rough=0.34, pillow=0.012, notch=0.2)
    a.leaf("heart", (256, 12), 490, 0.0, 205, (0.058, 0.150, 0.036), heart, cast=0)
    banana = LeafStyle(ovate(0.22, 0.4), veins=46, slant=0.8, vein_light=0.5, rough=0.36,
                       edge=(1.25, 0.95, 0.6), pillow=0.004)
    tears = [(rng.uniform(0.16, 0.9), rng.choice((-1, 1))) for _ in range(15)]
    a.leaf("banana", (256, 8), 1006, 0.0, 236, (0.092, 0.190, 0.040), banana, cast=0,
           tears=tears)
    a.stem("banana", [(256, 4), (256, 930)], 8, (0.17, 0.20, 0.07))
    lance = LeafStyle(ovate(0.45, 0.8), veins=13, slant=1.1, rough=0.36, pillow=0.006)
    a.leaf("lance", (128, 6), 500, 0.0, 108, (0.066, 0.160, 0.042), lance, cast=0)

    blade = LeafStyle(ovate(0.12, 0.75), veins=1, vein_light=0.3)
    for k in range(44):
        x = 256 + rng.gauss(0.0, 62)
        a.leaf("grass", (x, 4), rng.uniform(240, 500), (x - 256) / 230
               + rng.uniform(-0.2, 0.2), rng.uniform(5, 10),
               green(rng, lerp(0.6, 1.0, k / 44), 0.35 * rng.random()), blade,
               rng.uniform(-0.1, 0.1), (rng.uniform(-0.5, 0.5), 0.0), 7)


def paint_water_plants(a: Atlas, rng) -> None:
    index, x, y = a.window("pad", [(0, 0), (512, 512)], 0)
    dx, dy = x - 256, y - 256
    radius, angle = np.hypot(dx, dy) / 244, np.arctan2(dy, dx)
    mottle, grain = a.mottle[index], a.grain[index]
    spread = np.abs(np.mod(angle / TAU * 19 + 0.02 * mottle, 1.0) - 0.5) * 2
    fork = np.abs(np.mod(angle / TAU * 38 + 0.5, 1.0) - 0.5) * 2
    width = 0.10 / np.maximum(radius, 0.12)
    ribs = np.maximum(a.smooth(spread, 1.0 - width, 1.0),
                      a.smooth(fork, 1.0 - 0.7 * width, 1.0) * (radius > 0.55))
    rim = a.smooth(radius + 0.03 * mottle, 0.80, 1.0)
    colour = np.asarray((0.066, 0.165, 0.045)) * (
        1.0 + 0.16 * mottle + 0.08 * grain + 0.55 * ribs * (1 - 0.5 * radius))[..., None]
    colour = lerp(colour, np.asarray((0.17, 0.075, 0.035)), 0.65 * rim[..., None])
    colour = lerp(colour, np.asarray((0.22, 0.20, 0.05)),
                  0.7 * a.smooth(mottle, 1.3, 2.3)[..., None])
    a.lay(index, np.full(x.shape, 5.0), colour, 0.006 * (1 - ribs) * (1 - radius ** 4),
          0.3 + 0.05 * mottle, (0, 0), 0)

    petal = LeafStyle(ovate(0.95, 0.62), veins=1, vein_light=-0.05, rough=0.5,
                      edge=(1.0, 0.8, 0.9), pillow=0.003)
    a.leaf("petal", (128, 6), 500, 0.0, 112, (0.80, 0.52, 0.60), petal, cast=0)
    index, x, y = a.window("petal", [(0, 0), (256, 512)], 0)
    s = y / 512
    lines = 1.0 - 0.10 * a.smooth(np.sin((x - 128) / (0.3 + np.sin(math.pi * np.clip(
        s, 0.05, 0.95))) * 0.22), 0.6, 1.0)
    a.colour[index] = np.stack([0.83 * lines, lerp(0.74, 0.20, a.smooth(s, 0.15, 1.05))
                                * lines, lerp(0.60, 0.40, s) * lines], axis=-1)


def painted_atlas(t, seed) -> Atlas:
    a = Atlas(t)
    rng = random.Random(f"{seed}/atlas")
    paint_fronds(a, rng)
    broad = LeafStyle(ovate(0.55, 0.8), veins=7, rough=0.64)
    paint_cluster(a, rng, "canopy", 400, 47, 11.5, broad, 0.35, 0.95)
    slim = LeafStyle(ovate(0.5, 0.9), veins=9, rough=0.62)
    paint_cluster(a, rng, "willowy", 380, 66, 7, slim, 1.1, 0.9)
    paint_cluster(a, rng, "fine", 560, 34, 9, broad, 0.2, 1.0)
    paint_ivy(a, rng)
    paint_strands(a, rng)
    paint_broad_leaves(a, rng)
    paint_water_plants(a, rng)
    a.run_colour_under_mask()
    return a


# --- Materials --------------------------------------------------------------


def save_cutout(t, name: str, rgba):
    """The atlas as an image with its mask in alpha, recorded for
    encode_cutout_levels as t.bake_image records the others."""
    t.KTX2_SOURCES[name] = (np.ascontiguousarray(rgba[::-1]), CUTOUT)
    size = rgba.shape[0]
    image = bpy.data.images.new(name, size, size, alpha=True)
    stored = np.concatenate([t.srgb_from_linear(rgba[..., :3]), rgba[..., 3:]], axis=2)
    image.pixels.foreach_set(stored.astype(np.float32).ravel())
    path = t.TEXTURE_DIRECTORY / f"{name}.png"
    image.file_format = "PNG"
    image.save(filepath=str(path))
    bpy.data.images.remove(image)
    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.alpha_mode = "CHANNEL_PACKED"
    return loaded


def encode_cutout_levels(t, pixels) -> list:
    """RGBA8 mips of a cutout. Each region's alpha is scaled, level by level,
    so that as much of it passes the cutoff as in the first."""
    def coverage(alpha):
        return float((alpha >= CUTOFF).mean())

    def regions(size):
        for x, y, w, h in REGIONS.values():
            scale = size * CELL // ATLAS
            top = size - (y + h) * scale
            yield (slice(top, top + h * scale), slice(x * scale, (x + w) * scale))

    level = np.asarray(pixels, np.float32)
    wanted = [coverage(level[index][..., 3]) for index in regions(level.shape[0])]
    levels = []

    while True:
        stored = level.copy()
        if 16 <= level.shape[0] < ATLAS:
            for index, share in zip(regions(level.shape[0]), wanted):
                alpha = stored[index][..., 3]
                edge = float(np.quantile(alpha, clamp(1.0 - share)))
                stored[index][..., 3] = np.clip(alpha * CUTOFF / max(edge, 0.05), 0, 1)
        stored[..., :3] = t.srgb_from_linear(stored[..., :3])
        levels.append(np.ascontiguousarray(np.rint(stored * 255.0).astype(np.uint8)))
        if level.shape[0] == 1:
            return levels
        level = t.halved(level, CUTOUT)


def finish_export(document: dict, use_extension) -> None:
    """Light shining through the leaves, which Blender's exporter has no
    socket for; and the plants' places to a tenth of a millimetre, as the
    JSON would spell out every digit of over a thousand."""
    plants = {k for k, mesh in enumerate(document["meshes"])
              if any(document["materials"][p["material"]]["name"] in MATERIALS
                     for p in mesh["primitives"])}
    for node in document["nodes"]:
        if node.get("mesh") in plants:
            for key in ("translation", "rotation", "scale"):
                if key in node:
                    node[key] = [round(value, 5 if key == "rotation" else 4) for value in node[key]]

    for material in document["materials"]:
        if material["name"] != "Foliage":
            continue
        factor, colour = TRANSMISSION
        base = material["pbrMetallicRoughness"]["baseColorTexture"]
        material.setdefault("extensions", {})[DIFFUSE_TRANSMISSION] = {
            "diffuseTransmissionFactor": factor,
            "diffuseTransmissionColorFactor": list(colour),
            "diffuseTransmissionColorTexture": dict(base)}
        use_extension(document, DIFFUSE_TRANSMISSION)


def paint_bark(t):
    """Fibrous grey bark, its grain along v, mossed in the furrows."""
    def paint(tile):
        waver = tile.noise((4, 3), "waver", 4)
        at = tile.warp(0.03, waver, np.zeros_like(waver))
        ridges = tile.noise((16, 3), "ridges", 5, 0.55, at)
        fibre = tile.noise((70, 5), "fibre", 4, 0.7, at)
        rings = tile.noise((3, 26), "rings", 4, 0.6)
        furrow = t.smooth(ridges, 0.1, -1.4)
        height = 0.006 * ridges + 0.0012 * fibre + 0.0015 * rings - 0.006 * furrow
        colour = t.ramp(ridges + 0.35 * fibre + 0.3 * rings,
                        [(-2.0, (0.030, 0.022, 0.014)), (0.0, (0.115, 0.090, 0.062)),
                         (2.0, (0.225, 0.190, 0.140))])
        pale = t.smooth(tile.noise(5, "lichen", 6, 0.6) + 0.3 * fibre, 0.9, 1.5)
        colour = t.blend(colour, (0.27, 0.27, 0.21), 0.6 * pale)
        moss = t.smooth(tile.noise(3, "moss", 6, 0.65) + 0.5 * furrow, 0.4, 1.5)
        colour = t.blend(colour, (0.055, 0.085, 0.020), 0.75 * moss)
        return t.Surface(colour, 0.85 + 0.08 * moss, height)
    return paint


def paint_glow(t):
    """Left half: a mushroom's cap, its middle at the bottom. Right half: a
    flower's petal, its throat at the bottom."""
    def paint(tile):
        u, v = np.mod(tile.u * 2.0, 1.0), tile.v
        cap = tile.u < 0.5
        mottle = np.clip(1.0 + 0.16 * tile.noise(9, "mottle", 4), 0.5, 1.5)
        gills = 0.5 + 0.5 * np.cos(TAU * 16 * u)
        mushroom = t.ramp(v, [(0.0, (0.10, 0.42, 0.40)), (0.6, (0.06, 0.52, 0.46)),
                              (1.0, (0.18, 0.95, 0.75))])
        mushroom = mushroom * (mottle * (0.45 + 0.55 * gills * v))[..., None]
        ribs = np.abs(np.cos(math.pi * 5 * u)) ** 14
        flower = t.ramp(v, [(0.0, (1.0, 0.78, 0.32)), (0.22, (0.75, 0.66, 0.95)),
                            (1.0, (0.36, 0.34, 0.98))])
        flower = flower * (0.62 + 0.5 * ribs)[..., None]
        glow = np.where(cap[..., None], mushroom, flower)
        brown = t.ramp(v, [(0.0, (0.10, 0.055, 0.030)), (0.6, (0.21, 0.135, 0.070)),
                           (1.0, (0.36, 0.28, 0.17))]) * mottle[..., None]
        body = np.where(cap[..., None], brown, (0.72, 0.70, 0.82))
        return t.Surface(body, 0.45, 0.001 * np.where(cap, gills * v, ribs),
                         glow=np.clip(glow, 0.0, 1.0))
    return paint


@dataclass
class PlantMaterials:
    foliage: object
    bark: object
    glow: object


def make_materials(t, m, seed):
    a = painted_atlas(t, seed)
    normal = t.normal_from_height(a.tile, a.height)
    normal[..., :2] += 0.55 * a.lean * (a.alpha[..., None] > 0.5)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    colour = np.clip(a.colour * lerp(0.55, 1.0, a.shade)[..., None], 0.0, 1.0)
    orm = np.stack([0.35 + 0.65 * a.shade, np.clip(a.rough, 0.25, 0.9),
                    np.zeros_like(a.shade)], axis=-1)
    m.sets["Foliage"] = t.TextureSet(
        "Foliage", 0.0,
        save_cutout(t, "Foliage_Albedo",
                    np.concatenate([colour, a.alpha[..., None]], axis=2)),
        t.bake_image("Foliage_Normal", normal, "drowned normal", ATLAS_NORMAL),
        t.bake_image("Foliage_ORM", orm, "data", ATLAS_ORM), deep=False)

    for recipe in (t.Recipe("Bark", paint_bark(t), 1024, 512, 256, 1024, (1.0, 1.0),
                            deep=False, normal_kind="drowned normal"),
                   t.Recipe("PlantGlow", paint_glow(t), 256, 128, 64, 512, (0.2, 0.2),
                            deep=False, normal_kind="drowned normal")):
        m.sets[recipe.name] = t.bake_texture_set(recipe, t.painted(recipe))

    t.TINTED.add("Foliage")
    foliage = m.make("Foliage", (0.06, 0.14, 0.04), 0.5)
    foliage.use_backface_culling = False
    # A fifth of the usual reflectance: a low sun would grey the crowns, and
    # an overcast sky whiten every card seen edge on.
    foliage.node_tree.nodes["Principled BSDF"].inputs[
        "Specular IOR Level"].default_value = 0.1
    nodes, links = foliage.node_tree.nodes, foliage.node_tree.links
    image = next(n for n in nodes if n.type == "TEX_IMAGE"
                 and n.image.name == "Foliage_Albedo")
    # Rounding the alpha is how the exporter is told to write alphaMode MASK.
    cutoff = nodes.new("ShaderNodeMath")
    cutoff.operation = "ROUND"
    links.new(image.outputs["Alpha"], cutoff.inputs[0])
    links.new(cutoff.outputs[0], nodes["Principled BSDF"].inputs["Alpha"])

    glow = m.make("PlantGlow", (0.3, 0.4, 0.4), 0.5, emission=(0.3, 0.9, 0.8),
                  strength=GLOW_STRENGTH)
    glow.use_backface_culling = False
    return a, PlantMaterials(foliage, m.make("Bark", (0.12, 0.09, 0.06), 0.9), glow)


# --- Meshes -----------------------------------------------------------------


class Leaves:
    """Where each leaf lies in the atlas, and how much of its region it
    fills: meshes are cut close to it."""

    def __init__(self, a: Atlas):
        self.reach = {}
        self.polygons = {}
        for name, (x, y, w, h) in REGIONS.items():
            mask = a.alpha[y * CELL:(y + h) * CELL, x * CELL:(x + w) * CELL] > 0.35
            columns = np.abs(np.arange(w * CELL) + 0.5 - 0.5 * w * CELL)
            self.reach[name] = (np.where(mask, columns[None], 0).max(axis=1)
                                / (0.5 * w * CELL))
            self.polygons[name] = self.hull(mask)

    @staticmethod
    def hull(mask) -> list:
        """The hexagon round a mask, corners from -1 to 1."""
        rows, columns = np.nonzero(mask)
        h, w = mask.shape
        x, y = (columns + 0.5) / w * 2 - 1, (rows + 0.5) / h * 2 - 1
        ways = [(math.cos(TAU * k / 6), math.sin(TAU * k / 6)) for k in range(6)]
        far = [float((x * c + y * s).max()) + 0.01 for c, s in ways]
        corners = []
        for k in range(6):
            (a, b), (c, d) = ways[k], ways[(k + 1) % 6]
            p, q = far[k], far[(k + 1) % 6]
            det = a * d - b * c
            corners.append((clamp((p * d - q * b) / det, -1.0),
                            clamp((a * q - c * p) / det, -1.0)))
        return corners

    def uv(self, name: str, across: float, up: float) -> tuple:
        """across from -1 to 1, up from 0 to 1."""
        x, y, w, h = REGIONS[name]
        return ((x + (0.5 + 0.5 * across) * w) * CELL / ATLAS,
                (y + up * h) * CELL / ATLAS)

    def width(self, name: str, low: float, high: float) -> float:
        """The leaf's greatest half width between two heights, 0 to 1."""
        reach = self.reach[name]
        first = int(clamp(low) * (len(reach) - 1))
        last = int(clamp(high) * (len(reach) - 1)) + 1
        return min(1.0, float(reach[first:last].max()) + 0.015)


class Growth:
    """A mesh being grown: a normal, a UV, a tint and the wind per vertex.
    Triangles are turned to face the way their normals do."""

    def __init__(self, leaves: Leaves, materials: PlantMaterials):
        self.leaves = leaves
        self.materials = [materials.foliage, materials.bark, materials.glow]
        self.points, self.normals, self.uvs = [], [], []
        self.tints, self.wind, self.faces, self.slots = [], [], [], []

    def add(self, slot: int, points, normals, uvs, faces, sway, phase, tint=WHITE):
        base = len(self.points)
        self.points += [tuple(p) for p in points]
        self.normals += [tuple(n) for n in normals]
        self.uvs += uvs
        self.tints += [tint] * len(points)
        self.wind += [(clamp(s), phase) for s in sway]
        self.slots += [slot] * len(faces)
        self.faces += [tuple(base + k for k in face) for face in faces]

    def blade(self, region: str, root, way, face, length: float, width: float,
              rows: int, droop: float = 0.0, fold: float = 0.0, sway=(0.0, 0.3),
              phase: float = 0.0, tint=WHITE, puff=None, first: float = 0.0,
              twist: float = 0.0) -> Vector:
        """A leaf from root along way, its upper side towards face, bending to
        the ground by droop. width is its region's. Folded by fold along its
        midrib, it has three columns, else two. puff pulls its normals."""
        point, way = Vector(root), Vector(way).normalized()
        side = way.cross(Vector(face))
        side = side.normalized() if side.length > 1e-4 else way.orthogonal().normalized()
        step = length * (1.0 - first) / rows
        points, normals, uvs, weights = [], [], [], []
        columns = (-1.0, 0.0, 1.0) if fold else (-1.0, 1.0)

        for r in range(rows + 1):
            s = first + (1.0 - first) * r / rows
            gap = 0.6 * (1.0 - first) / rows
            half = self.leaves.width(region, s - gap, s + gap)
            across = Matrix.Rotation(twist * s, 3, way) @ side if twist else side
            normal = across.cross(way).normalized()
            for c in columns:
                lift = fold * abs(c) * half * 0.5 * width
                points.append(point + across * (c * half * 0.5 * width) + normal * lift)
                bent = normal - across * (c * 0.7 * fold)
                if puff is not None:
                    bent = bent.normalized().lerp(puff, 0.6)
                normals.append(bent.normalized())
                uvs.append(self.leaves.uv(region, c * half, s))
                weights.append(lerp(sway[0], sway[1], s ** 1.5))
            way = (way - UP * (droop / rows)).normalized()
            side = (side - way * side.dot(way)).normalized()
            point = point + way * step

        n = len(columns)
        faces = []
        for r in range(rows):
            for c in range(n - 1):
                a, b = r * n + c, r * n + c + 1
                faces += [(a, b, b + n), (a, b + n, a + n)]
        self.add(0, points, normals, uvs, faces, weights, phase, tint)
        return point

    def card(self, region: str, centre, up, face, size: float, sway: float,
             phase: float, tint=WHITE, puff=None) -> None:
        """A cluster of leaves, size metres across, looking towards face."""
        face, centre = Vector(face).normalized(), Vector(centre)
        side = Vector(up).cross(face)
        side = side.normalized() if side.length > 1e-4 else face.orthogonal().normalized()
        up = face.cross(side)
        corners = self.leaves.polygons[region]
        points = [centre + (side * x + up * y) * (0.5 * size) for x, y in corners]
        # Bent further from the card's own, normals would glint white edge on.
        out = face if puff is None else (face + puff).normalized()
        normals = [(out + (p - centre) * (0.7 / size)).normalized() for p in points]
        uvs = [self.leaves.uv(region, x, 0.5 + 0.5 * y) for x, y in corners]
        self.add(0, points, normals, uvs, [(0, k, k + 1) for k in range(1, 5)],
                 [sway] * 6, phase, tint)

    def tube(self, points, radii, sides: int, sway=None, phase: float = 0.0,
             shape=None, normals=None, flat: float = 1.0, repeat: int = 1) -> None:
        """Bark along points. shape(angle, k) scales the radius; normals and
        flat press it against the surface it grows on."""
        points = [Vector(p) for p in points]
        rows, uvs, along = [], [], 0.0
        side = None
        for k, p in enumerate(points):
            way = (points[min(k + 1, len(points) - 1)] - points[max(k - 1, 0)])
            way.normalize()
            if normals is not None:
                out = Vector(normals[k])
                side = way.cross(out)
            elif side is None:
                side = way.orthogonal()
            side = side - way * side.dot(way)
            side = side.normalized() if side.length > 1e-5 else way.orthogonal()
            out = side.cross(way)
            along += (p - points[k - 1]).length if k else 0.0
            row = []
            for s in range(sides + 1):
                angle = TAU * s / sides
                r = radii[k] * (shape(angle, k) if shape else 1.0)
                row.append(p + side * (r * math.cos(angle))
                           + out * (r * flat * math.sin(angle)))
                uvs.append((repeat * s / sides, 0.7 * along))
            rows.append(row)

        flatten = [p for row in rows for p in row]
        directions = []
        for k, row in enumerate(rows):
            ahead, behind = rows[min(k + 1, len(rows) - 1)], rows[max(k - 1, 0)]
            for s in range(sides + 1):
                round_ = row[(s + 1) % sides] - row[(s - 1) % sides]
                normal = round_.cross(ahead[s] - behind[s])
                if normal.dot(row[s] - points[k]) < 0.0:
                    normal.negate()
                if normal.length < 1e-9:
                    normal = row[s] - points[k] + Vector((0, 0, 1e-6))
                directions.append(normal.normalized())
        n, faces = sides + 1, []
        for k in range(len(rows) - 1):
            for s in range(sides):
                a = k * n + s
                faces += [(a, a + 1, a + 1 + n), (a, a + 1 + n, a + n)]
        weights = [w for w in (sway or [0.0] * len(rows)) for _ in range(n)]
        self.add(1, flatten, directions, uvs, faces, weights, phase)

    def mesh(self, name: str) -> bpy.types.Mesh:
        used = sorted(set(self.slots))
        points = np.array(self.points, np.float32)
        faces = np.array(self.faces, np.int32)
        normals = np.array(self.normals, np.float32)
        a, b, c = (points[faces[:, k]] for k in range(3))
        turned = (np.cross(b - a, c - a) * normals[faces].sum(1)).sum(1) < 0.0
        faces[turned] = faces[turned][:, ::-1]
        corners = faces.ravel()

        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(points, [], faces.tolist())
        for slot in used:
            mesh.materials.append(self.materials[slot])
        mesh.polygons.foreach_set("material_index", [used.index(s) for s in self.slots])
        mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
        # The wind and the tints lie on steps of a 16 bit number's upper byte,
        # which meshopt packs to less than half the size.
        coarse = 256.0 / 65535.0
        for layer, values, step in (("UVMap", self.uvs, 1.0 / ATLAS),
                                    (WIND_LAYER, self.wind, 4.0 * coarse)):
            uvs = mesh.uv_layers.new(name=layer)
            rounded = np.floor(np.array(values) / step + 0.5) * step
            if layer == WIND_LAYER:
                rounded = np.minimum(rounded, 63 * step)
            uvs.data.foreach_set("uv", rounded[corners].astype(np.float32).ravel())
        mesh.uv_layers.active_index = 0
        if 0 in used:
            tints = mesh.color_attributes.new("Tint", "FLOAT_COLOR", "CORNER")
            colours = np.ones((len(points), 4))
            # No eye sees finer steps from leaf to leaf, and fewer pack smaller.
            step = 8.0 * coarse
            steps = np.maximum(np.floor(np.array(self.tints) / step + 0.5), 1.0)
            colours[:, :3] = np.minimum(steps * 8.0, 255.0) * coarse
            tints.data.foreach_set("color", colours[corners].astype(np.float32).ravel())
        mesh.normals_split_custom_set_from_vertices(normals)
        mesh.update()
        return mesh


def random_way(rng, low: float = -1.0) -> Vector:
    z = rng.uniform(low, 1.0)
    angle = rng.uniform(0.0, TAU)
    flat = math.sqrt(1.0 - z * z)
    return Vector((flat * math.cos(angle), flat * math.sin(angle), z))


def tinted(rng, tone: float, spread: float = 0.12) -> tuple:
    value = tone * rng.uniform(1.0 - spread, 1.0)
    warm = rng.random()
    return (clamp(value * lerp(0.82, 1.0, warm)), clamp(value),
            clamp(value * lerp(1.0, 0.72, warm)))


def heading(angle: float, rise: float = 0.0) -> Vector:
    return Vector((math.cos(angle) * math.cos(rise), math.sin(angle) * math.cos(rise),
                   math.sin(rise)))


# --- The stone --------------------------------------------------------------


@dataclass
class Spot:
    point: Vector
    normal: Vector


class Ruin:
    """The stone as something to grow on: rays, what must stay clear, and
    walks over its surfaces."""

    PROTECTED = {"GlyphGlow", "GoldInlay", "ReliefPanel", "Bronze"}

    def __init__(self, t):
        self.t = t
        self.stone, self.kept_clear = self.trees()
        keys = [Vector(eye) for eye in FLIGHT]
        count = 12 * len(keys)
        self.camera = [t.closed_spline(keys, len(keys) * k / count) for k in range(count)]

    def trees(self):
        points, faces, clear = [], [], []
        for obj in bpy.context.scene.objects:
            if obj.type != "MESH":
                continue
            matrix, base = Matrix.LocRotScale(obj.location, obj.rotation_euler,
                                              obj.scale), len(points)
            points += [matrix @ v.co for v in obj.data.vertices]
            names = [material.name for material in obj.data.materials]
            for polygon in obj.data.polygons:
                corners = [base + k for k in polygon.vertices]
                faces.append(corners)
                if names[polygon.material_index] in self.PROTECTED:
                    clear.append(corners)
        return (BVHTree.FromPolygons(points, faces), BVHTree.FromPolygons(points, clear))

    def cast(self, origin, way, reach: float = 60.0):
        point, normal, _, _ = self.stone.ray_cast(origin, way, reach)
        if point is None:
            return None
        return Spot(point, -normal if normal.dot(Vector(way)) > 0.0 else normal)

    def below(self, x: float, y: float, z: float = 14.0):
        return self.cast(Vector((x, y, z)), -UP)

    def protects(self, point, reach: float) -> bool:
        x, y, z = point
        if abs(x) < 3.0 and 8.6 < y < 13.0 and z > 0.9:
            return True
        return self.kept_clear.find_nearest(point, reach)[0] is not None

    def in_the_way(self, point, reach: float) -> bool:
        """Whether the camera passes within reach."""
        return any((point - eye).length < reach for eye in self.camera)

    def hollow(self, point, reach: float) -> float:
        """How shut in a spot is, 0 to 1, by what stands round it."""
        shut = 0.0
        for k in range(8):
            hit = self.cast(point + UP * 0.25, heading(TAU * k / 8), reach)
            if hit is not None:
                shut += 1.0 - (hit.point - point).xy.length / reach
        return clamp(shut / 2.2)

    def walk(self, spot: Spot, way, steps: int, step: float, steer) -> list:
        """Spots a step apart over the surface: into corners, round edges.
        steer(spot, way, k) returns where to head, or None to stop."""
        lift = 0.06
        way = Vector(way)
        path = [spot]
        for k in range(steps):
            way = steer(spot, way, k)
            if way is None:
                break
            way = way - spot.normal * way.dot(spot.normal)
            if way.length < 1e-4:
                break
            way.normalize()
            above = spot.point + spot.normal * lift
            hit = self.cast(above, way, step + 0.03)
            if hit is not None and hit.normal.dot(way) < -0.3:
                way = way * 0.2 + spot.normal
            else:
                hit = self.cast(above + way * step, -spot.normal, lift + 0.16)
                if hit is None:
                    under = above + way * (step + 0.02) - spot.normal * (lift + 0.12)
                    hit = self.cast(under, -way, 2.0 * step + 0.2)
                    way = way * 0.2 - spot.normal
            if hit is None:
                break
            spot = hit
            path.append(spot)
        return path


# --- Ivy and vines ----------------------------------------------------------


class Ivy:
    """One mesh, grown over the stone in place."""

    def __init__(self, growth: Growth, ruin: Ruin, rng, quality: float):
        self.g, self.ruin, self.rng, self.quality = growth, ruin, rng, quality
        self.leaves = 0

    def colony(self, origin, way, strands: int, length: float, bias, spread: float = 0.9,
               full: float = 1.0) -> None:
        """Strands from where a ray meets the stone, first heading across the
        surface at up to spread to either side of bias."""
        start = self.ruin.cast(Vector(origin), Vector(way).normalized(), 9.0)
        if start is None:
            return
        rng, bias = self.rng, Vector(bias)
        for index in range(max(1, round(strands))):
            turn = Matrix.Rotation(rng.uniform(-spread, spread), 3, start.normal)
            first = turn @ bias
            self.strand(start, first, bias, round(length * rng.uniform(0.35, 1.0) / 0.1),
                        full)

    def strand(self, start: Spot, first, bias, steps: int, full: float,
               branch: int = 1) -> None:
        rng = self.rng
        curl = rng.uniform(-0.25, 0.25)

        def steer(spot, way, k):
            if self.ruin.protects(spot.point, 0.10):
                return None
            if spot.point.z < -0.02:
                return None
            turn = Matrix.Rotation(curl + rng.gauss(0.0, 0.33), 3, spot.normal)
            return turn @ way.normalized() * 1.0 + bias * 0.16

        path = self.ruin.walk(start, first, steps, 0.1, steer)
        if len(path) < 4:
            return
        for k, spot in enumerate(path):
            age = k / len(path)
            if rng.random() < full * self.quality * lerp(0.68, 0.27, age):
                self.sprout(spot, age)
            if branch and k > 3 and rng.random() < 0.07:
                side = Matrix.Rotation(rng.choice((-1, 1)) * rng.uniform(0.5, 1.2), 3,
                                       spot.normal)
                way = path[min(k + 1, len(path) - 1)].point - path[k - 1].point
                self.strand(spot, side @ way, bias, steps // 2, full, branch - 1)
        if branch and len(path) > 12 and rng.random() < 0.7:
            stem = path[::4]
            radii = [lerp(0.016, 0.004, k / len(stem)) for k in range(len(stem))]
            self.g.tube([s.point + s.normal * 0.008 for s in stem], radii, 3)

    def sprout(self, spot: Spot, age: float) -> None:
        rng = self.rng
        normal = spot.normal
        side = normal.orthogonal().normalized()
        side = Matrix.Rotation(rng.uniform(0.0, TAU), 3, normal) @ side
        point = spot.point + side * rng.uniform(0.0, 0.17)
        if self.ruin.protects(point, 0.13) or self.ruin.in_the_way(point, 0.5):
            return
        phase = rng.random()
        hang = -UP + side * rng.uniform(-0.7, 0.7)
        hang = hang - normal * hang.dot(normal)
        if normal.z > 0.6 or hang.length < 0.2:
            hang = side
        if rng.random() < lerp(0.80, 0.45, age):
            size = rng.uniform(0.40, 0.68) * lerp(1.0, 0.72, age)
            way = hang.normalized() + normal * rng.uniform(0.10, 0.45)
            root = point - hang.normalized() * 0.4 * size + normal * rng.uniform(0.02, 0.06)
            self.hung(root, way, normal, size, phase)
        else:
            size = rng.uniform(0.13, 0.24)
            way = hang.normalized() + normal * rng.uniform(0.15, 0.8)
            face = normal + Vector((rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4), 0.45))
            self.g.blade(rng.choice(IVY), point + normal * rng.uniform(0.03, 0.12), way,
                         face, size, size, 1, 0.0, 0.0, (0.03, 0.16), phase,
                         tinted(rng, 1.0, 0.3), normal, 0.13)
        self.leaves += 1

    def hung(self, root, way, normal, size: float, phase: float) -> None:
        """A sprig, which hangs from the top of its region."""
        g, rng = self.g, self.rng
        way = Vector(way).normalized()
        side = way.cross(normal).normalized()
        half = g.leaves.width("sprig", 0.0, 1.0)
        points, uvs = [], []
        for s in (0.0, 1.0):
            for c in (-1.0, 1.0):
                points.append(Vector(root) + way * (s * size)
                              + side * (c * half * 0.5 * size))
                uvs.append(g.leaves.uv("sprig", c * half, 1.0 - s))
        # One normal a sprig, which packs far better than one a corner.
        out = (normal + side * rng.uniform(-0.35, 0.35) + UP * 0.25).normalized()
        g.add(0, points, [out] * 4, uvs, [(0, 1, 3), (0, 3, 2)], [0.0, 0.0, 0.16, 0.16],
              phase, tinted(rng, 0.92, 0.35))


def grow_ivy(ruin: Ruin, growth: Growth, rng, quality: float) -> bpy.types.Object:
    ivy = Ivy(growth, ruin, rng, quality)
    up, down = UP, -UP
    colony = ivy.colony
    east, west = Vector((1, 0, 0)), Vector((-1, 0, 0))
    north, south = Vector((0, 1, 0)), Vector((0, -1, 0))

    # The gateway's west pier: over its broken top and down its corners.
    for x, y in ((-4.5, -12.9), (-4.3, -13.7), (-3.1, -12.7), (-2.4, -13.4)):
        colony((x, y, 12), down, 13, 3.6, south if y < -13.3 else north, 1.4)
    colony((-7.5, -13.5, 2.6), east, 13, 5.0, up, 0.7)
    colony((-4.5, -18.0, 0.6), north, 9, 3.4, up, 0.6)
    colony((-4.4, -9.0, 0.8), south, 9, 4.2, up, 0.7)
    colony((0.0, -12.7, 6.9), west, 9, 2.6, down, 1.1)
    colony((7.5, -13.6, 0.7), west, 8, 3.2, up, 0.8)

    # The front walls beside it.
    for x, rise in ((-10.2, 0.8), (-6.6, 0.6), (8.4, 0.7), (11.4, 0.9)):
        colony((x, -18.0, rise), north, 12, 4.6, up, 0.8)
        colony((x, -9.5, rise), south, 10, 4.2, up, 0.8)

    # Over the galleries' roofs and down their fronts.
    for y in (-11.2, -8.6, -6.1, -4.2, -2.4, 0.7, 3.0, 5.4, 7.7, 9.9):
        colony((-9.6, y, 12), down, 13, 3.4, east, 1.1)
    for y in (-10.8, -8.2, -6.0, 5.6, 8.1, 10.7):
        colony((9.6, y, 12), down, 13, 3.3, west, 1.1)
    # Along the very edges of the roofs, where they show against the sky.
    for y in (-9.8, -7.3, -5.0, -1.0, 2.0, 4.4, 6.8, 9.0):
        colony((-8.3, y, 12), down, 9, 2.0, south, 1.5)
    for y in (-9.6, -7.0, 6.6, 9.4):
        colony((8.3, y, 12), down, 9, 2.0, south, 1.5)
    for y, side in ((-9.0, -1), (-3.0, -1), (6.0, -1), (12.0, -1), (9.0, 1), (-9.0, 1)):
        colony((side * 6.0, y, 0.7), east * side, 9, 4.4, up, 0.6)

    # The galleries' back walls, inside.
    for y in (-10.6, -4.6, 2.6, 7.4, 10.8):
        colony((-10.4, y, 0.9), west, 9, 3.4, up, 0.8)
    for y in (-11.0, -5.6, -3.0, 0.4, 3.6, 7.5, 10.8):
        colony((10.8, y, 0.8), east, 12, 3.6, up, 0.9)
    for y in (-4.0, -1.5, 1.2, 4.0):
        colony((12.4, y, 9.0), down, 10, 2.4, west, 1.3)

    # The end walls and the shrine's flanks.
    for side in (-1, 1):
        for x in (7.6, 9.4, 11.2):
            colony((side * x, 11.0, 0.8), north, 12, 4.6, up, 0.8)
            colony((side * x, 12.5, 12), down, 9, 2.4, south, 1.2)
        colony((side * 6.3, 10.35, 12), down, 12, 2.6, south, 1.2)
        colony((side * 5.3, 11.05, 12), down, 12, 2.6, south, 1.2)
        colony((side * 4.2, 11.75, 12), down, 11, 2.4, south + east * side, 1.0)
        colony((side * 9.0, 11.6, 1.0), west * side, 11, 3.6, up, 0.8)

    # Rubble, and the columns that stand in the pool.
    for x, y in ((9.4, -1.5), (11.0, -3.4), (10.4, 1.8), (10.9, 3.4), (3.0, -14.9)):
        colony((x, y, 6), down, 10, 1.7, heading(rng.uniform(0, TAU)), 3.1)
    colony((-6.0, -0.4, 1.6), east, 7, 2.0, up, 1.0)
    colony((6.0, 5.0, 1.0), west, 7, 1.9, up, 1.0)

    print(f"ivy: {ivy.leaves} leaves and sprigs")
    return growth


def vine_mesh(growth: Growth, rng, length: float, flowers: int = 0) -> Growth:
    """Hangs from its origin, on the brink of an edge that drops away towards
    +X; behind it the vine lies over the top."""
    count = max(2, round(length / 0.42))
    phase, lean = rng.random(), rng.uniform(-0.05, 0.05)
    path = [Vector((-0.30, lean, 0.03)), Vector((-0.02, 0.0, 0.05))]
    for k in range(count + 1):
        s = k / count
        path.append(Vector((0.07 + 0.04 * math.sin(5.0 * s + lean * 40),
                            0.05 * math.sin(3.4 * s + 30 * lean) * s, -0.06 - length * s)))
    along = [0.0]
    for a, b in zip(path, path[1:]):
        along.append(along[-1] + (b - a).length)

    for turn in (0.35, 0.35 + math.pi / 2):
        across = heading(turn + rng.uniform(-0.2, 0.2))
        out = Vector((1.0, 0.0, 0.25)).normalized()
        for k in range(len(path) - 1):
            region = f"strand{(k // 2) % 2}"
            low = (k % 2) * 0.5
            half = 0.145 if k < len(path) - 2 else 0.12
            flat = Vector((0, 1, 0)) if k == 0 else across
            points = [path[k] - flat * half, path[k] + flat * half,
                      path[k + 1] + flat * half, path[k + 1] - flat * half]
            uvs = [growth.leaves.uv(region, x, 1.0 - y)
                   for x, y in ((-1, low), (1, low), (1, low + 0.5), (-1, low + 0.5))]
            sway = [0.75 * clamp((along[j] - 0.4) / 3.2) ** 1.3 for j in (k, k, k + 1, k + 1)]
            normals = [(out + flat * (0.5 * c)).normalized() for c in (-1, 1, 1, -1)]
            growth.add(0, points, normals, uvs, [(0, 1, 2), (0, 2, 3)], sway, phase,
                       tinted(rng, 0.95, 0.1))
    for _ in range(flowers):
        k = rng.randrange(2, len(path) - 1)
        night_flower(growth, path[k] + Vector((0.05, rng.uniform(-0.1, 0.1), 0.0)),
                     Vector((1.0, rng.uniform(-0.9, 0.9), rng.uniform(-0.3, 0.4))),
                     rng.uniform(0.10, 0.14), 0.75 * clamp((along[k] - 0.4) / 3.2) ** 1.3,
                     phase)
    return growth


def night_flower(g: Growth, root, way, size: float, sway: float, phase: float) -> None:
    """A trumpet opening along way."""
    way = Vector(way).normalized()
    side = way.orthogonal().normalized()
    other = way.cross(side)
    points, normals, uvs, faces = [], [], [], []
    rings = ((0.0, 0.05), (0.75, 0.13), (1.05, 0.55), (1.0, 1.0))
    sides = 10
    for row, (reach, radius) in enumerate(rings):
        for s in range(sides + 1):
            angle = TAU * s / sides
            star = 1.0 if row < 3 or s % 2 else 0.78
            out = side * math.cos(angle) + other * math.sin(angle)
            points.append(Vector(root) + way * (reach * size)
                          + out * (radius * star * 0.62 * size))
            normals.append((way * (0.3 + 0.3 * row) + out * (0.6 - 0.2 * row)).normalized())
            uvs.append((0.5 + 0.5 * s / sides, 0.02 + 0.96 * row / 3))
    n = sides + 1
    for row in range(3):
        for s in range(sides):
            a = row * n + s
            faces += [(a, a + 1, a + 1 + n), (a, a + 1 + n, a + n)]
    g.add(2, points, normals, uvs, faces, [sway] * len(points), phase)


# --- Plants of the court ----------------------------------------------------


def fern(g: Growth, rng, fronds: int, length: float) -> Growth:
    for ring, share in ((0, 1.0), (1, 0.62)):
        count = fronds if ring == 0 else fronds // 2
        for k in range(count):
            angle = TAU * (k + 0.5 * ring + rng.uniform(-0.3, 0.3)) / count
            rise = rng.uniform(0.65, 1.0) + 0.3 * ring
            long = length * share * rng.uniform(0.8, 1.15)
            face = UP - heading(angle) * 0.4
            g.blade("fern", heading(angle) * 0.04, heading(angle, rise), face, long,
                    0.46 * long, 4, rng.uniform(1.3, 2.0), 0.22, (0.0, 0.3 * share),
                    rng.random(), tinted(rng, 1.0, 0.22), None, 0.0,
                    rng.uniform(-0.3, 0.3))
    return g


def broad_plant(g: Growth, rng, count: int, height: float, region: str = "heart",
                leaf: float = 0.5) -> Growth:
    """Broad leaves on stalks, as elephant ears have them."""
    for k in range(count):
        angle = 2.4 * k + rng.uniform(-0.3, 0.3)
        share = lerp(1.0, 0.5, k / count)
        rise = rng.uniform(0.75, 1.25)
        long = height * share * rng.uniform(0.85, 1.15)
        way = heading(angle)
        top = heading(angle, rise) * long
        middle = heading(angle, rise + 0.2) * (0.55 * long)
        phase = rng.random()
        g.tube([Vector((0, 0, -0.05)), middle, top], [0.014, 0.011, 0.007], 3,
               [0.0, 0.06, 0.18], phase)
        size = leaf * lerp(1.1, 0.75, k / count) * rng.uniform(0.85, 1.15)
        down = heading(angle, rng.uniform(-0.75, -0.1))
        back = top - down * (0.22 * size)
        g.blade(region, back, down, UP + way * 0.5, size, size, 4, 0.7, 0.18,
                (0.16, 0.42), phase, tinted(rng, 1.0, 0.25))
    return g


def banana(g: Growth, rng, count: int, height: float) -> Growth:
    sway = [0.0, 0.08, 0.2]
    g.tube([Vector((0, 0, -0.1)), Vector((0.02, 0, 0.5 * height)), Vector((0, 0.03, height))],
           [0.13, 0.10, 0.06], 6, sway)
    for k in range(count):
        angle = 2.4 * k + rng.uniform(-0.2, 0.2)
        long = rng.uniform(1.5, 2.3)
        root = Vector((0, 0, height * lerp(0.82, 1.0, k / count))) + heading(angle) * 0.03
        g.blade("banana", root, heading(angle, lerp(0.7, 1.3, k / count)),
                UP - heading(angle) * 0.4, long, 0.30 * long, 6, rng.uniform(1.3, 2.3),
                0.25, (0.2, 0.85), rng.random(), tinted(rng, 1.0, 0.25))
    return g


def grass_tuft(g: Growth, rng, size: float) -> Growth:
    turn = rng.uniform(0.0, TAU)
    for k in range(4):
        way = heading(turn + TAU * k / 4)
        g.blade("grass", way * 0.03, UP + way * 0.35, UP - way, size, size, 2, 0.5, 0.0,
                (0.0, 0.25), rng.random(), tinted(rng, 1.0, 0.3),
                (UP + way * 0.5).normalized())
    return g


def mushrooms(g: Growth, rng, count: int) -> Growth:
    for k in range(count):
        reach = 0.16 * math.sqrt(rng.random()) if k else 0.0
        root = heading(rng.uniform(0, TAU)) * reach
        size = rng.uniform(0.035, 0.075) * (1.3 if k == 0 else 1.0)
        height = size * rng.uniform(1.6, 2.8)
        lean = heading(rng.uniform(0, TAU)) * (0.25 * height)
        phase = rng.random()
        rings = ((0.10, -0.02, 0.6), (0.16, 0.85, 0.75), (1.0, 0.72, 1.0),
                 (0.93, 0.92, 0.8), (0.55, 1.18, 0.45), (0.0, 1.28, 0.02))
        points, normals, uvs, faces = [], [], [], []
        sides = 11
        for row, (radius, up, v) in enumerate(rings):
            for s in range(sides + 1):
                angle = TAU * s / sides
                out = heading(angle)
                z = height * up if row < 2 else height * 0.85 + size * (up - 0.85)
                points.append(root + lean * min(up, 1.0) + out * (radius * size) + UP * z)
                normals.append((out * (radius + 0.05) + UP * (up - 0.7) * 1.5).normalized())
                uvs.append((0.5 * s / sides, clamp(v, 0.02, 0.98)))
        n = sides + 1
        for row in range(len(rings) - 1):
            for s in range(sides):
                a = row * n + s
                faces.append((a, a + 1, a + 1 + n))
                if row < len(rings) - 2:
                    faces.append((a, a + 1 + n, a + n))
        g.add(2, points, normals, uvs, faces,
              [0.03 * clamp(p.z / 0.15) for p in points], phase)
    return g


def lily_pad(g: Growth, rng, radius: float) -> Growth:
    """A cleft disc, its rim curling a little."""
    sides, cleft = 18, rng.uniform(0.10, 0.2)
    points, uvs, normals = [Vector((0, 0, 0.004))], [g.leaves.uv("pad", 0, 0.5)], [UP]
    curl = [rng.uniform(0.0, 0.035) for _ in range(sides + 1)]
    for ring in (0.66, 1.0):
        for k in range(sides + 1):
            angle = lerp(cleft, TAU - cleft, k / sides)
            r = ring * (1.0 + 0.03 * math.sin(3 * angle + radius * 50))
            lift = 0.004 + (curl[k] + 0.012 if ring == 1.0 else 0.0)
            points.append(heading(angle) * (r * radius) + UP * lift)
            x, y = 0.93 * r * math.cos(angle), 0.93 * r * math.sin(angle)
            uvs.append(g.leaves.uv("pad", x, 0.5 + 0.5 * y))
            normals.append((UP - heading(angle) * (0.22 if ring == 1.0 else 0.0)).normalized())
    n, faces = sides + 1, []
    for k in range(sides):
        a = 1 + k
        faces += [(0, a, a + 1), (a, a + n, a + n + 1), (a, a + n + 1, a + 1)]
    g.add(0, points, normals, uvs, faces, [0.0] * len(points), 0.0, tinted(rng, 1.0, 0.25))
    return g


def lotus(g: Growth, rng, size: float, opening: float) -> Growth:
    """opening: 0 a bud to 1 wide open. Its heart glows."""
    g.tube([Vector((0, 0, -0.5)), Vector((0.01, 0, 0.09))], [0.012, 0.012], 4)
    base = Vector((0.01, 0.0, 0.08))
    for ring, (count, rise, long) in enumerate(((9, 0.35, 1.0), (8, 0.75, 0.95),
                                                (6, 1.1, 0.78))):
        rise = lerp(1.38, rise, opening)
        for k in range(count):
            angle = TAU * (k + 0.5 * (ring % 2)) / count + rng.uniform(-0.08, 0.08)
            way = heading(angle, rise)
            g.blade("petal", base + heading(angle) * 0.015, way, UP - heading(angle) * 0.8,
                    size * long, 0.5 * size * long, 3, -0.55 * opening, 0.55, (0.0, 0.03),
                    0.0, WHITE)
    points = [base + UP * (0.13 * size)]
    points += [base + heading(TAU * k / 8) * (0.17 * size) + UP * (0.2 * size)
               for k in range(8)]
    points += [base + heading(TAU * k / 8) * (0.09 * size) for k in range(8)]
    faces = [(0, 1 + k, 1 + (k + 1) % 8) for k in range(8)]
    for k in range(8):
        a, b = 1 + k, 1 + (k + 1) % 8
        faces += [(a, b, b + 8), (a, b + 8, a + 8)]
    normals = [UP] * 9 + [heading(TAU * k / 8, 0.4) for k in range(8)]
    g.add(2, points, normals, [(0.75, 0.03)] + [(0.52 + 0.05 * k, 0.12) for k in range(16)],
          faces, [0.0] * 17, 0.0)
    return g


# --- Trees ------------------------------------------------------------------


@dataclass
class Tree:
    """One kind: height, how far its crown spreads, and the cards that fill
    each of its blobs of leaves."""

    name: str
    height: float
    spread: float
    trunk: float
    blobs: int
    cards: int
    leaf: str
    crown: float = 0.45
    size: float = 1.9
    lianas: int = 3
    tone: float = 1.0


TREES = [
    Tree("TreeBroad", 14.0, 3.7, 0.34, 7, 24, "canopy", 0.42),
    Tree("TreeDense", 11.5, 3.1, 0.27, 6, 24, "fine", 0.32, 1.7, 2),
    Tree("TreeWillowy", 12.5, 3.0, 0.25, 7, 21, "willowy", 0.40, 1.9, 4),
    Tree("TreeGiant", 18.5, 4.8, 0.50, 9, 24, "canopy", 0.58, 2.3, 5, 0.9),
    Tree("TreeSlender", 9.0, 2.0, 0.15, 4, 14, "fine", 0.35, 1.4, 0),
]


def crown_blob(g: Growth, rng, centre, radii, cards: int, leaf: str, size: float,
               sway: float, tone: float, low: float = -0.35) -> None:
    """A mass of leaves: cards round an ellipsoid, darker below."""
    for k in range(cards):
        z = lerp(1.0, low, (k + 0.5) / cards)
        angle = 2.39996 * k + rng.uniform(-0.4, 0.4)
        out = heading(angle, math.asin(z))
        reach = rng.uniform(0.62, 1.0)
        point = Vector(centre) + Vector((out.x * radii[0], out.y * radii[1],
                                         out.z * radii[2])) * reach
        face = out + random_way(rng) * 0.55
        inward = clamp((reach - 0.62) / 0.38)
        light = lerp(0.16, 1.0, clamp(0.60 * z + 0.42)) * lerp(0.42, 1.0, inward)
        g.card(leaf, point, UP + random_way(rng) * 0.5, face, size * rng.uniform(0.8, 1.2),
               sway, rng.random(), tinted(rng, tone * light), (out + UP * 0.35).normalized())


def tree(g: Growth, kind: Tree, rng, quality: float) -> Growth:
    fork = Vector((rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5),
                   kind.height * kind.crown))
    waver = rng.uniform(0.0, TAU)
    trunk = [Vector((0, 0, -0.5)), Vector((0, 0, 0.35)), Vector((0, 0, 1.3))]
    trunk += [fork * s + heading(waver + 4 * s) * (0.18 * math.sin(math.pi * s))
              for s in (0.55, 1.0)]
    r = kind.trunk
    g.tube(trunk, [2.3 * r, 1.7 * r, 1.05 * r, 0.9 * r, 0.75 * r], 8,
           [0.0, 0.0, 0.01, 0.04, 0.1], 0.0,
           lambda angle, k: 1.0 + (0.32 * math.cos(3 * angle + waver) if k < 2 else 0.0),
           repeat=2)
    fall = kind.height - fork.z
    for b in range(kind.blobs):
        angle = 2.4 * b + rng.uniform(-0.3, 0.3)
        out = kind.spread * (0.0 if b == 0 else rng.uniform(0.55, 0.8))
        up = 0.80 if b == 0 else rng.uniform(0.30, 0.72)
        centre = fork + heading(angle) * out + UP * (fall * up)
        radius = kind.spread * rng.uniform(0.42, 0.56)
        sway = lerp(0.35, 0.7, up)
        middle = fork.lerp(centre, 0.5) + UP * (0.10 * fall)
        g.tube([fork - UP * 0.2, middle, centre], [0.55 * r, 0.32 * r, 0.10 * r], 5,
               [0.1, 0.5 * sway, 0.8 * sway])
        crown_blob(g, rng, centre, (radius, radius, 0.62 * radius),
                   max(6, round(kind.cards * quality)), kind.leaf, kind.size, sway,
                   kind.tone)
        if b and b <= kind.lianas:
            top = centre + heading(angle + 1.0) * (0.6 * radius) - UP * (0.2 * radius)
            liana(g, rng, top, rng.uniform(0.35, 0.75) * top.z, sway)
    return g


def liana(g: Growth, rng, top, length: float, sway: float) -> None:
    phase, turn = rng.random(), rng.uniform(0.0, TAU)
    count = max(2, round(length / 1.1))
    for k in range(count):
        points, uvs = [], []
        low, across = k / count, heading(turn + 0.5 * k)
        for s, v in ((low, 1.0), (low + 1.0 / count, 0.0)):
            for c in (-1.0, 1.0):
                points.append(Vector(top) - UP * (length * s) + across * (0.24 * c))
                uvs.append(g.leaves.uv("strand1", c, v))
        out = across.cross(UP)
        g.add(0, points, [out] * 4, uvs, [(0, 1, 3), (0, 3, 2)],
              [lerp(sway, 1.0, low)] * 2 + [lerp(sway, 1.0, low + 1.0 / count)] * 2, phase,
              tinted(rng, 0.7))


def palm(g: Growth, rng, height: float) -> Growth:
    lean = rng.uniform(0.8, 1.8)
    path = [Vector((lean * s * s, 0.0, height * s - 0.3)) for s in (0, 0.08, 0.35, 0.7, 1)]
    g.tube(path, [0.26, 0.18, 0.14, 0.12, 0.12], 7, [0, 0, 0.06, 0.2, 0.4])
    for k in range(17):
        angle = 2.4 * k + rng.uniform(-0.2, 0.2)
        long = rng.uniform(2.6, 3.5)
        g.blade("palm", path[-1], heading(angle, lerp(-0.15, 1.2, k / 17)),
                UP - heading(angle) * 0.3, long, 0.40 * long, 6, rng.uniform(1.2, 1.9), 0.3,
                (0.4, 1.0), rng.random(), tinted(rng, lerp(0.65, 1.0, k / 17), 0.15))
    return g


def bush(g: Growth, rng, leaf: str, radius: float, height: float, cards: int) -> Growth:
    for k in range(3):
        centre = heading(2.1 * k + rng.random()) * (0.45 * radius) + UP * (0.42 * height)
        crown_blob(g, rng, centre, (0.75 * radius, 0.75 * radius, 0.55 * height), cards,
                   leaf, 0.85 * radius, 0.3, 0.9, -0.6)
    return g


class Jungle:
    """Trees and undergrowth on the hills, sharing the ground."""

    def __init__(self, t, rng):
        self.t, self.rng = t, rng
        self.taken = {}
        self.sun = -t.SUN_DIRECTION / -t.SUN_DIRECTION.z

    def beyond(self, x: float, y: float) -> float:
        """How far outside the walls; negative on the way to the gateway."""
        t = self.t
        if abs(x) < 3.4 and -25.5 < y < 0.0:
            return -1.0
        return max(abs(x) - t.COURT_HALF_WIDTH - t.GALLERY_DEPTH - 0.6,
                   -y - 14.4, y - t.SHRINE_BACK - 0.2)

    def headroom(self, x: float, y: float) -> float:
        """How tall a tree may be before it keeps the dawn sun off the court:
        its shadow falls opposite the sun, the longer the taller."""
        t = self.t
        for step in range(8, 40):
            h = 0.5 * step
            if (abs(x - self.sun.x * h) < t.COURT_HALF_WIDTH + 2.0
                    and abs(y - self.sun.y * h) < t.COURT_HALF_LENGTH + 2.0):
                return h + 0.8
        return 99.0

    def dawn_headroom(self, x: float, y: float) -> float:
        """The same for the low sun of the demo's dawn, which has to reach the
        guardian and the pool before it."""
        for step in range(4, 80):
            h = 0.25 * step
            if (abs(x - DAWN_SUN[0] * h) < 4.6 and -4.5 < y - DAWN_SUN[1] * h < 11.5):
                return h + 1.4
        return 99.0

    def before_dusk_sun(self, x: float, y: float) -> bool:
        """The gap beside the shrine that the demo's setting sun shines
        through, seen from the pool."""
        return y > self.t.SHRINE_BACK and abs(x - 7.5 - 0.25 * (y - 17.0)) < 1.5

    def before_lightning(self, x: float, y: float) -> bool:
        """The gap behind the guardian's crown, where the demo's storm strikes
        (Lightning.cpp)."""
        return self.t.SHRINE_BACK < y < 19.5 and -1.5 < x < 9.0

    def behind_lightning(self, at: Vector) -> Vector:
        """Where a tree beside that gap stands, whose leaves would else hang
        alone before the bolt: further back, with the others."""
        if not (self.t.SHRINE_BACK < at.y < 19.5 and 9.0 <= at.x < 10.5):
            return at
        x, y = at.x + 0.8, 19.6
        return Vector((x, y, self.t.ground_height(x, y) - 0.12))

    def free(self, x: float, y: float, room: float, take: bool = True) -> bool:
        near = int(math.ceil(room))
        cell = (int(x // 1), int(y // 1))
        for i in range(-near, near + 1):
            for j in range(-near, near + 1):
                for px, py in self.taken.get((cell[0] + i, cell[1] + j), ()):
                    if math.hypot(px - x, py - y) < room:
                        return False
        if take:
            self.taken.setdefault(cell, []).append((x, y))
        return True

    def scatter(self, tries: int, near: float, far: float, room: float):
        """Places on the hills between near and far metres from the walls."""
        for _ in range(tries):
            x, y = self.rng.uniform(-29.0, 29.0), self.rng.uniform(-32.5, 29.0)
            if (near < self.beyond(x, y) < far and not self.before_dusk_sun(x, y)
                    and self.free(x, y, room)):
                yield Vector((x, y, self.t.ground_height(x, y) - 0.12))


def plant_jungle(t, make, place, rng, quality: float) -> None:
    # The app tints them, tree by tree (Apps/SunkenTemple/Plants.cpp).
    kinds = {kind.name: tree(make(), kind, random.Random(f"{kind.name}"), quality)
             .mesh(kind.name) for kind in TREES}
    palms = [palm(make(), random.Random(f"palm{k}"), h).mesh(f"Palm{'AB'[k]}")
             for k, h in enumerate((7.5, 10.0))]
    bushes = [bush(make(), random.Random(f"bush{k}"), leaf, r, h,
                   max(6, round(10 * quality))).mesh(f"Bush{'ABC'[k]}")
              for k, (leaf, r, h) in enumerate((("canopy", 1.7, 2.4), ("fine", 1.5, 1.9),
                                                ("willowy", 2.0, 3.4)))]
    plants = [banana(make(), random.Random(f"banana{k}"), 8, h).mesh(f"Banana{'AB'[k]}")
              for k, h in enumerate((1.3, 2.2))]

    def stand(mesh, at, low, high):
        size = rng.uniform(low, high)
        turn, tall = rng.uniform(0.0, TAU), size * rng.uniform(0.92, 1.1)
        # Dropped only once drawn, so that every other plant stays put.
        if mesh.name.startswith("Tree"):
            if trees.before_lightning(at.x, at.y):
                return
            at = trees.behind_lightning(at)
        place(mesh, at, turn, (size, size, tall))

    trees = Jungle(t, rng)
    tall = {kind.name: kind.height for kind in TREES}
    rows = ((9.5, 17.5, 3.1, 1500, ("TreeGiant", "TreeBroad", "TreeBroad", "TreeWillowy",
                                    "TreeDense")),
            (1.8, 9.5, 3.4, 900, ("TreeBroad", "TreeDense", "TreeWillowy", "TreeSlender",
                                  "Palm")))
    for near, far, room, tries, names in rows:
        for at in trees.scatter(tries, near, far, room / math.sqrt(quality)):
            top = trees.headroom(at.x, at.y)
            if rng.random() < 0.04:
                top = 99.0
            # A few still stand in the dawn sun's way, to break it into shafts.
            if rng.random() < 0.8:
                top = min(top, trees.dawn_headroom(at.x, at.y))
            name = rng.choice(names)
            if name == "Palm":
                if top > 9.0:
                    stand(rng.choice(palms), at, 0.9, 1.25)
                continue
            fitting = [n for n in (name, "TreeDense", "TreeSlender")
                       if 0.62 * tall[n] < top]
            if fitting:
                size = min(1.18, top / tall[fitting[0]])
                stand(kinds[fitting[0]], at, 0.85 * size, size)
            else:
                size = min(2.0, top / 3.0)
                stand(rng.choice(bushes), at, 0.8 * size, size)

    low = Jungle(t, rng)
    for near, far, room, tries, scale in ((13.2, 17.5, 2.0, 1600, (1.7, 2.7)),
                                          (2.3, 13.2, 2.8, 800, (0.8, 1.4))):
        for at in low.scatter(tries, near, far, room / math.sqrt(quality)):
            before_gateway = abs(at.x) < 9.0 and -24.0 < at.y < 0.0
            if not before_gateway:
                stand(rng.choice(bushes), at, *scale)
    # A thicket behind the shrine, where the sky would show between trunks.
    for k in range(16):
        x, y = 2.1 * (k - 7.5), t.SHRINE_BACK + rng.uniform(3.2, 5.4)
        if low.before_dusk_sun(x, y):
            continue
        stand(bushes[k % 3], Vector((x, y, t.ground_height(x, y) - 0.3)), 1.9, 2.7)
    # Tall ones between the trunks right of the guardian, where gaps shaped like
    # windows would draw the eye; the dusk sun keeps the opening beside them.
    for mesh, x, y, turn, wide, tall in ((bushes[2], 3.9, 20.6, 0.6, 1.3, 2.6),
                                         (bushes[2], 6.1, 21.6, 2.9, 1.2, 2.45)):
        place(mesh, Vector((x, y, t.ground_height(x, y) - 0.3)), turn, (wide, wide, tall))
    # The way to the gateway comes out of the jungle.
    for k in range(12):
        x, y = 1.5 * (k % 6 - 2.5), -28.2 - 1.6 * (k // 6)
        sunk = 0.4 + 0.8 * (k // 6)
        stand(bushes[k % 3], Vector((x, y, t.ground_height(x, y) - sunk)), 1.5, 2.2)
    for at in low.scatter(260, 1.5, 6.0, 1.7):
        before_reliefs = abs(at.x) < 7.5 and at.y < 0.0
        if not before_reliefs:
            stand(rng.choice(plants), at, 0.8, 1.35)


# --- The strangler fig ------------------------------------------------------


def smoothed(points, times: int = 2) -> list:
    points = [Vector(p) for p in points]
    for _ in range(times):
        points = ([points[0]]
                  + [(a + b * 2.0 + c) / 4.0
                     for a, b, c in zip(points, points[1:], points[2:])] + [points[-1]])
    return points


def t_smooth(share: float) -> float:
    share = clamp(share)
    return share * share * (3.0 - 2.0 * share)


class Pier:
    """A free-standing mass of stone seen from its axis: its surface by angle
    and height, found from reach metres away."""

    # Heights at which the glyphs and the relief stand.
    BANDS = (4.95, 3.2, 2.3, 1.4)

    def __init__(self, ruin: Ruin, axis, reach: float):
        self.ruin, self.axis, self.reach = ruin, axis, reach

    def surface(self, angle: float, z: float):
        """The point there and how far from the axis it is, or None."""
        out = heading(angle)
        start = self.axis + out * self.reach
        hit = self.ruin.cast(Vector((start.x, start.y, z)), -out, self.reach)
        if hit is None:
            return None
        far = (hit.point - self.axis).xy.length
        return (hit.point, far) if far < self.reach - 0.08 else None

    def clear_angle(self, angle: float):
        """The nearest angle at which a root runs down past nothing that must
        stay clear."""
        for step in range(40):
            for side in (1.0, -1.0):
                lane = angle + side * 0.03 * step
                hits = [self.surface(lane, z) for z in self.BANDS]
                if all(hits) and not any(self.ruin.protects(p, 0.13) for p, _ in hits):
                    return lane
        return None

    def over_the_top(self, seat, angle: float) -> list:
        """From the seat outwards to the brink."""
        points = []
        for k in range(1, 24):
            p = seat + heading(angle) * (0.12 * k)
            hit = self.ruin.below(p.x, p.y)
            if hit is None or hit.point.z < 5.3:
                break
            points.append(hit.point + UP * 0.03)
        heights = [p.z for p in points] or [seat.z]
        if not points:
            points = [Vector(seat)]
        for k, p in enumerate(points):
            near = heights[max(0, k - 2):k + 3]
            p.z = 0.6 * max(near) + 0.4 * sum(near) / len(near)
        return points

    def descent(self, bearing, high: float, low: float) -> list:
        """Down the side, bridging what is set back further."""
        found, step = [], 0.24
        for k in range(int((high - low) / step)):
            z = high - step * k
            hit = self.surface(bearing(z), z)
            if hit is not None:
                found.append((z, hit[1]))
        for _ in range(3):
            far = [r for _, r in found]
            found = [(z, max(r, (far[max(i - 1, 0)] + 2 * r
                                 + far[min(i + 1, len(far) - 1)]) / 4 + 0.008))
                     for i, (z, r) in enumerate(found)]
        return [Vector((*(self.axis + heading(bearing(z)) * r).xy, z)) for z, r in found]

    def over_ground(self, foot, out, length: float, rng) -> list:
        points, way = [], Vector(out)
        p = Vector(foot)
        for k in range(1, max(2, round(length / 0.2))):
            way = (Matrix.Rotation(rng.uniform(-0.35, 0.35), 3, "Z") @ way).normalized()
            p = p + way * 0.2
            hit = self.ruin.below(p.x, p.y, 1.4)
            if hit is None:
                break
            points.append(Vector((p.x, p.y, max(hit.point.z, 0.2)
                                  + 0.05 * math.exp(-0.6 * k) - 0.015)))
        return points


def strangler_fig(g: Growth, ruin: Ruin, rng, axis, foot, height: float, roots: int,
                  size: float, quality: float) -> Growth:
    """A tree that sprouted on the top of the pier round axis, its roots down
    over the stone to the ground, round what must stay clear."""
    seat = ruin.below(*foot)
    crown = seat.point + UP * (0.55 * size)

    pier = Pier(ruin, Vector(axis), 2.35)
    grown = []

    for k in range(roots):
        angle = TAU * (k + rng.uniform(-0.35, 0.35)) / roots
        lane = pier.clear_angle(angle)
        if lane is None:
            continue
        lane += rng.uniform(-0.07, 0.07)
        top = pier.over_the_top(seat.point, angle)
        swing, spin = rng.uniform(0.0, TAU), rng.uniform(0.7, 1.5)
        high = top[-1].z
        wander = rng.uniform(0.02, 0.09)

        def bearing(z):
            aside = t_smooth((high - z) / max(high - 4.9, 0.4))
            free = clamp((high - z) / 0.6)
            return lerp(angle, lane, aside) + free * wander * math.sin(spin * z + swing)

        down = pier.descent(bearing, high - 0.12, 0.75)
        if len(down) < 9:
            continue
        thick = size * rng.choice((0.08, 0.11, 0.15, 0.21))
        out = heading(bearing(0.8))
        spread = pier.over_ground(down[-1], out, rng.uniform(0.3, 1.7), rng)
        points = ([crown + heading(angle) * (0.04 * size)] + top + down + spread)
        points = smoothed(points, 3)
        normals = []
        for i, p in enumerate(points):
            flat = (p - Vector((axis[0], axis[1], p.z))).normalized()
            level = i < len(top) or i > len(top) + len(down)
            normals.append((flat * (0.35 if level else 1.0)
                            + UP * (1.0 if level else 0.0)).normalized())
        normals = [n.normalized() for n in smoothed(normals, 2)]
        count = len(points)
        knots = [rng.uniform(0.80, 1.22) for _ in range(count // 3 + 2)]

        def radius(i):
            s = i / (count - 1)
            knot = lerp(knots[i // 3], knots[i // 3 + 1], (i % 3) / 3)
            return thick * knot * lerp(1.2, 0.55, s) * clamp(5.0 * (1.0 - s), 0.15, 1.0)

        g.tube(points, [radius(i) for i in range(count)], 6, normals=normals, flat=0.9,
               shape=lambda a, _: 1.0 + 0.10 * math.cos(2 * a + swing))
        grown.append((lane, bearing, high, thick))

    # Where roots cross they fuse: thinner ones run aslant between neighbours.
    grown.sort(key=lambda root: root[0])
    for (_, near, high, thick), (_, far, other, _) in zip(grown, grown[1:]):
        if far(3.0) - near(3.0) > 0.7:
            continue
        for _ in range(2):
            z0 = rng.uniform(1.4, min(high, other) - 0.6)
            z1 = z0 - rng.uniform(0.3, 0.9)
            link = [pier.surface(lerp(near(z0), far(z1), s / 5), lerp(z0, z1, s / 5))
                    for s in range(6)]
            if all(link):
                r = 0.32 * thick + 0.012
                g.tube(smoothed([p[0] for p in link], 1), [1.2 * r, r, 0.9 * r, 0.9 * r, r,
                                                           1.2 * r], 5)

    lean = Vector((-0.25, 0.15, 1.0)) * height
    middle = crown + lean * 0.45
    fluted = [seat.point - UP * 0.1, crown, crown.lerp(middle, 0.5), middle]
    g.tube(fluted, [0.46 * size, 0.36 * size, 0.27 * size, 0.22 * size], 12,
           [0, 0, 0.02, 0.05],
           shape=lambda a, k: 1.0 + 0.20 * math.cos(5 * a + 1.0) / (1 + k), repeat=2)

    for b in range(6):
        angle = 2.4 * b + 0.6
        out = height * (0.12 if b == 0 else rng.uniform(0.38, 0.58))
        centre = middle + heading(angle) * out + UP * (height * rng.uniform(0.25, 0.52))
        elbow = middle.lerp(centre, 0.5) + UP * (0.08 * height)
        g.tube(smoothed([middle - UP * 0.1, elbow, centre], 1),
               [0.17 * size, 0.10 * size, 0.03 * size], 6, [0.05, 0.15, 0.35])
        spread = height * rng.uniform(0.20, 0.27)
        crown_blob(g, rng, centre, (spread, spread, 0.6 * spread),
                   max(8, round(24 * quality)), "canopy" if b % 2 else "fine", 1.05, 0.4,
                   1.0)
        for _ in range(3):
            top = elbow.lerp(centre, rng.uniform(0.0, 0.9))
            drop = rng.uniform(0.8, 2.4)
            side = heading(rng.uniform(0, TAU)) * 0.1
            g.tube([top, top + side - UP * 0.5 * drop, top - UP * drop],
                   [0.014, 0.010, 0.005], 3, [0.15, 0.35, 0.6], rng.random())
    return g


# --- Planting ---------------------------------------------------------------


class Nursery:
    """Every plant's node, numbered by its kind."""

    def __init__(self):
        self.counts = {}
        self.objects = []

    def place(self, mesh, at, yaw: float = 0.0, scale=(1.0, 1.0, 1.0), tilt=(0.0, 0.0),
              name: str = None) -> bpy.types.Object:
        if name is None:
            self.counts[mesh.name] = self.counts.get(mesh.name, 0) + 1
            name = f"{mesh.name}_{self.counts[mesh.name]:02}"
        obj = bpy.data.objects.new(name, mesh)
        obj.location = at
        obj.rotation_euler = (*tilt, yaw)
        obj.scale = scale
        bpy.context.scene.collection.objects.link(obj)
        self.objects.append(obj)
        return obj


def hang_vines(ruin: Ruin, make, nursery: Nursery, rng, quality: float) -> None:
    """Curtains of vines, in clumps, wherever the stone drops away."""
    meshes = [vine_mesh(make(), random.Random(f"vine{k}"), length, flowers)
              .mesh(f"Vine{'ABCDEFG'[k]}")
              for k, (length, flowers) in enumerate(
                  ((0.7, 0), (1.1, 0), (1.6, 0), (2.2, 0), (3.0, 0), (1.3, 4), (2.1, 5)))]
    lengths = (0.7, 1.1, 1.6, 2.2, 3.0, 1.3, 2.1)
    hung = []
    for _ in range(round(26000 * quality)):
        x, y = rng.uniform(-13.2, 13.2), rng.uniform(-14.6, 13.4)
        if noise.noise(Vector((0.42 * x, 0.42 * y, 7.3))) < 0.06:
            continue
        top = ruin.below(x, y)
        if top is None or top.point.z < 2.2 or top.normal.z < 0.5:
            continue
        angle = TAU * rng.randrange(8) / 8
        out = heading(angle)
        next_to = ruin.cast(top.point + UP * 0.35 + out * 0.2, -UP)
        room = top.point.z - (next_to.point.z if next_to else 0.0)
        if room < 1.0 or any((p - top.point).length < 0.17 for p in hung):
            continue
        brink = ruin.cast(top.point + out * 0.3 - UP * 0.12, -out, 0.3)
        at = Vector((*(brink.point if brink else top.point + out * 0.1).xy, top.point.z))
        fits = [k for k, length in enumerate(lengths) if length < room - 0.25]
        if not fits:
            continue
        pick = rng.choice([k for k in fits if k < 5 or rng.random() < 0.35] or fits)
        spots = [at + out * 0.05 - UP * (0.2 * k) for k in range(int(lengths[pick] / 0.2))]
        if any(ruin.protects(p, 0.2) for p in spots) and (
                abs(x) < 6.9 and y > 8.0 or rng.random() < 0.86):
            continue
        if any(ruin.in_the_way(p, 0.6) for p in spots[::3]):
            continue
        hung.append(top.point)
        nursery.place(meshes[pick], at, angle + rng.uniform(-0.25, 0.25),
                      (1.0, 1.0, rng.uniform(0.85, 1.1)))


def plant_court(ruin: Ruin, make, nursery: Nursery, rng, quality: float) -> None:
    ferns = [fern(make(), random.Random(f"fern{k}"), n, size).mesh(f"Fern{'ABC'[k]}")
             for k, (n, size) in enumerate(((9, 0.68), (11, 0.95), (6, 0.46)))]
    broad = [broad_plant(make(), random.Random("ear"), 9, 0.75, "heart", 0.55)
             .mesh("ElephantEar"),
             broad_plant(make(), random.Random("lance"), 11, 0.35, "lance", 0.62)
             .mesh("LancePlant")]
    tufts = [grass_tuft(make(), random.Random(f"tuft{k}"), size).mesh(f"Tuft{'AB'[k]}")
             for k, size in enumerate((0.26, 0.42))]
    fungi = [mushrooms(make(), random.Random(f"cap{k}"), n).mesh(f"Mushrooms{'AB'[k]}")
             for k, n in enumerate((6, 9))]
    planted = {"fern": [], "broad": [], "tuft": [], "fungus": []}

    def crowded(kind, point, room):
        return any((p - point).length < room for p in planted[kind])

    def put(kind, meshes, spot, low, high):
        planted[kind].append(spot.point)
        size = rng.uniform(low, high)
        tilt = (0.35 * -spot.normal.y, 0.35 * spot.normal.x)
        nursery.place(rng.choice(meshes), spot.point - UP * 0.02, rng.uniform(0, TAU),
                      (size, size, size), tilt)

    for _ in range(round(5200 * quality)):
        x, y = rng.uniform(-13.6, 13.6), rng.uniform(-23.0, 12.3)
        spot = ruin.below(x, y, 14.0 if rng.random() < 0.45 else 3.0)
        if spot is None or spot.normal.z < 0.72 or spot.point.z < 0.12:
            continue
        point = spot.point
        if ruin.protects(point, 0.3) or ruin.in_the_way(point, 1.25):
            continue
        aisle = abs(x) < 2.3 and y < -5.0
        stairs = 2.2 < abs(x) < 4.5 and y > 8.6
        shut = ruin.hollow(point, 0.95)
        high = point.z > 0.9
        chance = shut ** 1.4 + (0.25 if high else 0.0)
        outside = y < -14.3 and abs(x) > 1.8
        if point.z < 0.31 or outside:
            chance += 0.8 if outside else 0.35
        if (aisle and not outside) or stairs:
            chance *= 0.12

        kind = rng.random()
        if kind < 0.42:
            if rng.random() < chance and not crowded("fern", point, 0.85):
                put("fern", ferns[2:] if high or aisle else ferns, spot, 0.75, 1.3)
        elif kind < 0.55:
            if (rng.random() < chance and (shut > 0.35 or outside) and not high and not aisle
                    and not crowded("broad", point, 1.5)):
                put("broad", broad, spot, 0.75, 1.3)
        elif kind < 0.93:
            if rng.random() < 0.10 + chance and not crowded("tuft", point, 0.7):
                put("tuft", tufts, spot, 0.6, 1.2)
        elif shut > 0.5 and not high and not aisle and not crowded("fungus", point, 3.4):
            put("fungus", fungi, spot, 0.9, 1.7)
    print("court: " + ", ".join(f"{len(v)} {k}" for k, v in planted.items()))


def float_lilies(t, ruin: Ruin, make, nursery: Nursery, rng, quality: float) -> None:
    pads = [(r, lily_pad(make(), random.Random(f"pad{k}"), r).mesh(f"LilyPad{'ABC'[k]}"))
            for k, r in enumerate((0.21, 0.30, 0.40))]
    flowers = [lotus(make(), random.Random(f"lotus{k}"), 0.23, opening)
               .mesh(f"Lotus{'AB'[k]}") for k, opening in enumerate((0.95, 0.35))]
    clusters = ((-3.3, -0.4, 1.15, 13),(3.5, 6.9, 1.1, 13), (-3.5, 7.9, 1.0, 9),
                (3.6, 3.4, 0.8, 8), (3.5, -2.5, 0.8, 7), (-3.6, -2.6, 0.8, 7),
                (-3.7, 4.9, 0.7, 6))
    floating, blooms = [], 0

    def fits(at, r):
        if ruin.in_the_way(at, r + 0.55):
            return False
        if any((at - p).length < 0.93 * (r + q) for p, q in floating):
            return False
        if abs(at.x) > t.POOL_HALF_WIDTH - r - 0.03 or at.y > t.POOL_FAR - r - 0.03:
            return False
        ring = [at] + [at + heading(TAU * k / 6) * r for k in range(6)]
        depths = [ruin.below(p.x, p.y, 1.2) for p in ring]
        return all(hit is not None and hit.point.z < -0.12 for hit in depths)

    for x, y, spread, count in clusters:
        middle = Vector((x, y, 0.0))
        found = 0
        for _ in range(400):
            if found >= round(count * quality):
                break
            r, mesh = rng.choice(pads)
            size = rng.uniform(0.75, 1.1)
            at = middle + heading(rng.uniform(0, TAU)) * (spread * rng.random() ** 0.7)
            if not fits(at, r * size):
                continue
            floating.append((at.copy(), r * size))
            found += 1
            nursery.place(mesh, at + UP * rng.uniform(0.004, 0.01), rng.uniform(0, TAU),
                          (size, size, size), name=f"LilyPad_{len(floating):02}")
        for index in range(1 + (count > 8)):
            for _ in range(200):
                at = middle + heading(rng.uniform(0, TAU)) * (0.8 * spread * rng.random())
                if fits(at, 0.09):
                    floating.append((at.copy(), 0.10))
                    blooms += 1
                    size = rng.uniform(0.85, 1.2)
                    nursery.place(flowers[index if rng.random() < 0.8 else 0], at,
                                  rng.uniform(0, TAU), (size, size, size),
                                  name=f"LotusFlower_{blooms:02}")
                    break
    print(f"pool: {len(floating) - blooms} pads, {blooms} flowers")


def add_plants(temple, m, seed: int = 1, quality: float = 1.0) -> list:
    """Grow the jungle over the scene's stone. temple: SunkenTemple.py's
    globals as a namespace; m: its Materials. Returns the plants' objects."""
    def rng(name: str) -> random.Random:
        return random.Random(f"{seed}/{name}")

    atlas, materials = make_materials(temple, m, seed)
    leaves = Leaves(atlas)
    ruin = Ruin(temple)
    nursery = Nursery()

    def make() -> Growth:
        return Growth(leaves, materials)

    ivy = grow_ivy(ruin, make(), rng("ivy"), quality)
    nursery.place(ivy.mesh("Ivy"), (0, 0, 0), name="Ivy")
    pier = temple.GATE_HALF_OPENING + 0.5 * temple.PIER_WIDTH
    fig = strangler_fig(make(), ruin, rng("fig"), (pier, temple.GATE_Y, 0.0),
                        (3.35, -13.25), 4.6, 34, 1.15, quality)
    nursery.place(fig.mesh("StranglerFig"), (0, 0, 0), name="StranglerFig")
    hang_vines(ruin, make, nursery, rng("vines"), quality)
    plant_court(ruin, make, nursery, rng("court"), quality)
    float_lilies(temple, ruin, make, nursery, rng("lilies"), quality)
    plant_jungle(temple, make, nursery.place, rng("jungle"), quality)

    triangles = {}
    for obj in nursery.objects:
        kind = obj.name.split("_")[0]
        triangles[kind] = triangles.get(kind, 0) + len(obj.data.polygons)
    print(f"plants: {sum(triangles.values())} triangles in {len(nursery.objects)} nodes: "
          + ", ".join(f"{k} {n}" for k, n in sorted(triangles.items())))
    return nursery.objects
