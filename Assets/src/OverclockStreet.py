"""Generate Assets/OverclockStreet.glb: the street of the Overclock demo (CC0).

An invented market street just after rain, at blue hour: wet asphalt with a
disused tram line, stone kerbs, 4 to 6 storey buildings in brick, glazed tile
and render, shuttered shops, and paper-shade lamps on overhead cables. Every
shop name is made up.

Layout, in metres and Blender's Z-up axes. The origin is on the road at the
middle of the fight area, which spans |x| < 5 and |y| < 7. The street runs
along y between facades at x = -6 (west) and x = 6 (east), and ends in a cross
street at each end that is itself closed. The road is within 3 cm of z = 0 and
the pavements are at z = 0.11.

Nodes an app reads. Every empty stands in a facade's frame: x to the right of
someone looking at the wall, y into the wall, z up, so that the outward normal
is Blender's -y and, in the .glb, the node's +Z axis.
- `ImpactWest_00`..., `ImpactEast_00`...: the chunks of each impact patch, each
  with its origin at its own centre; at their exported places they fit flush.
  A broken cavity lies 0.34 m deep behind them.
- `ImpactPoint_West`, `ImpactPoint_East`: the middle of each patch.
- `Doorway_*`: a threshold a fighter can step out over.
- `LampLight_*`, `DoorLight_*`, `ShopLight_*`: where lights belong.
- `FightArea`: the origin.

The texture, mesh and export helpers are RacewayCircuit.py's; that file and
RacewayStadium.py are dependencies of the export. Export with
--quantize --meshopt.

A Blender point (x, y, z) lands at glTF (x, z, -y).
"""

import math
import sys
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.geometry import tessellate_polygon

sys.path.insert(0, str(Path(__file__).resolve().parent))
import RacewayCircuit as c
import RacewayStadium as stadium
from RacewayCircuit import Recipe, Surface, Tile, array_rng, mix, smooth

FACADE_X = 6.0
STREET_END = 30.0
NORTH_LINE, SOUTH_LINE = 38.0, -37.0
CROSS_END = 24.0
PAVEMENT = 0.11
CROSS_PAVEMENT = 1.6
GROUND, STOREY = 3.15, 3.0
DEPTH = 9.0
PARAPET = 0.75
GAUGE = 1.435

PATCH_HALF, PATCH_LOW, PATCH_HIGH = 2.0, 2.9, 6.1
CAVITY, CHUNK_DEPTH = 0.34, 0.29

WET_WIDTH, WET_LENGTH = 48.0, 76.0

TILE_METRES = {"Brick": 2.7, "GlazedTile": 1.6, "Render": 3.0, "Paving": 2.4,
               "Concrete": 2.0, "Shutter": 2.4, "Wood": 1.2, "Rubble": 1.2,
               "Paintwork": 1.5, "Asphalt": 3.0}

WHITE = (1.0, 1.0, 1.0)
IRON = (0.045, 0.047, 0.05)
CREAM, INK = (0.72, 0.62, 0.45), (0.035, 0.04, 0.05)


# --- Texture fields ---------------------------------------------------------


def coursed(t: Tile, across: int, up: int, joint: float, key: str, shift=0.5,
            wobble=0.0015):
    """Blocks laid in courses: 1 on a block's face, 0 in the joint, the metres
    to the nearest edge, and a picker of one random number for each block."""
    u = t.u + wobble / t.metres[0] * t.noise(24, f"{key} u", 3)
    v = t.v + wobble / t.metres[1] * t.noise(24, f"{key} v", 3)
    row = np.floor(v * up).astype(int)
    along = u * across + shift * (row % 2)
    column = np.floor(along).astype(int)
    wide, tall = t.metres[0] / across, t.metres[1] / up
    fx, fy = along - column, v * up - row
    edge = np.minimum(np.minimum(fx, 1.0 - fx) * wide, np.minimum(fy, 1.0 - fy) * tall)
    row, column = row % up, column % across
    face = smooth(edge, joint * 0.5, joint * 0.5 + 0.004)

    def pick(name: str):
        return array_rng(t.name, key, name).random((up, across), np.float32)[row, column]

    return face, edge, pick


def wet_asphalt(t: Tile) -> Surface:
    dry = c.asphalt(t)
    return Surface(np.asarray(dry.colour) * 0.50, 0.4, np.asarray(dry.height) * 0.8)


def brick(t: Tile) -> Surface:
    face, edge, pick = coursed(t, 12, 36, 0.010, "bond")
    shade = pick("shade")
    colour = mix((0.235, 0.080, 0.048), (0.40, 0.165, 0.092), shade)
    colour = mix(colour, (0.115, 0.055, 0.045), (pick("burnt") > 0.90) * 0.75)
    colour = mix(colour, (0.47, 0.27, 0.165), (pick("pale") > 0.92) * 0.6)
    grain, broad = t.noise(130, "grain", 3), t.noise(4, "broad", 5)
    colour = colour * (1.0 + 0.09 * grain + 0.09 * broad)[..., None]
    chips = smooth(t.noise(60, "chips", 4), 1.4, 2.2) * smooth(edge, 0.03, 0.006)
    face = face * (1.0 - 0.8 * chips)
    mortar = (0.30, 0.275, 0.235) * (1.0 + 0.12 * grain + 0.12 * broad)[..., None]
    lime = smooth(t.noise(7, "lime", 5), 1.1, 2.4) * 0.35
    colour = mix(mix(mortar, colour, face), (0.52, 0.49, 0.44), lime)
    height = (0.0065 * face + 0.0016 * (pick("proud") - 0.5) * face
              + 0.0005 * grain - 0.0012 * chips)
    return Surface(colour, 0.86 - 0.10 * face + 0.03 * broad, height)


def glazed_tile(t: Tile) -> Surface:
    face, edge, pick = coursed(t, 8, 16, 0.004, "glaze", 0.0, 0.0004)
    pool = t.noise(18, "pool", 4)
    colour = mix((0.012, 0.105, 0.105), (0.040, 0.225, 0.205), pick("shade"))
    colour = mix(colour, (0.085, 0.30, 0.255), (pick("pale") > 0.88) * 0.6)
    colour = colour * (1.0 + 0.13 * pool)[..., None]
    colour = mix(colour, (0.022, 0.07, 0.07), smooth(edge, 0.010, 0.003) * 0.5)
    crazed = t.cells(70, "crazing")
    lines = smooth(crazed.second - crazed.nearest, 0.035, 0.0) * (pick("crazed") > 0.55)
    colour = colour * (1.0 - 0.28 * lines)[..., None]
    broken = (pick("broken") > 0.985).astype(np.float32)
    colour = mix(colour, (0.36, 0.31, 0.25), broken * 0.85)
    colour = mix((0.17, 0.165, 0.15), colour, face)
    height = 0.0026 * face * (1.0 - 0.7 * broken) + 0.00022 * pool
    # Each tile leans a little, which breaks up what the wall mirrors.
    height = height + face * 0.0012 * ((pick("lean u") - 0.5) * np.sin(t.u * 8 * math.pi) ** 2
                                       + (pick("lean v") - 0.5) * (t.v * 16 % 1.0))
    rough = 0.8 + (0.13 + 0.035 * pool - 0.8) * face
    return Surface(colour, np.clip(rough + 0.6 * broken, 0.07, 0.95), height)


def render_coat(t: Tile) -> Surface:
    trowel, broad = t.noise((14, 9), "trowel", 6), t.noise(3, "broad", 6)
    grit = t.noise(240, "grit", 2)
    colour = mix((0.45, 0.415, 0.345), (0.62, 0.585, 0.505), smooth(broad, -1.8, 1.8))
    streak = smooth(t.noise((44, 2), "streak", 5), 0.5, 2.6)
    colour = colour * (1.0 - 0.24 * streak)[..., None]
    cracked = t.cells(5, "cracks", (t.u + 0.010 * t.noise(9, "cu", 5),
                                    t.v + 0.010 * t.noise(9, "cv", 5)))
    line = smooth(cracked.second - cracked.nearest, 0.014, 0.003)
    line = line * smooth(t.noise(3, "where", 3), 0.3, 1.0)
    colour = colour * (1.0 - 0.6 * line + 0.03 * grit)[..., None]
    # Faint, since anything that stands out shows where the tile repeats.
    lost = 0.22 * smooth(t.noise(5, "lost", 6), 1.7, 2.6)
    colour = mix(colour, (0.33, 0.275, 0.21), lost)
    height = (0.0011 * trowel + 0.00035 * grit - 0.0016 * line - 0.004 * lost)
    return Surface(colour, 0.88 + 0.03 * trowel - 0.08 * streak, height)


def paving(t: Tile) -> Surface:
    face, edge, pick = coursed(t, 4, 6, 0.009, "flags", 0.5, 0.003)
    broad, grain = t.noise(5, "broad", 6), t.noise(170, "grain", 3)
    colour = mix((0.115, 0.115, 0.115), (0.205, 0.195, 0.18), pick("shade"))
    colour = colour * (1.0 + 0.13 * broad + 0.07 * grain)[..., None]
    gum = t.cells(17, "gum")
    colour = mix(colour, (0.05, 0.05, 0.05), smooth(gum.nearest, 0.11, 0.07)
                 * (gum.pick("is") > 0.88) * 0.7)
    colour = mix((0.035, 0.034, 0.03), colour, face)
    rough = 0.42 + 0.13 * smooth(broad, -0.6, 1.2) - 0.24 * (pick("wet") > 0.62) * face
    height = (0.0060 * face + 0.0020 * (pick("proud") - 0.5) * face + 0.0004 * grain
              + 0.0008 * broad)
    return Surface(colour, rough, height)


def shutter(t: Tile) -> Surface:
    """Roller shutter slats 80 mm tall, scuffed and rusting at the lips."""
    fall = t.v * 30.0 % 1.0
    curve = np.sin(np.clip(fall / 0.86, 0.0, 1.0) * math.pi).clip(0.0) ** 0.7
    broad, scuff = t.noise(4, "broad", 6), t.noise((9, 60), "scuff", 5)
    colour = np.full((t.size, t.size, 3), 0.56, np.float32)
    colour = colour * (1.0 + 0.07 * broad - 0.13 * smooth(scuff, 0.8, 2.4))[..., None]
    rust = smooth(t.noise((30, 14), "rust", 6) + 0.9 * smooth(fall, 0.16, 0.0), 1.9, 2.7)
    colour = mix(colour, (0.19, 0.075, 0.03), rust * 0.85)
    grime = smooth(fall, 0.20, 0.0) + smooth(fall, 0.82, 0.96)
    colour = colour * (1.0 - 0.45 * np.clip(grime, 0, 1))[..., None]
    return Surface(colour, np.clip(0.44 + 0.06 * broad + 0.35 * rust, 0.2, 0.95),
                   0.010 * curve + 0.0004 * broad)


def wood(t: Tile) -> Surface:
    plank = np.floor(t.v * 8.0).astype(int) % 8
    fall = t.v * 8.0 % 1.0
    gap = smooth(np.minimum(fall, 1.0 - fall), 0.015, 0.05)
    shade = array_rng("planks").random(8, np.float32)[plank]
    grain = t.noise((5, 90), "grain", 4)
    colour = mix((0.24, 0.155, 0.085), (0.42, 0.30, 0.18), shade)
    colour = colour * (1.0 + 0.17 * grain + 0.08 * t.noise(5, "broad", 5))[..., None]
    colour = colour * (0.35 + 0.65 * gap)[..., None]
    return Surface(colour, 0.72 + 0.05 * grain, 0.003 * gap + 0.0004 * grain)


def rubble(t: Tile) -> Surface:
    """The inside of a broken wall: brick bats in crumbling mortar."""
    bats = t.cells(11, "bats", (t.u + 0.02 * t.noise(9, "bu", 4),
                                t.v + 0.02 * t.noise(9, "bv", 4)))
    crumbs = t.cells(48, "crumbs")
    body = smooth(bats.second - bats.nearest, 0.05, 0.16) * (bats.pick("is") > 0.25)
    grain = t.noise(40, "grain", 5)
    red = mix((0.22, 0.075, 0.045), (0.42, 0.18, 0.10), bats.pick("shade"))
    grey = mix((0.20, 0.18, 0.15), (0.38, 0.35, 0.30), crumbs.pick("shade"))
    colour = mix(grey, red, body) * (1.0 + 0.16 * grain)[..., None]
    height = 0.012 * body + 0.004 * (1.0 - crumbs.nearest) + 0.002 * grain
    return Surface(colour, 0.95, height)


def paintwork(t: Tile) -> Surface:
    """A neutral painted surface with grime and chips, for the tint to colour."""
    broad, fine = t.noise(5, "broad", 6), t.noise(60, "fine", 4)
    colour = np.full((t.size, t.size, 3), 0.80, np.float32)
    colour = colour * (1.0 + 0.07 * broad - 0.16 * smooth(fine + broad, 1.4, 3.2))[..., None]
    chips = smooth(t.noise(26, "chips", 6), 2.1, 2.3)
    colour = mix(colour, (0.23, 0.12, 0.07), chips * 0.8)
    return Surface(colour, np.clip(0.46 + 0.07 * broad + 0.3 * chips, 0.2, 0.9),
                   0.0003 * fine)


GRIME = {"sill": (0, 0), "leak": (1, 0), "foot": (0, 1), "blotch": (1, 1)}


def grime(t: Tile) -> Surface:
    """Four stains, one to a quarter, dark at the top of the first two and at
    the bottom of the third."""
    a, b = t.u * 2.0 % 1.0, t.v * 2.0 % 1.0
    right, upper = t.u >= 0.5, t.v >= 0.5
    side = smooth(np.minimum(a, 1.0 - a), 0.02, 0.22)
    streaks, thin = t.noise((26, 3), "streaks", 5), t.noise((70, 4), "thin", 4)
    cloud = t.noise(9, "cloud", 6)
    ragged = smooth(streaks + 0.5 * thin, -0.4, 2.0)
    sill = ragged * smooth(b + 0.13 * streaks, 0.15, 1.05) * smooth(b, 1.0, 0.985)
    leak = (np.exp(-((a - 0.5 - 0.02 * cloud) / (0.10 + 0.05 * thin.clip(-1, 1))) ** 2)
            * smooth(b, 0.0, 0.6) * smooth(b, 1.0, 0.97) * (0.55 + 0.2 * streaks))
    foot = smooth(1.0 - b + 0.10 * cloud, 0.45, 1.1)
    blotch = smooth(cloud, 0.2, 1.7) * smooth(np.hypot(a - 0.5, b - 0.5), 0.48, 0.2)
    alpha = np.where(upper, np.where(right, blotch, foot * smooth(b, 0.98, 0.7)),
                     np.where(right, leak, sill))
    alpha = alpha * np.where(upper & ~right, 1.0, side)
    colour = np.empty((t.size, t.size, 3), np.float32)
    colour[:] = (0.040, 0.034, 0.027)
    colour = mix(colour, (0.085, 0.045, 0.022), (right & ~upper) * 0.8)
    return Surface(colour, 0.9, np.zeros_like(a), np.clip(alpha, 0.0, 1.0))


def square_metres(name: str) -> tuple:
    return TILE_METRES[name], TILE_METRES[name]


RECIPES = [
    Recipe("Asphalt", wet_asphalt, 2048, 2048, 2048, 0, square_metres("Asphalt")),
    Recipe("Brick", brick, 2048, 2048, 1024, 512, square_metres("Brick")),
    Recipe("GlazedTile", glazed_tile, 1024, 1024, 1024, 512, square_metres("GlazedTile"),
           normal_kind="light normal"),
    Recipe("Render", render_coat, 2048, 1024, 1024, 512, square_metres("Render"),
           normal_kind="light normal"),
    Recipe("Paving", paving, 2048, 1024, 1024, 512, square_metres("Paving"),
           normal_kind="light normal"),
    Recipe("Concrete", c.concrete, 1024, 512, 512, 256, square_metres("Concrete"),
           normal_kind="light normal"),
    Recipe("Shutter", shutter, 1024, 1024, 512, 512, square_metres("Shutter"),
           normal_kind="light normal"),
    Recipe("Wood", wood, 512, 512, 512, 256, square_metres("Wood"),
           normal_kind="light normal"),
    Recipe("Rubble", rubble, 1024, 512, 512, 0, square_metres("Rubble"),
           normal_kind="light normal"),
    Recipe("Paintwork", paintwork, 1024, 512, 0, 256, square_metres("Paintwork")),
    Recipe("Grime", grime, 1024, 1024, 0, 0, (1.0, 1.0), kind="blend"),
]


# --- Signs and what windows show --------------------------------------------

# (region, words, second line, ground, lettering)
FASCIAS = [
    ("tessel", "TESSEL & PLUM", "BUTTONS  RIBBON  THREAD", (0.030, 0.075, 0.065), CREAM),
    ("norrin", "NORRIN KEYS", "CUT WHILE YOU WAIT", (0.33, 0.055, 0.035), CREAM),
    ("otterlane", "OTTERLANE TEA", "BLENDED ON THE PREMISES", (0.46, 0.37, 0.24), INK),
    ("pell", "PELL RADIO REPAIR", "VALVES  AERIALS  DIALS", (0.028, 0.045, 0.10), CREAM),
    ("fennel", "SALT & FENNEL", "DRY GOODS", (0.42, 0.40, 0.33), (0.05, 0.13, 0.08)),
    ("brindle", "BRINDLE CYCLES", "WHEELS TRUED", (0.40, 0.20, 0.035), INK),
    ("quill", "QUILLFEATHER PAPER", "INKS  BINDING", (0.12, 0.032, 0.055), CREAM),
    ("loam", "LOAM GREENS", "FROM THE FIELD", (0.055, 0.125, 0.045), CREAM),
    ("orrin", "ORRINDALE LAMPS", "SHADES MADE HERE", (0.045, 0.045, 0.05), CREAM),
    ("copperkin", "COPPERKIN", "KETTLES MENDED", (0.17, 0.085, 0.045), CREAM),
]
POSTERS = ["posterA", "posterB", "posterC", "posterD"]


def draw_signs():
    size = 2048
    atlas = stadium.Atlas(size, (0.3, 0.3, 0.3))
    for k, (name, words, line, ground, ink) in enumerate(FASCIAS):
        x, y, w, h = atlas.region(name, (k % 2) * 1024, k // 2 * 256, 1024, 256, ground)
        for inset, thick in ((14, 5), (24, 2)):
            for box in ((inset, inset, w - 2 * inset, thick),
                        (inset, h - inset - thick, w - 2 * inset, thick),
                        (inset, inset, thick, h - 2 * inset),
                        (w - inset - thick, inset, thick, h - 2 * inset)):
                atlas.fill(x + box[0], y + box[1], *box[2:], ink, 0.8)
        atlas.text(x + 70, y + 48, w - 140, 104, words, ink, 0.02)
        atlas.text(x + 200, y + 178, w - 400, 28, line, ink, 0.008)

    papers = [((0.56, 0.49, 0.37), (0.36, 0.07, 0.04)), ((0.07, 0.13, 0.19), (0.62, 0.43, 0.13)),
              ((0.53, 0.35, 0.10), (0.05, 0.06, 0.07)), ((0.47, 0.45, 0.40), (0.05, 0.16, 0.14))]
    words = ["NIGHT MARKET", "SECOND-HAND SUNDAY", "BRASS & REED", "ROOMS TO LET"]
    for k, name in enumerate(POSTERS):
        x, y, w, h = atlas.region(name, k * 384, 1300, 360, 540, papers[k][0])
        ink = papers[k][1]
        turn = np.linspace(0.0, math.tau, 40, endpoint=False)

        def disc(cx, cy, radius, colour, squash=1.0):
            atlas.polygon(np.stack([x + cx + radius * np.cos(turn),
                                    y + cy + squash * radius * np.sin(turn)], 1), colour)

        if k == 0:
            atlas.fill(x, y, w, 370, ink)
            disc(230, 130, 82, papers[k][0])
            disc(262, 112, 74, ink)
            for step in range(6):
                tall = 20 + step % 3 * 34
                atlas.fill(x + 26 + step * 53, y + 370 - tall, 38, tall, papers[k][0])
        elif k == 1:
            for step in range(9):
                atlas.fill(x + 30, y + 40 + step * 37, 300 - 24 * step, 20, ink)
        elif k == 2:
            for step, wide in enumerate((40, 70, 105, 150)):
                disc(180, 70 + step * 82, wide, ink, 0.24)
            atlas.fill(x + 172, y + 40, 16, 330, ink)
        else:
            for row in range(4):
                for column in range(3):
                    lit = (row * 2 + column) % 5 == 0
                    atlas.fill(x + 66 + column * 82, y + 40 + row * 82, 60, 62,
                               (0.62, 0.40, 0.10) if lit else ink)
        atlas.text(x + 26, y + 400, w - 52, 56, words[k], ink, 0.02)
        atlas.text(x + 60, y + 474, w - 120, 22, "EVERY WEEK UNTIL SPRING", ink, 0.006)

    t = Tile("SignWear", size, (4.0, 4.0))
    wear = smooth(t.noise(40, "flakes", 6), 1.7, 2.1) * 0.6
    dirt = 1.0 + 0.10 * t.noise(9, "dirt", 6) - 0.14 * smooth(t.noise((60, 5), "run", 4), 0.6, 2)
    atlas.pixels = np.clip(mix(atlas.pixels, (0.21, 0.19, 0.165), wear)
                           * dirt[..., None], 0.0, 1.0).astype(np.float32)
    return atlas


ROOMS = [f"room{k}" for k in range(12)]
SHOPS = ["shopA", "shopB"]


def draw_interiors():
    """What stands behind the glass, as bright as a lamp-lit room."""
    size = 1024
    atlas = stadium.Atlas(size, (0.05, 0.04, 0.03))
    rng = array_rng("interiors")
    down = np.linspace(0.0, 1.0, 256)[:, None]
    over = np.linspace(0.0, 1.0, 256)[None, :]
    for k, name in enumerate(ROOMS):
        x, y, w, h = atlas.region(name, k % 4 * 256, k // 4 * 256, 256, 256)
        lamp = rng.uniform(0.25, 0.75), rng.uniform(0.18, 0.45)
        glow = np.exp(-((over - lamp[0]) ** 2 + (down - lamp[1]) ** 2) / 0.16)
        tone = np.array([(0.95, 0.50, 0.19), (0.90, 0.61, 0.30), (0.62, 0.66, 0.58)][k % 3])
        room = (0.10 + 0.80 * glow ** 1.6)[..., None] * tone
        shelf = int(rng.integers(90, 180))
        room[shelf:shelf + 6, 30:200] *= 0.3
        for at in range(34, 196, 13):
            tall = int(rng.integers(12, 34))
            room[shelf - tall:shelf, at:at + 10] *= rng.uniform(0.2, 0.7)
        folds = 0.62 + 0.26 * np.sin(over * rng.uniform(70, 120) + 2.2 * np.sin(over * 9 + k))
        cloth = np.array([(0.85, 0.72, 0.52), (0.62, 0.28, 0.16), (0.50, 0.58, 0.46)][k % 3])
        drape = (folds * (0.30 + 0.55 * glow))[..., None] * cloth
        drawn = rng.choice([0.16, 0.24, 0.36, 0.52])
        edge = drawn + 0.02 * np.sin(down * 7 + k)
        hidden = (over < edge) | (over > 1.0 - edge)
        if k % 4 == 3:
            slats = (0.45 + 0.4 * (down * 22 % 1.0 < 0.72)) * (0.3 + 0.6 * glow)
            drape = np.broadcast_to(slats[..., None] * np.array((0.8, 0.7, 0.52)), room.shape)
            hidden = np.broadcast_to(down < rng.uniform(0.45, 0.95), glow.shape)
        picture = np.where(hidden[..., None], drape, room)
        atlas.pixels[y:y + h, x:x + w] = picture
    for k, name in enumerate(SHOPS):
        x, y, w, h = atlas.region(name, k * 512, 768, 512, 256)
        wide = np.linspace(0.0, 1.0, 512)[None, :]
        room = np.zeros((256, 512, 3))
        for lamp in (0.2, 0.5, 0.8):
            room += (np.exp(-((wide - lamp) ** 2 * 9 + (down - 0.15) ** 2 * 2.2))[..., None]
                     * np.array((0.80, 0.55, 0.30)))
        for shelf in (92, 140, 188, 236):
            at = 8
            while at < 495:
                w0, tall = int(rng.integers(8, 24)), int(rng.integers(16, 38))
                tone = np.array([(0.5, 0.2, 0.12), (0.2, 0.32, 0.28), (0.75, 0.6, 0.38),
                                 (0.3, 0.22, 0.14)][int(rng.integers(4))])
                part = room[shelf - tall:shelf, at:at + w0]
                round_it = np.sin(np.linspace(0.25, 2.7, part.shape[1])) ** 1.5
                part *= tone * rng.uniform(0.5, 1.3) * round_it[None, :, None]
                at += w0 + int(rng.integers(1, 7))
            room[shelf:shelf + 5] *= 0.25
            # Each shelf shades what stands under it.
            shade = np.linspace(0.25, 1.0, 15)[:, None, None]
            room[shelf + 5:shelf + 20] *= shade[:len(room[shelf + 5:shelf + 20])]
        room *= (0.55 * (1.0 - 0.75 * np.abs(2.0 * wide - 1.0) ** 3))[..., None]
        for _ in range(2):
            room = (room + np.roll(room, 1, 0) + np.roll(room, 1, 1)
                    + np.roll(room, (1, 1), (0, 1))) / 4.0
        atlas.pixels[y:y + h, x:x + w] = np.clip(room, 0.0, 1.0)
    atlas.pixels = np.clip(atlas.pixels, 0.0, 1.0).astype(np.float32)
    return atlas


# --- Materials --------------------------------------------------------------


class Materials(c.Materials):
    def __init__(self, sets: dict):
        self.sets = sets
        self.road = self.make("Asphalt")
        self.brick = self.make("Brick")
        self.tile = self.make("GlazedTile")
        self.render = self.make("Render")
        self.paving = self.make("Paving")
        self.concrete = self.make("Concrete")
        self.shutter = self.make("Shutter")
        self.wood = self.make("Wood")
        self.rubble = self.make("Rubble", 0.95)
        self.paint = self.make("Paintwork")
        self.grime = self.make("Grime", 0.85, specular=0.2)
        self.water = self.make("PuddleWater", 0.03)
        self.rail = self.make("TramRail", 0.24, 0.9)
        self.iron = self.make("CastIron", 0.42, 0.6)
        self.cable = self.make("CableRubber", 0.6)
        self.canvas = self.make("AwningCanvas", 0.82, two_sided=True, specular=0.3)
        self.dark = self.make("DarkInterior", 0.95, specular=0.1)
        self.fruit = self.make("Produce", 0.38)
        self.paper = self.glowing("PaperLamp", (1.0, 0.58, 0.26), 2.2)
        self.bulb = self.glowing("DoorLamp", (1.0, 0.74, 0.45), 9.0)
        self.signs, self.rooms = draw_signs(), draw_interiors()
        self.sign = self.picture("Signs", "Signs", self.signs, 0.5)
        self.glass = self.picture("WindowDark", "Interiors", self.rooms, 0.05)
        self.lit = self.picture("WindowLit", "Interiors", self.rooms, 0.08, 0.75)
        self.wet_road()

    def shader(self, material):
        return material.node_tree.nodes["Principled BSDF"]

    def glowing(self, name: str, colour, strength: float):
        material = self.make(name, 0.6)
        self.shader(material).inputs["Emission Color"].default_value = (*colour, 1.0)
        self.shader(material).inputs["Emission Strength"].default_value = strength
        return material

    def picture(self, name: str, image_name: str, atlas, roughness: float, glow=0.0):
        image = bpy.data.images.get(f"{image_name}_Albedo") or c.bake_image(
            f"{image_name}_Albedo", atlas.pixels[::-1], "albedo", atlas.size)
        recipe = Recipe(name, None, atlas.size, atlas.size, 0, 0, (1.0, 1.0))
        self.sets[name] = c.TextureSet(recipe, image)
        material = self.make(name, roughness)
        if glow:
            nodes, links = material.node_tree.nodes, material.node_tree.links
            shown = next(node for node in nodes if node.type == "TEX_IMAGE")
            links.new(shown.outputs["Color"],
                      self.shader(material).inputs["Emission Color"])
            self.shader(material).inputs["Emission Strength"].default_value = glow
        return material

    def wet_road(self) -> None:
        """How wet the road is does not repeat: one map over the whole street,
        through the second UV set."""
        size = 1024
        image = c.bake_image("RoadWet_ORM", wetness_map(size), "data", size)
        nodes, links = self.road.node_tree.nodes, self.road.node_tree.links
        shown, where = nodes.new("ShaderNodeTexImage"), nodes.new("ShaderNodeUVMap")
        shown.image, where.uv_map = image, c.UV_SECOND
        channels = nodes.new("ShaderNodeSeparateColor")
        shader = self.shader(self.road)
        links.new(where.outputs["UV"], shown.inputs["Vector"])
        links.new(shown.outputs["Color"], channels.inputs["Color"])
        links.new(channels.outputs["Green"], shader.inputs["Roughness"])
        links.new(channels.outputs["Blue"], shader.inputs["Metallic"])


# --- Mesh building ----------------------------------------------------------


class Pieces(c.Soup):
    """A soup whose pieces are given in the frame `at`, textured by the metre
    from their own places in it. Seen from outside a wall, x runs right, y into
    the wall and z up."""

    def __init__(self, at=None, shift=(0.0, 0.0)):
        super().__init__([], 0)
        self.at, self.shift = at if at is not None else Matrix(), shift

    def add(self, material, points, quads, normals, *rest, **named) -> None:
        turn = np.array(self.at.to_3x3())
        points = np.asarray(points, float).reshape(-1, 3) @ turn.T + np.array(
            self.at.translation)
        super().add(material, points, quads, np.asarray(normals, float) @ turn.T,
                    *rest, **named)

    def face(self, material, corners, colour=WHITE, uv=None, alpha=1.0) -> None:
        """Corners counter-clockwise as seen: bottom left, bottom right, top
        right, top left."""
        corners = np.asarray(corners, float)
        normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
        normal /= np.linalg.norm(normal)
        if uv is None:
            uv = self.metres(material, corners, normal)
        self.add(material, corners, [0, 1, 2, 3], normal, uv, colour, alpha)

    def metres(self, material, points, normal):
        axis = int(np.argmax(np.abs(normal)))
        pair = {0: (1, 2), 1: (0, 2), 2: (0, 1)}[axis]
        tile = TILE_METRES.get(material.name, 1.0)
        return (np.asarray(points)[..., pair] + np.asarray(self.shift)) / tile

    def box(self, material, low, high, colour=WHITE, skip="") -> None:
        """skip names faces to leave out: l, r, f (front), b, d (down), u."""
        (x0, y0, z0), (x1, y1, z1) = low, high
        faces = {
            "f": [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)],
            "b": [(x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)],
            "l": [(x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)],
            "r": [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)],
            "u": [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)],
            "d": [(x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)]}
        for key, corners in faces.items():
            if key not in skip:
                self.face(material, corners, colour)

    def lining(self, material, x0, x1, z0, z1, depth, colour=WHITE, floor=True) -> None:
        """The four sides of an opening, facing into it."""
        self.face(material, [(x0, 0, z0), (x0, depth, z0), (x0, depth, z1), (x0, 0, z1)],
                  colour)
        self.face(material, [(x1, depth, z0), (x1, 0, z0), (x1, 0, z1), (x1, depth, z1)],
                  colour)
        self.face(material, [(x0, depth, z1), (x1, depth, z1), (x1, 0, z1), (x0, 0, z1)],
                  colour)
        if floor:
            self.face(material, [(x0, 0, z0), (x1, 0, z0), (x1, depth, z0), (x0, depth, z0)],
                      colour)

    def tube(self, material, points, radius, sides=8, colour=WHITE) -> None:
        c.add_tube(self, material, points, radius, sides, colour, (1.5, 1.5))

    def shown(self, material, atlas, name, x0, x1, y, z0, z1, colour=WHITE) -> None:
        corners = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)]
        self.face(material, corners, colour,
                  atlas.uv(name, np.array([0, 1, 1, 0]), np.array([0, 0, 1, 1])))

    def stain(self, m, kind: str, x0, x1, y, z0, z1, strength=0.8) -> None:
        cu, cv = GRIME[kind]
        uv = (np.array([(0, 0), (1, 0), (1, 1), (0, 1)]) * 0.98 + 0.01 + (cu, cv)) * 0.5
        self.face(m.grime, [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)], WHITE, uv,
                  strength)


def place(name: str, thing, matrix=None):
    if isinstance(thing, Pieces):
        if not thing.count:
            return None
        thing = c.make_mesh(name, thing)
    return c.place(name, thing, matrix)


def shifted(frame: Matrix, x=0.0, y=0.0, z=0.0, turn=0.0) -> Matrix:
    return frame @ Matrix.Translation((x, y, z)) @ Matrix.Rotation(turn, 4, "Z")


def facade_frame(x, y, inward) -> Matrix:
    """The frame of a wall whose left end, seen from outside, is at x, y."""
    along = np.cross((*inward, 0.0), (0.0, 0.0, 1.0))
    return c.frame_at((x, y, 0.0), along)


# --- The road ---------------------------------------------------------------


@dataclass
class Puddle:
    x: float
    y: float
    along_x: float
    along_y: float
    deep: float


PUDDLES = [
    Puddle(-2.7, 1.9, 0.95, 1.7, 0.022), Puddle(2.9, -3.2, 1.0, 1.35, 0.020),
    Puddle(1.9, 5.2, 0.65, 1.0, 0.018), Puddle(-1.9, -5.6, 0.7, 1.1, 0.018),
    Puddle(4.4, 2.4, 0.4, 2.3, 0.022), Puddle(-4.5, -2.6, 0.35, 1.9, 0.020),
    Puddle(-3.3, 14.2, 0.6, 2.7, 0.035), Puddle(2.2, 12.0, 1.0, 1.6, 0.030),
    Puddle(3.5, 20.5, 0.5, 3.0, 0.035), Puddle(-1.9, 23.5, 0.8, 1.9, 0.030),
    Puddle(1.5, 28.5, 1.6, 1.2, 0.030), Puddle(-3.4, -13.3, 0.6, 2.4, 0.035),
    Puddle(2.1, -15.0, 0.9, 2.1, 0.030), Puddle(3.5, -22.5, 0.5, 2.8, 0.035),
    Puddle(-2.2, -24.5, 0.9, 1.5, 0.030), Puddle(-9.0, 33.4, 2.4, 0.8, 0.030),
    Puddle(8.5, 35.2, 2.0, 0.7, 0.030), Puddle(-8.0, -33.0, 2.2, 0.8, 0.030),
    Puddle(9.0, -34.4, 2.6, 0.7, 0.030), Puddle(0.4, -31.8, 1.4, 0.9, 0.025),
]


def kerb_x(y):
    """Half the road's width: the pavement narrows beside the fight area."""
    return 4.0 + 1.0 * smooth(np.abs(y), 11.0, 8.2)


def puddle_reach(p: Puddle, x, y):
    """Distance from a puddle's middle, 1 near its shore, whose outline
    wanders."""
    away = np.hypot((x - p.x) / p.along_x, (y - p.y) / p.along_y)
    return away * (1.0 + 0.55 * c.world_noise(x, y, 0.9, "shore", 4))


def bare_road(x, y):
    """The road without its dips: a shallow camber with worn unevenness."""
    away = np.clip(np.abs(x) - GAUGE / 2 - 0.4, 0.0, 4.0)
    street = smooth(np.abs(y), 30.0, 28.0)
    camber = -0.0055 * away * street
    beside = smooth(np.abs(np.abs(x) - GAUGE / 2), 0.08, 0.45)
    uneven = 0.0055 * c.world_noise(x, y, 1.9, "road wear", 4)
    return camber + beside * uneven


def road_height(x, y):
    height = bare_road(x, y)
    beside = smooth(np.abs(np.abs(x) - GAUGE / 2), 0.05, 0.35)
    for p in PUDDLES:
        height = height - p.deep * np.exp(-puddle_reach(p, x, y) ** 2) * beside
    return height


def water_level(p: Puddle) -> float:
    return float(bare_road(np.array(p.x), np.array(p.y))) - 0.42 * p.deep


def damp(x, y):
    """How deep in water a point of the road nearly stands, 0 to 1."""
    share = np.zeros(np.shape(x))
    height = road_height(x, y)
    for p in PUDDLES:
        share = np.maximum(share, smooth(height - water_level(p), 0.008, 0.0)
                           * smooth(puddle_reach(p, x, y), 2.4, 1.5))
    return share


def wetness_map(size: int):
    steps = (np.arange(size) + 0.5) / size
    x, y = np.meshgrid((steps - 0.5) * WET_WIDTH, (steps - 0.5) * WET_LENGTH)
    patches = c.world_noise(x, y, 3.1, "drying", 5)
    rough = 0.33 + 0.10 * patches
    for wheel in (-1.55, 1.55):
        rough = rough - 0.07 * np.exp(-((x - wheel) / 0.45) ** 2)
    rough = mix(rough, 0.10, damp(x, y))
    rough = np.clip(rough, 0.09, 0.62).astype(np.float32)
    return np.stack([np.ones_like(rough), rough, np.zeros_like(rough)], -1)


# Trenches dug and filled: x0, x1, y0, y1, tone.
MENDS = [(1.5, 2.7, -9.5, 0.6, 0.72), (-3.9, -2.9, 5.1, 16.0, 0.80),
         (-2.4, -1.2, -21.0, -12.5, 1.22), (1.3, 3.4, 14.8, 17.6, 0.74),
         (-5.0, 5.0, -10.9, -10.1, 0.78), (-4.0, 4.0, 24.1, 24.9, 1.18)]


def road_tint(x, y):
    tone = 0.92 + 0.13 * c.world_noise(x, y, 5.0, "road tone", 4)
    for x0, x1, y0, y1, shade in MENDS:
        inside = (smooth(x, x0 - 0.05, x0 + 0.05) * smooth(x, x1 + 0.05, x1 - 0.05)
                  * smooth(y, y0 - 0.05, y0 + 0.05) * smooth(y, y1 + 0.05, y1 - 0.05))
        tone = tone * (1.0 + (shade - 1.0) * inside)
    tone = tone * (1.0 - 0.42 * damp(x, y))
    return np.clip(tone, 0.0, 1.0)[..., None] * np.array((1.0, 1.0, 1.0))


def add_road(soup, m, xs, ys) -> None:
    y, x = np.meshgrid(ys, xs, indexing="ij")
    points = np.stack([x, y, road_height(x, y)], -1)
    e = 0.05
    normals = np.stack([road_height(x - e, y) - road_height(x + e, y),
                        road_height(x, y - e) - road_height(x, y + e),
                        np.full_like(x, 2 * e)], -1)
    uv = np.stack([x, y], -1) / TILE_METRES["Asphalt"]
    whole = np.stack([x / WET_WIDTH + 0.5, y / WET_LENGTH + 0.5], -1)
    soup.grid(m.road, points, normals, uv, road_tint(x, y), np.ones_like(x), whole,
              flip=True)


def add_water(soup, m, p: Puddle) -> None:
    """Level water over the cells whose road lies below it."""
    level, cell = water_level(p), 0.08
    xs = np.arange(p.x - 1.9 * p.along_x, p.x + 1.9 * p.along_x + cell, cell)
    ys = np.arange(p.y - 1.9 * p.along_y, p.y + 1.9 * p.along_y + cell, cell)
    if abs(p.y) < 29.0:
        limit = float(kerb_x(p.y)) + 0.05
        xs = xs[np.abs(xs) < limit]
    y, x = np.meshgrid(ys, xs, indexing="ij")
    under = road_height(x, y) < level + 0.002
    wet = under[:-1, :-1] | under[1:, :-1] | under[1:, 1:] | under[:-1, 1:]
    between = np.abs(x) < GAUGE / 2 + 0.10
    k = np.arange(x.size).reshape(x.shape)
    quads = np.stack([k[:-1, :-1], k[:-1, 1:], k[1:, 1:], k[1:, :-1]], -1)
    quads = quads[wet & ~(between[:-1, :-1] | between[1:, 1:])]
    used, quads = np.unique(quads, return_inverse=True)
    points = np.stack([x, y, np.full_like(x, level)], -1).reshape(-1, 3)[used]
    soup.add(m.water, points, quads.reshape(-1, 4), (0.0, 0.0, 1.0), points[:, :2],
             (0.012, 0.013, 0.014))


def build_road(m) -> None:
    ys = np.linspace(-STREET_END, STREET_END, 301)
    xs = np.linspace(-5.2, 5.2, 53)
    for k, part in enumerate(np.array_split(np.arange(300), 3)):
        soup = Pieces()
        add_road(soup, m, xs, ys[part[0]:part[-1] + 2])
        place(f"Road_{k}", soup)
    for name, low, high in (("RoadNorth", STREET_END, NORTH_LINE),
                            ("RoadSouth", SOUTH_LINE, -STREET_END)):
        soup = Pieces()
        side = np.linspace(-CROSS_END, -5.2, 63)
        add_road(soup, m, np.concatenate([side[:-1], xs, -side[::-1][1:]]),
                 np.linspace(low, high, 31))
        place(name, soup)
    water = Pieces()
    for p in PUDDLES:
        add_water(water, m, p)
    place("Puddles", water)
    rails = Pieces()
    for side in (-1, 1):
        for x0, x1, z, material, tone in (
                (-0.036, 0.034, 0.0035, m.rail, (0.36, 0.35, 0.34)),
                (0.034, 0.074, 0.0030, m.dark, (0.012, 0.011, 0.010)),
                (0.074, 0.092, 0.0035, m.rail, (0.20, 0.13, 0.09))):
            a, b = sorted((side * (GAUGE / 2 - x0), side * (GAUGE / 2 - x1)))
            for y0 in range(-37, 38, 5):
                rails.face(material, [(a, y0, z), (b, y0, z), (b, y0 + 5, z), (a, y0 + 5, z)],
                           tone)
    place("TramRails", rails)


# --- Pavements --------------------------------------------------------------


def kerb_paths():
    """Each pavement's kerb and, point for point, the wall behind it."""
    ys = np.linspace(28.6, -28.6, 144)
    turn = np.linspace(0.0, math.pi / 2, 10)
    for side in (-1, 1):
        run = np.arange(CROSS_END, 6.0, -0.45)
        top, low = STREET_END + CROSS_PAVEMENT, -STREET_END - CROSS_PAVEMENT
        kerb = [(x, top) for x in run]
        wall = [(x, STREET_END) for x in run]
        # The corner turns from the cross street's kerb to the street's.
        round_x = 4.0 + 2.0 * (1.0 - np.sin(turn))
        round_y = 28.6 + (top - 28.6) * np.cos(turn)
        corner = list(zip(round_x, round_y))
        kerb += corner + list(zip(kerb_x(ys), ys))[1:-1] + [(x, -y - 0.0) for x, y in
                                                            corner[::-1]]
        wall += ([(FACADE_X, STREET_END)] * len(corner)
                 + [(FACADE_X, y) for y in np.linspace(STREET_END, -STREET_END, 144)][1:-1]
                 + [(FACADE_X, -STREET_END)] * len(corner))
        kerb += [(x, low) for x in run[::-1]]
        wall += [(x, -STREET_END) for x in run[::-1]]
        kerb, wall = np.array(kerb), np.array(wall)
        kerb[:, 0] *= side
        wall[:, 0] *= side
        yield (kerb, wall) if side > 0 else (kerb[::-1], wall[::-1])
    for y, inward in ((NORTH_LINE, 1), (SOUTH_LINE, -1)):
        x = np.linspace(-CROSS_END, CROSS_END, 60) * inward
        yield (np.stack([x, np.full(60, y - inward * CROSS_PAVEMENT)], 1),
               np.stack([x, np.full(60, y)], 1))


def add_kerbstone(soup, m, a, b, inward, rng) -> None:
    along = b - a
    long = np.linalg.norm(along)
    if long < 0.05:
        return
    soup.at = c.frame_at((*a, 0.0), (*along, 0.0))
    if np.dot(np.array(soup.at.to_3x3())[:2, 1], inward) < 0.0:
        soup.at = c.frame_at((*b, 0.0), (*-along, 0.0))
    soup.shift = tuple(rng.random(2) * 2.0)
    gap, top = 0.004, PAVEMENT + rng.normal(0.0, 0.004)
    out = rng.normal(0.0, 0.005)
    tone = np.array((0.42, 0.41, 0.40)) * rng.uniform(0.72, 1.12)
    x0, x1, wide = gap, long - gap, 0.17
    lean = rng.normal(0.0, 0.003)
    soup.face(m.concrete, [(x0, out, -0.12), (x1, out, -0.12), (x1, out, top - 0.03 + lean),
                           (x0, out, top - 0.03)], tone * 0.62)
    soup.face(m.concrete, [(x0, out, top - 0.03), (x1, out, top - 0.03 + lean),
                           (x1, out + 0.026, top + lean), (x0, out + 0.026, top)], tone)
    soup.face(m.concrete, [(x0, out + 0.026, top), (x1, out + 0.026, top + lean),
                           (x1, wide, top + lean), (x0, wide, top)], tone * 0.9)
    soup.face(m.dark, [(x0 - 0.02, 0.02, top - 0.012), (x1 + 0.02, 0.02, top - 0.012),
                       (x1 + 0.02, wide + 0.01, top - 0.012),
                       (x0 - 0.02, wide + 0.01, top - 0.012)], (0.02, 0.02, 0.018))


def resample(path, step: float):
    reach = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    rng = array_rng("kerb", len(path), round(path[0, 0]), round(path[0, 1]))
    cuts = [0.0]
    while cuts[-1] < reach[-1] - 1.4 * step:
        cuts.append(cuts[-1] + step * rng.uniform(0.72, 1.28))
    cuts.append(reach[-1])
    return np.stack([np.interp(cuts, reach, path[:, k]) for k in (0, 1)], 1), rng


def build_pavements(m) -> None:
    for k, (kerb, wall) in enumerate(kerb_paths()):
        flags, stones = Pieces(), Pieces()
        across = np.linspace(0.0, 1.0, 5)[:, None, None]
        flat = kerb[None] * (1.0 - across) + wall[None] * across
        x, y = flat[..., 0], flat[..., 1]
        high = PAVEMENT - 0.005 + 0.006 * across[..., 0] + 0.004 * c.world_noise(
            x, y, 1.6, "flags", 3)
        tone = 1.0 + 0.13 * c.world_noise(x, y, 2.3, "pavement", 4) - 0.22 * across[..., 0] ** 4
        points = np.stack([x, y, high], -1)
        way = np.cross(points[1, 1] - points[0, 1], points[0, 2] - points[0, 1])
        flags.grid(m.paving, points, np.broadcast_to((0.0, 0.0, 1.0), points.shape),
                   flat / TILE_METRES["Paving"],
                   np.clip(tone, 0, 1)[..., None] * np.array(WHITE), np.ones_like(x),
                   flip=bool(way[2] < 0.0))
        place(f"Pavement_{k}", flags)
        ends, rng = resample(kerb, 0.9)
        middle = 0.5 * (ends[1:] + ends[:-1])
        for a, b, at in zip(ends[:-1], ends[1:], middle):
            nearest = wall[np.argmin(np.linalg.norm(kerb - at, axis=1))]
            add_kerbstone(stones, m, a, b, nearest - at, rng)
        place(f"Kerb_{k}", stones)


# --- Windows, doors and what hangs on walls ---------------------------------

WINDOW_SIZES = {"sash": (1.10, 1.75), "casement": (1.30, 1.55), "tall": (1.20, 2.15)}
WINDOW_TONES = {"sash": (0.62, 0.59, 0.51), "casement": (0.055, 0.085, 0.075),
                "tall": (0.115, 0.055, 0.035)}
WINDOW_DEPTH = 0.17


@cache
def window_mesh(m, kind: str, room: int, lit: bool):
    wide, tall = WINDOW_SIZES[kind]
    tone, soup = WINDOW_TONES[kind], Pieces()
    half, bar, y = wide / 2, 0.055, WINDOW_DEPTH - 0.05

    def rod(x0, x1, z0, z1, front=0.0):
        soup.box(m.paint, (x0, y + front, z0), (x1, WINDOW_DEPTH, z1), tone, "b")

    material, dim = (m.lit, 0.35) if lit else (m.glass, 0.09)
    soup.shown(material, m.rooms, ROOMS[room], -half, half, WINDOW_DEPTH - 0.012, 0, tall,
               (dim,) * 3)
    for x in (-half, half - bar):
        rod(x, x + bar, 0.0, tall)
    rod(-half + bar, half - bar, 0.0, bar)
    rod(-half + bar, half - bar, tall - bar, tall)
    if kind == "sash":
        rod(-half + bar, half - bar, tall * 0.5 - 0.025, tall * 0.5 + 0.025, -0.02)
        rod(-0.012, 0.012, tall * 0.5 + 0.025, tall - bar, 0.015)
    else:
        rod(-0.04, 0.04, bar, tall - bar, -0.012)
        high = tall * 0.72
        rod(-half + bar, -0.04, high - 0.02, high + 0.02, 0.008)
        rod(0.04, half - bar, high - 0.02, high + 0.02, 0.008)
    soup.box(m.concrete, (-half - 0.09, -0.075, -0.085), (half + 0.09, 0.13, 0.0),
             (0.72, 0.70, 0.66), "b")
    soup.stain(m, "sill", -half - 0.06, half + 0.06, -0.004, -0.95, -0.08, 0.55)
    return c.make_mesh(f"Window_{kind}_{room}_{'Lit' if lit else 'Dark'}", soup)


@cache
def balcony_mesh(m):
    soup, half, out = Pieces(), 1.02, 0.78
    soup.box(m.concrete, (-half, -out, -0.13), (half, 0.0, 0.0), (0.66, 0.64, 0.60), "b")
    for x in (-0.75, 0.75):
        soup.face(m.concrete, [(x - 0.06, -0.55, -0.13), (x + 0.06, -0.55, -0.13),
                               (x + 0.06, 0, -0.5), (x - 0.06, 0, -0.5)][::-1],
                  (0.5, 0.48, 0.45))
        for side in (-1, 1):
            corners = [(x + side * 0.06, 0, -0.5), (x + side * 0.06, 0, -0.13),
                       (x + side * 0.06, -0.55, -0.13), (x + side * 0.06, -0.28, -0.33)]
            soup.face(m.concrete, corners if side < 0 else corners[::-1], (0.5, 0.48, 0.45))
    corners = np.array([(-half + 0.03, 0.0), (-half + 0.03, -out + 0.03),
                        (half - 0.03, -out + 0.03), (half - 0.03, 0.0)])
    for a, b in zip(corners[:-1], corners[1:]):
        for z, thick in ((0.09, 0.012), (0.98, 0.022)):
            soup.tube(m.paint, [(*a, z), (*b, z)], thick, 6, IRON)
        count = round(float(np.linalg.norm(b - a)) / 0.115)
        for k in range(count):
            x, y = a + (b - a) * (k + 0.5) / count
            soup.tube(m.paint, [(x, y, 0.0), (x, y, 0.98)], 0.0075, 4, IRON)
    return c.make_mesh("Balcony", soup)


@cache
def conditioner_mesh(m):
    soup, tone = Pieces(), (0.66, 0.65, 0.60)
    soup.box(m.paint, (-0.42, -0.42, 0.0), (0.42, -0.10, 0.60), tone)
    turn = np.linspace(0.0, c.TAU, 21)
    for radius in (0.07, 0.13, 0.19, 0.245):
        ring = np.stack([-0.12 + radius * np.cos(turn), np.full(21, -0.428),
                         0.30 + radius * np.sin(turn)], -1)
        soup.tube(m.paint, ring, 0.006, 4, (0.30, 0.30, 0.28))
    soup.face(m.dark, [(-0.36, -0.423, 0.06), (0.12, -0.423, 0.06), (0.12, -0.423, 0.54),
                       (-0.36, -0.423, 0.54)], (0.05, 0.05, 0.05))
    for z in np.arange(0.10, 0.52, 0.045):
        soup.box(m.paint, (0.18, -0.43, z), (0.38, -0.42, z + 0.018), (0.38, 0.37, 0.34), "b")
    for x in (-0.32, 0.32):
        soup.box(m.paint, (x - 0.02, -0.42, -0.04), (x + 0.02, 0.0, 0.0), IRON)
        soup.tube(m.paint, [(x, -0.36, -0.03), (x, 0.0, -0.34)], 0.014, 5, IRON)
    soup.tube(m.cable, [(0.42, -0.2, 0.15), (0.52, -0.1, 0.10), (0.52, -0.02, -0.1),
                        (0.52, -0.02, -1.3)], 0.014, 6, (0.35, 0.34, 0.31))
    soup.stain(m, "leak", -0.45, 0.15, -0.004, -1.5, 0.0, 0.8)
    return c.make_mesh("AirConditioner", soup)


@cache
def door_lamp_mesh(m):
    soup = Pieces()
    soup.box(m.paint, (-0.05, -0.03, -0.07), (0.05, 0.0, 0.09), IRON)
    soup.tube(m.paint, [(0, 0, 0.02), (0, -0.12, 0.10), (0, -0.22, 0.06)], 0.012, 6, IRON)
    stadium.loft(soup, m.paint, [(0, -0.22, -0.02), (0, -0.22, 0.07)],
                 [(0.13, 0.13), (0.035, 0.035)], 14, np.asarray(IRON))
    stadium.loft(soup, m.bulb, [(0, -0.22, -0.075), (0, -0.22, -0.05), (0, -0.22, 0.0)],
                 [(0.012, 0.012), (0.042, 0.042), (0.034, 0.034)], 10,
                 np.array((1.0, 0.85, 0.6)))
    return c.make_mesh("DoorLampFitting", soup)


@cache
def lamp_mesh(m, kind: int):
    """A pleated paper shade under its flex, hung from the origin."""
    soup, sides = Pieces(), 32
    section = [[(0.05, -0.32), (0.16, -0.36), (0.25, -0.56), (0.245, -0.60)],
               [(0.13, -0.32), (0.17, -0.33), (0.19, -0.66), (0.15, -0.68)],
               [(0.05, -0.32), (0.21, -0.45), (0.21, -0.52), (0.09, -0.70)]][kind]
    soup.tube(m.cable, [(0, 0, 0), (0, 0, -0.33)], 0.007, 5, (0.02, 0.02, 0.02))
    turn = np.linspace(0.0, c.TAU, 2 * sides + 1)
    pleat = np.where(np.arange(2 * sides + 1) % 2 == 0, 1.0, 0.93)
    radius, high = np.array(section).T
    points = np.stack([radius[:, None] * pleat * np.cos(turn),
                       radius[:, None] * pleat * np.sin(turn),
                       np.broadcast_to(high[:, None], (len(high), len(turn)))], -1)
    outward = np.stack(np.broadcast_arrays(np.cos(turn), np.sin(turn), 0.0), -1)
    normals = np.broadcast_to(outward, points.shape)
    tone = np.broadcast_to((0.78, 0.66, 0.48), points.shape)
    soup.grid(m.paper, points, normals, points[..., :2], tone, np.ones(points.shape[:2]),
              flip=False)
    for at in (0, -1):
        ring = np.stack([radius[at] * np.cos(turn[::4]), radius[at] * np.sin(turn[::4]),
                         np.full(len(turn[::4]), high[at])], -1)
        soup.tube(m.paint, ring, 0.007, 5, IRON)
    stadium.loft(soup, m.bulb, [(0, 0, high[-1] + 0.02), (0, 0, high[-1] + 0.10)],
                 [(radius[-1] * 0.9,) * 2, (radius[-1] * 0.9,) * 2], 16,
                 np.array((1.0, 0.85, 0.6)))
    return c.make_mesh(f"PaperLamp_{kind}", soup)


# --- Buildings --------------------------------------------------------------


@dataclass
class Shop:
    x: float
    wide: float
    sign: str
    tone: tuple
    stripes: tuple = None
    lit: bool = False


@dataclass
class Door:
    x: float
    name: str = None
    tone: tuple = (0.05, 0.10, 0.085)


@dataclass
class House:
    wide: float
    storeys: int
    wall: str
    tone: tuple
    window: str
    ground: list = field(default_factory=list)
    balconies: float = 0.0
    coolers: float = 0.2
    pitched: bool = False
    patch: str = None

    @property
    def tall(self) -> float:
        return GROUND + (self.storeys - 1) * STOREY


SHOP_HIGH, DOOR_WIDE, DOOR_HIGH, DOOR_DEEP = 2.45, 1.15, 2.32, 1.5


def wall_tint(house: House, seed: str, x, z):
    """Dirt gathers at the foot, under the parapet and in broad patches."""
    x, z = np.asarray(x, float), np.asarray(z, float)
    shift = array_rng(seed).random() * 500.0
    tone = 0.94 + 0.10 * c.world_noise(x + shift, z, 4.5, "wall", 3)
    tone = tone - 0.30 * np.exp(-np.maximum(z - 0.1, 0.0) / 0.7)
    tone = tone - 0.16 * np.exp(-np.maximum(house.tall + PARAPET - z, 0.0) / 0.6)
    return np.clip(tone[..., None] * np.asarray(house.tone), 0.0, 1.0)


def add_wall(soup, material, tint, x0, x1, z0, z1, holes) -> None:
    """A wall with rectangular holes, cut on one grid so no edge ends midway
    along another."""
    def cuts(low, high, edges, step):
        found = sorted({low, high, *(round(e, 4) for e in edges if low < e < high)})
        filled = []
        for a, b in zip(found[:-1], found[1:]):
            filled += list(np.linspace(a, b, max(math.ceil((b - a) / step), 1) + 1)[:-1])
        return np.array(filled + [high])

    xs = cuts(x0, x1, [e for h in holes for e in h[:2]], 1.3)
    zs = cuts(z0, z1, [e for h in holes for e in h[2:]] + [0.35, 0.8, 1.5, z1 - 0.5], 1.3)
    x, z = np.meshgrid(xs, zs)
    middle_x, middle_z = 0.5 * (xs[1:] + xs[:-1]), 0.5 * (zs[1:] + zs[:-1])
    solid = np.ones((len(zs) - 1, len(xs) - 1), bool)
    for a, b, low, high in holes:
        solid &= ~((middle_z[:, None] > low) & (middle_z[:, None] < high)
                   & (middle_x > a) & (middle_x < b))
    k = np.arange(x.size).reshape(x.shape)
    quads = np.stack([k[:-1, :-1], k[:-1, 1:], k[1:, 1:], k[1:, :-1]], -1)[solid]
    used, quads = np.unique(quads, return_inverse=True)
    points = np.stack([x, np.zeros_like(x), z], -1).reshape(-1, 3)[used]
    soup.add(material, points, quads.reshape(-1, 4), (0.0, -1.0, 0.0),
             soup.metres(material, points, (0.0, 1.0, 0.0)), tint(points[:, 0], points[:, 2]))


def add_awning(soup, m, x0, x1, stripes, out: float) -> None:
    high, low, count = 2.50, 2.14, max(round((x1 - x0) / 0.24), 4)
    edges = np.linspace(x0, x1, count + 1)
    for k, (a, b) in enumerate(zip(edges[:-1], edges[1:])):
        tone = stripes[k % 2]
        sag = [(0.0, high), (-0.5 * out, (high + low) / 2 - 0.035), (-out, low)]
        for (y0, z0), (y1, z1) in zip(sag[:-1], sag[1:]):
            soup.face(m.canvas, [(a, y1, z1), (b, y1, z1), (b, y0, z0), (a, y0, z0)], tone)
        middle = (a + b) / 2
        soup.face(m.canvas, [(a, -out, low - 0.13), (middle, -out, low - 0.19),
                             (middle, -out, low), (a, -out, low)], tone)
        soup.face(m.canvas, [(middle, -out, low - 0.19), (b, -out, low - 0.13),
                             (b, -out, low), (middle, -out, low)], tone)
    soup.tube(m.paint, [(x0, -out, low), (x1, -out, low)], 0.016, 6, IRON)
    for x in (x0 + 0.03, x1 - 0.03):
        soup.tube(m.paint, [(x, -out, low), (x, -0.02, low - 0.10)], 0.012, 5, IRON)


def add_shop(soup, m, frame, shop: Shop, wall, narrow: bool, name: str) -> None:
    x0, x1, z0 = shop.x, shop.x + shop.wide, PAVEMENT
    soup.lining(m.paint, x0, x1, z0, SHOP_HIGH, 0.30, shop.tone)
    if shop.lit:
        soup.box(m.paint, (x0, 0.13, z0), (x1, 0.3, 0.62), shop.tone, "bd")
        soup.shown(m.lit, m.rooms, SHOPS[len(shop.sign) % 2], x0, x1, 0.27, 0.62, SHOP_HIGH,
                   (0.4,) * 3)
        for x in np.linspace(x0, x1, max(round(shop.wide / 1.0), 2) + 1):
            soup.box(m.paint, (max(x - 0.035, x0), 0.18, 0.62),
                     (min(x + 0.035, x1), 0.27, SHOP_HIGH), shop.tone, "b")
        place(f"ShopLight_{name}", None, shifted(frame, shop.x + shop.wide / 2, -0.4, 1.6))
    else:
        soup.face(m.shutter, [(x0, 0.20, z0), (x1, 0.20, z0), (x1, 0.20, SHOP_HIGH),
                              (x0, 0.20, SHOP_HIGH)], np.asarray(shop.tone) * 0.75 + 0.16)
        soup.box(m.paint, (x0, 0.165, z0), (x1, 0.2, z0 + 0.09), (0.2, 0.2, 0.19), "bd")
        soup.stain(m, "foot", x0, x1, 0.195, z0, z0 + 0.7, 0.8)
    for x in (x0 - 0.17, x1):
        soup.box(m.paint, (x, -0.055, z0 - 0.02), (x + 0.17, 0.0, SHOP_HIGH + 0.05),
                 shop.tone, "b")
        soup.box(m.paint, (x - 0.015, -0.075, z0 - 0.02), (x + 0.185, 0.0, z0 + 0.24),
                 np.asarray(shop.tone) * 0.8, "b")
    low, high = SHOP_HIGH + 0.05, SHOP_HIGH + 0.05 + (shop.wide + 0.34) * 0.14
    high = min(high, GROUND - 0.09)
    soup.box(m.paint, (x0 - 0.17, -0.10, low), (x1 + 0.17, 0.0, high), shop.tone, "b")
    soup.box(m.paint, (x0 - 0.21, -0.16, high), (x1 + 0.21, 0.0, high + 0.05), shop.tone, "b")
    if shop.sign:
        reach = min(shop.wide / 2 + 0.12, (high - low) * 2.0 * 1.25)
        middle = (x0 + x1) / 2
        soup.shown(m.sign, m.signs, shop.sign, middle - reach, middle + reach, -0.104,
                   low + 0.015, high - 0.015)
    if shop.stripes:
        add_awning(soup, m, x0 - 0.05, x1 + 0.05, shop.stripes, 0.72 if narrow else 1.05)


def add_door(soup, m, frame, door: Door, house: House, material) -> None:
    """A deep lit porch, with a panelled door at its back."""
    x0, x1, z0 = door.x - DOOR_WIDE / 2, door.x + DOOR_WIDE / 2, PAVEMENT
    deep = DOOR_DEEP if door.name else 0.32
    soup.lining(m.render, x0, x1, z0, DOOR_HIGH, deep, (0.62, 0.55, 0.46), False)
    soup.face(m.paving, [(x0, 0, z0 + 0.012), (x1, 0, z0 + 0.012), (x1, deep, z0 + 0.012),
                         (x0, deep, z0 + 0.012)], (0.8, 0.78, 0.75))
    soup.box(m.wood, (x0, deep - 0.05, z0), (x1, deep, DOOR_HIGH), door.tone, "bd")
    for a, b in ((0.10, 0.43), (0.57, 0.90)):
        for low, high in ((0.09, 0.42), (0.48, 0.92)):
            inner = [x0 + a * DOOR_WIDE, x0 + b * DOOR_WIDE,
                     z0 + low * (DOOR_HIGH - z0), z0 + high * (DOOR_HIGH - z0)]
            soup.box(m.paint, (inner[0], deep - 0.066, inner[2]), (inner[1], deep, inner[3]),
                     np.asarray(door.tone) * 1.5, "b")
    soup.box(m.rail, (x1 - 0.16, deep - 0.12, 1.08), (x1 - 0.13, deep - 0.05, 1.24),
             (0.5, 0.36, 0.16))
    stone = (0.70, 0.67, 0.62)
    for a, b, low, high in ((x0 - 0.16, x0, 0.05, DOOR_HIGH), (x1, x1 + 0.16, 0.05, DOOR_HIGH),
                            (x0 - 0.22, x1 + 0.22, DOOR_HIGH, DOOR_HIGH + 0.2)):
        soup.box(m.concrete, (a, -0.045, low), (b, 0.0, high), stone, "b")
    soup.box(m.concrete, (x0 - 0.05, -0.18, 0.0), (x1 + 0.05, 0.02, z0 + 0.03), stone, "bd")
    place("DoorLampFitting", door_lamp_mesh(m), shifted(frame, door.x, 0.0, DOOR_HIGH + 0.34))
    if door.name:
        place(f"Doorway_{door.name}", None, shifted(frame, door.x, 0.0, z0))
        place(f"DoorLight_{door.name}", None,
              shifted(frame, door.x, -0.24, DOOR_HIGH + 0.24))


def add_front(m, house: House, frame, wide: float, ground: list, name: str) -> None:
    rng = array_rng("front", name)
    soup = Pieces(frame, tuple(rng.random(2) * 9.0))
    material = getattr(m, house.wall)
    holes, windows = [], []
    patch = None
    if house.patch:
        patch = (wide / 2 - PATCH_HALF, wide / 2 + PATCH_HALF, PATCH_LOW, PATCH_HIGH)
        holes.append(patch)
    w, h = WINDOW_SIZES[house.window]
    bays = max(round((wide - 0.5) / 2.55), 1)
    pitch = (wide - 0.5) / bays
    for floor in range(1, house.storeys):
        for bay in range(bays):
            x = 0.25 + (bay + 0.5) * pitch
            z = GROUND + (floor - 1) * STOREY + (0.32 if house.window == "tall" else 0.78)
            if patch and z < patch[3] + 0.3 and abs(x - wide / 2) < PATCH_HALF + w / 2 + 0.2:
                continue
            holes.append((x - w / 2, x + w / 2, z, z + h))
            windows.append((x, z))
    for thing in ground:
        if isinstance(thing, Shop):
            holes.append((thing.x, thing.x + thing.wide, PAVEMENT, SHOP_HIGH))
        else:
            holes.append((thing.x - DOOR_WIDE / 2, thing.x + DOOR_WIDE / 2, PAVEMENT,
                          DOOR_HIGH))

    top = house.tall if house.pitched else house.tall + PARAPET

    def tint(x, z):
        return wall_tint(house, name, x, z)

    add_wall(soup, material, tint, 0.0, wide, -0.05, top, holes)
    trim = np.array((0.74, 0.71, 0.65)) * rng.uniform(0.75, 1.0)
    spans = [(0.0, wide)]
    if patch:
        spans = [(0.0, patch[0] - 0.02), (patch[1] + 0.02, wide)]
    for a, b in spans:
        soup.box(m.concrete, (a, -0.07, GROUND - 0.03), (b, 0.0, GROUND + 0.10), trim, "b")
    for low, high, out in ((-0.42, -0.30, 0.07), (-0.30, -0.16, 0.16), (-0.16, -0.06, 0.24)):
        z = house.tall + 0.35
        soup.box(m.concrete, (0.0, -out, z + low), (wide, 0.0, z + high), trim, "b")

    for x, z in windows:
        soup.lining(material, x - w / 2, x + w / 2, z, z + h, WINDOW_DEPTH,
                    np.asarray(house.tone) * 0.86, False)
        if house.wall != "render":
            soup.box(m.concrete, (x - w / 2 - 0.10, -0.022, z + h), (x + w / 2 + 0.10, 0.0,
                                                                     z + h + 0.19),
                     trim, "b")
        window = window_mesh(m, house.window, int(rng.integers(len(ROOMS))),
                             bool(rng.random() < 0.30))
        place("Window", window, shifted(frame, x, 0.0, z))
        near = patch and abs(x - wide / 2) < PATCH_HALF + 1.6 and z < PATCH_HIGH
        draw = rng.random()
        if draw < house.balconies and not near:
            place("Balcony", balcony_mesh(m), shifted(frame, x, 0.0, z - 0.09))
        elif draw > 1.0 - house.coolers and not near and pitch - w > 1.0:
            place("AirConditioner", conditioner_mesh(m),
                  shifted(frame, x + pitch / 2, 0.0, z + rng.uniform(-0.1, 0.5)))
    for k, thing in enumerate(ground):
        if isinstance(thing, Shop):
            add_shop(soup, m, frame, thing, material, bool(house.patch), f"{name}_{k}")
        else:
            add_door(soup, m, frame, thing, house, material)
    dress_wall(soup, m, house, wide, top, holes, rng)
    place(f"Front_{name}", soup)
    if patch:
        break_wall(m, house, frame, patch, material, tint, soup.shift)


def dress_wall(soup, m, house, wide, top, holes, rng) -> None:
    """Pipes, wires, stains and posters."""
    tone = np.array([(0.10, 0.10, 0.10), (0.30, 0.28, 0.24), (0.13, 0.06, 0.04)][
        int(rng.integers(3))])
    x = wide - 0.13
    soup.tube(m.paint, [(x, -0.10, 0.12), (x, -0.10, top - 0.35), (x, 0.05, top - 0.15)],
              0.047, 9, tone)
    for z in np.arange(0.6, top - 0.6, 1.9):
        soup.tube(m.paint, [(x, -0.10, z), (x, -0.10, z + 0.07)], 0.061, 9, tone * 0.85)
        soup.box(m.paint, (x - 0.02, -0.08, z + 0.02), (x + 0.02, 0.0, z + 0.05), tone, "b")
    for a in np.arange(0.0, wide - 0.1, 2.0):
        b = min(a + 2.0, wide)
        soup.stain(m, "foot", a, b, -0.004, 0.09, 0.09 + rng.uniform(0.6, 1.1), 0.7)
        soup.stain(m, "sill", a, b, -0.005, house.tall - 1.5, house.tall - 0.07, 0.5)

    def free(x0, x1, z0, z1):
        return all(x1 < a or x0 > b or z1 < low or z0 > high for a, b, low, high in holes)

    for _ in range(9):
        a, z, size = rng.uniform(0, wide - 1.6), rng.uniform(1.0, top - 3), rng.uniform(0.7, 1.6)
        kind = "leak" if rng.random() < 0.5 else "blotch"
        if free(a, a + size, z, z + size * 1.5):
            soup.stain(m, kind, a, a + size, -0.0055, z, z + size * 1.5, rng.uniform(0.3, 0.6))
    put, first, designs = 0, 0.0, rng.permutation(len(POSTERS))
    for _ in range(60):
        a, z = rng.uniform(0.3, wide - 1.0), rng.uniform(0.95, 1.35)
        if put:
            # The others go up beside the first, in a cluster.
            a = first + rng.uniform(0.50, 0.58) * put
        box = (a, a + 0.48, z - 0.05, z + 0.8)
        if put < 3 and a < wide - 0.7 and free(*box):
            first = first if put else a
            holes = holes + [box]
            lean = rng.normal(0.0, 0.012)
            uv = m.signs.uv(POSTERS[designs[put]], np.array([0, 1, 1, 0]),
                            np.array([0, 0, 1, 1]))
            soup.face(m.sign, [(a, -0.007, z), (a + 0.48, -0.007, z + lean),
                               (a + 0.48 - lean, -0.007, z + 0.72 + lean),
                               (a - lean, -0.007, z + 0.72)], (0.85, 0.82, 0.76), uv)
            put += 1
    for _ in range(40):
        a = rng.uniform(0.4, wide - 1.2)
        if free(a - 0.1, a + 0.75, 0.3, 2.75):
            add_meters(soup, m, a, rng)
            break
    if not house.patch:
        for lift in (0.0, 0.07):
            xs = np.linspace(0.0, wide, max(round(wide / 0.4), 4) + 1)
            sag = 0.05 * np.abs(np.sin(xs / wide * math.pi * max(round(wide / 3), 1)))
            soup.tube(m.cable, np.stack([xs, np.full_like(xs, -0.10 - lift * 0.3),
                                         GROUND + 0.22 + lift - sag], -1), 0.013, 5,
                      (0.02, 0.02, 0.022))


def add_meters(soup, m, x: float, rng) -> None:
    """A meter cabinet and the conduits that feed it."""
    grey = np.array((0.40, 0.41, 0.39)) * rng.uniform(0.6, 1.0)
    soup.box(m.paint, (x, -0.17, 0.85), (x + 0.46, 0.0, 1.55), grey, "b")
    soup.box(m.paint, (x + 0.025, -0.18, 0.875), (x + 0.435, -0.16, 1.525), grey * 1.12, "b")
    soup.box(m.iron, (x + 0.38, -0.195, 1.15), (x + 0.40, -0.17, 1.25), IRON)
    for k, high in enumerate((2.72, 2.62, 2.72)):
        at = x + 0.09 + 0.13 * k
        soup.tube(m.paint, [(at, -0.05, 1.5), (at, -0.05, high), (at + 0.03, 0.02, high + 0.05)],
                  0.017, 7, grey * 0.8)
        soup.box(m.paint, (at - 0.035, -0.07, 2.1), (at + 0.035, 0.0, 2.125), grey * 0.6, "b")
    soup.stain(m, "leak", x - 0.1, x + 0.55, -0.0055, 0.12, 0.88, 0.6)


def add_roof(m, house: House, frame, wide: float, deep: float, name: str,
             fronted: str) -> None:
    """The walls without a front, and the roof. fronted names the side, l or r,
    that has a front of its own."""
    rng = array_rng("roof", name)
    soup, high = Pieces(frame, tuple(rng.random(2) * 5.0)), house.tall
    wall = getattr(m, house.wall)
    top = high if house.pitched else high + PARAPET
    tint = np.asarray(house.tone) * 0.78
    for side, corners in (
            ("l", [(0, deep, 0), (0, 0, 0), (0, 0, top), (0, deep, top)]),
            ("r", [(wide, 0, 0), (wide, deep, 0), (wide, deep, top), (wide, 0, top)]),
            ("b", [(wide, deep, 0), (0, deep, 0), (0, deep, top), (wide, deep, top)])):
        if side != fronted:
            soup.face(wall, corners, tint)
    if house.pitched:
        rise, eave, middle = deep * 0.33, 0.3, deep / 2
        slate = np.array((0.16, 0.165, 0.18))
        steps = np.linspace(0.0, 1.0, 17)
        for a, b in zip(steps[:-1], steps[1:]):
            for side in (0, 1):
                def across(share):
                    y = -eave + share * (middle + eave)
                    return deep - y if side else y

                low, up = high + rise * a + 0.03, high + rise * b
                corners = [(-0.05, across(a), low), (wide + 0.05, across(a), low),
                           (wide + 0.05, across(b), up), (-0.05, across(b), up)]
                if side:
                    corners = [corners[k] for k in (1, 0, 3, 2)]
                soup.face(m.concrete, corners, slate * rng.uniform(0.85, 1.15))
        for x, turn in ((0.0, 1), (wide, -1)):
            corners = [(x, deep, high), (x, 0, high), (x, middle - 0.1, high + rise),
                       (x, middle + 0.1, high + rise)]
            soup.face(wall, corners if turn > 0 else [corners[k] for k in (1, 0, 3, 2)], tint)
        soup.box(m.concrete, (-0.05, middle - 0.12, high + rise - 0.06),
                 (wide + 0.05, middle + 0.12, high + rise + 0.06), slate)
        soup.tube(m.paint, [(0, -0.36, high + 0.02), (wide, -0.36, high + 0.02)], 0.07, 8, IRON)
        chimney = rng.uniform(0.15, 0.8) * wide
        soup.box(m.brick, (chimney, middle - 0.9, high + 1.0),
                 (chimney + 0.75, middle - 0.35, high + rise + 1.1), (0.8, 0.8, 0.8), "d")
        for k in (0.2, 0.55):
            soup.tube(m.concrete, [(chimney + k, middle - 0.62, high + rise + 1.1),
                                   (chimney + k, middle - 0.62, high + rise + 1.5)],
                      [0.11, 0.09], 9, (0.5, 0.27, 0.18))
    else:
        t = 0.24
        soup.face(m.concrete, [(0, 0, high), (wide, 0, high), (wide, deep, high),
                               (0, deep, high)], (0.20, 0.20, 0.205))
        for low, up, outer in (((0, 0), (wide, t), "flr"),
                               ((0, deep - t), (wide, deep), "blr"),
                               ((0, t), (t, deep - t), "lfb"),
                               ((wide - t, t), (wide, deep - t), "rfb")):
            soup.box(m.render, (*low, high), (*up, top), (0.55, 0.54, 0.52), "du" + outer)
            soup.box(m.concrete, (low[0], low[1] - 0.04, top), (up[0], up[1] + 0.04, top + 0.07),
                     (0.7, 0.68, 0.64))
        x = rng.uniform(0.2, 0.45) * wide
        soup.box(m.render, (x, deep * 0.55, high), (x + 2.4, deep * 0.55 + 2.6, high + 2.4),
                 (0.7, 0.67, 0.62), "d")
        soup.box(m.concrete, (x - 0.1, deep * 0.55 - 0.1, high + 2.4),
                 (x + 2.5, deep * 0.55 + 2.7, high + 2.52), (0.4, 0.4, 0.4))
        soup.box(m.wood, (x + 0.7, deep * 0.55 - 0.03, high), (x + 1.6, deep * 0.55, high + 2.0),
                 (0.3, 0.35, 0.34), "bd")
        for _ in range(3):
            px, py = rng.uniform(0.6, wide - 0.6), rng.uniform(0.9, deep * 0.5)
            soup.tube(m.paint, [(px, py, high), (px, py, high + 0.7), (px + 0.2, py, high + 0.85)],
                      0.08, 8, (0.42, 0.42, 0.40))
        place("AirConditioner", conditioner_mesh(m),
              shifted(frame, min(x + 3.4, wide - 0.8), deep * 0.6, high + 0.36))
        ax = rng.uniform(0.2, 0.8) * wide
        soup.tube(m.paint, [(ax, deep * 0.5, high), (ax, deep * 0.5, high + 3.2)], 0.018, 5, IRON)
        for k in range(5):
            half = 0.5 - 0.06 * k
            z = high + 3.1 - 0.16 * k
            soup.tube(m.paint, [(ax - half, deep * 0.5, z), (ax + half, deep * 0.5, z)], 0.008, 4,
                      IRON)
    place(f"Block_{name}", soup)


def build_house(m, house: House, frame, name: str, fronted: str = "") -> None:
    add_front(m, house, frame, house.wide, house.ground, name)
    add_roof(m, house, frame, house.wide, DEPTH, name, fronted)


# --- The impact patches -----------------------------------------------------


def clipped(polygon, point, normal):
    """The part of a convex polygon behind a line."""
    kept = []
    for a, b in zip(polygon, np.roll(polygon, -1, axis=0)):
        da, db = np.dot(a - point, normal), np.dot(b - point, normal)
        if da <= 0.0:
            kept.append(a)
        if (da < 0.0 < db) or (db < 0.0 < da):
            kept.append(a + (b - a) * da / (da - db))
    return np.array(kept)


def broken_cells(low, high, key: str, count: int = 34) -> list:
    """The rectangle in jagged cells, smaller towards the middle. Neighbours
    share every point of the edge between them."""
    rng, middle = array_rng("cells", key), 0.5 * (low + high)
    half = 0.5 * (high - low)
    radius = rng.random(count) ** 0.75
    angle = np.arange(count) * 2.39996 + rng.random(count) * 0.5
    seeds = middle + np.stack([np.cos(angle), np.sin(angle)], 1) * radius[:, None] * half
    box = np.array([low, (high[0], low[1]), high, (low[0], high[1])])

    def cells():
        for k, seed in enumerate(seeds):
            cell = box
            for j, other in enumerate(seeds):
                if j != k:
                    cell = clipped(cell, 0.5 * (seed + other), other - seed)
            yield cell

    for _ in range(3):
        seeds = 0.45 * seeds + 0.55 * np.array([cell.mean(0) for cell in cells()])

    corners, edges = [], {}

    def corner(point) -> int:
        for k, known in enumerate(corners):
            if np.linalg.norm(known - point) < 1e-3:
                return k
        corners.append(point)
        return len(corners) - 1

    def on_border(a, b) -> bool:
        return any(abs(a[k] - side[k]) < 1e-6 and abs(b[k] - side[k]) < 1e-6
                   for k in (0, 1) for side in (low, high))

    def jagged(i: int, j: int):
        """The points from corner i up to j, without j."""
        first, last = min(i, j), max(i, j)
        if (first, last) not in edges:
            a, b = corners[first], corners[last]
            line = [a, b]
            if not on_border(a, b):
                draw = array_rng("edge", key, first, last)
                for level in range(3):
                    finer = [line[0]]
                    for p, q in zip(line[:-1], line[1:]):
                        aside = np.array((p[1] - q[1], q[0] - p[0]))
                        finer += [0.5 * (p + q) + aside * draw.uniform(-0.16, 0.16), q]
                    line = finer
            edges[first, last] = line
        line = edges[first, last]
        return line[:-1] if i == first else line[:0:-1]

    result = []
    for cell in cells():
        ring = [corner(point) for point in cell]
        ring = [k for n, k in enumerate(ring) if k != ring[n - 1]]
        result.append(np.array([p for i, j in zip(ring, ring[1:] + ring[:1])
                                for p in jagged(i, j)]))
    return result


def chunk_mesh(name: str, outline, centre, front, tint, m, shift):
    """A prism of wall about its centre, finished on its front alone."""
    count = len(outline)
    points, faces, uvs, tints, slots = [], [], [], [], []

    def add(corners, uv, colour, slot):
        start = len(points)
        points.extend(np.asarray(corners) - centre)
        faces.append(tuple(range(start, start + len(corners))))
        uvs.extend(uv)
        tints.extend(np.broadcast_to(colour, (len(corners), 3)))
        slots.append(slot)

    front_tile, inner_tile = TILE_METRES[front.name], TILE_METRES["Rubble"]
    flat = [Vector((*p, 0.0)) for p in outline]
    area = 0.5 * np.sum(outline[:, 0] * np.roll(outline[:, 1], -1)
                        - np.roll(outline[:, 0], -1) * outline[:, 1])
    if area < 0.0:
        raise RuntimeError(f"{name} runs clockwise")
    for triangle in tessellate_polygon([flat]):
        p = outline[list(triangle)]
        one, two = p[1] - p[0], p[2] - p[0]
        p = p if one[0] * two[1] > one[1] * two[0] else p[::-1]
        add([(x, 0.0, z) for x, z in p], (p + shift) / front_tile, tint(p[:, 0], p[:, 1]), 0)
        p = p[::-1]
        add([(x, CHUNK_DEPTH, z) for x, z in p], p / inner_tile, (0.7, 0.7, 0.7), 1)
    reach = 0.0
    for k in range(count):
        a, b = outline[k], outline[(k + 1) % count]
        long = float(np.linalg.norm(b - a))
        add([(a[0], 0.0, a[1]), (a[0], CHUNK_DEPTH, a[1]), (b[0], CHUNK_DEPTH, b[1]),
             (b[0], 0.0, b[1])],
            np.array([(reach, 0), (reach, CHUNK_DEPTH), (reach + long, CHUNK_DEPTH),
                      (reach + long, 0)]) / inner_tile, (0.85, 0.85, 0.85), 1)
        reach += long

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(p) for p in points], [], faces)
    mesh.materials.append(front)
    mesh.materials.append(m.rubble)
    mesh.polygons.foreach_set("material_index", slots)
    layer = mesh.uv_layers.new(name=c.UV_MAIN)
    layer.data.foreach_set("uv", np.asarray(uvs, np.float32).ravel())
    colours = mesh.color_attributes.new(c.TINT, "FLOAT_COLOR", "POINT")
    colours.data.foreach_set("color", c.rgba(np.asarray(tints), len(points))
                             .astype(np.float32).ravel())
    mesh.update()
    return mesh


def break_wall(m, house, frame, patch, front, tint, shift) -> None:
    x0, x1, z0, z1 = patch
    low, high = np.array((x0, z0)), np.array((x1, z1))
    for k, outline in enumerate(broken_cells(low, high, house.patch)):
        middle = outline.mean(0)
        centre = np.array((middle[0], CHUNK_DEPTH / 2, middle[1]))
        name = f"Impact{house.patch}_{k:02d}"
        place(name, chunk_mesh(name, outline, centre, front, tint, m, np.asarray(shift)),
              shifted(frame, *centre))
    cavity = Pieces(frame)
    cavity.lining(m.rubble, x0, x1, z0, z1, CAVITY, (0.7, 0.7, 0.7))
    cavity.face(m.rubble, [(x0, CAVITY, z0), (x1, CAVITY, z0), (x1, CAVITY, z1),
                           (x0, CAVITY, z1)], (0.42, 0.40, 0.38))
    place(f"ImpactCavity_{house.patch}", cavity)
    place(f"ImpactPoint_{house.patch}", None, shifted(frame, *(0.5 * (low + high))[[0]], 0.0,
                                                     float(0.5 * (z0 + z1))))


# --- Who stands where -------------------------------------------------------

GREEN, RED = (0.045, 0.115, 0.085), (0.24, 0.045, 0.035)
NAVY, OCHRE, GREY = (0.035, 0.055, 0.11), (0.42, 0.24, 0.06), (0.22, 0.22, 0.21)
OFF = (0.66, 0.61, 0.50)
WARM, SAND, ROSE = (1.0, 0.94, 0.88), (1.0, 0.95, 0.84), (1.0, 0.82, 0.72)

# West runs south to north and east north to south: left to right as seen.
WEST = [
    House(11.0, 5, "render", SAND, "tall",
          [Shop(0.6, 3.4, "fennel", GREEN, (OFF, GREEN)), Door(5.2),
           Shop(6.4, 3.8, "quill", RED)], 0.35),
    House(12.0, 4, "tile", (1.0, 1.0, 1.0), "casement",
          [Shop(0.7, 4.0, "otterlane", OCHRE, (OFF, OCHRE), True), Door(6.1, "West_0"),
           Shop(7.6, 3.6, "norrin", NAVY)], 0.0, 0.3, True),
    House(14.0, 6, "brick", WARM, "sash",
          [Shop(0.7, 3.2, "pell", NAVY), Door(12.0, "West_1", RED)], 0.0, 0.25, False, "West"),
    House(10.0, 5, "render", ROSE, "casement",
          [Shop(0.7, 3.4, "loam", GREEN, (OFF, RED)), Door(5.2, "West_2"),
           Shop(6.4, 2.9, "", GREY)], 0.3),
    House(13.0, 5, "brick", (0.84, 0.80, 0.78), "tall",
          [Shop(0.8, 4.2, "tessel", RED, (OFF, NAVY)), Door(6.4),
           Shop(7.8, 4.2, "copperkin", GREEN, None, True)], 0.35),
]
EAST = [
    House(12.0, 4, "brick", (1.0, 0.90, 0.80), "sash",
          [Shop(0.7, 3.8, "orrin", GREY, None, True), Door(5.8),
           Shop(7.2, 4.0, "tessel", OCHRE, (OFF, OCHRE))], 0.0, 0.25, True),
    House(11.0, 6, "tile", (0.95, 1.0, 1.0), "tall",
          [Shop(0.8, 3.5, "quill", NAVY), Door(5.6, "East_0"),
           Shop(6.9, 3.3, "brindle", RED, (OFF, GREEN))], 0.4),
    House(14.0, 5, "render", (0.98, 0.95, 0.88), "casement",
          [Door(2.0, "East_1"), Shop(10.2, 3.1, "fennel", GREEN)], 0.0, 0.25, False, "East"),
    House(11.0, 5, "brick", (0.92, 0.84, 0.80), "sash",
          [Shop(0.7, 3.5, "copperkin", RED, (OFF, RED)), Door(5.4, "East_2"),
           Shop(6.8, 3.5, "pell", GREY)], 0.0, 0.35),
    House(12.0, 6, "render", (0.90, 0.93, 0.88), "tall",
          [Shop(0.7, 4.0, "loam", GREEN), Door(6.2),
           Shop(7.6, 3.6, "norrin", RED, (OFF, NAVY))], 0.3),
]


def filler_house(key: str, wide: float) -> House:
    """A quieter house for the cross streets."""
    rng = array_rng("filler", key)
    wall = ("brick", "render", "tile", "render", "brick")[int(rng.integers(5))]
    tone = np.array(WARM) * rng.uniform(0.78, 1.0)
    colours = (GREEN, RED, NAVY, OCHRE, GREY)
    ground, x = [], 0.6
    while x + 2.8 < wide:
        if rng.random() < 0.35:
            ground.append(Door(x + 0.9))
            x += 2.2
        else:
            broad = min(rng.uniform(2.6, 3.9), wide - x - 0.5)
            paint = colours[int(rng.integers(5))]
            stripes = (OFF, paint) if rng.random() < 0.4 else None
            sign = FASCIAS[int(rng.integers(len(FASCIAS)))][0]
            ground.append(Shop(x, broad, sign, paint, stripes, bool(rng.random() < 0.2)))
            x += broad + 0.6
    return House(wide, int(rng.integers(4, 7)), wall, tuple(tone),
                 ("sash", "casement", "tall")[int(rng.integers(3))], ground, 0.15, 0.2,
                 bool(rng.random() < 0.3))


def build_houses(m) -> None:
    y = -STREET_END
    for k, house in enumerate(WEST):
        build_house(m, house, facade_frame(-FACADE_X, y, (-1.0, 0.0)), f"West_{k}",
                    {0: "l", len(WEST) - 1: "r"}.get(k, ""))
        y += house.wide
    y = STREET_END
    for k, house in enumerate(EAST):
        build_house(m, house, facade_frame(FACADE_X, y, (1.0, 0.0)), f"East_{k}",
                    {0: "l", len(EAST) - 1: "r"}.get(k, ""))
        y -= house.wide

    # The corner houses turn a second front to the cross streets.
    side = FACADE_X + DEPTH
    for name, house, x, y, inward in (
            ("WestSouthSide", WEST[0], -side, -STREET_END, 1.0),
            ("WestNorthSide", WEST[-1], -FACADE_X, STREET_END, -1.0),
            ("EastNorthSide", EAST[0], side, STREET_END, -1.0),
            ("EastSouthSide", EAST[-1], FACADE_X, -STREET_END, 1.0)):
        quiet = House(DEPTH, house.storeys, house.wall, house.tone, house.window,
                      pitched=house.pitched)
        frame = facade_frame(x, y, (0.0, inward))
        add_front(m, quiet, frame, DEPTH,
                  [Shop(0.9, 3.4, "orrin", house.ground[0].tone), Door(6.6)], name)

    for name, line, inward in (("North", NORTH_LINE, 1.0), ("South", SOUTH_LINE, -1.0)):
        for k, (x, wide) in enumerate(((-CROSS_END, 11.0), (-13.0, 9.0), (-4.0, 11.0),
                                       (7.0, 8.0), (15.0, 9.0))):
            left = x if inward > 0 else -x
            build_house(m, filler_house(f"{name} {k}", wide),
                        facade_frame(left, line, (0.0, inward)), f"{name}_{k}")
        near, far = sorted((abs(line), STREET_END))
        for side, letter in ((-1.0, "W"), (1.0, "E")):
            beside = facade_frame(side * (15.0 if side * inward < 0 else CROSS_END),
                                  math.copysign(STREET_END, line), (0.0, -inward))
            build_house(m, filler_house(f"{name} beside {letter}", 9.0), beside,
                        f"{name}Beside{letter}")
            wide = far - near
            start = (min if side < 0 else max)(line, math.copysign(STREET_END, line))
            build_house(m, filler_house(f"{name} end {letter}", wide),
                        facade_frame(side * CROSS_END, start, (side, 0.0)),
                        f"{name}End{letter}")


def build_skyline(m) -> None:
    """Plain blocks behind the street, seen past the roofs."""
    rng, soup = array_rng("skyline"), Pieces()
    window = window_mesh(m, "sash", 3, False), window_mesh(m, "sash", 1, True)
    places = []
    for k in range(22):
        angle = c.TAU * k / 22 + rng.normal(0, 0.05)
        places.append((41.0 * math.cos(angle) + rng.normal(0, 2),
                       66.0 * math.sin(angle) + rng.normal(0, 2), angle))
    for x, y, angle in places:
        wide, tall = rng.uniform(13, 21), rng.uniform(13, 24)
        inward = (math.cos(angle), math.sin(angle))
        frame = facade_frame(x, y, inward)
        soup.at, soup.shift = frame, tuple(rng.random(2) * 9)
        material = (m.brick, m.render, m.concrete)[int(rng.integers(3))]
        soup.box(material, (-wide / 2, 0.0, 0.0), (wide / 2, 11.0, tall),
                 np.array((0.8, 0.77, 0.74)) * rng.uniform(0.6, 1.0), "d")
        soup.box(m.concrete, (-wide / 2 - 0.1, -0.1, tall), (wide / 2 + 0.1, 11.1, tall + 0.3),
                 (0.5, 0.5, 0.5))
        for z in np.arange(tall - 2.8, 8.0, -3.0):
            for across in np.arange(-wide / 2 + 1.4, wide / 2 - 1.0, 2.4):
                place("Window", window[int(rng.random() < 0.25)],
                      shifted(frame, float(across), -0.17, float(z)))
    soup.at, soup.shift = Matrix(), (0.0, 0.0)
    soup.face(m.concrete, [(-75, -95, -0.2), (75, -95, -0.2), (75, 95, -0.2), (-75, 95, -0.2)],
              (0.13, 0.13, 0.135))
    place("Skyline", soup)


# --- Cables, lamps and street clutter ---------------------------------------

# y at the west and east walls, height, where along it lamps hang.
LAMP_LINES = [(-27.0, -24.5, 6.3, (0.3, 0.68)), (-20.5, -21.5, 6.8, (0.5,)),
              (-16.0, -14.0, 6.2, (0.28, 0.7)), (-9.6, -10.6, 7.3, (0.45,)),
              (-4.4, -3.4, 8.6, (0.25, 0.74)), (3.8, 4.8, 8.4, (0.3, 0.7)),
              (10.4, 9.4, 7.2, (0.55,)), (14.0, 16.0, 6.3, (0.3, 0.72)),
              (20.5, 19.0, 6.7, (0.48,)), (25.2, 27.0, 6.2, (0.3, 0.7))]


def hanging(a, b, sag: float, share):
    a, b, share = np.asarray(a, float), np.asarray(b, float), np.asarray(share, float)
    points = a + (b - a) * share[..., None]
    points[..., 2] -= sag * 4.0 * share * (1.0 - share)
    return points


def build_cables(m) -> None:
    soup, rng, count = Pieces(), array_rng("cables"), 0
    black = (0.018, 0.018, 0.02)
    for k, (west, east, high, lamps) in enumerate(LAMP_LINES):
        a = (-FACADE_X, west, high + rng.uniform(-0.2, 0.3))
        b = (FACADE_X, east, high + rng.uniform(-0.2, 0.3))
        soup.tube(m.cable, hanging(a, b, 0.45, np.linspace(0, 1, 25)), 0.012, 6, black)
        soup.tube(m.cable, hanging(a, b, 0.38, np.linspace(0, 1, 25)), 0.005, 4, black)
        for end, side in ((a, 1), (b, -1)):
            soup.tube(m.paint, [end, (end[0] + side * 0.16, end[1], end[2])], 0.02, 6, IRON)
        for n, share in enumerate(lamps):
            at = hanging(a, b, 0.45, share)
            turn = Matrix.Translation(at.tolist()) @ Matrix.Rotation(rng.random() * 6, 4, "Z")
            place("PaperLamp", lamp_mesh(m, (k + n) % 3), turn)
            place(f"LampLight_{count:02d}", None, Matrix.Translation((*at[:2], at[2] - 0.52)))
            count += 1
    for _ in range(13):
        y = rng.uniform(-29, 29)
        away = y + rng.uniform(-9, 9)
        high = rng.uniform(8.8, 10.5) if min(abs(y), abs(away)) < 9 else rng.uniform(6.6, 10.0)
        a, b = (-FACADE_X, y, high), (FACADE_X, np.clip(away, -29, 29), high + rng.normal(0, 0.8))
        for strand in range(int(rng.integers(1, 4))):
            soup.tube(m.cable, hanging(a, b, rng.uniform(0.3, 0.9), np.linspace(0, 1, 21)),
                      rng.uniform(0.006, 0.012), 5, black)
    place("Cables", soup)


@cache
def crate_mesh(m, filling: str = None):
    soup, x, y, z = Pieces(), 0.31, 0.21, 0.27
    pine = (1.0, 0.95, 0.86)
    for k in range(3):
        low = 0.02 + k * 0.088
        for a, b in (((-x, -y), (x, -y + 0.012)), ((-x, y - 0.012), (x, y)),
                     ((-x, -y + 0.012), (-x + 0.012, y - 0.012)),
                     ((x - 0.012, -y + 0.012), (x, y - 0.012))):
            soup.box(m.wood, (*a, low), (*b, low + 0.072), pine)
    for sx in (-1, 1):
        for sy in (-1, 1):
            cx, cy = sx * (x - 0.03), sy * (y - 0.03)
            soup.box(m.wood, (cx - 0.018, cy - 0.018, 0.0), (cx + 0.018, cy + 0.018, z + 0.02),
                     pine)
    soup.box(m.wood, (-x + 0.01, -y + 0.01, 0.015), (x - 0.01, y - 0.01, 0.028), (0.7,) * 3)
    if filling:
        rng = array_rng("produce", filling)
        tone = np.array({"orange": (0.62, 0.20, 0.018), "green": (0.14, 0.26, 0.035),
                         "plum": (0.13, 0.022, 0.055)}[filling])
        size = {"orange": 0.042, "green": 0.055, "plum": 0.030}[filling]
        lift = np.linspace(-1.0, 1.0, 6)
        for px in np.arange(-x + 0.055, x - 0.04, size * 1.9):
            for py in np.arange(-y + 0.055, y - 0.04, size * 1.9):
                at = np.array((px, py, 0.225)) + rng.normal(0, size * 0.16, 3)
                stadium.loft(soup, m.fruit, [at + (0, 0, size * h) for h in lift],
                             [(size * math.sqrt(max(1.0 - h * h, 0.01)),) * 2 for h in lift], 8,
                             tone * rng.uniform(0.7, 1.2))
    return c.make_mesh(f"Crate_{filling or 'Empty'}", soup)


@cache
def bike_mesh(m, name: str, red: float, green: float, blue: float):
    """A long-fronted cargo bike with a plywood box, along x."""
    soup, paint = Pieces(), (red, green, blue)
    turn = np.linspace(0.0, c.TAU, 29)
    for x, radius in ((-0.72, 0.33), (1.28, 0.25)):
        ring = np.stack([x + radius * np.cos(turn), np.zeros(29), radius + radius * np.sin(turn)],
                        -1)
        ring[:, 2] = radius + 0.022 + (radius * np.sin(turn))
        soup.tube(m.cable, ring, 0.024, 7, (0.02, 0.02, 0.02))
        rim = ring.copy()
        rim[:, 0] = x + (radius - 0.03) * np.cos(turn)
        rim[:, 2] = radius + 0.022 + (radius - 0.03) * np.sin(turn)
        soup.tube(m.rail, rim, 0.010, 5, (0.5, 0.5, 0.5))
        for k in range(14):
            angle = c.TAU * k / 14
            soup.tube(m.rail, [(x, 0.02 * (-1) ** k, radius + 0.022),
                               (x + (radius - 0.03) * math.cos(angle), 0,
                                radius + 0.022 + (radius - 0.03) * math.sin(angle))], 0.002, 3,
                      (0.5, 0.5, 0.5))
        soup.tube(m.rail, [(x, -0.06, radius + 0.022), (x, 0.06, radius + 0.022)], 0.022, 7,
                  (0.4, 0.4, 0.4))
    crank, seat, head = (-0.27, 0, 0.30), (-0.42, 0, 0.78), (0.16, 0, 0.84)
    for a, b, radius in ((crank, seat, 0.019), (crank, head, 0.024), (seat, head, 0.018),
                         (seat, (-0.46, 0, 0.93), 0.014), (crank, (0.30, 0, 0.20), 0.024),
                         ((0.30, 0, 0.20), (1.06, 0, 0.20), 0.024),
                         ((1.06, 0, 0.20), (1.16, 0, 0.62), 0.022),
                         (head, (0.12, 0, 1.03), 0.016)):
        soup.tube(m.paint, [a, b], radius, 8, paint)
    for side in (-0.055, 0.055):
        soup.tube(m.paint, [(-0.72, side, 0.352), (crank[0], side * 0.5, crank[2])], 0.011, 6,
                  paint)
        soup.tube(m.paint, [(-0.72, side, 0.352), (seat[0], side * 0.4, seat[2])], 0.009, 6,
                  paint)
        soup.tube(m.paint, [(1.16, side, 0.62), (1.28, side, 0.272)], 0.013, 6, paint)
    soup.tube(m.paint, [(-0.02, -0.31, 1.06), (0.10, -0.2, 1.05), (0.12, 0, 1.03),
                        (0.10, 0.2, 1.05), (-0.02, 0.31, 1.06)], 0.012, 7, (0.35, 0.35, 0.35))
    for side in (-1, 1):
        soup.tube(m.cable, [(-0.08, side * 0.33, 1.06), (0.0, side * 0.30, 1.06)], 0.017, 7,
                  (0.03, 0.02, 0.015))
        soup.box(m.cable, (-0.32, side * 0.13 - 0.045, 0.30 + side * 0.15),
                 (-0.22, side * 0.13 + 0.045, 0.32 + side * 0.15), (0.03, 0.03, 0.03))
    soup.tube(m.rail, [(-0.27, -0.045, 0.30), (-0.27, -0.055, 0.30)], 0.09, 16, (0.3, 0.3, 0.3))
    stadium.loft(soup, m.cable, [(-0.48, 0, 0.92), (-0.48, 0, 0.955), (-0.48, 0, 0.985)],
                 [(0.09, 0.05), (0.135, 0.08), (0.10, 0.055)], 12, np.array((0.05, 0.025, 0.012)))
    soup.box(m.wood, (0.28, -0.27, 0.24), (1.00, 0.27, 0.27), (0.9, 0.85, 0.75))
    for a, b in (((0.28, -0.27), (1.00, -0.25)), ((0.28, 0.25), (1.00, 0.27)),
                 ((0.28, -0.25), (0.30, 0.25)), ((0.98, -0.25), (1.00, 0.25))):
        soup.box(m.wood, (*a, 0.27), (*b, 0.64), (0.95, 0.88, 0.76))
    soup.tube(m.paint, [(-0.18, 0.05, 0.28), (-0.16, 0.24, 0.02)], 0.011, 5, IRON)
    return c.make_mesh(f"CargoBike_{name}", soup)


@cache
def grate_mesh(m):
    soup = Pieces()
    soup.box(m.dark, (-0.20, -0.26, 0.001), (0.20, 0.26, 0.002), (0.004,) * 3)
    for a, b in (((-0.22, -0.28), (-0.19, 0.28)), ((0.19, -0.28), (0.22, 0.28)),
                 ((-0.19, -0.28), (0.19, -0.25)), ((-0.19, 0.25), (0.19, 0.28))):
        soup.box(m.iron, (*a, 0.0), (*b, 0.012), (0.10, 0.095, 0.09))
    for y in np.arange(-0.215, 0.22, 0.054):
        soup.box(m.iron, (-0.19, y - 0.011, 0.0), (0.19, y + 0.011, 0.011), (0.12, 0.11, 0.10))
    return c.make_mesh("GullyGrate", soup)


@cache
def cover_mesh(m):
    soup = Pieces()
    stadium.loft(soup, m.iron, [(0, 0, -0.03), (0, 0, 0.004), (0, 0, 0.005)],
                 [(0.36, 0.36), (0.36, 0.36), (0.001, 0.001)], 40, np.array((0.10, 0.095, 0.09)))
    turn = np.linspace(0, c.TAU, 41)
    for radius in (0.31, 0.355):
        soup.tube(m.iron, np.stack([radius * np.cos(turn), radius * np.sin(turn),
                                    np.full(41, 0.004)], -1), 0.006, 5, (0.13, 0.12, 0.11))
    for x in np.arange(-0.26, 0.27, 0.052):
        for y in np.arange(-0.26, 0.27, 0.052):
            if math.hypot(x, y) < 0.285:
                soup.box(m.iron, (x - 0.015, y - 0.015, 0.004), (x + 0.015, y + 0.015, 0.009),
                         (0.14, 0.13, 0.12), "d")
    return c.make_mesh("ManholeCover", soup)


# x, y, turn, how many high; the filling of the top one.
CRATES = [(-5.35, 10.6, 0.05, 2, "orange"), (-5.33, 11.3, -0.06, 2, "green"),
          (-5.3, 12.0, 0.1, 1, "plum"), (-5.35, 9.8, 1.5, 3, None), (-5.45, -28.0, 0.0, 3, "green"),
          (-5.4, -27.3, 0.12, 1, "orange"), (-5.4, -26.5, 1.45, 2, None),
          (5.35, 13.0, 0.0, 2, None), (5.3, 13.7, 0.16, 1, "plum"), (5.35, 17.6, 0.08, 4, None),
          (5.4, -8.2, 0.05, 3, None), (5.3, -9.0, -0.1, 1, "orange"), (5.35, -19.6, 0.0, 2, "green"),
          (5.35, -20.3, 0.1, 2, "plum"), (5.3, -21.1, 1.5, 3, None), (-5.4, 19.4, 0.1, 2, None),
          (-5.35, 20.1, -0.1, 1, "green"), (-5.45, -10.2, 0.04, 3, None),
          (-4.9, 37.5, 0.1, 3, None), (3.2, -36.4, 0.05, 2, "orange")]


def build_clutter(m) -> None:
    rng = array_rng("clutter")
    for x, y, turn, stack, filling in CRATES:
        turn += math.pi / 2 if abs(y) < 30 else 0.0
        for k in range(stack):
            mesh = crate_mesh(m, filling if k == stack - 1 else None)
            at = (x + rng.normal(0, 0.012), y + rng.normal(0, 0.012), PAVEMENT + 0.01 + k * 0.292)
            place("Crate", mesh, Matrix.Translation(at) @ Matrix.Rotation(
                turn + rng.normal(0, 0.05), 4, "Z"))
    for name, tone, x, y, turn in (("Teal", (0.03, 0.17, 0.16), -4.75, 15.8, 1.52),
                                   ("Mustard", (0.45, 0.25, 0.03), 4.8, -13.4, -1.66),
                                   ("Teal", (0.03, 0.17, 0.16), 4.75, 22.6, 1.62)):
        place("CargoBike", bike_mesh(m, name, *tone),
              Matrix.Translation((x, y, PAVEMENT + 0.005)) @ Matrix.Rotation(turn, 4, "Z")
              @ Matrix.Rotation(0.07, 4, "X"))
    for x, y in ((-4.72, 6.4), (4.72, -6.0), (-3.72, -18.0), (3.72, 18.4), (3.72, -26.0)):
        place("GullyGrate", grate_mesh(m),
              Matrix.Translation((x, y, float(road_height(np.array(x), np.array(y))) + 0.004)))
    for x, y in ((-2.1, 8.9), (2.3, -11.9), (0.0, 31.9)):
        place("ManholeCover", cover_mesh(m),
              Matrix.Translation((x, y, float(road_height(np.array(x), np.array(y))) + 0.004)))


# --- Export -----------------------------------------------------------------


def finish_export(path: Path) -> None:
    document, binary = c.read_glb(path)
    binary = bytearray(binary)
    c.gather_instances(document, binary)
    dropped = c.replace_images_with_ktx2(document, binary)
    binary = c.compact_buffer(document, bytes(binary), dropped)
    document["buffers"][0]["byteLength"] = len(binary)
    c.write_glb(path, document, binary)


def describe() -> None:
    def triangles(mesh) -> int:
        return sum(len(polygon.vertices) - 2 for polygon in mesh.polygons)

    counts = {mesh: triangles(mesh) for mesh in bpy.data.meshes}
    drawn = sum(counts[o.data] for o in bpy.data.objects if o.type == "MESH")
    print(f"{drawn} triangles drawn, {sum(counts.values())} stored, "
          f"{len(bpy.data.objects)} objects")
    empties = sorted(o.name for o in bpy.data.objects if o.type == "EMPTY")
    print("empties:", " ".join(empties))


def main() -> None:
    if c.exporting_in_this_run():
        c.basisu_executable()
    c.finish_export = finish_export
    c.register_export_hooks()
    c.RECIPES = RECIPES
    m = Materials(c.bake_texture_sets())
    place("FightArea", None)
    build_road(m)
    build_pavements(m)
    build_houses(m)
    build_skyline(m)
    build_cables(m)
    build_clutter(m)
    describe()


if __name__ == "__main__":
    main()
