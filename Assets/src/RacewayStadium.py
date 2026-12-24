"""The Raceway circuit's stadium: stands, crowd, pits, gantries and boards (CC0).

RacewayCircuit.py calls `build(c, m)` with its own globals as `c` and its
Materials as `m`; nothing here runs alone. Every name, brand and team is
fictional.

Repeated things (a 38 m section of the grandstand, a garage, a spectator) are
one mesh placed many times, which the circuit's export hook gathers into one
instanced node for each mesh. A module's x runs along the road and its y away
from the front it shows, except the pit building's, which is in world axes.

People face their own +x with their feet at the origin. Lettering is Blender's
Inter font drawn into the `Signs` atlas; what glows is in the `Glow` atlas,
which the materials Screens and LitInterior also emit.
"""

import math
import os
from functools import cache

import bpy
import numpy as np

UP = (0.0, 0.0, 1.0)

# The grandstand, in metres: a section holds four blocks of seats, and each
# tier is (y of its first row, height of it, rows, depth of a row, its rise).
SECTION, SECTIONS, BLOCK, AISLE = 38.4, 9, 9.6, 1.2
SEATS_ACROSS, SEAT_PITCH = 14, 0.6
LOWER, UPPER = (1.9, 1.55, 12, 0.85, 0.38), (11.2, 10.2, 11, 0.85, 0.52)
MAIN_AT = (-213.0, 16.0)
ROOF_FRONT, ROOF_BACK = (1.5, 21.6), (24.2, 19.2)

BLEACHER = 14.0
BLEACHER_ROWS, BLEACHER_DEPTH, BLEACHER_RISE, BLEACHER_LOW = 14, 0.8, 0.40, 1.7

GARAGE, GARAGES, GARAGE_FROM, FACADE = 9.0, 27, -150.0, -28.0


def linear(code: str):
    value = np.array([int(code[k:k + 2], 16) for k in (0, 2, 4)]) / 255.0
    return tuple(np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4))


WHITE, CREAM, BLACK = linear("F2F2EE"), linear("E9E4D4"), linear("131417")
GREY, DARK, PALE = linear("8C9094"), linear("33373C"), linear("C9CCCE")
NAVY, BLUE, RED = linear("10244F"), linear("1C4FA8"), linear("C01822")
GREEN, YELLOW, ORANGE = linear("0E5C3A"), linear("F5B800"), linear("F0600F")
TEAL, PLUM = linear("0B7F86"), linear("5B1F4E")

BRANDS = [("NORVANE OIL", ORANGE, WHITE, 0.18), ("TORVANE", NAVY, WHITE, 0.0),
          ("HALDRIX", WHITE, RED, 0.2), ("OSTREL", BLACK, YELLOW, 0.0),
          ("KARDINE", GREEN, WHITE, 0.0), ("BRENWICK TYRES", YELLOW, BLACK, 0.15),
          ("AUREVO", TEAL, WHITE, 0.0), ("KORVEX", RED, WHITE, 0.22),
          ("TARNWOOD CIRCUIT", WHITE, NAVY, 0.0), ("SOLVANTE", BLUE, WHITE, 0.12),
          ("QUINTARA AIR", CREAM, PLUM, 0.0), ("MIRADON", DARK, WHITE, 0.0)]
TEAMS = [("MERIDIAN RACING", linear("0B2E9E"), WHITE), ("VANTOR WORKS", linear("B80F1A"), WHITE),
         ("HALCYON MOTORSPORT", YELLOW, BLACK), ("KESTREL ENDURANCE", linear("0A3B24"), WHITE),
         ("ORDELL AUTOSPORT", ORANGE, BLACK), ("NORTHMOOR RACING", linear("5E6A74"), WHITE),
         ("CASTELAN CORSE", linear("7E1230"), CREAM), ("LUMEN TEAM", TEAL, WHITE)]


# --- Atlases ----------------------------------------------------------------


@cache
def lettering(text: str, weight: float):
    """A line of text as triangles, its box from (0, 0), and the box's size."""
    path = os.path.join(bpy.utils.system_resource("DATAFILES"), "fonts", "Inter.woff2")
    font = bpy.data.fonts.load(path, check_existing=True)
    curve = bpy.data.curves.new("Lettering", "FONT")
    curve.font, curve.body = font, text
    curve.resolution_u, curve.fill_mode, curve.space_character = 4, "FRONT", 1.03 + 1.6 * weight
    thing = bpy.data.objects.new("Lettering", curve)
    bpy.context.scene.collection.objects.link(thing)
    mesh = thing.to_mesh()
    mesh.calc_loop_triangles()
    points = np.array([v.co[:2] for v in mesh.vertices])
    triangles = np.array([t.vertices[:] for t in mesh.loop_triangles])
    thing.to_mesh_clear()
    bpy.data.objects.remove(thing)
    bpy.data.curves.remove(curve)
    points = points - points.min(0)
    return points, triangles, points.max(0)


class Atlas:
    """A square picture in linear light, drawn in pixels from its top left."""

    FINE = 4

    def __init__(self, size: int, ground):
        self.size = size
        self.pixels = np.empty((size, size, 3), np.float32)
        self.pixels[:] = ground
        self.regions = {}

    def region(self, name: str, x, y, w, h, colour=None):
        self.regions[name] = (x, y, w, h)
        if colour is not None:
            self.fill(x, y, w, h, colour)
        return x, y, w, h

    def fill(self, x, y, w, h, colour, share=1.0) -> None:
        x0, y0, x1, y1 = (int(round(v)) for v in (x, y, x + w, y + h))
        part = self.pixels[max(y0, 0):max(y1, 0), max(x0, 0):max(x1, 0)]
        part += (np.asarray(colour, np.float32) - part) * share

    def fade(self, x, y, w, h, top, bottom) -> None:
        down = np.linspace(0.0, 1.0, int(h))[:, None, None]
        self.pixels[int(y):int(y) + int(h), int(x):int(x) + int(w)] = (
            np.asarray(top) * (1.0 - down) + np.asarray(bottom) * down)

    def triangles(self, points, triangles, colour, grow: float = 0.0) -> None:
        """grow: pixels the shape is thickened by, all round."""
        margin = 1 + math.ceil(grow)
        low = np.maximum(np.floor(points.min(0)).astype(int) - margin, 0)
        high = np.minimum(np.ceil(points.max(0)).astype(int) + margin, self.size)
        wide, tall = (high - low) * self.FINE
        cover = np.zeros((tall, wide), bool)
        fine = (points - low) * self.FINE
        for corners in fine[triangles]:
            x0, y0 = np.maximum(np.floor(corners.min(0)).astype(int), 0)
            x1, y1 = np.minimum(np.ceil(corners.max(0)).astype(int) + 1, (wide, tall))
            if x1 <= x0 or y1 <= y0:
                continue
            x, y = np.arange(x0, x1) + 0.5, np.arange(y0, y1)[:, None] + 0.5
            sides = [(b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])
                     for a, b in zip(corners, np.roll(corners, -1, 0))]
            cover[y0:y1, x0:x1] |= (np.min(sides, 0) >= 0) | (np.max(sides, 0) <= 0)
        if grow:
            thin = cover.copy()
            for reach in np.arange(1.0, grow * self.FINE + 0.99, 1.5):
                for angle in np.linspace(0.0, math.tau, 16, endpoint=False):
                    cover |= np.roll(thin, (round(reach * math.sin(angle)),
                                            round(reach * math.cos(angle))), (0, 1))
        share = cover.reshape(tall // self.FINE, self.FINE, wide // self.FINE,
                              self.FINE).mean(axis=(1, 3))[..., None]
        part = self.pixels[low[1]:high[1], low[0]:high[0]]
        part += (np.asarray(colour, np.float32) - part) * share

    def polygon(self, points, colour) -> None:
        """A convex one."""
        count = len(points)
        self.triangles(np.asarray(points, float),
                       np.array([(0, k, k + 1) for k in range(1, count - 1)]), colour)

    def text(self, x, y, w, h, text, colour, weight=0.022, slant=0.0, align=0.5) -> None:
        """As large as fits the box."""
        points, triangles, size = lettering(text, weight)
        wide = size[0] + abs(slant) * size[1]
        scale = min(w / wide, h / size[1])
        across = points[:, 0] + slant * points[:, 1]
        px = x + (w - wide * scale) * align + across * scale
        py = y + 0.5 * (h + size[1] * scale) - points[:, 1] * scale
        self.triangles(np.stack([px, py], 1), triangles, colour, weight * scale)

    def uv(self, name: str, a, b):
        """Texture coordinates a of the way right and b up a region."""
        x, y, w, h = self.regions[name]
        return np.stack([(x + 0.5 + np.asarray(a) * (w - 1)) / self.size,
                         1.0 - (y + h - 0.5 - np.asarray(b) * (h - 1)) / self.size], -1)


def draw_signs() -> Atlas:
    atlas = Atlas(2048, GREY)
    for k, (name, ground, ink, slant) in enumerate(BRANDS):
        x, y, w, h = atlas.region(f"board{k}", (k % 2) * 1024, (k // 2) * 170, 1024, 170, ground)
        badge = k in (1, 4, 6, 9)
        room = 170 if badge else 130 if slant else 60
        atlas.text(x + room, y + 36, w - room - 60, h - 72, name, ink, 0.03, slant)
        if badge:
            middle = (x + 100, y + 85)
            for r, colour in ((52, ink), (36, ground), (20, ink)):
                atlas.polygon([(middle[0] + r * math.cos(a), middle[1] + r * math.sin(a))
                               for a in np.linspace(0, math.tau, 6 if k % 3 else 28,
                                                    endpoint=False)], colour)
        elif slant:
            for j in range(3):
                left = x + 14 + 20 * j
                atlas.polygon([(left, y + 170), (left + 10, y + 170), (left + 44, y),
                               (left + 34, y)], ink)

    for k, (name, ground, ink) in enumerate(TEAMS):
        x, y, w, h = atlas.region(f"team{k}", (k % 4) * 512, 1024 + (k // 4) * 64, 512, 64, ground)
        atlas.text(x + 20, y + 16, w - 40, h - 32, name, ink, 0.02)
    for k in range(16):
        x, y, w, h = atlas.region(f"number{k + 1}", k * 128, 1152, 128, 128, NAVY)
        atlas.fill(x + 6, y + 6, w - 12, h - 12, WHITE)
        atlas.text(x + 14, y + 26, w - 28, h - 52, str(k + 1), NAVY, 0.03)
    x, y, w, h = atlas.region("circuit", 0, 1280, 2048, 128, NAVY)
    atlas.fill(x, y + 112, w, 16, RED)
    atlas.text(x + 60, y + 24, w - 120, 68, "TARNWOOD  GRAND PRIX  CIRCUIT", WHITE, 0.025)
    x, y, w, h = atlas.region("start", 0, 1408, 1024, 128, RED)
    for side in (0, 1):
        for row in range(4):
            for column in range(6):
                atlas.fill(x + side * (w - 192) + column * 32, y + row * 32, 32, 32,
                           WHITE if (row + column) % 2 else BLACK)
    atlas.text(x + 220, y + 26, w - 440, 76, "START / FINISH", WHITE, 0.03)
    x, y, w, h = atlas.region("lap", 1024, 1408, 1024, 128, NAVY)
    atlas.text(x + 40, y + 28, w - 80, 72, "TARNWOOD 6 HOURS", WHITE, 0.03, 0.15)

    for k, metres in enumerate((150, 100, 50)):
        x, y, w, h = atlas.region(f"distance{metres}", 192 * k, 1536, 192, 256, WHITE)
        atlas.text(x + 16, y + 34, w - 32, 78, str(metres), BLACK, 0.03)
        for j in range(3 - k):
            atlas.polygon([(x + 20, y + 178 + 25 * j), (x + 20, y + 162 + 25 * j),
                           (x + 172, y + 148 + 25 * j), (x + 172, y + 164 + 25 * j)], RED)
    stripes = [(NAVY, WHITE, RED), (YELLOW, BLACK, YELLOW), (WHITE, GREEN, WHITE),
               (RED, WHITE, RED), (BLUE, YELLOW, BLUE), (WHITE, ORANGE, BLACK)]
    for k, colours in enumerate(stripes):
        x, y, w, h = atlas.region(f"flag{k}", 576 + 245 * k, 1536, 245, 128)
        for j, colour in enumerate(colours):
            if k % 2:
                atlas.fill(x + j * w / 3, y, w / 3 + 1, h, colour)
            else:
                atlas.fill(x, y + j * h / 3, w, h / 3 + 1, colour)
    for k, (text, ground, ink) in enumerate((
            ("GO 27", NAVY, WHITE), ("VANTOR", RED, WHITE), ("63", YELLOW, BLACK),
            ("KESTREL", GREEN, WHITE), ("MEDICAL", WHITE, RED), ("MARSHAL", ORANGE, WHITE))):
        x, y, w, h = atlas.region(f"cloth{k}", 576 + 245 * k, 1664, 245, 128, ground)
        atlas.text(x + 18, y + 34, w - 36, h - 68, text, ink, 0.03)
    for k in range(2):
        name, ground, ink = TEAMS[k]
        x, y, w, h = atlas.region(f"truck{k}", 1024 * k, 1792, 1024, 256, ground)
        atlas.polygon([(x + 640, y + 256), (x + 740, y + 256), (x + 900, y), (x + 800, y)], WHITE)
        atlas.polygon([(x + 770, y + 256), (x + 810, y + 256), (x + 970, y), (x + 930, y)],
                      ORANGE if k == 0 else BLACK)
        atlas.text(x + 40, y + 70, 570, 90, name, ink, 0.03, 0.18, 0.0)
        atlas.text(x + 40, y + 190, 300, 30, "NORVANE OIL  /  TORVANE", ink, 0.02, 0.0, 0.0)
    return atlas


def silhouettes(atlas: Atlas, rng, x, y, w, h, count, tones) -> None:
    """People from the waist up along the foot of a lit room."""
    for _ in range(count):
        tall = h * rng.uniform(0.34, 0.5)
        middle = x + rng.uniform(0.02, 0.98) * w
        tone = np.asarray(tones[int(rng.integers(len(tones)))]) * rng.uniform(0.3, 0.8)
        atlas.fill(middle - 0.17 * tall, y + h - 0.72 * tall, 0.34 * tall, 0.72 * tall, tone)
        head = np.linspace(0.0, math.tau, 10, endpoint=False)
        atlas.polygon([(middle + 0.11 * tall * math.cos(a),
                        y + h - 0.86 * tall + 0.14 * tall * math.sin(a)) for a in head],
                      np.asarray(linear("B98A6B")) * rng.uniform(0.3, 0.9))


def draw_screen(atlas: Atlas, x, y, w, h) -> None:
    """The broadcast: a car on the straight, the order and the lap."""
    atlas.fade(x, y, w, 250, linear("6FA3D8"), linear("F3D9B0"))
    rng = np.random.default_rng(5)
    for left in range(0, w, 32):
        tall = 50 + 24 * math.sin(left / 90.0) + rng.uniform(0, 18)
        atlas.fill(x + left, y + 250 - tall, 32, tall, linear("2E4A30"))
    atlas.fade(x, y + 250, w, h - 250, linear("7F8A58"), linear("4C5E33"))
    atlas.polygon([(x + 430, y + 250), (x + 560, y + 250), (x + 1010, y + h), (x + 40, y + h)],
                  linear("5A5C60"))
    for a, b in (((436, 440), (90, 64)), ((550, 554), (986, 960))):
        atlas.polygon([(x + a[0], y + 250), (x + a[1], y + 250), (x + b[0], y + h),
                       (x + b[1], y + h)], WHITE)
    atlas.polygon([(x + 640, y + 205), (x + w, y + 90), (x + w, y + 260), (x + 640, y + 246)],
                  linear("8D99A8"))
    for px, py, size, paint in ((420, 290, 0.55, YELLOW), (600, 420, 1.35, linear("1A49D8"))):
        def part(points, colour):
            atlas.polygon([(x + px + a * size, y + py + b * size) for a, b in points], colour)
        part([(-125, 62), (125, 62), (115, 84), (-115, 84)], (0.01, 0.01, 0.01))
        part([(-110, 66), (-70, 66), (-70, 92), (-110, 92)], (0.012, 0.012, 0.012))
        part([(70, 66), (110, 66), (110, 92), (70, 92)], (0.012, 0.012, 0.012))
        part([(-120, 10), (120, 10), (124, 66), (-124, 66)], paint)
        part([(-78, -38), (78, -38), (104, 12), (-104, 12)], linear("1B222A"))
        part([(-74, -48), (74, -48), (80, -36), (-80, -36)], paint)
        part([(-20, 10), (20, 10), (26, 58), (-26, 58)], WHITE)
        part([(-70, 40), (70, 40), (60, 60), (-60, 60)], (0.01, 0.01, 0.012))
        for side in (-1, 1):
            part([(side * 74, 20), (side * 114, 16), (side * 114, 34), (side * 80, 36)],
                 (1.0, 1.0, 0.9))
    atlas.fill(x + 24, y + 24, 250, 396, linear("0C1220"), 0.88)
    atlas.fill(x + 24, y + 24, 250, 46, RED)
    atlas.text(x + 34, y + 36, 230, 22, "LAP 14 / 32", WHITE)
    order = [("27", "MERIDIAN"), ("8", "VANTOR"), ("63", "HALCYON"), ("114", "KESTREL"),
             ("41", "ORDELL"), ("19", "NORTHMOOR"), ("5", "CASTELAN"), ("77", "LUMEN")]
    for k, (number, name) in enumerate(order):
        top = y + 80 + 42 * k
        atlas.fill(x + 32, top, 8, 34, TEAMS[k][1])
        atlas.text(x + 46, top + 8, 22, 18, str(k + 1), WHITE)
        atlas.text(x + 76, top + 8, 40, 18, number, YELLOW, align=0.0)
        atlas.text(x + 124, top + 8, 140, 18, name, WHITE, align=0.0)
    atlas.fill(x + 620, y + h - 74, 380, 50, linear("0C1220"), 0.88)
    atlas.text(x + 636, y + h - 60, 348, 22, "TARNWOOD 6 HOURS", WHITE)
    atlas.fill(x + w - 130, y + 24, 106, 36, RED)
    atlas.text(x + w - 120, y + 32, 86, 20, "LIVE", WHITE, 0.03)


def draw_glow() -> Atlas:
    atlas = Atlas(2048, (0.0, 0.0, 0.0))
    rng = np.random.default_rng(17)
    draw_screen(atlas, *atlas.region("screen", 0, 0, 1024, 576))

    for k in range(3):
        x, y, w, h = atlas.region(f"garage{k}", 1024 + 512 * (k % 2), 256 * (k // 2), 512, 256)
        atlas.fade(x, y, w, h, linear("F4F5F2"), linear("9FA6AB"))
        paint = (linear("0B2E9E"), linear("B80F1A"), DARK)[k]
        atlas.fill(x, y + 60, w, 26, paint)
        atlas.text(x + 60, y + 20, 392, 28, ("PIT CREW ONLY", "RACE CONTROL CH 4", "BRENWICK TYRES")[k],
                   paint)
        for j in range(8):
            left = x + 10 + 62 * j
            if (j + k) % 3 == 0:
                for row in range(3):
                    for column in range(2):
                        atlas.fill(left + 2 + 28 * column, y + 108 + 48 * row, 26, 44, BLACK)
                        atlas.fill(left + 10 + 28 * column, y + 118 + 48 * row, 10, 24, GREY)
            elif (j + k) % 3 == 1:
                tone = (RED, BLUE, DARK, ORANGE)[int(rng.integers(4))]
                atlas.fill(left, y + 150, 56, 106, tone)
                for row in range(6):
                    atlas.fill(left + 4, y + 158 + 16 * row, 48, 2, BLACK)
                atlas.fill(left + 6, y + 104, 44, 34, linear("111820"))
                for row in range(4):
                    atlas.fill(left + 10, y + 109 + 7 * row, rng.uniform(12, 34), 3,
                               (linear("7DE08A"), WHITE, YELLOW)[row % 3])
            else:
                atlas.fill(left, y + 100, 56, 3, DARK)
                atlas.fill(left, y + 140, 56, 3, DARK)
                for column in range(6):
                    tall = rng.uniform(12, 30)
                    atlas.fill(left + 2 + 9 * column, y + 140 - tall, 7, tall,
                               (RED, YELLOW, BLUE, GREY)[int(rng.integers(4))])
                atlas.fill(left, y + 170, 56, 86, linear("5B6066"))

    for row in range(2):
        x, y, w, h = atlas.region(f"lounge{row}", 0, 576 + 224 * row, 2048, 224)
        atlas.fade(x, y, w, h, linear("E8C79A"), linear("7A5B40"))
        atlas.fill(x, y, w, 26, linear("FFF1DA"))
        for left in range(0, w, 128):
            atlas.fill(x + left + 20, y + 6, 88, 10, (1.0, 1.0, 0.95))
            shade = linear(("8A6B52", "C9A67E", "3D4C5C", "A8482F")[int(rng.integers(4))])
            atlas.fill(x + left + 6, y + 60, 100, 110, shade, 0.7)
            if rng.random() < 0.4:
                atlas.fill(x + left + 24, y + 70, 72, 42, linear("9CC4EA"))
        atlas.fill(x, y + 186, w, 38, linear("3A2C22"))
        silhouettes(atlas, rng, x, y, w, h, 70, (NAVY, WHITE, RED, DARK, CREAM, BLUE))

    x, y, w, h = atlas.region("control", 0, 1024, 1024, 224)
    atlas.fade(x, y, w, h, linear("A9C3D6"), linear("35424E"))
    for left in range(0, w, 64):
        for row in range(2):
            atlas.fill(x + left + 4, y + 40 + 50 * row, 56, 42, linear("0E2236"))
            atlas.fill(x + left + 8, y + 46 + 50 * row, rng.uniform(14, 48), 6, linear("6FD3F0"))
            atlas.fill(x + left + 8, y + 58 + 50 * row, rng.uniform(14, 48), 6, linear("8AE39A"))
    silhouettes(atlas, rng, x, y, w, h, 26, (WHITE, DARK, NAVY))
    for k in range(4):
        x, y, w, h = atlas.region(f"timing{k}", 1024 + 256 * k, 1024, 256, 160, linear("081019"))
        for row in range(9):
            atlas.fill(x + 8, y + 10 + 16 * row, 20, 10, (YELLOW, WHITE, GREY)[row % 3])
            atlas.fill(x + 36, y + 10 + 16 * row, rng.uniform(40, 110), 10, linear("C9D6E2"))
            atlas.fill(x + 170, y + 10 + 16 * row, 60, 10,
                       (linear("58E07C"), linear("C86BF0"), YELLOW)[int(rng.integers(3))])
    x, y, w, h = atlas.region("green", 1024, 1184, 64, 64, linear("1FE060"))
    return atlas


class Paints:
    """The stadium's materials over the circuit's."""

    def __init__(self, c, m):
        self.c = c
        self.m = m
        self.signs, self.glow = draw_signs(), draw_glow()
        self.sign = self.textured("Signs", self.signs, "sign", 0.42)
        self.lit = self.textured("LitInterior", self.glow, "albedo", 0.7, 0.55, "Glow")
        self.screen = self.textured("Screens", self.glow, "albedo", 0.25, 1.5, "Glow")
        self.cloth = self.textured("FlagCloth", self.signs, "sign", 0.85, 0.0, "Signs", True)
        self.metal = m.make("PaintedMetal", 0.38)
        self.seat = m.make("SeatPlastic", 0.46)
        self.clothes = m.make("Clothing", 0.86, specular=0.3)
        self.floor = m.make("GarageFloor", 0.22)
        self.glass = m.make("Glazing", 0.05)
        shader = self.glass.node_tree.nodes["Principled BSDF"]
        shader.inputs["Alpha"].default_value = 0.42
        self.lamp = self.glowing("LampGlow", (1.0, 0.94, 0.82), 5.0)
        self.steel, self.concrete = m.steel, m.concrete

    @staticmethod
    def shader(material):
        return material.node_tree.nodes["Principled BSDF"]

    def glowing(self, name, colour, strength):
        material = self.m.make(name, 0.3)
        self.shader(material).inputs["Emission Color"].default_value = (*colour, 1.0)
        self.shader(material).inputs["Emission Strength"].default_value = strength
        return material

    def textured(self, name, atlas, kind, roughness, glow=0.0, image_name=None,
                 two_sided=False):
        c = self.c
        image_name = image_name or name
        recipe = c.Recipe(name, None, atlas.size, atlas.size, 0, 0, (1.0, 1.0), kind=kind)
        image = bpy.data.images.get(f"{image_name}_Albedo") or c.bake_image(
            f"{image_name}_Albedo", atlas.pixels[::-1], kind, atlas.size)
        self.m.sets[name] = c.TextureSet(recipe, image)
        material = self.m.make(name, roughness, two_sided=two_sided)
        if glow:
            nodes, links = material.node_tree.nodes, material.node_tree.links
            picture = next(n for n in nodes if n.type == "TEX_IMAGE")
            links.new(picture.outputs["Color"], self.shader(material).inputs["Emission Color"])
            self.shader(material).inputs["Emission Strength"].default_value = glow
        return material


# --- Shapes -----------------------------------------------------------------


def quad(soup, material, corners, colour=WHITE, tile=4.0) -> None:
    """Four corners anticlockwise as seen from the side it shows."""
    corners = np.asarray(corners, float)
    normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
    normal /= np.linalg.norm(normal)
    axis = int(np.argmax(np.abs(normal)))
    flat = {0: (1, 2), 1: (0, 2), 2: (0, 1)}[axis]
    soup.add(material, corners, [0, 1, 2, 3], normal, corners[:, flat] / tile, colour)


def picture(soup, material, atlas, name, corners, colour=(1.0, 1.0, 1.0), part=(0, 1)) -> None:
    """A region of an atlas over four corners: bottom left, bottom right, top
    right, top left as read. part: how much of its width."""
    corners = np.asarray(corners, float)
    normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
    normal /= np.linalg.norm(normal)
    a, b = part
    soup.add(material, corners, [0, 1, 2, 3], normal,
             atlas.uv(name, [a, b, b, a], [0, 0, 1, 1]), colour)


def upright(x0, x1, y, z0, z1, facing=-1):
    """Corners of a wall along x that faces -y or +y."""
    a, b = (x0, x1) if facing < 0 else (x1, x0)
    return [(a, y, z0), (b, y, z0), (b, y, z1), (a, y, z1)]


def across(y0, y1, x, z0, z1, facing=1):
    """Corners of a wall along y that faces -x or +x."""
    a, b = (y0, y1) if facing > 0 else (y1, y0)
    return [(x, a, z0), (x, b, z0), (x, b, z1), (x, a, z1)]


def level(x0, x1, y0, y1, z, facing=1):
    a, b = (y0, y1) if facing > 0 else (y1, y0)
    return [(x0, a, z), (x1, a, z), (x1, b, z), (x0, b, z)]


def loft(soup, material, centres, radii, sides, colour) -> None:
    """Rings about the vertical, each with a depth (x) and a width (y)."""
    turn = np.linspace(0.0, math.tau, sides + 1)
    round_it = np.stack([np.cos(turn), np.sin(turn), np.zeros(sides + 1)], -1)
    centres, radii = np.asarray(centres, float), np.asarray(radii, float)
    scale = np.concatenate([radii, np.zeros((len(radii), 1))], 1)
    points = centres[:, None] + round_it[None] * scale[:, None]
    slope = -np.gradient(radii.mean(1)) / np.maximum(np.gradient(centres[:, 2]), 1e-3)
    normals = np.broadcast_to(round_it, points.shape).copy()
    normals[..., 2] = np.clip(slope, -3.0, 3.0)[:, None]
    soup.grid(material, points, normals, points[..., [1, 2]],
              np.broadcast_to(np.asarray(colour, float), points.shape),
              np.ones(points.shape[:2]), flip=True)


class Shapes:
    """The circuit's mesh helpers with the stadium's paints at hand."""

    def __init__(self, c, p: Paints):
        self.c, self.p = c, p
        self.soup = c.Soup()

    def box(self, low, high, colour=WHITE, material=None, skip=()):
        self.c.add_box(self.soup, material or self.p.metal, low, high, colour, skip=skip)

    def tube(self, a, b, radius, colour=PALE, sides=6, material=None):
        self.c.add_tube(self.soup, material or self.p.steel, [a, b], radius, sides, colour)

    def wall(self, corners, colour=WHITE, material=None):
        quad(self.soup, material or self.p.metal, corners, colour)

    def around(self, piece, span, holes, colour=WHITE, material=None):
        """A wall over span (from, to, low, high) but for its holes; piece gives
        the corners of such a span. What fills a hole is the only face there:
        a sign laid over a wall flickers with it in a long lens."""
        cuts = [sorted({edge for box in (span, *holes) for edge in box[axis:axis + 2]})
                for axis in (0, 2)]
        for a0, a1 in zip(cuts[0], cuts[0][1:]):
            for z0, z1 in zip(cuts[1], cuts[1][1:]):
                a, z = (a0 + a1) / 2, (z0 + z1) / 2
                if not any(h[0] < a < h[1] and h[2] < z < h[3] for h in holes):
                    self.wall(piece(a0, a1, z0, z1), colour, material)

    def sign(self, name, corners, part=(0, 1)):
        picture(self.soup, self.p.sign, self.p.signs, name, corners, part=part)

    def lit(self, name, corners, part=(0, 1), tint=(0.55, 0.55, 0.55)):
        picture(self.soup, self.p.lit, self.p.glow, name, corners, tint, part)

    def screen(self, name, corners):
        picture(self.soup, self.p.screen, self.p.glow, name, corners, (0.03, 0.03, 0.03))

    def lamp(self, corners):
        quad(self.soup, self.p.lamp, corners, (0.9, 0.9, 0.9))

    def rail(self, a, b, height=1.05, every=2.4, bars=(0.55, 1.0), colour=PALE):
        a, b = np.asarray(a, float), np.asarray(b, float)
        count = max(round(float(np.linalg.norm(b - a)) / every), 1)
        for share in np.linspace(0.0, 1.0, count + 1):
            foot = a + (b - a) * share
            self.tube(foot, foot + (0, 0, height), 0.022, colour, 5)
        for bar in bars:
            lift = np.array((0.0, 0.0, height * bar))
            self.tube(a + lift, b + lift, 0.022, colour, 5)

    def mesh(self, name):
        return self.c.make_mesh(name, self.soup)


# --- People -----------------------------------------------------------------

SKINS = [linear(code) for code in ("F0C8A8", "D9A07A", "A86E4A", "6E4630", "4A2E22", "E8B898")]
HAIRS = [linear(code) for code in ("1A1410", "3A2618", "6B4A2A", "B08A50", "8C8C8C", "20150F")]
TOPS = [linear(code) for code in (
    "F0F0EC", "C41A24", "173F9E", "F2B705", "1C1E22", "0D6B45", "E8651A", "7FB2DC", "D9D3C2",
    "8A2140", "3E4C5E", "E9E9E6", "2A6FB8", "B3B7BB", "F4F4F0", "D13F6A", "4B7A3A", "0F2350")]
TROUSERS = [linear(code) for code in ("22304A", "1B1C20", "6F6A5C", "3A4A66", "8D8672", "2B2B2E")]


def person(c, p: Paints, name: str, sitting: bool, arms: str, top, trousers, skin, hair,
           cap=None, holds=None, sides: int = 6, helmet: bool = False, vest=None,
           emblem=None, glasses: bool = False, sleeves: bool = False):
    """arms: lap, up, one, front, clap, cheer or sides. holds: phone, or a
    region of the signs to wave."""
    soup = c.Soup()
    cloth = p.clothes
    limb = max(sides - 2, 4)

    def tube(points, radii, colour):
        c.add_tube(soup, cloth, points, radii, limb, colour)

    hip = 0.50 if sitting else 0.93
    lean = -0.05 if sitting else 0.0
    chest = vest or top
    covered = vest is not None or helmet or sleeves
    loft(soup, cloth, [(0.0, 0, hip - 0.09), (0.0, 0, hip + 0.10), (lean, 0, hip + 0.36),
                       (lean, 0, hip + 0.50), (lean, 0, hip + 0.57)],
         [(0.12, 0.165), (0.105, 0.150), (0.125, 0.185), (0.085, 0.165), (0.04, 0.05)],
         sides, np.array([trousers, chest, chest, chest, top])[:, None])
    if emblem is not None:
        for facing in (-1, 1):
            x = lean + facing * 0.128
            quad(soup, cloth, across(-0.07, 0.07, x, hip + 0.33, hip + 0.41, facing), emblem)
    neck, head = hip + 0.55, hip + 0.705
    hx = lean + 0.02
    if helmet:
        c.add_box(soup, cloth, (hx + 0.05, -0.062, head - 0.03), (hx + 0.128, 0.062, head + 0.045),
                  (0.012, 0.012, 0.016), skip=("-x",))
    else:
        eyes = (0.012, 0.012, 0.014) if glasses else np.asarray(skin) * 0.55
        quad(soup, cloth, across(-0.045, 0.045, hx + 0.108, head + 0.006,
                                 head + (0.032 if glasses else 0.018), 1), eyes)
    tones = np.array([skin, skin, skin, skin, hair, hair])[:, None]
    loft(soup, cloth, [(hx, 0, neck - 0.03), (hx, 0, neck + 0.05), (hx + 0.01, 0, head - 0.04),
                       (hx + 0.01, 0, head + 0.03), (hx, 0, head + 0.08), (hx, 0, head + 0.11)],
         [(0.050, 0.052), (0.066, 0.060), (0.095, 0.080), (0.10, 0.085), (0.075, 0.066),
          (0.008, 0.008)], sides, tones)
    cover = np.asarray(cap if cap is not None else hair)
    grow = 0.022 if helmet else 0.0
    low = 0.13 if helmet else 0.02 if cap is not None else 0.075
    loft(soup, cloth, [(hx - 0.026 + grow, 0, head - low), (hx - 0.016, 0, head + 0.045),
                       (hx - 0.010, 0, head + 0.100 + grow), (hx - 0.010, 0, head + 0.128 + grow)],
         np.array([(0.090, 0.092), (0.108, 0.100), (0.082, 0.078), (0.008, 0.008)]) + grow,
         sides, cover)
    if cap is not None and not helmet:
        c.add_box(soup, cloth, (hx + 0.06, -0.065, head + 0.045), (hx + 0.19, 0.065, head + 0.058),
                  np.asarray(cap) * 0.7, skip=("-x",))

    for side in (-1, 1):
        y = side * 0.09
        if sitting:
            knee, foot = (0.41, side * 0.12, hip + 0.03), (0.35, side * 0.12, 0.08)
            start = (0.0, y, hip)
        else:
            knee, foot = (0.02, side * 0.10, 0.50), (0.0, side * 0.11, 0.08)
            start = (0.0, y, hip - 0.03)
        tube([start, knee, foot], (0.082, 0.062, 0.045), trousers)
        fx, fy = foot[0], foot[1]
        c.add_box(soup, cloth, (fx - 0.08, fy - 0.045, 0.0), (fx + 0.18, fy + 0.045, 0.09),
                  WHITE if sum(top) > 1.5 else DARK, skip=("-z",))

        shoulder = np.array((lean, side * 0.185, hip + 0.47))
        style = {"one": "up" if side > 0 else "lap", "wave": "up" if side < 0 else "sides"}.get(
            arms, arms)
        elbow, hand = {
            "lap": ((0.08, side * 0.24, hip + 0.22), (0.30, side * 0.10, hip + 0.10)),
            "sides": ((-0.02, side * 0.26, hip + 0.20), (0.08, side * 0.27, hip - 0.04)),
            "up": ((0.06, side * 0.33, hip + 0.66), (0.08, side * 0.27, hip + 0.94)),
            "cheer": ((0.10, side * 0.36, hip + 0.60), (0.12, side * 0.42, hip + 0.88)),
            "front": ((0.14, side * 0.23, hip + 0.32), (0.32, side * 0.05, hip + 0.66)),
            "clap": ((0.13, side * 0.25, hip + 0.28), (0.32, side * 0.03, hip + 0.44)),
        }[style]
        elbow, hand = np.array(elbow), np.array(hand)
        tube([shoulder, elbow], (0.058, 0.046), top)
        tube([elbow, hand], (0.040, 0.034), top if covered else skin)
        if holds and holds != "phone" and side < 0:
            tip = hand + (0.10, 0.0, 0.62)
            tube([hand - (0.03, 0, 0.2), tip], (0.010, 0.010), CREAM)
            waves = np.linspace(0.0, 1.0, 4)
            for a, b in zip(waves[:-1], waves[1:]):
                def at(share, z):
                    return (tip[0] + 0.05 * math.sin(share * 7.0), tip[1] - 0.62 * share,
                            tip[2] - z - 0.05 * share)
                picture(soup, p.cloth, p.signs, holds, [at(b, 0.40), at(a, 0.40), at(a, 0), at(b, 0)],
                        part=(1 - b, 1 - a))
    if holds == "phone":
        c.add_box(soup, cloth, (0.33, -0.075, hip + 0.64), (0.342, 0.075, hip + 0.72), BLACK)
    return c.make_mesh(name, soup)


def spectators(c, p: Paints):
    """(seated meshes, standing meshes)."""
    rng = c.array_rng("spectators")
    seated, standing = [], []
    poses = [(True, "lap", None)] * 6 + [(True, "clap", None)] * 2 + [
        (True, "front", "phone"), (True, "one", None), (True, "one", "flag0"),
        (True, "cheer", None), (True, "cheer", "cloth0"), (True, "sides", None),
        (False, "sides", None), (False, "clap", None), (False, "cheer", None),
        (False, "front", "phone"), (False, "one", "flag1"), (False, "cheer", "cloth2")]
    order = np.concatenate([rng.permutation(len(TOPS)) for _ in range(3)])
    swap = {"flag0": "flag3", "cloth0": "cloth1", "flag1": "flag4", "cloth2": "cloth3"}
    for k in range(2 * len(poses)):
        sitting, arms, holds = poses[k % len(poses)]
        if k >= len(poses):
            holds = swap.get(holds, holds)

        def one_of(choices):
            return choices[int(rng.integers(len(choices)))]

        mesh = person(c, p, f"Crowd_{'Seated' if sitting else 'Standing'}_{k:02d}", sitting, arms,
                      TOPS[order[k]], TROUSERS[k % len(TROUSERS)], one_of(SKINS), one_of(HAIRS),
                      one_of(TOPS) if rng.random() < 0.45 else None, holds,
                      emblem=one_of(TOPS) if rng.random() < 0.55 else None,
                      glasses=rng.random() < 0.25, sleeves=rng.random() < 0.45)
        (seated if sitting else standing).append(mesh)
    return seated, standing


def seat_people(c, people, places, yaw, share, key: str) -> int:
    """places: the seats' feet (x, y, z) in the world; share: how full."""
    rng = c.array_rng("crowd", key)
    seated, standing = people
    places = np.asarray(places)
    yaw = np.broadcast_to(yaw, (len(places),))
    count = 0
    keep = rng.random(len(places)) < share
    favour = np.array(([1.0] * 8 + [0.8, 0.5, 0.25, 0.3, 0.12, 0.9]) * 2)
    favour /= favour.sum()
    for (x, y, z), turn in zip(places[keep], yaw[keep]):
        if rng.random() < 0.10:
            mesh = standing[int(rng.integers(len(standing)))]
        else:
            mesh = seated[int(rng.choice(len(seated), p=favour))]
        shift = rng.normal(0.0, 0.035)
        c.place("Crowd_Fan", mesh,c.standing(
            x + shift * math.sin(turn), y + shift * math.cos(turn), z,
            turn + rng.normal(0.0, 0.22), rng.uniform(0.90, 1.06)))
        count += 1
    return count


# --- The grandstand ---------------------------------------------------------


def rows_of(tier):
    first, low, rows, depth, rise = tier
    return [(first + depth * k, low + rise * k) for k in range(rows)]


VOMITORY_ROWS = range(4, 8)


def section_seats():
    """The section's seats: x, y and z of each one's feet, its row and tier."""
    seats = []
    for tier, shape in enumerate((LOWER, UPPER)):
        for row, (y, z) in enumerate(rows_of(shape)):
            for block in range(4):
                for k in range(SEATS_ACROSS):
                    x = block * BLOCK + AISLE / 2 + (k + 0.5) * SEAT_PITCH
                    if tier == 0 and row in VOMITORY_ROWS and abs(x - 2 * BLOCK) < 1.8:
                        continue
                    seats.append((x, y + 0.49, z, row, tier))
    return np.array(seats)


def add_seats(soup, material, places, colours) -> None:
    """Tip-up seats: a pan and a back of six quads each to its own place."""
    w = 0.235
    shape = [((-w, -0.16, 0.44), (w, -0.16, 0.44), (w, 0.24, 0.41), (-w, 0.24, 0.41), 1.0),
             ((-w, -0.17, 0.37), (w, -0.17, 0.37), (w, -0.16, 0.44), (-w, -0.16, 0.44), 0.8),
             ((-w, 0.24, 0.41), (w, 0.24, 0.41), (w, 0.32, 0.84), (-w, 0.32, 0.84), 1.0),
             ((-w, 0.32, 0.84), (w, 0.32, 0.84), (w, 0.36, 0.82), (-w, 0.36, 0.82), 1.0),
             ((w, 0.29, 0.38), (-w, 0.29, 0.38), (-w, 0.36, 0.82), (w, 0.36, 0.82), 0.7),
             ((w, 0.24, 0.41), (w, 0.29, 0.38), (w, 0.36, 0.82), (w, 0.32, 0.84), 0.8),
             ((-w, 0.29, 0.38), (-w, 0.24, 0.41), (-w, 0.32, 0.84), (-w, 0.36, 0.82), 0.8)]
    count = len(places)
    for *corners, shade in shape:
        corners = np.array(corners)
        normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
        normal /= np.linalg.norm(normal)
        points = (places[:, None] + corners[None]).reshape(-1, 3)
        soup.add(material, points, np.arange(count * 4).reshape(-1, 4), normal, points[:, :2],
                 np.repeat(colours * shade, 4, axis=0))


def add_terrace(g: Shapes, tier, x0, x1) -> None:
    first, low, rows, depth, rise = tier
    for row, (y, z) in enumerate(rows_of(tier)):
        shade = np.array((0.74, 0.73, 0.70))
        g.wall(level(x0, x1, y, y + depth, z), shade, g.p.concrete)
        g.wall(upright(x0, x1, y, z - rise, z), shade * 0.9, g.p.concrete)


def section_mesh(c, p, name: str, accent):
    g = Shapes(c, p)
    seats = section_seats()
    rng = c.array_rng(name)
    tone = np.array(NAVY)[None] * rng.uniform(0.85, 1.25, (len(seats), 1))
    drift = rng.random(len(seats)) < 0.10 + 0.05 * seats[:, 3]
    tone[drift] = accent
    tone[rng.random(len(seats)) < 0.05] = linear("7E93B0")
    add_seats(g.soup, p.seat, seats[:, :3], tone)
    for tier in (LOWER, UPPER):
        add_terrace(g, tier, 0.0, SECTION)
        first, low, rows, depth, rise = tier
        for block in range(5):
            x0 = max(block * BLOCK - AISLE / 2, 0.0)
            x1 = min(block * BLOCK + AISLE / 2, SECTION)
            for row, (y, z) in enumerate(rows_of(tier)):
                if row:
                    g.box((x0, y - 0.40, z - rise), (x1, y, z - rise / 2), (0.62, 0.61, 0.58),
                          p.concrete, skip=("-z", "+y", "-x", "+x"))
                    g.wall(level(x0, x1, y - 0.40, y - 0.34, z - rise / 2 + 0.004), YELLOW)
            if 0 < block < 4 and tier is UPPER:
                end = rows - 1
                g.rail((block * BLOCK, first, low), (block * BLOCK, first + depth * end,
                                                     low + rise * end), 0.95, 2.4, (1.0,))

    # The front: a wall that carries boards, the walkway and its rail.
    for z0, z1 in ((-0.1, 0.0), (1.27, 1.55)):
        g.wall(upright(0, SECTION, 1.0, z0, z1), (0.8, 0.79, 0.76), p.concrete)
    g.wall(level(0, SECTION, 1.0, LOWER[0], 1.17), (0.7, 0.69, 0.66), p.concrete)
    g.rail((0, 1.06, 1.17), (SECTION, 1.06, 1.17), 1.1, 1.92, (0.35, 0.68, 1.0))
    wide = SECTION / 5
    for k in range(5):
        g.sign(f"board{(3 * k + 1) % 12}", upright(k * wide, (k + 1) * wide, 1.0, 0.0, 1.27))

    # A way in through the lower tier.
    x, row = 2 * BLOCK, VOMITORY_ROWS[0]
    y0, z0 = rows_of(LOWER)[row]
    y1 = y0 + 0.85 * len(VOMITORY_ROWS)
    for side in (-1, 1):
        g.box((x + side * 1.45 - 0.12, y0, z0 - 0.3), (x + side * 1.45 + 0.12, y1, z0 + 2.45),
              (0.82, 0.81, 0.78), p.concrete)
        g.rail((x + side * 1.45, y0, z0 + 2.45), (x + side * 1.45, y1, z0 + 2.45), 0.9, 1.7)
    g.box((x - 1.57, y0, z0 + 2.2), (x + 1.57, y1, z0 + 2.45), (0.82, 0.81, 0.78), p.concrete)
    g.rail((x - 1.45, y0, z0 + 2.45), (x + 1.45, y0, z0 + 2.45), 0.9, 1.4)
    g.wall(upright(x - 1.33, x + 1.33, y1 - 0.2, z0, z0 + 2.2), (0.02, 0.02, 0.022))
    g.lamp(upright(x - 0.4, x + 0.4, y1 - 0.25, z0 + 1.85, z0 + 2.0))
    g.box((x - 0.5, y0 - 0.04, z0 + 2.22), (x + 0.5, y0, z0 + 2.43), GREEN)

    # Hospitality between the tiers.
    floor, ceiling, front = 6.15, 9.45, 12.5
    g.wall(level(0, SECTION, 12.0, 16.2, floor), (0.35, 0.33, 0.31))
    g.wall(upright(0, SECTION, 12.1, 5.7, floor), (0.7, 0.7, 0.68), p.concrete)
    for k in range(2):
        g.lit(f"lounge{k}", upright(k * SECTION / 2, (k + 1) * SECTION / 2, 16.0, floor, ceiling))
    g.wall(level(0, SECTION, 11.1, 16.2, ceiling, -1), (0.78, 0.76, 0.72))
    for k in range(8):
        g.lamp(level(k * 4.8 + 0.8, k * 4.8 + 4.0, 13.6, 13.75, ceiling - 0.02, -1))
    quad(g.soup, p.glass, upright(0, SECTION, front, floor, ceiling), (0.05, 0.07, 0.08))
    for k in range(17):
        x = min(k * 2.4, SECTION - 0.06)
        g.box((x, front - 0.09, floor), (x + 0.06, front + 0.05, ceiling), DARK, skip=("-z", "+z"))
    g.box((0, front - 0.10, floor + 1.02), (SECTION, front - 0.02, floor + 1.08), DARK)

    # The upper tier's fascia, and the back of it all.
    for z0, z1 in ((9.45, 9.62), (10.89, 11.2)):
        g.wall(upright(0, SECTION, 11.1, z0, z1), WHITE)
    for k in range(5):
        g.sign(f"board{(5 * k + 2) % 12}", upright(k * wide, (k + 1) * wide, 11.1, 9.62, 10.89))
    g.rail((0, 11.16, 10.6), (SECTION, 11.16, 10.6), 0.95, 2.4, (1.0,))
    top = UPPER[1] + UPPER[2] * UPPER[4]
    back = UPPER[0] + UPPER[2] * UPPER[3]
    g.wall(level(0, SECTION, back, 22.0, top - UPPER[4]), (0.7, 0.69, 0.66), p.concrete)
    g.wall(upright(0, SECTION, 22.0, top - UPPER[4], 16.9), PALE)
    for z0, z1, colour in ((0.0, 4.2, GREY), (4.2, 5.4, WHITE), (5.4, 9.2, NAVY),
                           (9.2, 10.4, WHITE), (10.4, 16.9, PALE)):
        g.wall(upright(0, SECTION, 22.1, z0, z1, 1), colour)
    for k in range(32):
        g.box((k * 1.2, 22.1, 4.2), (k * 1.2 + 0.08, 22.32, 16.9), WHITE, skip=("-z",))
    g.wall(level(0, SECTION, 22.0, 22.32, 16.9), WHITE)
    return g.mesh(name)


def roof_z(y):
    (y0, z0), (y1, z1) = ROOF_FRONT, ROOF_BACK
    return z0 + (z1 - z0) * (y - y0) / (y1 - y0)


def roof_mesh(c, p):
    """A section's roof: ribbed sheets on purlins over cantilevered trusses."""
    g = Shapes(c, p)
    (y0, z0), (y1, z1) = ROOF_FRONT, ROOF_BACK

    def sheet(xa, xb, lift, facing, colour):
        a, b = (xa, xb) if facing > 0 else (xb, xa)
        g.wall([(a, y0, z0 + lift), (b, y0, z0 + lift), (b, y1, z1 + lift), (a, y1, z1 + lift)],
               colour)

    for k in range(6):
        sheet(k * 6.4, (k + 1) * 6.4, 0.0, 1, np.array(WHITE) * (0.92 + 0.05 * (k % 2)))
    sheet(0, SECTION, -0.14, -1, (0.80, 0.81, 0.80))
    for k in range(48):
        x = 0.4 + 0.8 * k
        sheet(x, x + 0.07, 0.07, 1, WHITE)
        for side, xx in ((1, x + 0.07), (-1, x)):
            ends = [(xx, y0, z0), (xx, y1, z1), (xx, y1, z1 + 0.07), (xx, y0, z0 + 0.07)]
            g.wall(ends if side > 0 else [ends[k] for k in (1, 0, 3, 2)], PALE)

    g.box((0, y0 - 0.12, z0 - 0.75), (SECTION, y0, z0 + 0.35), NAVY, skip=("-y",))
    low, high = z0 - 0.72, z0 + 0.32
    boards = {"board0": (1.5, 7.8, low, high), "circuit": (10.8, 27.6, low, high),
              "board7": (30.6, 36.9, low, high)}

    def fascia(a, b, za, zb):
        return upright(a, b, y0 - 0.12, za, zb)

    g.around(fascia, (0, SECTION, z0 - 0.75, z0 + 0.35), list(boards.values()), NAVY)
    for name, place in boards.items():
        g.sign(name, fascia(*place))
    g.box((0, y1, z1 - 0.4), (SECTION, y1 + 0.12, z1 + 0.15), WHITE)

    for y in (2.6, 7.5, 12.5, 17.5, 22.4):
        g.tube((0, y, roof_z(y) - 0.24), (SECTION, y, roof_z(y) - 0.24), 0.09, WHITE, 6, p.metal)
    column, foot = 22.4, 16.4
    for k in range(4):
        x = 4.8 + 9.6 * k
        upper = [(x, y, roof_z(y) - 0.42) for y in np.linspace(column, 2.4, 9)]
        lower = [(x, y, z) for y, z in zip(np.linspace(column, 2.4, 9),
                                           np.linspace(foot, roof_z(2.4) - 0.62, 9))]
        g.tube(upper[0], upper[-1], 0.13, WHITE, 8, p.metal)
        g.tube(lower[0], lower[-1], 0.11, WHITE, 8, p.metal)
        for j in range(8):
            a, b = (upper[j], lower[j + 1]) if j % 2 else (lower[j], upper[j + 1])
            g.tube(a, b, 0.06, WHITE, 6, p.metal)
            g.tube(upper[j + 1], lower[j + 1], 0.05, WHITE, 6, p.metal)
        g.tube((x, column + 0.35, -0.1), (x, column + 0.35, roof_z(column) - 0.2), 0.24, WHITE, 10,
               p.metal)
        g.tube((x, 27.5, -0.1), (x, column + 0.4, roof_z(column) - 0.3), 0.15, WHITE, 8, p.metal)
        g.box((x - 0.4, 27.1, -0.1), (x + 0.4, 27.9, 0.35), GREY, p.concrete, skip=("-z",))
        g.tube((x, y0 + 0.05, z0 - 0.4), (x, y0 + 0.05, z0 + 4.6), 0.035, PALE, 6)

    # Floodlights under the edge, turned to the road.
    for k in range(12):
        x, z = 1.6 + 3.2 * k, z0 - 0.98
        g.box((x - 0.5, 2.0, z - 0.02), (x + 0.5, 2.35, z + 0.42), DARK)
        g.lamp([(x - 0.44, 1.98, z + 0.02), (x + 0.44, 1.98, z + 0.02), (x + 0.44, 1.98, z + 0.38),
                (x - 0.44, 1.98, z + 0.38)])
        g.tube((x, 2.2, z + 0.4), (x, 2.2, z0 - 0.2), 0.03, DARK, 5)
    return g.mesh("Stand_MainRoof")


def end_wall_mesh(c, p, side: int):
    """The stand's gable: a stair tower 2 m wide beside the stepped tiers."""
    g = Shapes(c, p)
    tone = (0.80, 0.79, 0.76)
    for tier, base in ((LOWER, -0.1), (UPPER, 9.45)):
        first, low, rows, depth, rise = tier
        for y, z in rows_of(tier):
            g.wall(across(y, y + depth, 0.0, base, z, side), tone, p.concrete)
        end = rows - 1
        g.rail((0.05 * side, first, low), (0.05 * side, first + depth * end, low + rise * end), 1.0)
    g.wall(across(1.0, LOWER[0], 0.0, -0.1, 1.17, side), tone, p.concrete)
    low, high = sorted((0.0, side * 1.9))
    g.box((low, 12.1, -0.1), (high, 22.3, 17.4), WHITE,
          skip=("-z", "+x" if side > 0 else "-x"))
    g.around(lambda a, b, za, zb: across(a, b, side * 1.9, za, zb, side), (12.1, 22.3, -0.1, 17.4),
             [(13.2, 21.2, 1.2 + 3.2 * k, 2.9 + 3.2 * k) for k in range(5)], WHITE)
    g.box((low - 0.05, 12.0, 17.4), (high + 0.05, 22.4, 17.7), NAVY)
    face = side * 1.92
    for floor in range(5):
        z = 1.2 + 3.2 * floor
        corners = across(13.2, 21.2, face, z, z + 1.7, side)
        g.wall(corners, (0.035, 0.05, 0.06), p.glass)
        g.lit("lounge1", across(13.2, 21.2, face - 0.20 * side, z, z + 1.7, side), (0.1, 0.35))
        for k in range(6):
            y = 13.2 + 1.6 * k
            g.box((min(face, face + 0.06 * side), y - 0.04, z), (max(face, face + 0.06 * side),
                                                                y + 0.04, z + 1.7), DARK)
    return g.mesh("Stand_MainEndEast" if side > 0 else "Stand_MainEndWest")


def flag_mesh(c, p, name: str, region: str, length=1.7, height=1.0):
    """Cloth in a steady wind along +x, hung from the top of its pole."""
    soup = c.Soup()
    a, b = np.meshgrid(np.linspace(0, 1, 11), np.linspace(0, 1, 4), indexing="ij")
    wave = 0.16 * a ** 0.7 * np.sin(a * 8.5 - b * 0.9)
    points = np.stack([a * length, wave, (b - 1.0) * height - 0.22 * a ** 2], -1)
    normals = np.cross(np.gradient(points, axis=0), np.gradient(points, axis=1))
    soup.grid(p.cloth, points, normals, p.signs.uv(region, a, b), np.ones(points.shape),
              np.ones(a.shape))
    return c.make_mesh(name, soup)


def build_main_stand(c, p, people, flags) -> int:
    sections = [section_mesh(c, p, f"Stand_MainSection_{k}", tone)
                for k, tone in enumerate((BLUE, linear("2E7FD0")))]
    roof = roof_mesh(c, p)
    x0, y0 = MAIN_AT
    seats = section_seats()
    count = 0
    half = SECTION * SECTIONS / 2.0
    for k in range(SECTIONS):
        x = x0 + k * SECTION
        at = c.frame_at((x, y0, 0.0), (1.0, 0.0, 0.0))
        c.place(f"Stand_MainSection_{k}", sections[k % 2], at)
        c.place(f"Stand_MainRoof_{k}", roof, at)
        for j in range(4):
            c.place("Prop_Flag", flags[(k * 4 + j) % len(flags)], c.standing(
                x + 4.8 + 9.6 * j, y0 + ROOF_FRONT[0] + 0.05, ROOF_FRONT[1] + 4.55, 0.35))
        places = seats[:, :3] + (x, y0, 0.0)
        away = np.abs(places[:, 0] - (x0 + half)) / half
        share = 0.95 - 0.24 * away ** 2 - 0.012 * seats[:, 3] * away
        count += seat_people(c, people, places, -math.pi / 2, share, f"main{k}")
    for side, x in ((-1, x0), (1, x0 + SECTION * SECTIONS)):
        name = "Stand_MainEndEast" if side > 0 else "Stand_MainEndWest"
        c.place(name, end_wall_mesh(c, p, side), c.frame_at((x, y0, 0.0), (1.0, 0.0, 0.0)))
    return count


# --- Open stands ------------------------------------------------------------


def bleacher_rows():
    return [(0.9 + BLEACHER_DEPTH * k, BLEACHER_LOW + BLEACHER_RISE * k)
            for k in range(BLEACHER_ROWS)]


def bleacher_mesh(c, p, name: str, tone, boards):
    """Fourteen metres of benches on a scaffold."""
    g = Shapes(c, p)
    half = BLEACHER / 2
    plank = (0.62, 0.63, 0.64)
    rows = bleacher_rows()
    for y, z in rows:
        g.box((-half, y, z - 0.05), (half, y + 0.62, z), plank, p.steel, skip=("-x", "+x"))
        for x0, x1 in ((-half + 0.1, -0.6), (0.6, half - 0.1)):
            g.box((x0, y + 0.30, z + 0.40), (x1, y + 0.62, z + 0.45), tone, p.seat)
        g.box((-0.6, y - 0.32, z - 0.24), (0.6, y, z - 0.20), YELLOW)
        for x in (-half + 0.2, -0.65, 0.65, half - 0.2):
            g.box((x - 0.02, y + 0.42, z), (x + 0.02, y + 0.5, z + 0.40), GREY, p.steel,
                  skip=("-z", "+z"))
    last_y, last_z = rows[-1]
    back = last_y + 0.75
    depths = np.linspace(0.6, back, 5)
    xs = np.linspace(-half + 0.05, half - 0.05, 7)

    def deck(y):
        return BLEACHER_LOW + BLEACHER_RISE * max(math.floor((y - 0.9) / BLEACHER_DEPTH), 0) - 0.06

    for i, x in enumerate(xs):
        for y in depths:
            g.tube((x, y, -0.3), (x, y, deck(y)), 0.028, PALE, 5)
        for a, b in zip(depths[:-1], depths[1:]):
            g.tube((x, a, 0.3), (x, b, deck(b) - 0.2), 0.022, PALE, 4)
        for z in (0.9, 2.9, 4.9):
            start = next((y for y in depths if deck(y) > z), None)
            if start is not None:
                g.tube((x, start, z), (x, back, z), 0.022, PALE, 4)
        if i:
            for y in depths[1::2]:
                low, high = 0.3, deck(y) - 0.1
                g.tube((xs[i - 1], y, low if i % 2 else high), (x, y, high if i % 2 else low),
                       0.022, PALE, 4)
            for z in np.arange(1.8, deck(back), 1.8):
                g.tube((xs[i - 1], back, z), (x, back, z), 0.022, PALE, 4)

    for z0, z1 in ((0.0, 0.25), (1.40, 1.62)):
        g.wall(upright(-half, half, 0.55, z0, z1), NAVY)
    for k in range(2):
        x0 = -half + 7 * k
        g.sign(f"board{boards[k]}", upright(x0, x0 + 7, 0.55, 0.25, 1.40))
        g.sign(f"board{boards[k + 2]}", upright(x0, x0 + 7, back + 0.03, last_z - 0.65,
                                                last_z + 0.6, 1))
    g.wall(upright(-half, half, back + 0.01, last_z, last_z + 0.6), PALE)
    g.rail((-half, 0.62, BLEACHER_LOW - 0.1), (half, 0.62, BLEACHER_LOW - 0.1), 1.1, 2.0,
           (0.35, 0.68, 1.0))
    g.rail((-half, back, last_z), (half, back, last_z), 1.3, 2.33, (0.8, 1.0))
    for side in (-1, 1):
        x = side * half
        g.rail((x, rows[0][0], rows[0][1]), (x, last_y, last_z), 1.05, 2.0)
        plate = (5.4, back - 0.4)
        cuts = sorted({*np.linspace(0.6, back, 7), *plate})
        for a, b in zip(cuts[:-1], cuts[1:]):
            tops = deck(a) + 0.02, deck(b) + 0.02
            named = plate[0] <= a and b <= plate[1]
            strips = [((0.15, 0.15), (1.0, 1.0)), ((2.05, 2.05), tops)] if named else [
                ((0.15, 0.15), tops)]
            for (low_a, low_b), (high_a, high_b) in strips:
                corners = [(x, a, low_a), (x, b, low_b), (x, b, high_b), (x, a, high_a)]
                g.wall(corners if side > 0 else [corners[k] for k in (1, 0, 3, 2)], tone,
                       p.cloth_plain)
        g.sign(f"board{boards[1]}", across(*plate, x, 1.0, 2.05, side))
    return g.mesh(name)


def bleacher_seats():
    spots = [(side * (0.6 + 0.35 + 0.56 * k), y + 0.38, z) for y, z in bleacher_rows()
             for side in (-1, 1) for k in range(11)]
    return np.array(spots)


def build_open_stands(c, p, people, flags) -> int:
    meshes = [bleacher_mesh(c, p, "Stand_BleacherRed", RED, (7, 0, 5, 1)),
              bleacher_mesh(c, p, "Stand_BleacherBlue", BLUE, (9, 1, 3, 8))]
    seats = bleacher_seats()
    count = 0
    for pad_name, radius, low, high, z, fill in (
            ("HairpinStand", 64.0, -54.0, 87.0, 0.0, 0.90),
            ("LastCornerStand", 94.5, 97.5, 166.5, 1.2, 0.80)):
        pad = next(pad for pad in c.PADS if pad.name == pad_name)
        step = math.degrees((BLEACHER + 0.45) / radius)
        number = int((high - low) / step)
        middle = 0.5 * (low + high)
        for k in range(number):
            offset = k - (number - 1) / 2.0
            angle = math.radians(middle + offset * step)
            out = np.array((math.cos(angle), math.sin(angle), 0.0))
            origin = np.array((*pad.centre, z)) + out * radius
            matrix = c.frame_at(origin, (out[1], -out[0], 0.0))
            c.place(f"Stand_{pad_name}_{k}", meshes[k % 2], matrix)
            turn = np.array(matrix)[:3, :3]
            places = seats @ turn.T + origin
            share = fill - 0.18 * (abs(offset) / (number / 2.0)) ** 2
            count += seat_people(c, people, places, angle + math.pi, share, f"{pad_name}{k}")
            for side in (-6.6, 6.6):
                top = np.array((side, bleacher_rows()[-1][0] + 0.8, 0.0)) @ turn.T + origin
                c.place("Prop_FlagPole", p.pole, c.standing(top[0], top[1], z, 0.0))
                c.place("Prop_Flag", flags[(2 * k + int(side > 0)) % len(flags)],
                        c.standing(top[0], top[1], z + 11.0, 0.35))
    return count


# --- The pits ---------------------------------------------------------------


def wheel_stack_mesh(c, p, name, levels, columns):
    soup = c.Soup()
    for column in range(columns):
        for k in range(levels):
            c.add_tyre(soup, c_materials(p), (0.72 * column, 0.0, 0.14 + 0.29 * k), 0.34,
                       (0.025, 0.025, 0.026))
            quad(soup, p.metal, [(0.72 * column + dx * 0.2, dy * 0.2, 0.2 + 0.29 * k)
                                 for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1))], GREY)
    return c.make_mesh(name, soup)


def c_materials(p):
    return p.m


def cabinet(g: Shapes, x, y, width, depth, tone, facing) -> None:
    """A chest of drawers whose drawers face +x or -x."""
    g.box((x - depth / 2, y - width / 2, 0.14), (x + depth / 2, y + width / 2, 0.98), tone)
    g.box((x - depth / 2, y - width / 2, 0.98), (x + depth / 2, y + width / 2, 1.03), DARK)
    front = x + facing * (depth / 2 + 0.006)
    for k in range(6):
        z = 0.22 + 0.125 * k
        g.wall(across(y - width / 2 + 0.04, y + width / 2 - 0.04, front, z, z + 0.018, facing), PALE)


# Over each garage's door, across and up: its front leaves holes for them.
TEAM_SIGN, NUMBER_SIGN = (1.75, 8.35, 3.68, 4.5), (0.75, 1.6, 3.66, 4.52)


def garage_mesh(c, p, k: int, opening: float, paint):
    """One garage and what is above it: x 0 to 9, its face at y 0 to +y."""
    g = Shapes(c, p)
    w, deep, head = GARAGE, 11.0, 3.6
    for x0, x1 in ((0.0, 0.55), (w - 0.55, w)):
        g.box((x0, -0.6, -0.1), (x1, 0.0, 4.6), WHITE, skip=("-z", "+z"))
        g.box((x0, -0.02, 0.0), (x1, 0.03, 1.1), paint, skip=("-z", "-y"))
    g.box((0.55, -0.6, head), (w - 0.55, 0.0, 4.6), DARK, skip=("-x", "+x", "+y", "+z"))
    g.around(lambda a, b, z0, z1: upright(a, b, 0.0, z0, z1, 1), (0.55, w - 0.55, head, 4.6),
             [TEAM_SIGN, NUMBER_SIGN], DARK)

    g.wall(level(0.0, w, -deep, 0.35, 0.045), (0.36, 0.37, 0.38), p.floor)
    g.wall(level(2.0, w - 2.0, -7.6, -1.6, 0.052), np.array(paint) * 0.8, p.floor)
    g.lit(f"garage{k % 3}", upright(0.0, w, -deep, 0.0, head, 1))
    g.lit(f"garage{(k + 1) % 3}", across(-deep, -0.6, 0.12, 0.0, head, 1), (0.0, 0.9))
    g.lit(f"garage{(k + 2) % 3}", across(-deep, -0.6, w - 0.12, 0.0, head, -1), (0.1, 1.0))
    g.wall(level(0.0, w, -deep, -0.6, head, -1), (0.55, 0.55, 0.54))
    for x in (2.2, 4.5, 6.8):
        g.lamp(level(x - 0.12, x + 0.12, -9.6, -1.4, head - 0.03, -1))

    if opening < head:
        slats = np.arange(opening, head, 0.24)
        for z in slats:
            top = min(z + 0.225, head)
            g.wall(upright(0.55, w - 0.55, -0.28, z, top, 1), (0.66, 0.68, 0.70))
            g.wall(level(0.55, w - 0.55, -0.31, -0.28, z, -1), GREY)
        g.box((0.55, -0.33, opening - 0.06), (w - 0.55, -0.25, opening), YELLOW)

    cabinet(g, 0.62, -3.2, 1.7, 0.6, RED if k % 2 else BLUE, 1)
    cabinet(g, 0.62, -5.3, 1.7, 0.6, RED if k % 2 else BLUE, 1)
    cabinet(g, w - 0.62, -4.2, 2.2, 0.6, paint, -1)
    g.box((3.0, -10.6, 0.0), (6.0, -9.9, 0.95), DARK)
    for x in (3.5, 4.5, 5.5):
        g.box((x - 0.36, -10.3, 1.15), (x + 0.36, -10.26, 1.62), BLACK)
        g.screen(f"timing{int(x) % 4}", upright(x - 0.34, x + 0.34, -10.25, 1.17, 1.60, 1))
    g.box((4.42, 0.0, 3.05), (4.58, 4.3, 3.17), paint)
    g.box((4.3, 4.1, 2.75), (4.7, 4.35, 3.2), DARK)
    g.tube((4.5, 4.2, 2.8), (4.5, 4.2, 1.6), 0.015, RED, 5, p.metal)

    # The terrace, the glazed floor behind it, and the roof.
    g.box((0, -deep, 4.6), (w, 0.9, 4.95), WHITE, p.concrete, skip=("-x", "+x", "-y"))
    quad(g.soup, p.glass, upright(0, w, 0.82, 4.98, 5.95, 1), (0.10, 0.14, 0.15))
    g.box((0, 0.78, 5.95), (w, 0.86, 6.0), PALE, p.steel)
    for x in (0.0, 3.0, 6.0):
        g.box((x, 0.79, 4.95), (x + 0.05, 0.85, 5.95), PALE, p.steel, skip=("-z", "+z"))
    g.lit(f"lounge{k % 2}", upright(0, w, -5.4, 4.95, 7.9, 1), (0.25 * (k % 4), 0.25 * (k % 4) + 0.25))
    g.wall(level(0, w, -5.4, -2.4, 4.97), (0.30, 0.25, 0.20))
    g.wall(level(0, w, -5.4, 0.7, 7.9, -1), (0.72, 0.71, 0.68))
    for x in (1.5, 4.5, 7.5):
        g.lamp(level(x - 0.5, x + 0.5, -0.6, -0.45, 7.88, -1))
    quad(g.soup, p.glass, upright(0, w, -2.4, 4.95, 7.9, 1), (0.05, 0.07, 0.08))
    for x in np.arange(0.0, w, 1.5):
        g.box((x, -2.44, 4.95), (x + 0.06, -2.28, 7.9), DARK, skip=("-z", "+z"))
    g.box((0, -24.0, 7.9), (w, 0.75, 8.5), WHITE, skip=("-x", "+x"))
    g.box((0, 0.75, 8.02), (w, 0.79, 8.18), BLUE, skip=("-y",))
    g.box((1.5, -14.0, 8.5), (3.6, -11.4, 9.7), PALE)
    if k % 2:
        g.box((5.2, -18.0, 8.5), (7.9, -15.0, 9.4), GREY)

    # The paddock's side.
    g.wall(upright(0, w, -24.0, -0.1, 7.9), (0.80, 0.80, 0.78))
    g.wall(upright(2.4, 6.6, -24.02, 0.0, 3.4), (0.42, 0.46, 0.50))
    g.box((2.2, -25.4, 3.5), (6.8, -24.0, 3.65), paint)
    g.wall(upright(0.6, w - 0.6, -24.02, 4.9, 6.9), (0.03, 0.045, 0.055))
    for x in np.arange(0.6, w - 0.5, 1.56):
        g.box((x - 0.03, -24.1, 4.9), (x + 0.03, -24.0, 6.9), PALE)
    return g.mesh(f"Pit_Garage_{k}")


def tower_mesh(c, p):
    """Race control: x 0 to 15, the same face line as the garages."""
    g = Shapes(c, p)
    w, deep = 15.0, 16.0
    g.box((0, -deep, -0.1), (w, 0, 4.6), WHITE, skip=("-z", "+y"))
    window, name = (2.0, 13.0, 0.3, 3.6), (0.6, 14.4, 3.7, 4.55)

    def front(a, b, z0, z1):
        return upright(a, b, 0.0, z0, z1, 1)

    g.around(front, (0, w, -0.1, 4.6), [window, name], WHITE)
    g.wall(front(*window), (0.03, 0.045, 0.05))
    g.sign("circuit", front(*name))
    base = 4.6
    for floor in range(4):
        grow = 1.2 if floor == 3 else 0.0
        low, high = (-grow, -deep - grow), (w + grow, grow)
        g.box((low[0], low[1], base), (high[0], high[1], base + 0.7), WHITE,
              skip=() if floor else ("+x",))
        if not floor:
            g.around(lambda a, b, za, zb: across(a, b, w, za, zb, 1),
                     (-deep, 0.0, base, base + 0.7), [(-deep + 2.0, -2.0, 4.65, 5.25)], WHITE)
        z0, z1 = base + 0.7, base + 3.6
        room = "control" if floor % 2 else "lounge0"
        g.lit(room, upright(low[0] + 0.5, high[0] - 0.5, high[1] - 1.6, z0, z1, 1), (0.0, 0.55))
        for side, x in ((1, high[0] - 1.6), (-1, low[0] + 1.6)):
            g.lit(room, across(low[1] + 0.5, high[1] - 0.5, x, z0, z1, side), (0.4, 1.0))
        g.wall(level(low[0], high[0], low[1], high[1], z1, -1), (0.7, 0.7, 0.68))
        tint = (0.05, 0.07, 0.08)
        for corners in (upright(low[0], high[0], high[1] - 0.05, z0, z1, 1),
                        upright(low[0], high[0], low[1] + 0.05, z0, z1, -1),
                        across(low[1], high[1], high[0] - 0.05, z0, z1, 1),
                        across(low[1], high[1], low[0] + 0.05, z0, z1, -1)):
            quad(g.soup, p.glass, corners, tint)
        for x in np.linspace(low[0], high[0] - 0.08, 11):
            for y in (high[1] - 0.08, low[1]):
                g.box((x, y, z0), (x + 0.08, y + 0.08, z1), DARK, skip=("-z", "+z"))
        for y in np.linspace(low[1], high[1] - 0.08, 11)[1:-1]:
            for x in (high[0] - 0.08, low[0]):
                g.box((x, y, z0), (x + 0.08, y + 0.08, z1), DARK, skip=("-z", "+z"))
        base += 3.6
    g.box((-1.8, -deep - 1.8, base), (w + 1.8, 1.8, base + 0.5), WHITE)
    g.box((-1.9, 1.8, base + 0.1), (w + 1.9, 1.86, base + 0.3), BLUE)
    g.rail((-1.0, 0.8, base + 0.5), (w + 1.0, 0.8, base + 0.5), 1.0, 2.0)
    g.box((4.0, -11.0, base + 0.5), (10.0, -6.0, base + 2.6), PALE)
    for x, y, tall in ((2.0, -3.0, 7.0), (12.0, -4.0, 9.0), (12.8, -13.0, 5.0)):
        g.tube((x, y, base), (x, y, base + tall), 0.05, PALE, 6)
        for z in (0.55, 0.75, 0.9):
            g.tube((x - 0.7, y, base + tall * z), (x + 0.7, y, base + tall * z), 0.02, PALE, 4)
    g.sign("board8", across(-deep + 2.0, -2.0, w, 5.0 - 0.35, 5.0 + 0.25, 1), (0.1, 0.9))
    return g.mesh("Pit_RaceControl")


def east_block_mesh(c, p):
    g = Shapes(c, p)
    g.box((0, -24, -0.1), (12.0, 0.3, 10.6), WHITE, skip=("-z", "+x", "+y"))
    floors = (0.4, 4.0, 7.4)
    g.around(lambda a, b, z0, z1: upright(a, b, 0.3, z0, z1, 1), (0, 12.0, -0.1, 10.6),
             [(1.0, 11.0, z, z + 2.4) for z in floors], WHITE)
    g.around(lambda a, b, z0, z1: across(a, b, 12.0, z0, z1, 1), (-24.0, 0.3, -0.1, 10.6),
             [(-22.0, -3.0, z, z + 2.4) for z in floors], WHITE)
    for z in floors:
        g.wall(upright(1.0, 11.0, 0.33, z, z + 2.4, 1), (0.03, 0.045, 0.055), p.glass)
        g.lit("lounge0", upright(1.0, 11.0, 0.10, z, z + 2.4, 1), (0.3, 0.6))
        for x in np.linspace(1.0, 10.94, 8):
            g.box((x, 0.32, z), (x + 0.06, 0.42, z + 2.4), DARK)
        g.wall(across(-22.0, -3.0, 12.0, z, z + 2.4, 1), (0.03, 0.045, 0.055))
    g.box((-0.1, -24.1, 10.6), (12.1, 0.6, 11.0), NAVY)
    g.sign("board8", upright(0.4, 11.6, 0.45, 11.05, 12.9, 1))
    g.wall(upright(0.4, 11.6, 0.40, 11.05, 12.9, -1), WHITE)
    return g.mesh("Pit_EastBlock")


def timing_stand_mesh(c, p, name: str, paint):
    """The team's perch on the pit wall: x 0 to 4.2, y 0 at the wall back to
    -0.95, and no further out than the line."""
    g = Shapes(c, p)
    g.box((0, -0.92, 0.42), (4.2, -0.02, 0.50), DARK)
    for x in (0.05, 4.15):
        for y in (-0.88, -0.06):
            g.tube((x, y, 0.0), (x, y, 2.75), 0.035, PALE, 6)
    g.box((-0.15, -1.0, 2.75), (4.35, 0.15, 2.87), paint)
    g.box((-0.15, -1.03, 2.87), (4.35, 0.18, 2.95), WHITE)
    g.box((0.1, -0.28, 1.25), (4.1, -0.05, 1.32), DARK)
    for x in (0.7, 1.65, 2.6, 3.55):
        g.box((x - 0.36, -0.12, 1.40), (x + 0.36, -0.07, 1.86), BLACK)
        g.screen(f"timing{int(x) % 4}", upright(x - 0.33, x + 0.33, -0.125, 1.43, 1.83))
        g.tube((x, -0.66, 0.5), (x, -0.66, 1.05), 0.03, DARK, 5)
        g.box((x - 0.19, -0.80, 1.05), (x + 0.19, -0.50, 1.11), DARK)
    g.wall(across(-0.9, -0.05, 4.2, 0.5, 1.3, 1), paint)
    g.wall(across(-0.9, -0.05, 0.0, 0.5, 1.3, -1), paint)
    g.box((0, -0.06, 0.5), (4.2, -0.03, 1.25), paint)
    return g.mesh(name)


def truck_mesh(c, p, k: int):
    """A race transporter: nose to +x, 16 m long, its middle at the origin."""
    g = Shapes(c, p)
    paint = TEAMS[k][1]
    g.box((-8.0, -1.27, 1.05), (4.4, 1.27, 4.0), paint, skip=("-y", "+y"))
    for side in (-1, 1):
        g.sign(f"truck{k}", upright(-8.0, 4.4, side * 1.27, 1.05, 4.0, side))
    g.box((-7.8, -1.2, 0.45), (0.6, 1.2, 1.05), DARK)
    g.box((5.0, -1.22, 0.75), (7.6, 1.22, 3.0), paint)
    g.box((5.0, -1.15, 3.0), (6.9, 1.15, 3.75), paint)
    g.box((7.0, -1.1, 1.85), (7.63, 1.1, 2.9), (0.02, 0.025, 0.03))
    for y in (-1.23, 1.23):
        g.wall(upright(6.1, 7.2, y, 1.9, 2.75, 1 if y > 0 else -1), (0.02, 0.025, 0.03))
    g.box((7.55, -1.15, 0.45), (7.72, 1.15, 1.2), DARK)
    for y in (-0.85, 0.85):
        g.lamp(across(y - 0.17, y + 0.17, 7.73, 0.8, 0.98, 1))
    turn = np.linspace(0.0, math.tau, 15)
    for x in (-6.6, -5.3, -4.0, 5.2, 6.8):
        for side in (-1, 1):
            ring = np.stack([x + 0.5 * np.cos(turn), np.full(15, side * 1.25),
                             0.5 + 0.5 * np.sin(turn)], -1)
            g.c.add_tube(g.soup, p.m.tyre, [(x, side * 0.9, 0.5), (x, side * 1.25, 0.5)], 0.5, 14,
                         (0.02, 0.02, 0.02))
            hub = np.array((x, side * 1.25, 0.5))
            for j in range(0, 14, 2):
                corners = [hub, ring[j], ring[j + 1], ring[(j + 2) % 14]]
                corners = corners if side < 0 else [corners[i] for i in (0, 3, 2, 1)]
                quad(g.soup, p.m.tyre, corners, (0.03, 0.03, 0.03))
            g.wall(upright(x - 0.2, x + 0.2, side * 1.262, 0.3, 0.7, side), GREY)
    return g.mesh(f"Pit_Truck_{k}")


def tent_mesh(c, p, name, size, paint):
    g = Shapes(c, p)
    h = size / 2
    for x in (-h, h):
        for y in (-h, h):
            g.tube((x, y, 0), (x, y, 2.5), 0.04, WHITE, 6)
    rings = [(h + 0.15, 2.45), (h * 0.55, 3.2), (h * 0.18, 4.2), (0.02, 4.9)]
    turned = [(1, 0), (0, 1), (-1, 0), (0, -1)]
    for (r0, z0), (r1, z1) in zip(rings[:-1], rings[1:]):
        for ux, uy in turned:
            def at(r, z, side):
                return (ux * r - uy * r * side, uy * r + ux * r * side, z)
            corners = [at(r0, z0, -1), at(r0, z0, 1), at(r1, z1, 1), at(r1, z1, -1)]
            g.wall(corners, WHITE, p.cloth_plain)
            if r0 > h:
                g.wall([at(r0, z0 - 0.35, -1), at(r0, z0 - 0.35, 1), at(r0, z0, 1), at(r0, z0, -1)],
                       paint, p.cloth_plain)
    g.box((-h + 0.4, h - 0.9, 0.0), (h - 0.4, h - 0.3, 1.0), paint)
    return g.mesh(name)


def crew_meshes(c, p):
    looks = [("sides", linear("1A49C8"), WHITE, False, "Crew_Blue"),
             ("clap", linear("B80F1A"), BLACK, False, "Crew_Red"),
             ("clap", linear("2C2F36"), YELLOW, True, "Crew_Helmet"),
             ("sides", linear("12704A"), WHITE, True, "Crew_Green"),
             ("wave", WHITE, NAVY, False, "Crew_White")]
    return [person(c, p, f"Crowd_{name}", False, arms, suit, suit, SKINS[k % 6], HAIRS[k % 6], cap,
                   None, 8, helmet, emblem=cap, sleeves=True)
            for k, (arms, suit, cap, helmet, name) in enumerate(looks)]


def build_pits(c, p, people) -> None:
    doors = (3.6, 2.35, 3.6, 1.3, 2.9, 0.1)
    garages = [garage_mesh(c, p, k, doors[k], TEAMS[k][1]) for k in range(6)]
    order = [0, 1, 2, 4, 0, 3, 1, 4, 5, 2, 0, 1, 4, 3, 2]
    stacks = [wheel_stack_mesh(c, p, "Pit_Wheels_0", 4, 3), wheel_stack_mesh(c, p, "Pit_Wheels_1", 3, 2)]
    crew = crew_meshes(c, p)
    rng = c.array_rng("pits")
    signs = Shapes(c, p)

    def stand(mesh, x, y, yaw, z=0.03, scale=1.0):
        c.place("Crowd_Crew", mesh, c.standing(x, y, z, yaw, scale))

    for k in range(GARAGES):
        x = GARAGE_FROM + GARAGE * k
        kind = order[k % len(order)]
        c.place(f"Pit_Garage_{k:02d}", garages[kind], c.frame_at((x, FACADE, 0.0), (1, 0, 0)))
        team = kind if kind < 6 else 0
        for name, (x0, x1, z0, z1) in ((f"team{team}", TEAM_SIGN),
                                       (f"number{k % 16 + 1}", NUMBER_SIGN)):
            signs.sign(name, upright(x + x0, x + x1, FACADE, z0, z1, 1))
        if doors[kind] > 1.5:
            c.place("Pit_Wheels", stacks[k % 2], c.standing(x + rng.uniform(5.9, 6.4),
                                                           FACADE - rng.uniform(7.5, 9.0), 0.05, 0.0))
            for _ in range(int(rng.integers(1, 4))):
                stand(crew[int(rng.integers(5))], x + rng.uniform(1.6, 7.4),
                      FACADE - rng.uniform(1.0, 7.0), rng.uniform(0, math.tau), 0.05)
        if rng.random() < 0.7:
            c.place("Pit_Wheels", stacks[(k + 1) % 2], c.standing(
                x + rng.uniform(0.6, 1.6), FACADE + rng.uniform(0.9, 1.5), 0.03,
                rng.normal(0, 0.1)))
        for _ in range(int(rng.integers(0, 4))):
            stand(crew[int(rng.integers(5))], x + rng.uniform(1.0, 8.0),
                  FACADE + rng.uniform(1.0, 5.4), math.pi / 2 + rng.normal(0, 0.9))
        for _ in range(int(rng.integers(1, 6))):
            guest = people[1][int(rng.integers(3))]
            stand(guest, x + rng.uniform(0.4, 8.6), FACADE + rng.uniform(-0.6, 0.4),
                  math.pi / 2 + rng.normal(0, 0.3), 4.95)
    c.place("Pit_Signs", c.make_mesh("Pit_Signs", signs.soup))
    c.place("Pit_RaceControl", tower_mesh(c, p), c.frame_at((-165.0, FACADE, 0.0), (1, 0, 0)))
    c.place("Pit_EastBlock", east_block_mesh(c, p),
            c.frame_at((GARAGE_FROM + GARAGE * GARAGES, FACADE, 0.0), (1, 0, 0)))

    perches = [timing_stand_mesh(c, p, f"Pit_TimingStand_{k}", TEAMS[k][1]) for k in range(4)]
    sitters = [person(c, p, f"Crowd_Engineer_{k}", True, "lap", suit, suit, SKINS[k], HAIRS[k], cap,
                      None, 8, emblem=cap, sleeves=True) for k, (suit, cap) in enumerate(((TEAMS[0][1], WHITE),
                                                               (TEAMS[1][1], BLACK)))]
    wall = -c.PIT_WALL - 0.27
    for k in range(14):
        x = GARAGE_FROM + 6.0 + 2 * GARAGE * k
        if abs(x + 2.1 - c.START_X) < 4.0:
            x += 8.0
        if x > 98.0:
            break
        c.place(f"Pit_TimingStand_{k}", perches[k % 4], c.frame_at((x, wall, 0.0), (1, 0, 0)))
        for seat in (0.7, 1.65, 2.6, 3.55):
            if rng.random() < 0.75:
                c.place("Crowd_Engineer", sitters[int(rng.integers(2))], c.standing(
                    x + seat, wall - 0.65, 0.64, math.pi / 2 + rng.normal(0, 0.15), 0.94))


def build_paddock_village(c, p, people) -> None:
    trucks = [truck_mesh(c, p, k) for k in range(2)]
    tents = [tent_mesh(c, p, "Pit_Tent_0", 6.0, NAVY), tent_mesh(c, p, "Pit_Tent_1", 5.0, RED)]
    rng = c.array_rng("paddock village")
    for k in range(15):
        x = -152.0 + 15.6 * k
        c.place("Pit_Truck", trucks[k % 2], c.standing(x, -69.5, 0.03, math.pi / 2, (
            1.0, 1.0 if k % 3 else 1.02, 1.0)))
        if k % 2:
            c.place("Pit_Tent", tents[k // 2 % 2], c.standing(x + 7.6, -70.0, 0.03, 0.0))
        for _ in range(5):
            mesh = people[1][int(rng.integers(3))]
            c.place("Crowd_Paddock", mesh, c.standing(x + rng.uniform(-5, 9), rng.uniform(-60, -55),
                                                      0.03, rng.uniform(0, math.tau)))


# --- Over and beside the road -----------------------------------------------


def lattice(g: Shapes, a, b, half: float, colour, bays: int, radius=0.05) -> None:
    """A square box truss from a to b, along x or y."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    along = (b - a) / np.linalg.norm(b - a)
    side = np.cross(UP, along) if abs(along[2]) < 0.9 else np.array((1.0, 0.0, 0.0))
    other = np.cross(along, side)
    corners = [side * i * half + other * j * half for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for corner in corners:
        g.tube(a + corner, b + corner, radius, colour, 6, g.p.metal)
    cuts = np.linspace(0.0, 1.0, bays + 1)
    for k in range(bays):
        for j in range(4):
            start, end = corners[j], corners[(j + 1) % 4]
            if k % 2:
                start, end = end, start
            g.tube(a + (b - a) * cuts[k] + start, a + (b - a) * cuts[k + 1] + end, radius * 0.6,
                   colour, 4, g.p.metal)


def gantry_mesh(c, p):
    """Over the start line, in world axes about (START_X, 0)."""
    g = Shapes(c, p)
    left, right, z = float(c.barrier_offset(0.0, c.LEFT)) + 1.4, -10.55, 8.1
    for y in (left, right):
        lattice(g, (0, y, -0.1), (0, y, z + 0.6), 0.3 if y > 0 else 0.24, WHITE, 10, 0.045)
        g.box((-0.55, y - 0.42, -0.1), (0.55, y + 0.42, 0.25), GREY, p.concrete, skip=("-z",))
    lattice(g, (0, right - 0.5, z), (0, left + 0.5, z), 0.6, WHITE, 18, 0.055)
    for facing, x in ((-1, -0.72), (1, 0.72)):
        front = ("+x" if facing > 0 else "-x",)
        g.box((min(x, x - 0.05 * facing), -7.7, z - 0.95), (max(x, x - 0.05 * facing), 7.7, z + 0.98),
              DARK, skip=front)
        g.sign("start", across(-7.7, 7.7, x, z - 0.95, z + 0.98, facing))
        for y0, y1, board in ((7.9, 12.2, 1), (-10.4, -7.9, 7)):
            part = (0.0, 1.0) if y1 - y0 > 4 else (0.12, 1.0)
            g.box((min(x, x - 0.05 * facing), y0, z - 0.4), (max(x, x - 0.05 * facing), y1, z + 0.4),
                  WHITE, skip=front)
            g.sign(f"board{board}", across(y0, y1, x, z - 0.4, z + 0.4, facing), part)
    for k in range(5):
        y = -2.4 + 1.2 * k
        g.box((-0.62, y - 0.42, z - 2.05), (-0.36, y + 0.42, z - 1.0), BLACK)
        for row in range(2):
            for column in (-0.19, 0.19):
                zc = z - 1.76 + 0.48 * row
                corners = across(y + column - 0.13, y + column + 0.13, -0.63, zc - 0.13, zc + 0.13, -1)
                if row == 0:
                    picture(g.soup, p.screen, p.glow, "green", corners, (0.05, 0.05, 0.05))
                else:
                    g.wall(corners, (0.10, 0.004, 0.004))
    for y in np.linspace(-6.0, 6.0, 7):
        g.box((-0.45, y - 0.3, z - 0.86), (0.0, y + 0.3, z - 0.62), DARK)
    return g.mesh("Prop_StartGantry")


# Between the last corner's stand and the grandstand, behind the TV tower there.
BRIDGE_S = -156.0


def bridge_ends(c):
    left = float(c.barrier_offset(BRIDGE_S, c.LEFT)) + 2.6
    right = -float(c.barrier_offset(BRIDGE_S, c.RIGHT)) - 2.6
    return left, right


def bridge_mesh(c, p):
    """A footbridge across the straight, in world axes about (x at s, 0)."""
    g = Shapes(c, p)
    left, right = bridge_ends(c)
    deck, half = 6.9, 1.6
    g.box((-half, right - 1.2, deck), (half, left + 1.2, deck + 0.28), GREY, p.concrete)
    length = left - right + 2.4
    for x in (-half, half):
        facing = 1 if x > 0 else -1
        for z in (deck + 0.1, deck + 3.0):
            g.tube((x, right - 1.2, z), (x, left + 1.2, z), 0.10, WHITE, 8, p.metal)
        bays = round(length / 2.4)
        for k in range(bays + 1):
            y = right - 1.2 + length * k / bays
            g.tube((x, y, deck), (x, y, deck + 3.0), 0.06, WHITE, 6, p.metal)
            if k < bays:
                ends = [(x, y, deck + 0.2), (x, y + length / bays, deck + 2.9)]
                if k % 2:
                    ends = [(x, y, deck + 2.9), (x, y + length / bays, deck + 0.2)]
                g.tube(*ends, 0.04, WHITE, 5, p.metal)
        count = max(round(length / 9.0), 1)
        for k in range(count):
            y0 = right - 1.2 + length * k / count
            y1 = y0 + length / count
            outer = x + facing * 0.12
            front = outer + 0.04 * facing
            g.box((min(outer, front), y0 + 0.03, deck + 0.15),
                  (max(outer, front), y1 - 0.03, deck + 1.72), WHITE,
                  skip=("+x" if facing > 0 else "-x",))
            g.sign(f"board{(0, 1, 5, 3)[k % 4]}",
                   across(y0 + 0.03, y1 - 0.03, front, deck + 0.15, deck + 1.72, facing))
    g.box((-half - 0.15, right - 1.4, deck + 3.05), (half + 0.15, left + 1.4, deck + 3.17), PALE)
    ground = -0.6
    for end, way in ((left, 1), (right, -1)):
        for x in (-half, half):
            for y in (end, end + way * 1.2):
                g.tube((x, y, ground), (x, y, deck), 0.14, WHITE, 8, p.metal)
        g.tube((-half, end, 0.4), (half, end, deck - 0.4), 0.06, WHITE, 5, p.metal)
        run, steps = 11.5, 36
        start = end + way * 1.2
        for k in range(steps):
            y0, z = start + way * run * k / steps, deck - (deck - 0.1) * (k + 1) / steps
            y1 = y0 + way * run / steps * 1.15
            g.box((-1.1, min(y0, y1), z), (1.1, max(y0, y1), z + 0.06), GREY, p.steel)
        foot = (start + way * run, 0.0)
        for x in (-1.12, 1.12):
            g.tube((x, start, deck), (x, *foot), 0.09, WHITE, 6, p.metal)
            g.rail((x, start, deck), (x, *foot), 1.1, 2.0)
    return g.mesh("Prop_Footbridge")


def video_mesh(c, p):
    """A 16 by 9 metre screen on legs, showing to +y."""
    g = Shapes(c, p)
    low, high, half = 11.0, 20.0, 8.0
    picture_at, name_at = (-half, half, low, high), (-half + 3.7, half - 3.7, high + 0.4, high + 1.65)

    def front(y):
        return lambda a, b, z0, z1: upright(a, b, y, z0, z1, 1)

    g.box((-half - 0.3, -0.9, low - 0.3), (half + 0.3, 0.0, high + 0.3), BLACK, skip=("+y",))
    g.around(front(0.0), (-half - 0.3, half + 0.3, low - 0.3, high + 0.3), [picture_at], BLACK)
    g.screen("screen", front(0.0)(*picture_at))
    g.box((-half - 0.3, -0.9, high + 0.3), (half + 0.3, 0.06, high + 1.75), NAVY, skip=("+y",))
    g.around(front(0.06), (-half - 0.3, half + 0.3, high + 0.3, high + 1.75), [name_at], NAVY)
    g.sign("board1", front(0.06)(*name_at))
    for x in (-5.5, 5.5):
        lattice(g, (x, -1.2, -0.1), (x, -1.2, high), 0.55, WHITE, 14, 0.07)
        g.tube((x, -5.4, 0.0), (x, -1.8, low + 3.0), 0.10, WHITE, 6, p.metal)
    return g.mesh("Prop_VideoScreen")


def camera_tower_mesh(c, p):
    """A scaffold 8 m high with a covered platform; the camera looks to +x."""
    g = Shapes(c, p)
    half, deck = 1.25, 8.0
    corners = [(-half, -half), (half, -half), (half, half), (-half, half)]
    for x, y in corners:
        g.tube((x, y, -0.8), (x, y, deck + 2.6), 0.04, PALE, 6)
    for k, z in enumerate(np.arange(0.0, deck, 2.0)):
        for j in range(4):
            a, b = corners[j], corners[(j + 1) % 4]
            g.tube((*a, z + 2.0), (*b, z + 2.0), 0.03, PALE, 5)
            a, b = (a, b) if k % 2 else (b, a)
            g.tube((*a, z), (*b, z + 2.0), 0.025, PALE, 5)
    g.box((-half - 0.1, -half - 0.1, deck), (half + 0.1, half + 0.1, deck + 0.08), GREY, p.steel)
    for j in range(4):
        g.rail((*corners[j], deck), (*corners[(j + 1) % 4], deck), 1.1, 2.5)
    g.box((-half - 0.25, -half - 0.25, deck + 2.6), (half + 0.35, half + 0.25, deck + 2.7), WHITE)
    for facing in (-1, 1):
        g.sign("board8", upright(-half, half, facing * (half + 0.06), deck + 0.25, deck + 0.68,
                                 facing), (0.05, 0.95))
    g.sign("board9", across(-half, half, half + 0.06, deck + 0.25, deck + 0.68, 1))
    for x in np.arange(0.4, deck, 0.4):
        g.tube((-half - 0.12, -0.25, x), (-half - 0.12, 0.25, x), 0.014, PALE, 4)
    for y in (-0.25, 0.25):
        g.tube((-half - 0.12, y, 0.0), (-half - 0.12, y, deck + 1.0), 0.02, PALE, 5)
    head = np.array((0.75, 0.0, deck + 1.35))
    for angle in (0.6, 2.7, 4.8):
        g.tube(head - (0, 0, 0.15), head + (0.42 * math.cos(angle), 0.42 * math.sin(angle), -1.3),
               0.022, DARK, 5, p.metal)
    g.box(head + (-0.30, -0.13, -0.1), head + (0.22, 0.13, 0.22), DARK)
    g.box(head + (0.22, -0.17, -0.12), head + (0.75, 0.17, 0.24), GREY)
    g.box(head + (0.75, -0.13, -0.08), head + (0.76, 0.13, 0.20), (0.01, 0.01, 0.015))
    g.box(head + (-0.48, -0.10, 0.02), head + (-0.32, 0.10, 0.2), BLACK)
    return g.mesh("Prop_CameraTower")


def mast_mesh(c, p):
    """A floodlight mast 30 m high; the lamps look to +x."""
    g = Shapes(c, p)
    c.add_tube(g.soup, p.steel, [(0, 0, -0.5), (0, 0, 15.0), (0, 0, 30.0)], (0.38, 0.27, 0.16), 10,
               PALE)
    g.box((-0.9, -0.9, -0.6), (0.9, 0.9, 0.3), GREY, p.concrete)
    for z in (28.2, 29.4, 30.6):
        g.box((0.05, -2.6, z - 0.05), (0.17, 2.6, z + 0.05), GREY)
        for k in range(6):
            y = -2.3 + 0.92 * k
            g.box((0.2, y - 0.36, z + 0.08), (0.55, y + 0.36, z + 0.72), DARK)
            g.lamp([(0.56, y - 0.31, z + 0.12), (0.56, y + 0.31, z + 0.12), (0.56, y + 0.31, z + 0.68),
                    (0.56, y - 0.31, z + 0.68)])
    g.box((-0.6, -2.6, 27.9), (0.7, 2.6, 27.96), GREY, p.steel)
    for x in (-0.6, 0.7):
        g.rail((x, -2.6, 27.96), (x, 2.6, 27.96), 1.0, 1.3, (1.0,))
    return g.mesh("Prop_FloodlightMast")


def marshal_post_mesh(c, p):
    """A shelter open to +x with its light panel and board."""
    g = Shapes(c, p)
    for y in (-1.15, 1.15):
        g.box((-0.75, y - 0.03, -0.4), (0.75, y + 0.03, 2.3), ORANGE)
    g.box((-0.78, -1.15, -0.4), (-0.72, 1.15, 2.3), ORANGE)
    g.box((-0.9, -1.3, 2.3), (0.95, 1.3, 2.4), WHITE)
    g.sign("cloth5", across(-0.80, 0.80, 0.96, 2.4, 3.1, 1))
    g.box((0.90, -0.80, 2.4), (0.96, 0.80, 3.1), DARK, skip=("+x",))
    g.box((-0.4, -1.0, 0.0), (0.0, 0.2, 0.5), DARK)
    g.tube((0.4, 1.75, -0.4), (0.4, 1.75, 3.0), 0.05, GREY, 6)
    g.box((0.30, 1.25, 2.0), (0.46, 2.25, 3.0), BLACK, skip=("+x",))
    light = (1.32, 2.18, 2.07, 2.93)
    g.around(lambda a, b, z0, z1: across(a, b, 0.46, z0, z1, 1), (1.25, 2.25, 2.0, 3.0), [light],
             BLACK)
    picture(g.soup, p.screen, p.glow, "green", across(*light[:2], 0.46, *light[2:], 1),
            (0.05, 0.05, 0.05))
    for y in (-1.45, -1.75):
        c.add_tube(g.soup, p.metal, [(0.3, y, -0.3), (0.3, y, 0.55)], 0.09, 8, RED)
    return g.mesh("Prop_MarshalPost")


def distance_mesh(c, p, metres: int):
    """1.05 by 1.4 m, shown to -x, its foot at the barrier's top."""
    g = Shapes(c, p)
    g.box((-0.02, -0.55, 1.15), (0.02, 0.55, 2.6), GREY, skip=("-x",))
    g.sign(f"distance{metres}", across(-0.55, 0.55, -0.02, 1.15, 2.6, -1))
    for y in (-0.4, 0.4):
        g.tube((0.05, y, -0.4), (0.05, y, 2.5), 0.03, PALE, 5)
    return g.mesh(f"Prop_Distance_{metres}")


def wall_board_mesh(c, p, k: int):
    """An advertisement 4 m along x that fills the gap in a concrete unit's face."""
    soup = c.Soup()
    (low_y, low_z), (high_y, high_z) = c.WALL_BOARD
    x0, x1 = c.WALL_JOINT, c.MODULE - c.WALL_JOINT
    picture(soup, p.sign, p.signs, f"board{k}",
            [(x1, low_y, low_z), (x0, low_y, low_z), (x0, high_y, high_z), (x1, high_y, high_z)])
    return c.make_mesh(f"Prop_WallBoard_{k:02d}", soup)


def tall_board_mesh(c, p, k: int):
    """A 6 by 1 m board on posts behind the barrier; +y is the track's side."""
    g = Shapes(c, p)
    g.box((0.02, -0.05, 1.25), (5.98, 0.0, 2.25), linear("4A5560"), skip=("+y",))
    g.sign(f"board{k}", upright(0.02, 5.98, 0.0, 1.25, 2.25, 1))
    for x in (0.8, 3.0, 5.2):
        g.box((x - 0.04, -0.13, -0.5), (x + 0.04, -0.05, 2.2), GREY, p.steel, skip=("-z",))
        g.tube((x, -0.1, 1.7), (x, -1.0, -0.3), 0.025, GREY, 4)
    return g.mesh(f"Prop_TallBoard_{k:02d}")


def frame_beside(c, s, side, away, toward=None):
    """(x, y, z, yaw) behind the barrier there; yaw to the road or toward."""
    point = c.verge_surface(np.array([float(s)]),
                            np.array([side * (float(c.barrier_offset(s, side)) + away)]))[0]
    aim = toward if toward is not None else c.track.surface(s, 0.0)
    return (*point, math.atan2(aim[1] - point[1], aim[0] - point[0]))


def camera_towers(c):
    """(s, side, metres behind the barrier, s it looks to)."""
    return [(c.HAIRPIN.s0 - 32.0, c.LEFT, 4.5, 120.0),
            (c.HAIRPIN.at(0.62), c.RIGHT, 5.0, c.HAIRPIN.at(0.5)),
            (c.KINK.at(0.5), c.KINK.outside, 5.0, c.KINK.s0 - 40.0),
            (c.SWEEPER.at(0.55), c.LEFT, 4.5, c.SWEEPER.s0),
            (c.ESSES[1].at(0.5), c.ESSES[1].outside, 5.0, c.ESSES[1].s0 - 50.0),
            (c.LAST.s0 - 55.0, c.LEFT, 5.0, c.LAST.s0 - 160.0),
            (c.LAST.at(0.9), c.RIGHT, 5.0, c.LAST.at(0.45)),
            (c.PIT_IN + 12.0, c.LEFT, 2.9, c.LAST.at(0.6))]


def masts(c):
    """(x, y) of the floodlight masts."""
    hairpin, last = np.array(c.HAIRPIN.centre), np.array(c.LAST.centre)

    def about(centre, radius, degrees):
        return tuple(centre + radius * np.array((math.cos(math.radians(degrees)),
                                                 math.sin(math.radians(degrees)))))
    return [(-158.0, -80.5), (-80.0, -80.5), (0.0, -80.5), (74.0, -80.5),
            about(hairpin, 82.0, 100.0), about(hairpin, 82.0, -64.0), about(hairpin, 86.0, 16.0),
            about(last, 113.0, 176.0), about(last, 113.0, 90.0)]


def marshal_posts(c):
    spots = []
    towers = [c.track.surface(s, side * float(c.barrier_offset(s, side)))
              for s, side, _, _ in camera_towers(c)]
    for k, s in enumerate(np.arange(60.0, c.track.length - 20.0, 128.0)):
        for side in ((c.LEFT, c.RIGHT) if k % 2 else (c.RIGHT, c.LEFT)):
            x, y, z, yaw = frame_beside(c, s, side, 2.2)
            number = int(s / c.track.step) % c.track.count
            if c.ZONES[side].kind[number] == "none" or float(c.off_pads(x, y)) < 2.0:
                continue
            if min(np.hypot(x - t[0], y - t[1]) for t in towers) < 14.0:
                continue
            spots.append((s, side))
            break
    return spots


def built_on(c, x, y):
    """Where the stadium's lone pieces stand, for the trees to keep off."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    spots = [(*frame_beside(c, s, side, away)[:2], 7.0) for s, side, away, _ in camera_towers(c)]
    spots += [(*frame_beside(c, s, side, 2.2)[:2], 5.0) for s, side in marshal_posts(c)]
    spots += [(mx, my, 6.0) for mx, my in masts(c)]
    at = float(c.START_X + BRIDGE_S)
    left, right = bridge_ends(c)
    spots += [(at, right - step, 6.0) for step in (0.0, 5.0, 10.0, 15.0)]
    taken = np.zeros(x.shape, bool)
    for sx, sy, reach in spots:
        taken |= np.hypot(x - sx, y - sy) < reach
    return taken


def build_boards(c, p) -> None:
    glued = [wall_board_mesh(c, p, k) for k in range(12)]
    tall = [tall_board_mesh(c, p, k) for k in range(12)]
    order = (0, 1, 5, 3, 7, 4, 2, 6, 9, 8, 10, 11)
    # As build_barriers lays the units these are glued to, so that they agree.
    for start, end in c.barrier_runs(c.LEFT, ["wall"]):
        c.along_barrier("Prop_WallBoard", lambda k: glued[order[k // 5 % 12]], c.MODULE, c.LEFT,
                        start, end)
    c.along_barrier("Prop_WallBoard", lambda k: glued[order[(k // 5 + 4) % 12]], c.MODULE, c.RIGHT,
                    c.PIT_IN + 62.0, c.PIT_OUT - 62.0, u=-c.PIT_WALL)

    hairpin, sweeper, last = c.HAIRPIN, c.SWEEPER, c.LAST
    runs = [(c.LEFT, hairpin.s0 - 6.0, hairpin.s1 + 26.0, 1.0),
            (c.LEFT, sweeper.at(0.15), sweeper.s1 + 10.0, 1.0),
            (c.RIGHT, last.s0 - 60.0, last.s1 - 10.0, 0.7),
            (c.LEFT, last.s0 - 150.0, last.s0 - 70.0, 0.7),
            (c.LEFT, last.s0 - 40.0, last.s0 - 22.0, 0.7),
            (c.RIGHT, hairpin.at(0.2), hairpin.s1 + 60.0, 0.7)]
    runs += [(esse.outside, esse.at(0.3), esse.s1 + 28.0, 0.9) for esse in c.ESSES]
    runs += [(c.KINK.outside, c.KINK.at(0.7), c.KINK.s1 + 30.0, 0.8)]
    for j, (side, start, end, away) in enumerate(runs):
        c.along_barrier("Prop_TallBoard", lambda k: tall[order[(k // 3 + 2 * j) % 12]], 6.0, side,
                        start, end, away)

    signs = {metres: distance_mesh(c, p, metres) for metres in (150, 100, 50)}
    for corner, sides in ((hairpin, (c.LEFT,)), (last, (c.LEFT, c.RIGHT))):
        for metres, mesh in signs.items():
            for side in sides:
                away = 0.03 if corner is hairpin else 0.45
                s = corner.s0 - metres
                x, y, z, _ = frame_beside(c, s, side, away + 0.55)
                forward = c.track.along(c.track.forward, s)
                c.place(f"Prop_Distance_{metres}", mesh,
                        c.standing(x, y, z, math.atan2(forward[1], forward[0])))


def build_trackside(c, p, people) -> None:
    c.place("Prop_StartGantry", gantry_mesh(c, p), c.frame_at((c.START_X, 0, 0), (1, 0, 0)))
    c.place("Prop_Footbridge", bridge_mesh(c, p),
            c.frame_at((c.START_X + BRIDGE_S, 0, 0), (1, 0, 0)))
    video = video_mesh(c, p)
    for x in (-108.0, 26.0):
        c.place("Prop_VideoScreen", video, c.frame_at((x, -53.5, 0.0), (1, 0, 0)))

    tower = camera_tower_mesh(c, p)
    operator = person(c, p, "Crowd_CameraOperator", False, "front", DARK, TROUSERS[1], SKINS[1],
                      HAIRS[0], NAVY, None, 8, vest=ORANGE)
    for k, (s, side, away, looks) in enumerate(camera_towers(c)):
        x, y, z, yaw = frame_beside(c, s, side, away, c.track.surface(looks, 0.0))
        c.place(f"Prop_CameraTower_{k}", tower, c.standing(x, y, z, yaw))
        c.place("Crowd_CameraOperator", operator, c.standing(
            x + 0.05 * math.cos(yaw), y + 0.05 * math.sin(yaw), z + 8.08, yaw))
        print(f"TV tower {k}: s {s:.0f}, lens at glTF ({x + 1.5 * math.cos(yaw):.1f}, "
              f"{z + 9.4:.1f}, {-(y + 1.5 * math.sin(yaw)):.1f}), looks to s {looks:.0f}")

    mast = mast_mesh(c, p)
    for k, (x, y) in enumerate(masts(c)):
        s, _ = c.track.nearest(x, y)
        aim = c.track.surface(s, 0.0)
        c.place(f"Prop_FloodlightMast_{k}", mast, c.standing(
            x, y, float(c.ground_height(x, y)), math.atan2(aim[1] - y, aim[0] - x)))

    post = marshal_post_mesh(c, p)
    marshals = [person(c, p, f"Crowd_Marshal_{k}", False, "wave", ORANGE, ORANGE, SKINS[k], HAIRS[k],
                       WHITE, flag, 8) for k, flag in enumerate(("flag1", "flag2"))]
    for k, (s, side) in enumerate(marshal_posts(c)):
        x, y, z, yaw = frame_beside(c, s, side, 2.2)
        c.place(f"Prop_MarshalPost_{k}", post, c.standing(x, y, z, yaw))
        c.place("Crowd_Marshal", marshals[k % 2], c.standing(
            x + 0.95 * math.cos(yaw), y + 0.95 * math.sin(yaw), z, yaw))


# --- Checks -----------------------------------------------------------------


def report_clearance(c, before: set) -> None:
    """Everything built here must stand off the road and its runoff, up to
    5.5 m above it. Behind the pit wall, off the fast lane is enough."""
    worst, trouble = {}, {}
    for thing in bpy.data.objects:
        if thing.name in before or thing.type != "MESH":
            continue
        mesh = thing.data
        points = np.empty(len(mesh.vertices) * 3, np.float32)
        mesh.vertices.foreach_get("co", points)
        if thing.name.startswith("Crowd_"):
            points = points[:3 * 8]
        matrix = np.array(thing.matrix_world)
        points = points.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]
        if float(c.track_distance(*points.mean(0)[:2])) > 130.0:
            continue
        if len(points) > 6000:
            points = points[points[:, 2] < 6.0][::7]
        s, u = c.track.nearest(points[:, 0], points[:, 1])
        road = c.track.along(c.track.z, s)
        low = points[:, 2] - road < 5.5
        if not low.any():
            continue
        s, u = s[low], u[low]
        kind = mesh.name.split(".")[0]
        for side in (c.LEFT, c.RIGHT):
            here = np.sign(u) == side
            if not here.any():
                continue
            fence = c.barrier_offset(s[here], side)
            out = np.abs(u[here])
            gap = out - fence
            if side == c.RIGHT:
                pits = (s[here] > c.PIT_IN + 25.0 - 0.0) & (s[here] < c.PIT_OUT - 12.0)
                pits |= s[here] > c.track.length + c.PIT_IN + 25.0
                lane = np.where(out < 13.0, np.minimum(out - 9.5, 11.2 - out), out - 21.6)
                gap = np.where(pits, lane, gap)
            least = float(gap.min())
            worst[kind] = min(worst.get(kind, 1e9), least)
            if least < -0.32:
                where = points[low][here][int(np.argmin(gap))]
                trouble[thing.name] = (round(least, 2), *(round(float(v), 1) for v in where))
    least = sorted(worst.items(), key=lambda item: item[1])[:8]
    print("least clearance behind the barrier or the pit's lines: "
          + ", ".join(f"{name} {gap:.2f}" for name, gap in least))
    print(f"intrusions: {len(trouble)} {dict(list(trouble.items())[:12])}")


def build(c, m) -> None:
    before = {thing.name for thing in bpy.data.objects}
    p = Paints(c, m)
    p.cloth_plain = m.make("TentCloth", 0.8, two_sided=True)
    pole = Shapes(c, p)
    pole.tube((0, 0, -0.3), (0, 0, 11.05), 0.045, PALE, 6)
    p.pole = pole.mesh("Prop_FlagPole")
    flags = [flag_mesh(c, p, f"Prop_Flag_{k}", f"flag{k}") for k in range(6)]
    people = spectators(c, p)
    triangles = [2 * len(mesh.polygons) for mesh in (*people[0], *people[1])]
    print(f"spectators: {min(triangles)} to {max(triangles)} triangles")
    count = build_main_stand(c, p, people, flags)
    count += build_open_stands(c, p, people, flags)
    build_pits(c, p, people)
    build_paddock_village(c, p, people)
    build_boards(c, p)
    build_trackside(c, p, people)
    bpy.context.view_layer.update()
    print(f"crowd of {count}")
    drawn = {}
    for thing in bpy.data.objects:
        if thing.type == "MESH" and thing.name not in before:
            key = thing.name.split("_")[0].split(".")[0]
            drawn[key] = drawn.get(key, 0) + 2 * len(thing.data.polygons)
    print(f"stadium triangles drawn: {drawn}, {sum(drawn.values())} in all")
    report_clearance(c, before)
