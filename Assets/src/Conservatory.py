"""Generate Assets/Conservatory.glb: the Conservatory demo's scene (CC0).

A Victorian iron-and-glass palm house at blue hour. A basilica section: a
barrel-vaulted nave on wrought-iron half ribs, carried by fluted cast-iron
columns, an arcade girder and a clerestory; glazed quarter-vault aisles; a
raised ridge lantern with cresting; and a half-domed apse holding a glowing
doorway. Inside, an encaustic tile floor with bordered paths and cast-iron
grates, brick planter beds, a gallery reached by a spiral stair, and a sunken
pool with a tiered stone fountain. Hanging lanterns light it warm, the evening
sky cool.

Stages. build_planting() fills BEDS, URNS, the pool and some HANGING_POINTS,
and build_garden() the walled garden outside. build_props() furnishes it: the
potting bench in its ALCOVE, the cafe table, garden seats, sundial, birdcage
and tools, five koi and eight butterflies. A PropBuilder's mesh takes its
materials from Materials.make_props; printed, painted and engraved faces share
one atlas, "Prints". light_beds() adds lamps among the plants and candles.

Planting. A Foliage gathers one plant's leaves, stems and petals as arrays:
every leaf is modelled (creased, curled, torn or lobed), unrolled onto a cell
of the LeafWaxy, LeafSoft or Petals atlas, so a plant is one mesh of a few
primitives. species() grows two to four variants of each kind, and a Planter
places them. alcove_reach() keeps the large plants of the aisle beds off the
glass and the columns.

Repeated pieces share one mesh between their objects (linked duplicates). The
export hook turns those that neither move nor have a parent into one
EXT_mesh_gpu_instancing node per mesh, so the renderer draws them as GPU
instances. It also gives the leaves KHR_materials_diffuse_transmission, which
Blender has no equivalent of, and writes the props' KHR_materials_iridescence
and KHR_materials_anisotropy.

Everything that moves is keyed as rigid transforms in one action, "Loop",
LOOP_SECONDS long and seamless: the lanterns and baskets sway, the two
circulation fans turn whole turns, the koi circle the fountain and the
butterflies drift and flap.

Names the renderer or an app looks up: the mesh object "WaterSurface" with the
material "Water", the camera "ConservatoryCamera", "Bed_*" (soil), and the
lights "SkyKey", "Lantern_*_Light", "DoorwayGlow", "RidgeSky" and "GableSky".
The app's camera tour focuses on "Fountain", "TeaSet", "BenchTools",
"ArmillarySphere", "Birdcage" and "Doorway".

The moon, "SkyKey", shines through "CloudGaps", a sheet of cloud over the house
seen only by its shadow: each of CLOUD_GAPS sends one shaft through the vault.

Textures. Each textured surface uses a set worked out here with numpy on a
wrapping unit square (periodic noise, cells and distance fields): albedo,
tangent-space normal, ORM and, for the surfaces deep enough for parallax,
height. The export hook replaces the exporter's JPEGs with Basis Universal
KTX2 images (KHR_texture_basisu, required), as Assets/src/Vault.py does, and
adds EACP_materials_height. The export finds basisu through
EACP_MODELS_BASISU.

The exporter skips area lights, so the three rectangular lights carry theirs in
extras: eacpRectLight = {"width", "height" (metres, along the node's local X
and Y), "color" (linear RGB), "intensity" (nits)}, emitting down local -Z.
Every light's node records castsShadows and shadowRadius.

To look at the scene in Blender:

    blender --factory-startup --python Assets/src/Conservatory.py

The scene is authored in Blender's Z-up axes, the nave along Y; the exporter
turns it Y-up, so a Blender point (x, y, z) lands at glTF (x, z, -y).
"""

import atexit
import itertools
import json
import math
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import traceback
import types
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path

import blf
import bmesh
import bpy
import imbuf
import numpy as np
from mathutils import Matrix, Vector

FPS = 24
LOOP_SECONDS = 32
LOOP_FRAMES = LOOP_SECONDS * FPS
TAU = 2.0 * math.pi
RANDOM = random.Random(1851)

# --- Plan ---------------------------------------------------------------------

BAY = 2.0
NAVE_START = -13.0
NAVE_BAYS = 11
NAVE_END = NAVE_START + BAY * NAVE_BAYS
FRAMES = [NAVE_START + BAY * index for index in range(NAVE_BAYS + 1)]
BAY_CENTRES = [y + BAY / 2 for y in FRAMES[:-1]]

COLUMN_X = 4.4
WALL_X = 6.45
PLINTH_HEIGHT = 0.7
WALL_TOP = 3.1
CAPITAL_TOP = 4.35
GIRDER_TOP = 4.72
SPRING = 5.2
VAULT_RADIUS = COLUMN_X
CURB_X = 0.95
CURB_ANGLE = math.acos(CURB_X / VAULT_RADIUS)
FIRST_PANE_ANGLE = math.radians(2.5)
VAULT_ROWS = 10
LANTERN_TOP = 10.0
RIDGE_TOP = 10.45

GORES = 7
GORE_ANGLE = math.pi / GORES
GORE_X = VAULT_RADIUS * math.cos(GORE_ANGLE / 2)
GORE_HALF_CHORD = VAULT_RADIUS * math.sin(GORE_ANGLE / 2)
DOOR_GORE = GORES // 2

CELL = 0.4
FLOOR_ORIGIN = (-6.8, -13.2)
FLOOR_CELLS = (34, 68)

# The planting beds: name -> the soil's rectangle in plan (x0, y0, x1, y1),
# inside the walls. The brick walls stand outside it, BED_WALL thick.
BED_WALL = 0.12
BED_WALL_TOP = 0.42
SOIL_Z = 0.37
BEDS = {}
for _side, _sign in (("Left", -1), ("Right", 1)):
    for _number, (_y0, _y1) in enumerate(((-12.4, -6.4), (-5.2, 0.8), (2.0, 8.4))):
        _x0, _x1 = sorted((_sign * 4.8, _sign * 6.28))
        BEDS[f"Bed_Aisle{_side}{_number + 1}"] = (_x0, _y0, _x1, _y1)
    for _name, _near, _far, _y0, _y1 in (("Front", 1.6, 3.2, -10.4, -8.8),
                                         ("Back", 1.6, 3.2, 3.6, 5.2),
                                         ("Apse", 1.2, 2.8, 10.0, 11.6)):
        _x0, _x1 = sorted((_sign * _near, _sign * _far))
        BEDS[f"Bed_{_name}{_side}"] = (_x0, _y0, _x1, _y1)
# The third right-hand bed starts late, leaving an alcove for the potting bench.
ALCOVE = (0.8, 3.6)
BEDS["Bed_AisleRight3"] = (4.8, ALCOVE[1], 6.28, 8.4)
BEDS = {name: (x0 + BED_WALL,y0 + BED_WALL, x1 - BED_WALL, y1 - BED_WALL)
        for name, (x0, y0, x1, y1) in BEDS.items()}

POOL_CENTRE = Vector((0.0, -2.0, 0.0))
POOL_HALF = (1.7, 3.3)
POOL_DEPTH = 0.6
POOL_KERB = 0.3
# How far the tiled walls stand back behind the kerb, whose face runs down over
# their top: level with it, the two surfaces flicker.
POOL_TILE_SETBACK = 0.002
WATER_Z = -0.07

# Empty urns (centre in plan, top of the soil) at the pool's corners.
URNS = [(sx * 2.32, POOL_CENTRE.y + sy * 3.92) for sx in (-1, 1) for sy in (-1, 1)]
URN_TOP = 1.02

GRATE_X = 3.8
GRATE_PIT = 0.14

GALLERY_Z = 3.4
GALLERY_X = (-4.2, -3.05)
GALLERY_BAYS = [y for y in BAY_CENTRES if -9.0 < y < 7.0]
STAIR_CENTRE = Vector((-3.3, 8.0, 0.0))
STAIR_RADIUS = 0.9
STAIR_TREADS = 16

# Hooks under the brackets on the nave's right-hand columns, for baskets.
HANGING_POINTS = [(COLUMN_X - 0.72, y, 3.24) for y in FRAMES[1:-1]]

LANTERN_X = 2.4
LANTERN_FRAMES = (-9.0, -5.0, -1.0, 3.0)
LANTERN_DROP = 4.6
TIE_FRAMES = FRAMES[1:-1:2]

# Light outputs in the exported file: candela, lux and nits.
LANTERN_CANDELA = 42.0
CHANDELIER_CANDELA = 70.0
SKY_KEY_LUX = 26.0
SKY_KEY_TRAVEL = Vector((-0.50, -0.45, -0.74))
# The sheet of cloud over the house, and its gaps: the spot on the floor each
# one's shaft lands on, and its radius.
CLOUD_Z = 16.0
CLOUD_GAPS = ((-2.5, -7.4, 0.75), (0.5, -7.9, 0.45), (0.6, -3.7, 0.72),
              (-1.9, -0.6, 0.5), (1.9, 0.9, 0.5), (-0.4, 3.4, 0.65),
              (2.6, 7.2, 0.6), (-2.0, 7.6, 0.6), (0.2, 10.6, 0.6),
              (-3.6, 2.2, 0.45), (3.3, -9.6, 0.5))
DOORWAY_NITS = 55.0
RIDGE_NITS = 5.0
GABLE_NITS = 4.0
WARM = (1.0, 0.63, 0.31)
COOL = (0.42, 0.62, 1.0)

# The exporter's "Standard" lighting mode writes a point or spot lamp's power
# P (W) as P / (4 pi) * 683 candela and a sun's strength S as 683 S lux.
LUMENS_PER_WATT = 683.0

CAMERA_EYE = Vector((0.62, -12.45, 1.68))
CAMERA_TARGET = Vector((-0.12, 0.0, 3.05))
CAMERA_HEIGHT_OF_VIEW = 56.0

JPEG_QUALITY = 90
HOOK_MODULE = "eacp_conservatory_gltf_hooks"
HEIGHT_EXTENSION = "EACP_materials_height"
DIFFUSE_TRANSMISSION_EXTENSION = "KHR_materials_diffuse_transmission"
IRIDESCENCE_EXTENSION = "KHR_materials_iridescence"
ANISOTROPY_EXTENSION = "KHR_materials_anisotropy"
INSTANCING_EXTENSION = "EXT_mesh_gpu_instancing"
# Linked duplicates from this many on become one instanced node.
INSTANCED_FROM = 3

TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="conservatory-textures-"))
atexit.register(shutil.rmtree, TEXTURE_DIRECTORY, ignore_errors=True)


# --- Wrapping noise -----------------------------------------------------------


def gradient_noise(size: int, fx: int, fy: int, rng) -> np.ndarray:
    """Perlin noise with fx by fy cells over the unit square, wrapping."""
    angle = rng.random((fy, fx)) * TAU
    gx, gy = np.cos(angle), np.sin(angle)
    x = (np.arange(size) + 0.5) / size * fx
    y = (np.arange(size) + 0.5) / size * fy
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    xf, yf = (x - xi)[None, :], (y - yi)[:, None]
    u = xf ** 3 * (xf * (xf * 6 - 15) + 10)
    v = yf ** 3 * (yf * (yf * 6 - 15) + 10)

    def corner(dx, dy):
        rows, columns = np.ix_((yi + dy) % fy, (xi + dx) % fx)
        return gx[rows, columns] * (xf - dx) + gy[rows, columns] * (yf - dy)

    low = corner(0, 0) * (1 - u) + corner(1, 0) * u
    high = corner(0, 1) * (1 - u) + corner(1, 1) * u
    return low * (1 - v) + high * v


def fbm(size: int, frequency, octaves: int, seed: int,
        gain: float = 0.5) -> np.ndarray:
    """Summed octaves, spread to about 0 to 1 round a mean of a half."""
    fx, fy = frequency if isinstance(frequency, tuple) else (frequency, frequency)
    rng = np.random.default_rng(seed)
    total, amplitude, weight = 0.0, 1.0, 0.0
    for _ in range(octaves):
        if max(fx, fy) > size // 3:
            break
        total = total + gradient_noise(size, fx, fy, rng) * amplitude
        weight += amplitude ** 2
        amplitude *= gain
        fx, fy = fx * 2, fy * 2
    return np.clip(0.5 + total / math.sqrt(weight) * 0.72, 0.0, 1.0)


def cells(size: int, frequency: int, seed: int):
    """Worley cells: the distance to the nearest point, in cells, and a random
    number per cell."""
    rng = np.random.default_rng(seed)
    px, py, tone = (rng.random((frequency, frequency)) for _ in range(3))
    axis = (np.arange(size) + 0.5) / size * frequency
    x, y = np.meshgrid(axis, axis)
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    nearest = np.full((size, size), 9.0)
    identity = np.zeros((size, size))
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            cx, cy = (xi + dx) % frequency, (yi + dy) % frequency
            distance = np.hypot(xi + dx + px[cy, cx] - x, yi + dy + py[cy, cx] - y)
            closer = distance < nearest
            nearest = np.where(closer, distance, nearest)
            identity = np.where(closer, tone[cy, cx], identity)
    return nearest, identity


def step(value, low: float, high: float):
    t = np.clip((value - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def blend(mask, a, b) -> np.ndarray:
    """Colour a where mask is 0, b where it is 1; either may be one colour."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    return a + (b - a) * mask[..., None]


def scatter(*integers) -> np.ndarray:
    """A random number in 0 to 1 for each combination of whole numbers."""
    total = 0.0
    for value, prime in zip(integers, (12.9898, 78.233, 37.719, 94.673)):
        total = total + np.asarray(value, dtype=float) * prime
    return np.mod(np.sin(total) * 43758.5453, 1.0)


def pixel_grid(size: int, tile: float):
    axis = (np.arange(size) + 0.5) / size * tile
    return np.meshgrid(axis, axis)


# --- Texture recipes ------------------------------------------------------------


@dataclass
class Recipe:
    """build(size) returns linear colour, roughness, metallic and height (0 to
    1) arrays, rows up the texture. depth is the height map's range in metres
    as parallax reads it, relief the one the normal map is derived with.
    Normals and ORM are kept at detail_size, averaged down, height at half
    that."""

    name: str
    size: int
    detail_size: int
    tile: float
    depth: float
    relief: float
    build: object
    parallax: bool = False


@dataclass
class TextureSet:
    name: str
    tile: float
    depth: float
    albedo: object
    normal: object
    orm: object
    height: object = None
    height_path: Path = field(default=None)
    glow: object = None
    glow_path: Path = field(default=None)
    cutout: bool = False


GREEN_PAINT = (0.020, 0.074, 0.046)
GREEN_FADED = (0.052, 0.118, 0.080)
RUST_DARK = (0.075, 0.022, 0.008)
RUST_BRIGHT = (0.27, 0.085, 0.022)
BARE_IRON = (0.30, 0.29, 0.28)


def painted_iron(size: int, wear, seed: int, streak):
    """Green gloss paint over iron: chipped where wear is high, rust in the
    chips and bleeding round them, bright metal at the freshest."""
    grain = fbm(size, 24, 6, seed + 1, 0.62)
    broad = fbm(size, 3, 5, seed + 2)
    peel = fbm(size, 90, 3, seed + 3)
    chip_field = 0.62 * grain + 0.38 * broad + wear
    chip = step(chip_field, 0.76, 0.80)
    halo = step(chip_field, 0.62, 0.80) * 0.75
    fresh = step(chip_field, 0.96, 1.04) * step(peel, 0.35, 0.6)
    rust_tone = fbm(size, 40, 5, seed + 4, 0.65)

    paint = blend(step(broad, 0.3, 0.75), GREEN_PAINT, GREEN_FADED)
    paint = paint * (0.82 + 0.36 * fbm(size, 11, 5, seed + 5))[..., None]
    rust = blend(rust_tone, RUST_DARK, RUST_BRIGHT)
    colour = blend(np.maximum(halo * 0.55, streak * 0.5), paint, rust * 0.75)
    colour = blend(chip, colour, rust)
    colour = blend(fresh, colour, BARE_IRON)

    roughness = 0.33 + 0.2 * broad + 0.1 * peel
    roughness = roughness + (0.86 - roughness) * np.maximum(chip, streak * 0.6)
    roughness = roughness + (0.38 - roughness) * fresh
    metallic = fresh * 0.95
    height = 0.72 + 0.05 * peel + 0.10 * broad
    height = height + halo * (1.0 - chip) * 0.10
    height = height + chip * (0.30 * rust_tone - 0.42) - fresh * 0.08
    return dict(colour=colour, roughness=roughness, metallic=metallic,
                height=height)


TRIM_BANDS = 8
TRIM_TILE = 0.8


def iron_trim(size: int):
    """TRIM_BANDS strips, each run along one face of an iron section: worn
    through at the strip's long edges, rust creeping in from them."""
    _, y = pixel_grid(size, float(TRIM_BANDS))
    edge = np.minimum(y % 1.0, 1.0 - y % 1.0)
    wear = 0.46 * np.exp(-edge / 0.035) + 0.12 * np.exp(-edge / 0.16) - 0.05
    streak = step(fbm(size, (4, 40), 4, 71), 0.62, 0.85) * 0.5
    result = painted_iron(size, wear, 40, streak)
    result["height"] = result["height"] - 0.35 * np.exp(-edge / 0.02)
    return result


def iron_cast(size: int):
    """The same paint over sand-cast iron, for turned and modelled pieces."""
    cast, _ = cells(size, 60, 91)
    streak = step(fbm(size, (22, 3), 5, 92), 0.62, 0.85) * 0.6
    result = painted_iron(size, np.full((size, size), 0.015), 90, streak)
    result["height"] = result["height"] - 0.12 * step(0.5 - cast, 0.1, 0.4)
    return result


FLOOR_TILE = CELL * 4
TERRACOTTA = (0.29, 0.072, 0.034)
BUFF = (0.46, 0.315, 0.165)
BLACK_TILE = (0.022, 0.022, 0.026)
CREAM = (0.60, 0.53, 0.40)
BLUE_TILE = (0.030, 0.075, 0.185)
GREEN_TILE = (0.040, 0.118, 0.075)


class Inlay:
    """Tiles laid over one another as distance fields, keeping for each pixel
    its tile's colour, a number naming the tile and the distance to a joint."""

    def __init__(self, shape):
        self.colour = np.zeros((*shape, 3))
        self.name = np.zeros(shape)
        self.edge = np.full(shape, 1.0)
        self.count = 0

    def lay(self, distance, colour, joint=None, sector=0.0):
        inside = distance < 0.0
        self.count += 1
        edge = np.minimum(self.edge, distance)
        within = -distance if joint is None else np.minimum(-distance, joint)
        self.edge = np.where(inside, within, edge)
        self.colour = np.where(inside[..., None], np.asarray(colour), self.colour)
        self.name = np.where(inside, self.count + 17.0 * sector, self.name)


def octagon(x, y, radius):
    return np.maximum(np.maximum(abs(x), abs(y)),
                      (abs(x) + abs(y)) / math.sqrt(2.0)) - radius


def square(x, y, half):
    return np.maximum(abs(x), abs(y)) - half


def diamond(x, y, half):
    return (abs(x) + abs(y)) / math.sqrt(2.0) - half


def lay_field(inlay: Inlay, x, y):
    """One CELL of the field: an eight-pointed star in an octagon, small
    squares between the octagons."""
    angle = np.arctan2(y, x)
    radius = np.hypot(x, y)
    turn = angle / (TAU / 8)
    sector = np.round(turn)
    from_ray = radius * np.sin((0.5 - abs(turn - sector)) * TAU / 8)
    sector = sector % 8
    inlay.lay(square(x, y, 0.2), BUFF)
    inlay.lay(diamond(abs(x) - 0.2, abs(y) - 0.2, 0.052), TERRACOTTA)
    inlay.lay(octagon(x, y, 0.190), BLACK_TILE, from_ray, sector)
    inlay.lay(octagon(x, y, 0.164), BUFF, from_ray, sector)
    star = np.minimum(square(x, y, 0.106), diamond(x, y, 0.106))
    inlay.lay(star, TERRACOTTA, from_ray, sector)
    inlay.lay(octagon(x, y, 0.098), CREAM, from_ray, sector)
    inlay.lay(octagon(x, y, 0.070), BLUE_TILE)
    petals = radius - 0.054 * (0.45 + 0.55 * abs(np.cos(2.0 * angle)))
    flower = petals < 0.0
    inlay.colour = np.where(flower[..., None], np.asarray(CREAM), inlay.colour)
    centre = radius < 0.014
    inlay.colour = np.where(centre[..., None], np.asarray(TERRACOTTA),
                            inlay.colour)


def lay_border(inlay: Inlay, x, y, corner):
    """A strip running along x, CELL wide; where corner, the same bands turned
    into a square with a star."""
    across = np.where(corner, np.maximum(abs(x), abs(y)), abs(y))
    run = np.where(corner, np.where(abs(x) > abs(y), y, x), x)
    joint = 0.05 - abs(run % 0.1 - 0.05)
    piece = np.floor(run / 0.1) + 5.0 * (y > 0)
    inlay.lay(across - 0.2, BLACK_TILE, joint, piece)
    inlay.lay(across - 0.172, BUFF, joint, piece + 9)
    inlay.lay(across - 0.142, GREEN_TILE, joint, piece + 18)
    lozenge_x = np.where(corner, x, x % 0.2 - 0.1)
    number = np.where(corner, 0.0, np.floor(x / 0.2))
    size = np.where(corner, 0.092, 0.068)
    inlay.lay(diamond(lozenge_x, y, size), CREAM, None, number)
    inlay.lay(diamond(lozenge_x, y, size * 0.72), TERRACOTTA, None, number)
    inlay.lay(diamond(lozenge_x, y, size * 0.36), CREAM, None, number)
    inlay.lay(np.where(corner, 1.0,
                       diamond(x % 0.2 - 0.1, abs(y) - 0.142, 0.036)),
              BLUE_TILE, None, number)


def floor_tiles(size: int):
    """Rows 0 to 2 of cells hold the field, row 3 the border: three straight
    cells, then a corner."""
    px, py = pixel_grid(size, FLOOR_TILE)
    column, row = np.floor(px / CELL), np.floor(py / CELL)
    x, y = px - (column + 0.5) * CELL, py - (row + 0.5) * CELL
    field_tiles, border = Inlay(px.shape), Inlay(px.shape)
    lay_field(field_tiles, x, y)
    lay_border(border, x, y, column == 3)
    is_border = row == 3
    colour = np.where(is_border[..., None], border.colour, field_tiles.colour)
    edge = np.where(is_border, border.edge, field_tiles.edge)
    name = np.where(is_border, border.name + 400, field_tiles.name)

    tone = scatter(np.round(name), column, row)
    warmth = scatter(np.round(name), row, column + 7)
    wear = fbm(size, 5, 6, 201)
    speckle = fbm(size, 110, 3, 202)
    colour = colour * (0.74 + 0.42 * tone)[..., None]
    colour = colour * np.stack([1.0 + 0.10 * warmth, np.ones_like(warmth),
                                1.0 - 0.12 * warmth], axis=-1)
    colour = colour * (0.86 + 0.28 * speckle)[..., None]
    colour = blend(step(wear, 0.55, 0.9) * 0.28, colour, (0.17, 0.145, 0.115))

    joint = 1.0 - step(edge, 0.0011, 0.0021)
    dirt = 0.6 + 0.8 * fbm(size, 40, 4, 203)
    colour = blend(joint, colour, np.array((0.060, 0.052, 0.044)) * dirt[..., None])
    rim = step(edge, 0.0014, 0.0052)
    roughness = 0.17 + 0.20 * wear + 0.10 * speckle + 0.08 * tone
    roughness = roughness + (0.9 - roughness) * joint
    height = 0.55 * rim + 0.18 * tone + 0.16 * wear + 0.05 * speckle
    height = height * (1.0 - 0.75 * joint)
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


def limestone(size: int):
    """Weathered warm limestone: bedding, pits, soot in the hollows, moss."""
    bed = fbm(size, (3, 9), 7, 301, 0.58)
    grain = fbm(size, 60, 5, 302, 0.65)
    broad = fbm(size, 3, 5, 303)
    pits, pit_tone = cells(size, 74, 304)
    ragged = pits + 1.1 * (grain - 0.5) + 0.5 * (broad - 0.5)
    pit = (1.0 - step(ragged, 0.02, 0.26)) * step(pit_tone, 0.62, 0.95) * 0.8
    chips, chip_tone = cells(size, 9, 305)
    chip = (1.0 - step(chips + 0.35 * (grain - 0.5), 0.18, 0.30)) \
        * step(chip_tone, 0.72, 0.8)
    colour = blend(bed, (0.255, 0.215, 0.160), (0.500, 0.450, 0.360))
    colour = colour * (0.82 + 0.36 * grain)[..., None]
    soot = step(1.0 - broad, 0.45, 0.85)
    colour = blend(soot * 0.45, colour, (0.085, 0.080, 0.070))
    moss = step(fbm(size, 5, 7, 306, 0.6), 0.60, 0.78) * step(grain, 0.3, 0.6)
    colour = blend(moss * 0.62, colour, (0.060, 0.095, 0.028))
    colour = blend(pit * 0.7, colour, (0.07, 0.06, 0.05))
    roughness = 0.62 + 0.18 * grain + 0.14 * moss - 0.12 * step(broad, 0.6, 0.9)
    height = (0.42 * bed + 0.26 * grain + 0.32 - 0.5 * pit - 0.32 * chip
              + 0.10 * moss)
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


BRICK_TILE = 0.6


def brick(size: int):
    """Eight courses of running bond, soft red stock bricks in lime mortar."""
    px, py = pixel_grid(size, BRICK_TILE)
    warp = 0.004 * (fbm(size, 14, 4, 401) - 0.5)
    course_height, length = BRICK_TILE / 8, BRICK_TILE / 3
    course = np.floor(py / course_height)
    shifted = px + (course % 2) * length / 2
    column = np.floor(shifted / length) % 3
    x = abs(shifted % length - length / 2)
    y = abs(py % course_height - course_height / 2)
    edge = np.minimum(length / 2 - x, course_height / 2 - y) + warp
    face = step(edge, 0.0040, 0.0085)
    tone = scatter(course, column)
    grain = fbm(size, 50, 5, 402, 0.65)
    broad = fbm(size, 4, 5, 403)
    colour = blend(tone, (0.125, 0.036, 0.022), (0.300, 0.105, 0.052))
    burnt = step(scatter(column, course + 3), 0.78, 0.8)
    colour = blend(burnt * 0.6, colour, (0.055, 0.032, 0.034))
    colour = colour * (0.7 + 0.6 * grain)[..., None]
    mortar = np.array((0.215, 0.190, 0.150)) * (0.6 + 0.7 * grain)[..., None]
    colour = blend(1.0 - face, colour, mortar)
    damp = step(broad, 0.55, 0.85)
    colour = blend(damp * 0.35, colour, (0.040, 0.055, 0.026))
    roughness = 0.76 + 0.16 * grain - 0.18 * damp
    height = face * (0.55 + 0.20 * tone) + 0.25 * grain
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


POOL_TILE = 0.8


def pool_mosaic(size: int):
    """Hand-cut glass tesserae in a scallop pattern of blues and greens with
    gold-leaf outlines."""
    count = 48
    px, py = pixel_grid(size, float(count))
    column, row = np.floor(px), np.floor(py)
    x, y = (column + 0.5) / count * 8.0, (row + 0.5) / count * 8.0
    best, tone = np.full(px.shape, -1.0), np.zeros(px.shape)
    for level in range(-1, 18):
        centre_y = level * 0.5
        offset = 0.5 * (level % 2)
        centre_x = np.floor(x - offset) + 0.5 + offset
        distance = np.hypot(x - centre_x, y - centre_y)
        covered = (distance < 0.5) & (y >= centre_y) & (best < 0.0)
        best = np.where(covered, distance, best)
        tone = np.where(covered, scatter(centre_x % 8, level % 16), tone)
    best = np.where(best < 0.0, 0.25, best)
    chosen = scatter(column, row)
    colour = blend(step(best, 0.05, 0.45), (0.012, 0.085, 0.120),
                   (0.060, 0.330, 0.315))
    colour = colour * (0.55 + 0.6 * chosen + 0.3 * tone)[..., None]
    gold = ((best > 0.40) & (chosen > 0.25)).astype(float)
    colour = blend(gold, colour, (0.70, 0.46, 0.15))
    skew = 0.08 * (scatter(row, column) - 0.5)
    edge = 0.5 - np.maximum(abs(px % 1.0 - 0.5 + skew * (py % 1.0 - 0.5)),
                            abs(py % 1.0 - 0.5 - skew * (px % 1.0 - 0.5)))
    face = step(edge, 0.05, 0.11)
    grain = fbm(size, 40, 4, 501)
    colour = blend(1.0 - face, colour, np.array((0.13, 0.14, 0.13))
                   * (0.5 + grain)[..., None])
    roughness = 0.12 + 0.12 * chosen + (1.0 - face) * 0.6 + 0.08 * grain
    lean = ((px % 1.0 - 0.5) * (scatter(column, row + 5) - 0.5)
            + (py % 1.0 - 0.5) * (scatter(column + 5, row) - 0.5))
    height = face * (0.6 + 0.6 * lean) + 0.05 * grain
    return dict(colour=colour, roughness=roughness, metallic=gold * face * 0.9,
                height=height)


GLASS_CELLS = 4


def old_glass(size: int):
    """GLASS_CELLS squared panes, each its own: drawn-glass ripples, grime
    gathered at the putty and washed down, a few frosted ones."""
    px, py = pixel_grid(size, float(GLASS_CELLS))
    column, row = np.floor(px), np.floor(py)
    x, y = px % 1.0, py % 1.0
    chosen = scatter(column, row)
    dirtiness = 0.35 + 0.65 * scatter(row, column + 2)
    frosted = (((column + 2 * row) % 7) == 3).astype(float)
    edge = np.minimum(np.minimum(x, 1.0 - x), np.minimum(y, 1.0 - y))
    grain = fbm(size, 16, 6, 601, 0.6)
    wash = fbm(size, (40, 4), 5, 602)
    grime = np.exp(-edge / 0.035) * (0.45 + grain) + np.exp(-y / 0.10) * 0.5 * grain
    grime = np.clip((grime + 0.22 * step(wash, 0.6, 0.9)) * dirtiness, 0.0, 1.0)
    spots, spot_tone = cells(size, 40, 603)
    spot = (1.0 - step(spots, 0.12, 0.2)) * step(spot_tone, 0.86, 0.9) * dirtiness
    grime = np.maximum(grime, spot * 0.6)
    # A pane much rougher than its neighbours gathers every lantern into one
    # pale sheet, so the frosted ones are told by tint, barely by roughness.
    clear = blend(chosen, (0.86, 0.95, 0.91), (0.94, 0.97, 0.95))
    colour = blend(grime * 0.8, clear, (0.20, 0.23, 0.17))
    colour = blend(frosted * 0.6, colour, (0.50, 0.66, 0.60))
    roughness = 0.03 + 0.04 * chosen + 0.16 * grime + frosted * (0.03 + 0.04 * grain)
    ripple = fbm(size, (6, 24), 3, 604)
    height = 0.5 + 0.8 * (ripple - 0.5) + 0.06 * grime
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


def soil(size: int):
    clods, clod_tone = cells(size, 22, 701)
    crumbs, crumb_tone = cells(size, 70, 702)
    grain = fbm(size, 40, 4, 703, 0.7)
    broad = fbm(size, 3, 4, 704)
    colour = blend(broad, (0.022, 0.014, 0.009), (0.062, 0.040, 0.024))
    colour = colour * (0.5 + 0.6 * clod_tone + 0.5 * grain)[..., None]
    bark = step(crumb_tone, 0.86, 0.9) * (1.0 - step(crumbs, 0.35, 0.5))
    colour = blend(bark * 0.8, colour, (0.150, 0.080, 0.040))
    height = 0.5 * (1.0 - step(clods, 0.0, 0.8)) + 0.3 * (1.0 - crumbs) \
        + 0.2 * grain + 0.1 * bark
    return dict(colour=colour, roughness=0.84 + 0.14 * grain, metallic=0.0,
                height=height)


# Foliage atlases: ATLAS_CELLS squared cells, each one leaf unrolled, s from
# -1 to 1 across it and t from 0 at the stalk to 1 at the tip.
ATLAS_CELLS = 4


@dataclass
class LeafCell:
    """veins: "pinnate" side veins leaving the midrib, "parallel" ones along
    the leaf, or "radial" ones from the cell's centre. markings(s, t, noise)
    is a mask painting `marked` over the blade."""

    low: tuple
    high: tuple
    vein: tuple
    veins: str = "pinnate"
    count: float = 9.0
    slant: float = 2.0
    strength: float = 0.55
    tip: tuple = None
    margin: tuple = None
    marked: tuple = None
    markings: object = None
    roughness: float = 0.42
    quilting: float = 0.5
    midrib: float = 0.05
    gain: float = 1.55


def leaf_axes(size: int, inset: float = 1.0):
    """s and t over a cell, the leaf's own 0 to 1 filling inset of it."""
    axis = (np.arange(size) + 0.5) / size
    return np.meshgrid((axis * 2.0 - 1.0) / inset, 0.5 + (axis - 0.5) / inset)


def fibres(size: int, seed: int) -> np.ndarray:
    """Streaks running the length of a leaf, about 0 to 1."""
    noise = np.random.default_rng(seed).random((2, size))
    broad = np.convolve(np.tile(noise[0], 3), np.ones(7) / 7, "same")[size:2 * size]
    return np.broadcast_to(0.5 * noise[1] + 1.5 * broad - 0.5, (size, size))


def paint_leaf(cell: LeafCell, size: int, seed: int, inset: float = 1.0):
    s, t = leaf_axes(size, inset)
    across = np.abs(s)
    broad = fbm(size, 3, 4, seed)
    fine = fbm(size, 24, 4, seed + 1, 0.6)
    if cell.veins == "radial":
        radius = np.hypot(s, 2.0 * t - 1.0)
        phase = np.arctan2(2.0 * t - 1.0, s) / TAU * cell.count
        rib = np.exp(-(radius / 0.10) ** 2)
        fade = 1.0 - 0.6 * radius
        across = np.clip(radius, 0.0, 1.0)
    elif cell.veins == "parallel":
        phase = s * cell.count + 0.25 * (broad - 0.5)
        rib = np.exp(-(s / cell.midrib) ** 2)
        fade = np.ones_like(s)
    else:
        phase = t * cell.count - across ** 0.85 * cell.slant + 0.3 * (broad - 0.5)
        rib = np.exp(-(s / (cell.midrib * (1.25 - t))) ** 2)
        fade = 1.0 - 0.7 * across
    offset = np.abs(np.mod(phase, 1.0) - 0.5)
    lines = np.exp(-(offset / 0.055) ** 2) * fade
    net, _ = cells(size, max(8, size // 14), seed + 2)
    net = step(net, 0.55, 0.95)
    if cell.veins == "parallel":
        net = np.clip(fibres(size, seed + 3), 0.0, 1.0)
    elif cell.veins == "pinnate":
        rungs = np.abs(np.mod(across * 13.0 + 2.0 * phase + 1.5 * fine, 1.0) - 0.5)
        net = np.maximum(0.6 * net, 1.3 * np.exp(-(rungs / 0.09) ** 2)
                         * np.clip(across * 6.0, 0.0, 1.0))

    colour = blend(np.clip(0.75 * broad + 0.35 * fine, 0.0, 1.0), cell.low, cell.high)
    if cell.tip is not None:
        colour = blend(step(t + 0.3 * (fine - 0.5), 0.72, 1.02), colour, cell.tip)
    if cell.markings is not None:
        mask = np.clip(cell.markings(s, t, 0.5 * broad + 0.5 * fine), 0.0, 1.0)
        colour = blend(mask, colour, cell.marked)
    if cell.margin is not None:
        edge = step(across + 0.16 * (fine - 0.5), 0.86, 0.98)
        colour = blend(edge, colour, cell.margin)
    veined = np.maximum(rib, lines * cell.strength)
    colour = blend(np.clip(veined + 0.16 * net * cell.strength, 0.0, 1.0),
                   colour, cell.vein)
    colour = np.minimum(colour * (0.86 + 0.28 * fine)[..., None] * cell.gain, 0.92)
    swell = np.sin(np.pi * np.mod(phase + 0.5, 1.0))
    height = (0.42 + cell.quilting * 0.34 * swell - 0.22 * lines - 0.34 * rib
              - 0.035 * net + 0.045 * fine)
    roughness = cell.roughness + 0.16 * (fine - 0.5) + 0.10 * rib
    return colour, roughness, height


def leaf_atlas(leaves: list, seed: int):
    def build(size: int):
        cell_size = size // ATLAS_CELLS
        colour = np.zeros((size, size, 3))
        roughness, height = np.ones((size, size)), np.zeros((size, size))
        for index, cell in enumerate(leaves):
            x, y = index % ATLAS_CELLS * cell_size, index // ATLAS_CELLS * cell_size
            area = np.s_[y:y + cell_size, x:x + cell_size]
            colour[area], roughness[area], height[area] = paint_leaf(
                cell, cell_size, seed + 10 * index)
        return dict(colour=colour, roughness=roughness, metallic=0.0, height=height,
                    glow=light_through(colour))
    return build


def light_through(colour: np.ndarray) -> np.ndarray:
    """What a leaf passes on: petals a little more than they reflect, greens
    about as much, turned a warm yellow-green with their veins' contrast kept."""
    colour = np.clip(colour, 0.0, 1.0)
    red, green, blue = np.moveaxis(colour, -1, 0)
    leafy = step(green / np.maximum(np.maximum(red, blue), 1e-3), 1.02, 1.5)
    warm = np.power(green, 0.95)[..., None] * (0.80, 0.98, 0.09)
    return np.clip(blend(leafy, np.power(colour, 0.8) * 1.05, warm), 0.0, 0.92)


(PALM, PALM_WARM, BANANA, BANANA_OLD, MONSTERA, MONSTERA_YOUNG, HEARTLEAF, POTHOS,
 AGAVE, BROMELIAD, IVY, LILY_PAD, ANTHURIUM, CROTON, STRAP, STALK) = range(16)
WAXY_LEAVES = [
    LeafCell((0.030, 0.115, 0.022), (0.070, 0.215, 0.035), (0.150, 0.270, 0.070),
             "parallel", 3, tip=(0.170, 0.190, 0.040)),
    LeafCell((0.090, 0.190, 0.028), (0.190, 0.270, 0.045), (0.270, 0.290, 0.080),
             "parallel", 3, tip=(0.300, 0.170, 0.050)),
    LeafCell((0.050, 0.175, 0.026), (0.110, 0.290, 0.042), (0.240, 0.360, 0.110),
             count=34, slant=2.2, strength=0.55, roughness=0.34, quilting=0.9),
    LeafCell((0.075, 0.190, 0.028), (0.170, 0.290, 0.045), (0.290, 0.340, 0.110),
             count=30, slant=2.0, strength=0.55, margin=(0.200, 0.095, 0.030),
             roughness=0.42, quilting=0.9),
    LeafCell((0.014, 0.075, 0.018), (0.036, 0.140, 0.026), (0.110, 0.220, 0.060),
             count=9, slant=1.2, roughness=0.28),
    LeafCell((0.045, 0.175, 0.025), (0.095, 0.270, 0.040), (0.200, 0.340, 0.100),
             count=9, slant=1.2, roughness=0.30),
    LeafCell((0.020, 0.095, 0.020), (0.050, 0.180, 0.030), (0.120, 0.240, 0.065),
             count=8, slant=2.6, roughness=0.30),
    LeafCell((0.050, 0.180, 0.026), (0.100, 0.280, 0.040), (0.200, 0.340, 0.090),
             count=8, slant=2.6, marked=(0.520, 0.520, 0.190),
             markings=lambda s, t, n: step(n, 0.56, 0.62), roughness=0.33),
    LeafCell((0.070, 0.165, 0.110), (0.130, 0.250, 0.170), (0.150, 0.270, 0.190),
             "parallel", 9, strength=0.2, tip=(0.120, 0.050, 0.022),
             margin=(0.420, 0.420, 0.160), roughness=0.55, quilting=0.2),
    LeafCell((0.050, 0.170, 0.035), (0.100, 0.250, 0.045), (0.150, 0.280, 0.070),
             "parallel", 7, strength=0.3, marked=(0.480, 0.022, 0.030),
             markings=lambda s, t, n: step(0.42 - t + 0.5 * n, 0.25, 0.55),
             roughness=0.27),
    LeafCell((0.016, 0.075, 0.022), (0.036, 0.130, 0.030), (0.200, 0.300, 0.140),
             count=5, slant=2.6, strength=0.8, roughness=0.38),
    LeafCell((0.040, 0.130, 0.030), (0.090, 0.210, 0.040), (0.190, 0.260, 0.080),
             "radial", 16, margin=(0.180, 0.050, 0.030), roughness=0.24),
    LeafCell((0.016, 0.085, 0.020), (0.040, 0.150, 0.030), (0.140, 0.250, 0.080),
             count=8, slant=2.4, strength=0.7, roughness=0.26),
    LeafCell((0.045, 0.120, 0.020), (0.110, 0.170, 0.025), (0.620, 0.330, 0.030),
             count=11, slant=1.6, strength=1.0, marked=(0.520, 0.060, 0.022),
             markings=lambda s, t, n: step(n, 0.50, 0.62), roughness=0.28),
    LeafCell((0.030, 0.120, 0.025), (0.065, 0.200, 0.036), (0.110, 0.230, 0.060),
             "parallel", 5, strength=0.4, roughness=0.34),
    LeafCell((0.060, 0.130, 0.030), (0.110, 0.180, 0.045), (0.120, 0.190, 0.060),
             "parallel", 6, strength=0.3, marked=(0.130, 0.075, 0.035),
             markings=lambda s, t, n: 0.7 * step(n, 0.52, 0.66), roughness=0.45),
]

(FERN, FERN_LIGHT, FERN_DARK, TREE_FERN, CALATHEA, BEGONIA, HIBISCUS, HIBISCUS_YOUNG,
 COLEUS, REED, BABY_TEARS, FALLEN_YELLOW, FALLEN_BROWN, FALLEN_RED, FIDDLEHEAD,
 SOFT_STALK) = range(16)
SOFT_LEAVES = [
    LeafCell((0.040, 0.170, 0.024), (0.090, 0.270, 0.040), (0.130, 0.270, 0.060),
             count=8, slant=1.0, strength=0.4, roughness=0.60),
    LeafCell((0.110, 0.290, 0.034), (0.210, 0.400, 0.055), (0.250, 0.400, 0.090),
             count=8, slant=1.0, strength=0.4, roughness=0.60),
    LeafCell((0.016, 0.090, 0.024), (0.040, 0.155, 0.034), (0.080, 0.190, 0.055),
             count=8, slant=1.0, strength=0.4, roughness=0.55),
    LeafCell((0.050, 0.180, 0.022), (0.120, 0.290, 0.038), (0.160, 0.270, 0.055),
             count=8, slant=1.0, strength=0.4, roughness=0.62),
    LeafCell((0.018, 0.085, 0.026), (0.036, 0.130, 0.034), (0.330, 0.420, 0.200),
             count=9, slant=2.2, strength=0.5, marked=(0.270, 0.420, 0.170),
             markings=lambda s, t, n: step(np.abs(np.mod(
                 t * 9 - np.abs(s) ** 0.85 * 2.2, 1.0) - 0.5), 0.27, 0.33)
             * step(0.93 - np.abs(s), 0.0, 0.08) * 0.9, roughness=0.50),
    LeafCell((0.070, 0.016, 0.026), (0.150, 0.030, 0.045), (0.050, 0.060, 0.024),
             count=7, slant=2.8, strength=0.9, marked=(0.400, 0.380, 0.360),
             markings=lambda s, t, n: step(n + 0.4 * (1 - np.abs(s)), 0.72, 0.95)
             * 0.75, roughness=0.62),
    LeafCell((0.028, 0.125, 0.020), (0.065, 0.210, 0.032), (0.150, 0.270, 0.070),
             count=6, slant=2.6, roughness=0.52),
    LeafCell((0.080, 0.240, 0.028), (0.150, 0.340, 0.045), (0.230, 0.380, 0.090),
             count=6, slant=2.6, roughness=0.52),
    LeafCell((0.330, 0.018, 0.075), (0.480, 0.040, 0.120), (0.560, 0.090, 0.170),
             count=7, slant=2.4, margin=(0.260, 0.420, 0.040),
             marked=(0.120, 0.016, 0.034),
             markings=lambda s, t, n: step(np.abs(s) + 0.4 * n, 0.55, 0.85),
             roughness=0.66),
    LeafCell((0.070, 0.190, 0.034), (0.130, 0.280, 0.050), (0.180, 0.300, 0.080),
             "parallel", 5, strength=0.4, tip=(0.250, 0.200, 0.060), roughness=0.55),
    LeafCell((0.110, 0.290, 0.030), (0.190, 0.390, 0.048), (0.220, 0.400, 0.080),
             count=4, slant=1.6, strength=0.3, roughness=0.50),
    LeafCell((0.420, 0.250, 0.030), (0.560, 0.360, 0.050), (0.350, 0.170, 0.040),
             count=7, slant=2.2, margin=(0.220, 0.090, 0.025), roughness=0.62),
    LeafCell((0.130, 0.058, 0.022), (0.230, 0.110, 0.040), (0.100, 0.046, 0.020),
             count=7, slant=2.2, margin=(0.070, 0.032, 0.015), roughness=0.72),
    LeafCell((0.330, 0.045, 0.022), (0.470, 0.120, 0.030), (0.420, 0.210, 0.050),
             count=7, slant=2.2, margin=(0.120, 0.040, 0.018), roughness=0.62),
    LeafCell((0.130, 0.120, 0.035), (0.210, 0.180, 0.055), (0.100, 0.060, 0.025),
             "parallel", 8, strength=0.7, roughness=0.75),
    LeafCell((0.075, 0.130, 0.032), (0.120, 0.175, 0.045), (0.130, 0.100, 0.045),
             "parallel", 6, strength=0.4, roughness=0.60),
]

(HIBISCUS_RED, HIBISCUS_PINK, ORCHID_WHITE, ORCHID_PURPLE, SPATHE_RED, SPATHE_PINK,
 SPADIX, SEPAL_ORANGE, SEPAL_BLUE, BRACT_SCARLET, BRACT_PINK, LILY_WHITE,
 LILY_MAGENTA, STAMEN, BOUGAINVILLEA, ORCHID_YELLOW) = range(16)


def petal(low, high, throat, reach: float = 0.35, vein=None, roughness=0.5, **more):
    looks = dict(count=6, strength=0.35) | more
    return LeafCell(low, high, vein or throat, "parallel",
                    midrib=0.03, gain=1.0, marked=throat, roughness=roughness, quilting=0.35,
                    markings=lambda s, t, n: step(reach - t + 0.25 * (n - 0.5),
                                                  0.0, 0.25), **looks)


PETALS = [
    petal((0.560, 0.012, 0.014), (0.780, 0.035, 0.026), (0.200, 0.004, 0.012)),
    petal((0.740, 0.150, 0.260), (0.880, 0.330, 0.420), (0.520, 0.012, 0.060)),
    petal((0.800, 0.740, 0.700), (0.900, 0.860, 0.830), (0.620, 0.060, 0.280), 0.18,
          vein=(0.780, 0.480, 0.620)),
    petal((0.420, 0.045, 0.360), (0.620, 0.120, 0.540), (0.800, 0.640, 0.720), 0.12,
          vein=(0.260, 0.012, 0.200)),
    petal((0.560, 0.008, 0.012), (0.700, 0.016, 0.018), (0.420, 0.006, 0.012),
          roughness=0.20),
    petal((0.780, 0.240, 0.280), (0.860, 0.380, 0.400), (0.700, 0.420, 0.240),
          roughness=0.22),
    petal((0.760, 0.480, 0.110), (0.840, 0.620, 0.200), (0.660, 0.300, 0.060)),
    petal((0.840, 0.230, 0.012), (0.920, 0.340, 0.022), (0.760, 0.120, 0.012)),
    petal((0.085, 0.055, 0.330), (0.180, 0.130, 0.520), (0.560, 0.480, 0.700), 0.22),
    petal((0.620, 0.014, 0.012), (0.800, 0.040, 0.020), (0.820, 0.300, 0.040), 0.22,
          vein=(0.420, 0.006, 0.014), tip=(0.760, 0.300, 0.030), roughness=0.30,
          count=11),
    petal((0.700, 0.060, 0.170), (0.840, 0.160, 0.290), (0.800, 0.420, 0.360), 0.22,
          vein=(0.520, 0.020, 0.110), tip=(0.560, 0.050, 0.200), roughness=0.34,
          count=11),
    petal((0.840, 0.740, 0.740), (0.920, 0.860, 0.840), (0.860, 0.500, 0.520), 0.3),
    petal((0.700, 0.060, 0.260), (0.840, 0.180, 0.420), (0.900, 0.640, 0.420), 0.25),
    petal((0.840, 0.520, 0.030), (0.920, 0.680, 0.080), (0.760, 0.320, 0.020)),
    petal((0.620, 0.024, 0.260), (0.800, 0.080, 0.420), (0.420, 0.010, 0.160), 0.15),
    petal((0.840, 0.560, 0.040), (0.920, 0.700, 0.110), (0.520, 0.060, 0.030), 0.22),
]


# The cut-out atlas: leaves and petals whose outline is in the texture's alpha.
# A cell is a rectangle in eighths of the atlas, numbered on from the others'.
CUT_UNITS = 8
CUT_INSET = 0.94


@dataclass
class CutCell:
    """inside(s, t, rng) is positive within the outline, in half widths of the
    leaf; paint(cell, size, seed) replaces both that and paint_leaf."""

    area: tuple
    leaf: LeafCell
    inside: object = None
    paint: object = None


def serrated(teeth: float, depth: float, wobble: float = 0.02, sharp: bool = True,
             edge: float = 0.97):
    """A margin of teeth leaning to the tip, or of round scallops."""
    def inside(s, t, rng):
        across = np.abs(s)
        phase = np.mod(t * teeth - 0.35 * across + 0.37 * (s > 0), 1.0)
        tooth = phase ** 1.3 if sharp else np.abs(np.cos(np.pi * phase)) ** 1.5
        drift = np.sin(t * 23.0 + rng.uniform(0, 6) + 2.0 * np.sign(s))
        return edge - depth * tooth - wobble * (1.0 + drift) / 2 - across
    return inside


def ruffled(edge, waves: float, depth: float, notch: float = 0.0):
    """A petal's: soft waves of uneven depth, the outer end notched."""
    def inside(s, t, rng):
        a, b, c = rng.uniform(0, TAU, 3)
        side = np.sign(s)
        wave = np.sin(t * TAU * waves + a + side) \
            + 0.6 * np.sin(t * TAU * waves * 1.73 + b + 2 * side)
        limit = edge(t) if callable(edge) else edge
        end = 0.985 - notch * (0.5 + 0.5 * np.sin(s * 9.0 + c)) \
            - 0.5 * notch * np.exp(-(s / 0.14) ** 2)
        return np.minimum(limit - depth * (0.5 + 0.31 * wave) - np.abs(s),
                          2.0 * (end - t))
    return inside


IVY_ENVELOPE = ((0.0, 0.07, 0.24, 0.50, 0.78, 1.0), (0.50, 0.86, 1.0, 0.92, 0.42, 0.04))
IVY_LOBES = ((0.0, 0.03, 0.12, 0.22, 0.30, 0.42, 0.47, 0.56, 0.64, 0.80, 1.0),
             (0.24, 0.50, 0.76, 0.66, 0.60, 0.92, 0.88, 0.50, 0.42, 0.26, 0.02))


HEART_ENVELOPE = (IVY_ENVELOPE[0], (0.62, 0.94, 1.05, 0.93, 0.53, 0.06))


def heart_outline(s, t, rng):
    return 0.96 * heart(np.clip(t, 0.0, 1.0)) / np.interp(t, *HEART_ENVELOPE) - np.abs(s)


def ivy_outline(s, t, rng):
    across = np.abs(s)
    lean = t - 0.10 * (across - 0.5)
    lobes = np.interp(lean, *IVY_LOBES) / np.interp(t, *IVY_ENVELOPE)
    return np.minimum(lobes, 0.96) - across


def paint_pinna(pinnules: int, teeth: float, depth: float, lean: float = 0.075,
                spent: float = 0.0):
    """One pinna of a frond: a rib with toothed, domed pinnules either side,
    joined at their feet."""
    def paint(cell: LeafCell, size: int, seed: int):
        s, t = leaf_axes(size, CUT_INSET)
        rng = np.random.default_rng(seed)
        across = np.abs(s)
        broad, fine = fbm(size, 3, 4, seed), fbm(size, 24, 4, seed + 1, 0.6)
        phase = (t - lean * across ** 1.2) * pinnules + 0.5 * (s > 0)
        which = np.floor(phase).astype(int) + 2
        x = np.mod(phase, 1.0) - 0.5
        reach = rng.uniform(0.87, 0.97, (2, pinnules + 6))[
            (s > 0).astype(int), np.clip(which, 0, pinnules + 5)]
        a = across / reach
        lobe = np.abs(np.cos(np.pi * (a * teeth - 1.1 * np.abs(x))))
        half = 0.47 * np.sqrt(np.clip(1.0 - np.clip(a, 0.0, 1.0) ** 3.2, 0.0, 1.0)) \
            - depth * lobe ** 2 * np.clip(3.0 * a, 0.0, 1.0)
        inside = np.where(a < 1.0, half - np.abs(x), -0.2)
        inside = np.maximum(inside, 0.17 - across)
        inside = np.minimum(inside, 1.5 * (0.985 - t))

        shade = rng.uniform(0.0, 1.0, pinnules + 6)[np.clip(which, 0, pinnules + 5)]
        colour = blend(np.clip(0.55 * broad + 0.25 * fine + 0.35 * shade, 0.0, 1.0),
                       cell.low, cell.high)
        colour = blend(0.45 * step(t + 0.4 * a, 0.75, 1.35), colour,
                       np.minimum(np.asarray(cell.high) * (1.5, 1.25, 1.0), 0.9))
        if spent > 0.0:
            brown = step(a + 0.7 * (broad - 0.5) + 0.35 * t, 1.30 - spent, 1.62 - spent)
            colour = blend(brown, colour, (0.230, 0.105, 0.032))
        rib = np.exp(-(s / 0.055) ** 2)
        midvein = np.exp(-(x / 0.045) ** 2) * np.clip(1.15 - a, 0.0, 1.0)
        forks = np.abs(np.mod(a * teeth - 1.1 * np.abs(x), 1.0) - 0.5)
        forks = np.exp(-(forks / 0.10) ** 2) * np.clip(1.0 - a, 0.0, 1.0)
        veined = np.clip(np.maximum(rib, 0.75 * midvein) + 0.22 * forks, 0.0, 1.0)
        colour = blend(veined, colour, cell.vein)
        gap = step(np.abs(x), 0.30, 0.52) * (1.0 - rib)
        colour = np.minimum(colour * (0.88 + 0.24 * fine - 0.22 * gap)[..., None]
                            * cell.gain, 0.92)
        dome = np.sqrt(np.clip(1.0 - (x / 0.52) ** 2, 0.0, 1.0))
        height = 0.10 + 0.62 * dome - 0.16 * midvein - 0.10 * forks + 0.20 * rib \
            + 0.06 * fine
        roughness = cell.roughness + 0.16 * (fine - 0.5) - 0.06 * dome
        return colour, roughness, height, inside
    return paint


def paint_monstera(cell: LeafCell, size: int, seed: int):
    """Split between the side veins from the margin in, with holes by the
    midrib."""
    s, t = leaf_axes(size, CUT_INSET)
    rng = np.random.default_rng(seed)
    colour, roughness, height = paint_leaf(cell, size, seed, CUT_INSET)
    across = np.abs(s)
    lobes = 9
    lean = (-0.13 + 0.28 * np.minimum(1.0, 1.7 * np.clip(t, 0.0, 1.0))) \
        * np.clip(2.6 * (1.0 - t), 0.0, 1.0)
    phase = (t - lean * across ** 1.35) * lobes + 0.5
    which = np.clip(np.rint(phase).astype(int) + 3, 0, lobes + 7)
    side = (s > 0).astype(int)
    pick = lambda low, high: rng.uniform(low, high, (2, lobes + 8))[side, which]
    x = phase - np.rint(phase) + pick(-0.05, 0.05)
    start, wide = pick(0.40, 0.62), pick(0.13, 0.21)
    along = np.clip((across - start) / np.maximum(0.97 - start, 0.1), -1.0, 1.0)
    slit = np.where(along > 0.0, wide * np.sqrt(np.abs(along)) * (0.55 + 0.45 * along),
                    4.0 * along)
    inside = np.abs(x) - slit
    centre, long, thick = pick(0.17, 0.25), pick(0.055, 0.095), pick(0.10, 0.17)
    ring = np.hypot((across - centre) / long, x / thick)
    held = pick(0.0, 1.0) < 0.72
    inside = np.minimum(inside, np.where(held, (ring - 1.0) * 0.10, 1.0))
    inside = np.where(t > 0.94, 1.0, inside)
    inside = np.minimum(inside, (0.965 - 0.10 * (2.0 * np.abs(x) - 1.0) ** 4
                                 * step(across, 0.8, 0.95)) - across)
    rim = step(0.05 - inside, 0.0, 0.05)
    colour = colour * (1.0 + 0.25 * rim)[..., None]
    fold = np.exp(-((np.abs(x) - 0.5) / 0.05) ** 2) * (1.0 - 0.6 * across)
    colour = blend(0.6 * fold, colour, np.asarray(cell.vein) * cell.gain)
    height = height + 0.10 * np.cos(TAU * x) - 0.18 * fold - 0.10 * rim
    return colour, roughness, height, inside


def cut_atlas(entries: list, seed: int):
    def build(size: int):
        unit_size = size // CUT_UNITS
        colour = np.full((size, size, 3), (0.06, 0.16, 0.03))
        roughness, height = np.full((size, size), 0.6), np.zeros((size, size))
        alpha = np.ones((size, size))
        for index, entry in enumerate(entries):
            x, y, w, h = (v * unit_size for v in entry.area)
            side = max(w, h)
            if entry.paint is not None:
                *layers, inside = entry.paint(entry.leaf, side, seed + 10 * index)
            else:
                layers = paint_leaf(entry.leaf, side, seed + 10 * index, CUT_INSET)
                s, t = leaf_axes(side, CUT_INSET)
                inside = np.full((side, side), 1.0) if entry.inside is None else \
                    entry.inside(s, t, np.random.default_rng(seed + 10 * index + 5))
            slope = np.hypot(*np.gradient(inside)) + 1e-4
            cover = np.clip(0.5 + inside / np.clip(slope, 0.002, 0.03) / 2.5, 0.0, 1.0)
            narrowed = lambda v: v.reshape(h, side // h, w, side // w, -1).mean((1, 3))
            area = np.s_[y:y + h, x:x + w]
            colour[area] = narrowed(layers[0])
            for target, layer in ((roughness, layers[1]), (height, layers[2]),
                                  (alpha, cover)):
                target[area] = narrowed(layer)[..., 0]
        return dict(colour=colour, roughness=roughness, metallic=0.0, height=height,
                    glow=light_through(colour), alpha=alpha)
    return build


def speckled(reach: float, spots: float):
    """A throat's colour, breaking into spots further out."""
    return lambda s, t, n: np.clip(
        step(reach - t + 0.3 * (n - 0.5), 0.0, 0.2)
        + step(n, 0.60, 0.66) * step(spots - t, 0.0, 0.15), 0.0, 1.0)


def bloom(low, high, throat, vein, reach: float = 0.14, spots: float = 0.0,
          margin=None, roughness: float = 0.46, count: float = 7, strength=0.45):
    return LeafCell(low, high, vein, "parallel", count, strength=strength, midrib=0.035,
                    gain=1.0, marked=throat, margin=margin, roughness=roughness,
                    quilting=0.45, markings=speckled(reach, spots))


def lip_edge(t):
    return np.interp(t, (0.0, 0.14, 0.30, 0.42, 0.55, 0.80, 1.0),
                     (0.50, 0.92, 0.96, 0.60, 0.62, 0.97, 0.90))


CUT_FERN, CUT_FERN_LIGHT, CUT_FERN_DARK, CUT_TREE_FERN, CUT_FERN_OLD, CUT_SWORD = \
    range(16, 22)
CUT_MONSTERA, CUT_MONSTERA_YOUNG, CUT_HIBISCUS, CUT_HIBISCUS_YOUNG, CUT_COLEUS = \
    range(22, 27)
CUT_BEGONIA, CUT_IVY, CUT_CALATHEA, MALLOW_RED, MALLOW_PINK, PAPERY = range(27, 33)
MOTH_WHITE, MOTH_PURPLE, MOTH_YELLOW, MOTH_SEPAL, MOTH_LIP, CUT_TEARS = \
    33, 34, 35, 36, 39, 42
CUT_HEART, CUT_POTHOS = 43, 44

FERN_GREEN = LeafCell((0.034, 0.165, 0.014), (0.085, 0.300, 0.026),
                      (0.150, 0.330, 0.050), roughness=0.56)
CUT_LEAVES = [
    CutCell((6, 0, 1, 2), FERN_GREEN, paint=paint_pinna(13, 4.0, 0.075)),
    CutCell((7, 0, 1, 2), LeafCell((0.090, 0.290, 0.016), (0.190, 0.430, 0.034),
                                   (0.260, 0.460, 0.070), roughness=0.54),
            paint=paint_pinna(12, 5.0, 0.095)),
    CutCell((6, 2, 1, 2), LeafCell((0.014, 0.098, 0.018), (0.038, 0.185, 0.028),
                                   (0.080, 0.220, 0.045), roughness=0.44),
            paint=paint_pinna(11, 3.0, 0.045, 0.06)),
    CutCell((7, 2, 1, 2), LeafCell((0.040, 0.175, 0.014), (0.110, 0.310, 0.028),
                                   (0.170, 0.300, 0.050), roughness=0.58),
            paint=paint_pinna(19, 7.0, 0.130, 0.05)),
    CutCell((6, 4, 1, 2), LeafCell((0.080, 0.180, 0.016), (0.170, 0.260, 0.030),
                                   (0.190, 0.200, 0.050), roughness=0.66),
            paint=paint_pinna(13, 4.0, 0.080, spent=0.42)),
    CutCell((7, 4, 1, 2), LeafCell((0.070, 0.250, 0.018), (0.150, 0.390, 0.034),
                                   (0.220, 0.420, 0.070), count=26, slant=1.0,
                                   strength=0.5, roughness=0.50),
            inside=serrated(26, 0.13, 0.03, False)),
    CutCell((0, 0, 3, 3), LeafCell((0.010, 0.080, 0.014), (0.028, 0.150, 0.022),
                                   (0.120, 0.250, 0.055), count=27, slant=0.3,
                                   strength=0.22, midrib=0.028, roughness=0.26,
                                   quilting=0.3), paint=paint_monstera),
    CutCell((3, 0, 3, 3), LeafCell((0.036, 0.180, 0.018), (0.085, 0.285, 0.032),
                                   (0.210, 0.380, 0.090), count=27, slant=0.3,
                                   strength=0.22, midrib=0.028, roughness=0.29,
                                   quilting=0.3), paint=paint_monstera),
    CutCell((0, 3, 1, 2), LeafCell((0.022, 0.125, 0.014), (0.056, 0.215, 0.024),
                                   (0.150, 0.300, 0.060), count=6, slant=2.2,
                                   roughness=0.38),
            inside=serrated(11, 0.16)),
    CutCell((1, 3, 1, 2), LeafCell((0.070, 0.240, 0.018), (0.140, 0.350, 0.034),
                                   (0.230, 0.420, 0.080), count=6, slant=2.2,
                                   roughness=0.40),
            inside=serrated(10, 0.18)),
    CutCell((2, 3, 1, 2), LeafCell((0.330, 0.012, 0.060), (0.500, 0.034, 0.105),
                                   (0.600, 0.110, 0.190), count=8, slant=2.0,
                                   margin=(0.260, 0.430, 0.030),
                                   marked=(0.110, 0.010, 0.028), roughness=0.60,
                                   quilting=0.8,
                                   markings=lambda s, t, n: step(
                                       np.abs(s) + 0.5 * n, 0.55, 0.85)),
            inside=serrated(15, 0.12, 0.03, False)),
    CutCell((3, 3, 1, 2), LeafCell((0.070, 0.016, 0.026), (0.160, 0.030, 0.045),
                                   (0.044, 0.058, 0.020), count=7, slant=2.6,
                                   strength=0.9, marked=(0.400, 0.385, 0.365),
                                   markings=lambda s, t, n: step(
                                       n + 0.4 * (1 - np.abs(s)), 0.72, 0.95) * 0.8,
                                   roughness=0.50, quilting=0.9),
            inside=serrated(9, 0.10, 0.08)),
    CutCell((4, 3, 1, 2), LeafCell((0.012, 0.078, 0.016), (0.032, 0.140, 0.024),
                                   (0.230, 0.350, 0.150), count=5, slant=2.6,
                                   strength=0.85, roughness=0.34), inside=ivy_outline),
    CutCell((5, 3, 1, 2), LeafCell((0.014, 0.085, 0.020), (0.032, 0.135, 0.028),
                                   (0.300, 0.430, 0.170), count=9, slant=2.2,
                                   strength=0.45, marked=(0.270, 0.450, 0.140),
                                   markings=lambda s, t, n: step(np.abs(np.mod(
                                       t * 9 - np.abs(s) ** 0.85 * 2.2, 1.0) - 0.5),
                                       0.24, 0.36)
                                   * step(0.93 - np.abs(s) + 0.1 * (n - 0.5), 0.0, 0.10)
                                   * 0.9, roughness=0.48, quilting=0.8)),
    CutCell((0, 5, 1, 2), bloom((0.560, 0.010, 0.014), (0.800, 0.032, 0.026),
                                (0.170, 0.002, 0.012), (0.420, 0.004, 0.014), 0.24),
            inside=ruffled(0.96, 4, 0.08, 0.05)),
    CutCell((1, 5, 1, 2), bloom((0.740, 0.150, 0.260), (0.880, 0.330, 0.430),
                                (0.500, 0.008, 0.050), (0.640, 0.060, 0.170), 0.26),
            inside=ruffled(0.96, 4, 0.08, 0.05)),
    CutCell((2, 5, 1, 2), bloom((0.620, 0.020, 0.250), (0.820, 0.080, 0.420),
                                (0.560, 0.200, 0.120), (0.420, 0.006, 0.150), 0.10,
                                roughness=0.60, count=4, strength=0.7),
            inside=ruffled(0.97, 3, 0.05)),
    CutCell((3, 5, 1, 2), bloom((0.820, 0.770, 0.740), (0.910, 0.880, 0.850),
                                (0.640, 0.180, 0.420), (0.800, 0.560, 0.680), 0.10,
                                0.30), inside=ruffled(0.96, 3, 0.05, 0.03)),
    CutCell((4, 5, 1, 2), bloom((0.420, 0.030, 0.380), (0.660, 0.110, 0.580),
                                (0.850, 0.700, 0.800), (0.260, 0.006, 0.210), 0.10,
                                margin=(0.780, 0.330, 0.700)),
            inside=ruffled(0.96, 3, 0.05, 0.03)),
    CutCell((5, 5, 1, 2), bloom((0.820, 0.520, 0.012), (0.910, 0.660, 0.030),
                                (0.460, 0.040, 0.014), (0.600, 0.200, 0.020), 0.12,
                                0.55), inside=ruffled(0.96, 3, 0.05, 0.03)),
    CutCell((0, 7, 1, 1), bloom((0.780, 0.740, 0.690), (0.890, 0.860, 0.820),
                                (0.560, 0.620, 0.260), (0.760, 0.540, 0.620), 0.10),
            inside=ruffled(0.96, 2, 0.04)),
    CutCell((1, 7, 1, 1), bloom((0.360, 0.024, 0.300), (0.580, 0.090, 0.480),
                                (0.760, 0.560, 0.640), (0.220, 0.006, 0.160), 0.10),
            inside=ruffled(0.96, 2, 0.04)),
    CutCell((2, 7, 1, 1), bloom((0.700, 0.480, 0.030), (0.880, 0.640, 0.070),
                                (0.420, 0.050, 0.016), (0.480, 0.110, 0.018), 0.10,
                                0.70), inside=ruffled(0.96, 2, 0.04)),
    CutCell((3, 7, 1, 1), bloom((0.620, 0.020, 0.260), (0.800, 0.090, 0.420),
                                (0.900, 0.620, 0.060), (0.330, 0.004, 0.110), 0.30,
                                0.55, roughness=0.36),
            inside=ruffled(lip_edge, 5, 0.06, 0.05)),
    CutCell((4, 7, 1, 1), bloom((0.300, 0.006, 0.200), (0.460, 0.020, 0.330),
                                (0.920, 0.700, 0.120), (0.160, 0.002, 0.090), 0.30,
                                0.50, roughness=0.36),
            inside=ruffled(lip_edge, 5, 0.06, 0.05)),
    CutCell((5, 7, 1, 1), bloom((0.520, 0.050, 0.016), (0.700, 0.130, 0.024),
                                (0.920, 0.740, 0.140), (0.280, 0.012, 0.010), 0.26,
                                0.45, roughness=0.36),
            inside=ruffled(lip_edge, 5, 0.06, 0.05)),
    CutCell((6, 6, 1, 1), LeafCell((0.080, 0.260, 0.018), (0.170, 0.400, 0.036),
                                   (0.240, 0.450, 0.080), count=4, slant=1.4,
                                   strength=0.5, roughness=0.42),
            inside=lambda s, t, rng: 0.90 - 0.20 * np.exp(-(s / 0.22) ** 2) * (t < 0.5)
            - np.hypot(s, 2.0 * t - 1.0)),
    CutCell((7, 6, 1, 1), WAXY_LEAVES[HEARTLEAF], inside=heart_outline),
    CutCell((6, 7, 1, 1), WAXY_LEAVES[POTHOS], inside=heart_outline),
]
LEAF_AREAS = np.array(
    [(k % ATLAS_CELLS / ATLAS_CELLS, k // ATLAS_CELLS / ATLAS_CELLS,
      1.0 / ATLAS_CELLS, 1.0 / ATLAS_CELLS) for k in range(16)]
    + [tuple(v / CUT_UNITS for v in cell.area) for cell in CUT_LEAVES])


def bark(size: int):
    """Fibrous trunk: leaf-scar rings across, matted fibres along."""
    _, v = pixel_grid(size, 1.0)
    fibres = fbm(size, (40, 5), 4, 801, 0.6)
    broad = fbm(size, 4, 4, 802)
    ring = np.mod(v * 8 + 0.12 * (broad - 0.5), 1.0)
    scar = np.exp(-((ring - 0.5) / 0.09) ** 2)
    colour = blend(fibres, (0.055, 0.036, 0.022), (0.190, 0.140, 0.090))
    colour = blend(scar * 0.75, colour, (0.032, 0.021, 0.014))
    lichen = step(broad + 0.3 * (fibres - 0.5), 0.64, 0.78)
    colour = blend(lichen * 0.5, colour, (0.120, 0.170, 0.070))
    height = 0.45 + 0.4 * fibres - 0.35 * scar
    return dict(colour=colour, roughness=0.78 + 0.16 * fibres, metallic=0.0,
                height=height)


def moss(size: int):
    tufts, tone = cells(size, 26, 811)
    sprigs, sprig_tone = cells(size, 74, 812)
    broad = fbm(size, 3, 4, 813)
    height = 0.55 * (1.0 - step(tufts, 0.0, 0.8)) + 0.45 * (1.0 - sprigs)
    colour = blend(np.clip(0.5 * tone + 0.6 * broad, 0.0, 1.0), (0.030, 0.082, 0.014),
                   (0.110, 0.200, 0.026))
    colour = colour * (0.45 + 0.7 * height + 0.3 * sprig_tone)[..., None]
    return dict(colour=colour, roughness=0.92, metallic=0.0, height=height)


def gravel(size: int):
    stones, tone = cells(size, 34, 821)
    broad = fbm(size, 3, 4, 822)
    colour = blend(tone, (0.115, 0.098, 0.076), (0.290, 0.250, 0.195))
    colour = colour * (0.55 + 0.45 * (1.0 - step(stones, 0.35, 0.75))
                       + 0.2 * (broad - 0.5))[..., None]
    return dict(colour=colour, roughness=0.90, metallic=0.0,
                height=1.0 - step(stones, 0.0, 0.8))


def lawn(size: int):
    blades = fbm(size, (90, 30), 3, 831, 0.7)
    broad = fbm(size, 3, 5, 832)
    colour = blend(broad, (0.026, 0.075, 0.014), (0.070, 0.135, 0.026))
    colour = colour * (0.45 + 0.95 * blades)[..., None]
    return dict(colour=colour, roughness=0.93, metallic=0.0, height=blades)


def clipped_box(size: int):
    leaves, tone = cells(size, 38, 841)
    broad = fbm(size, 4, 4, 842)
    colour = blend(np.clip(0.6 * tone + 0.4 * broad, 0.0, 1.0), (0.012, 0.042, 0.013),
                   (0.046, 0.110, 0.026))
    colour = colour * (0.25 + 0.95 * (1.0 - step(leaves, 0.25, 0.75)))[..., None]
    return dict(colour=colour, roughness=0.72, metallic=0.0,
                height=1.0 - step(leaves, 0.1, 0.8))


def aged_oak(size: int):
    """Tool-worn oak, its grain along u."""
    broad = fbm(size, (2, 7), 4, 1201)
    fibre = fbm(size, (6, 90), 4, 1202, 0.7)
    x, y = pixel_grid(size, 1.0)
    rings = 0.5 + 0.5 * np.sin(TAU * (9.0 * y + 2.6 * broad))
    colour = blend(rings * 0.7 + 0.3 * fibre, (0.095, 0.046, 0.018),
                   (0.235, 0.128, 0.056))
    colour = colour * (0.55 + 0.75 * fibre)[..., None]
    wear = step(broad + 0.3 * fibre, 0.72, 0.95)
    colour = blend(wear * 0.5, colour, (0.300, 0.215, 0.130))
    crack = step(fbm(size, (3, 60), 3, 1203), 0.70, 0.80)
    colour = colour * (1.0 - 0.7 * crack)[..., None]
    return dict(colour=colour, roughness=0.44 + 0.22 * fibre + 0.12 * wear,
                metallic=0.0, height=0.5 + 0.35 * (fibre - 0.5) - 0.5 * crack)


def terracotta(size: int):
    """Thrown clay: fine turning lines, lime bloom and damp algae."""
    broad, grain = fbm(size, 4, 5, 1301), fbm(size, 60, 4, 1302, 0.7)
    lines = fbm(size, (2, 80), 3, 1303)
    colour = blend(broad, (0.300, 0.105, 0.046), (0.500, 0.200, 0.095))
    colour = colour * (0.70 + 0.55 * grain)[..., None]
    bloom = step(fbm(size, 6, 5, 1304) + 0.25 * grain, 0.60, 0.92)
    colour = blend(bloom * 0.6, colour, (0.560, 0.470, 0.380))
    algae = step(fbm(size, 3, 5, 1305), 0.62, 0.82)
    colour = blend(algae * 0.6, colour, (0.070, 0.090, 0.035))
    return dict(colour=colour, roughness=0.74 + 0.18 * grain, metallic=0.0,
                height=0.5 + 0.5 * (lines - 0.5) + 0.35 * (grain - 0.5))


def aged_metal(bright, dull, crust, crusted: float, seed: int):
    """Handled metal: polished where hands reach, brown and crusted where
    not."""
    def build(size: int):
        broad, grain = fbm(size, 3, 6, seed), fbm(size, 36, 5, seed + 1, 0.7)
        tarnish = step(0.75 * broad + 0.35 * grain, 0.46, 0.78)
        green = step(fbm(size, 5, 6, seed + 2) + 0.2 * grain, 1.0 - crusted, 1.14 - crusted)
        colour = blend(tarnish, bright, dull)
        colour = blend(green * 0.85, colour, crust)
        scratches = fbm(size, (4, 120), 3, seed + 3)
        return dict(colour=colour,
                    roughness=0.15 + 0.24 * tarnish + 0.45 * green
                    + 0.10 * abs(scratches - 0.5),
                    metallic=1.0 - 0.75 * green,
                    height=0.5 + 0.12 * (scratches - 0.5) + 0.25 * green * grain)
    return build


# The props' printed and painted faces: ATLAS_CELLS squared cells.
(PLATE, PAGE, NEWSPAPER, CLOTH, WILLOW, PACKETS, ENGRAVED, KOI_RED, KOI_INK, MORPHO,
 MONARCH) = range(11)

LABELS = (("PTERIS TREMULA", "Tender Brake  -  N.S.W. 1851"),
          ("MUSA CAVENDISHII", "Dwarf Plantain  -  Mauritius"),
          ("STRELITZIA REGINAE", "Bird of Paradise  -  The Cape"),
          ("DICKSONIA ANTARCTICA", "Soft Tree Fern  -  Tasmania"))

PROSE = ("the fronds are borne in a loose crown and when",
         "young are coiled like the head of a crozier each",
         "clothed in soft russet scales that fall away as it",
         "opens to the light. It delights in a moist and",
         "shaded air and should never be suffered to dry at",
         "the root. Water freely from April until September",
         "and syringe the leaves at evening with rain water",
         "warmed to the temperature of the house. The spores",
         "ripen in rows beneath the margin of each leaflet")


def lettering(n: int, lines) -> np.ndarray:
    """A mask of text, rows up: lines hold (text, centre x, baseline y, cap
    height), in parts of the cell."""
    sheet = imbuf.new((n, n))
    blf.color(0, 1.0, 1.0, 1.0, 1.0)
    with blf.bind_imbuf(0, sheet):
        for text, x, y, height in lines:
            blf.size(0, height * n * 1.38)
            blf.position(0, x * n - blf.dimensions(0, text)[0] / 2, y * n, 0)
            blf.draw_buffer(0, text)
    path = TEXTURE_DIRECTORY / "lettering.png"
    imbuf.write(sheet, filepath=str(path))
    image = bpy.data.images.load(str(path))
    pixels = np.empty(len(image.pixels), dtype=np.float32)
    image.pixels.foreach_get(pixels)
    bpy.data.images.remove(image)
    return pixels.reshape(n, n, -1)[..., 0].astype(float)


def line_distance(n: int, points, closed: bool = False) -> np.ndarray:
    """From every pixel of a unit cell to a polyline."""
    x, y = pixel_grid(n, 1.0)
    best = np.full(x.shape, 9.0)
    points = [tuple(p) for p in points]
    for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1] if closed
                                  else points[1:]):
        dx, dy = bx - ax, by - ay
        along = np.clip(((x - ax) * dx + (y - ay) * dy)
                        / max(dx * dx + dy * dy, 1e-12), 0.0, 1.0)
        best = np.minimum(best, np.hypot(x - ax - along * dx, y - ay - along * dy))
    return best


def paper(n: int, seed: int):
    """Foxed and browned to the edges: colour and grain."""
    x, y = pixel_grid(n, 1.0)
    grain, broad = fbm(n, 60, 4, seed, 0.7), fbm(n, 4, 5, seed + 1)
    edge = np.minimum(np.minimum(x, 1 - x), np.minimum(y, 1 - y))
    brown = np.clip(0.75 * np.exp(-edge / 0.06) + 0.45 * step(broad, 0.55, 0.85), 0, 1)
    spots, tone = cells(n, 26, seed + 2)
    fox = (1 - step(spots, 0.10, 0.30)) * step(tone, 0.90, 0.94)
    colour = blend(brown, (0.660, 0.570, 0.400), (0.390, 0.265, 0.130))
    colour = blend(fox * 0.5, colour, (0.300, 0.140, 0.050))
    return colour * (0.88 + 0.2 * grain)[..., None], grain


def printed(n: int, seed: int, ink, tint=(0.030, 0.024, 0.020)):
    colour, grain = paper(n, seed)
    return dict(colour=blend(np.clip(ink, 0, 1) * 0.88, colour, tint),
                roughness=0.82 - 0.15 * ink, metallic=0.0, height=0.5 + 0.10 * grain)


def framed(n: int, inset: float, width: float) -> np.ndarray:
    x, y = pixel_grid(n, 1.0)
    edge = np.minimum(np.minimum(x, 1 - x), np.minimum(y, 1 - y))
    return 1.0 - step(abs(edge - inset), width, width * 1.8)


def paint_plate(n: int):
    """An engraved fern frond, hand coloured."""
    stem = [(0.36 + 0.24 * t + 0.10 * math.sin(2.6 * t), 0.20 + 0.66 * t)
            for t in np.linspace(0, 1, 18)]
    ink = 1.0 - step(line_distance(n, stem), 0.003, 0.006)
    tinted = np.zeros((n, n))
    for k in range(1, 17):
        (x0, y0), (x1, y1) = stem[k - 1], stem[min(k + 1, 17)]
        heading = math.atan2(y1 - y0, x1 - x0)
        reach = 0.25 * math.sin(math.pi * (0.10 + 0.86 * k / 17)) ** 0.8
        for side in (-1, 1):
            angle = heading + side * 1.05
            tip = (stem[k][0] + reach * math.cos(angle),
                   stem[k][1] + reach * math.sin(angle))
            distance = line_distance(n, [stem[k], tip])
            x, y = pixel_grid(n, 1.0)
            along = np.clip(((x - stem[k][0]) * math.cos(angle)
                             + (y - stem[k][1]) * math.sin(angle)) / reach, 0, 1)
            half = 0.017 * (1 - along ** 2) ** 0.5 * (0.72 + 0.28 * abs(
                np.sin(along * reach * 210)))
            leaf = 1.0 - step(distance, half * 0.85, half + 0.002)
            hatching = 0.5 + 0.5 * np.sin((x + y) * 620)
            ink = np.maximum(ink, leaf * (0.18 + 0.40 * hatching * along))
            ink = np.maximum(ink, leaf * step(distance, half * 0.65, half * 0.95) * 0.8)
            ink = np.maximum(ink, 1.0 - step(distance, 0.0012, 0.003))
            tinted = np.maximum(tinted, leaf)
    ink = np.maximum(ink, framed(n, 0.065, 0.0018))
    ink = np.maximum(ink, lettering(n, [("PLATE XII.", 0.5, 0.895, 0.022),
                                        ("PTERIS LONGIFOLIA", 0.5, 0.125, 0.030),
                                        ("drawn from life at Kew", 0.5, 0.088, 0.016)]))
    result = printed(n, 1401, ink)
    result["colour"] = blend(tinted * 0.55, result["colour"],
                             np.array((0.110, 0.230, 0.060)) * (1.1 - ink)[..., None])
    return result


def paint_page(n: int):
    lines = [("CHAPTER THE SEVENTH", 0.5, 0.880, 0.018),
             ("OF THE BRAKES AND MAIDENHAIRS", 0.5, 0.830, 0.027)]
    lines += [(PROSE[(k * 4 + k // 9) % len(PROSE)], 0.5, 0.765 - 0.036 * k, 0.0195)
              for k in range(19)]
    return printed(n, 1411, np.maximum(lettering(n, lines + [("83", 0.5, 0.05, 0.02)]),
                                       1.0 - step(abs(pixel_grid(n, 1.0)[1] - 0.81),
                                                  0.0012, 0.0025)
                                       * (framed(n, 0.5, 0.42))))


def paint_newspaper(n: int):
    x, y = pixel_grid(n, 1.0)
    lines = [("THE EVENING HERALD", 0.5, 0.885, 0.050),
             ("LONDON, THURSDAY, MAY 1, 1851.   PRICE FIVEPENCE", 0.5, 0.845, 0.015),
             ("OPENING OF THE GREAT PALM HOUSE", 0.5, 0.785, 0.028)]
    for column in range(3):
        centre = 0.5 + 0.305 * (column - 1)
        for k in range(28):
            if column == 1 and 7 <= k < 18:
                continue
            words = PROSE[(k * 5 + column * 3) % len(PROSE)]
            lines.append((words[:38], centre, 0.742 - 0.0255 * k, 0.0125))
    ink = lettering(n, lines)
    for level in (0.832, 0.870):
        ink = np.maximum(ink, 1.0 - step(abs(y - level), 0.001, 0.0025))
    for edge in (0.345, 0.655):
        ink = np.maximum(ink, (1.0 - step(abs(x - edge), 0.0008, 0.002))
                         * (y < 0.765))
    u, v = (x - 0.5) / 0.14, (y - 0.31) / 0.13
    inside = (abs(u) < 1) & (v > 0) & (v < 2)
    dome = np.hypot(u, v * 0.9)
    ribs = np.minimum(abs(dome - 0.9), abs(np.sin(np.arctan2(v, u) * 9)) * dome * 0.12)
    ink = np.where(inside, np.where(dome < 0.92, 1 - step(ribs, 0.02, 0.06),
                                    0.35 + 0.3 * np.sin(y * 900)), ink)
    result = printed(n, 1421, ink)
    result["colour"] *= 0.86
    return result


def paint_cloth(n: int):
    """A green book cloth, its title and ornament blocked in gold."""
    x, y = pixel_grid(n, 1.0)
    weave = 0.5 + 0.25 * np.sin(x * TAU * 90) + 0.25 * np.sin(y * TAU * 90)
    wear = np.exp(-np.minimum(np.minimum(x, 1 - x), np.minimum(y, 1 - y)) / 0.02)
    gold = np.maximum(framed(n, 0.07, 0.006), framed(n, 0.10, 0.002))
    radius, angle = np.hypot(x - 0.5, y - 0.42), np.arctan2(y - 0.42, x - 0.5)
    gold = np.maximum(gold, 1 - step(abs(radius - 0.15 - 0.03 * np.cos(8 * angle)),
                                     0.006, 0.010))
    gold = np.maximum(gold, lettering(n, [("FERNS", 0.5, 0.74, 0.075),
                                          ("OF THE EMPIRE", 0.5, 0.67, 0.032)]))
    colour = blend(wear * 0.6, np.array((0.020, 0.075, 0.048))
                   * (0.6 + 0.6 * weave)[..., None], (0.240, 0.200, 0.140))
    return dict(colour=blend(gold, colour, (0.82, 0.58, 0.22)),
                roughness=0.72 - 0.42 * gold, metallic=gold,
                height=0.5 + 0.2 * weave * (1 - gold) - 0.25 * gold)


def paint_willow(n: int):
    """White china printed in cobalt: a scalloped border under a gilt rim and
    sprigs below, wrapping along u."""
    x, y = pixel_grid(n, 1.0)
    u, v = x * 8.0 % 1.0 - 0.5, y
    scallop = 0.80 + 0.055 * abs(np.cos(math.pi * x * 16))
    blue = (1 - step(abs(v - scallop), 0.007, 0.014)) \
        + (1 - step(abs(v - 0.925), 0.006, 0.011)) \
        + ((v > scallop) & (v < 0.925)) * (0.35 + 0.35 * step(
            np.sin(x * TAU * 48) * np.sin(v * TAU * 34), -0.1, 0.4))
    for centre, size in ((0.60, 0.11), (0.30, 0.085)):
        a, b = u / 8.0, (v - centre) * 0.55
        radius, angle = np.hypot(a, b) / size * 2.3, np.arctan2(b, a)
        petals = 0.55 + 0.35 * abs(np.cos(2.5 * angle))
        blue = blue + (1 - step(radius, petals, petals + 0.12)) \
            * (0.45 + 0.55 * step(radius, 0.25, petals))
        blue = blue + (1 - step(abs(radius - 1.15 - 0.12 * np.sin(6 * angle)),
                                0.04, 0.08)) * 0.8
    gold = step(v, 0.965, 0.975)
    colour = blend(np.clip(blue, 0, 1) * (1 - gold), (0.80, 0.79, 0.74),
                   (0.018, 0.050, 0.250))
    return dict(colour=blend(gold, colour, (0.83, 0.60, 0.25)),
                roughness=0.10 + 0.10 * gold, metallic=gold,
                height=np.full((n, n), 0.5))


def paint_packets(n: int):
    """Four seed packets."""
    x, y = pixel_grid(n, 2.0)
    column, row = np.floor(x), np.floor(y)
    u, v = x % 1.0, y % 1.0
    which = (column + 2 * row).astype(int)
    petal = np.array([(0.55, 0.05, 0.03), (0.70, 0.42, 0.04), (0.30, 0.07, 0.42),
                      (0.72, 0.30, 0.34)])[which]
    ground = np.array([(0.60, 0.52, 0.34), (0.42, 0.50, 0.46), (0.62, 0.56, 0.42),
                       (0.50, 0.52, 0.34)])[which]
    radius, angle = np.hypot(u - 0.5, v - 0.56), np.arctan2(v - 0.56, u - 0.5)
    bloom = 1 - step(radius, 0.17 + 0.06 * np.cos(angle * (5 + which)),
                     0.18 + 0.06 * np.cos(angle * (5 + which)))
    stem = (1 - step(abs(u - 0.5 - 0.05 * np.sin(v * 9)), 0.010, 0.016)) \
        * (v < 0.46) * (v > 0.22)
    colour = blend(stem, ground, (0.05, 0.16, 0.04))
    colour = blend(bloom, colour, petal * (0.45 + 2.6 * radius)[..., None])
    colour = blend(1 - step(radius, 0.045, 0.055), colour, (0.45, 0.26, 0.03))
    edge = np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v))
    names = ("NASTURTIUM", "SWEET SULTAN", "HELIOTROPE", "CANTERBURY")
    ink = lettering(n, [(name, 0.25 + 0.5 * (k % 2), 0.06 + 0.5 * (k // 2), 0.026)
                        for k, name in enumerate(names)])
    ink = np.maximum(ink, lettering(n, [("CARTER & SON, HOLBORN",
                                         0.25 + 0.5 * (k % 2), 0.445 + 0.5 * (k // 2),
                                         0.014) for k in range(4)]))
    ink = np.maximum(ink, 1 - step(abs(edge - 0.035), 0.004, 0.008))
    grain = fbm(n, 50, 4, 1431)
    colour = blend(ink * 0.9, colour, (0.05, 0.035, 0.03)) * (0.8 + 0.3 * grain)[..., None]
    return dict(colour=colour, roughness=0.62, metallic=0.0, height=0.5 + 0.1 * grain)


def paint_engraved(n: int):
    """Four brass plant labels, one above another, their letters cut and
    blacked."""
    x, y = pixel_grid(n, 1.0)
    v = y * 4.0 % 1.0
    lines = []
    for k, (name, remark) in enumerate(LABELS):
        lines += [(name, 0.5, (k + 0.52) / 4, 0.052), (remark, 0.5, (k + 0.24) / 4, 0.026)]
    cut = lettering(n, lines)
    edge = np.minimum(np.minimum(x, 1 - x) * 4.0, np.minimum(v, 1 - v))
    cut = np.maximum(cut, 1 - step(abs(edge - 0.09), 0.010, 0.022))
    for hole in (0.04, 0.96):
        cut = np.maximum(cut, 1 - step(np.hypot((x - hole) * 4, v - 0.5), 0.05, 0.07))
    broad, brushed = fbm(n, 5, 5, 1441), fbm(n, (4, 120), 3, 1442)
    tarnish = step(broad, 0.45, 0.8)
    colour = blend(tarnish * 0.7, (0.80, 0.58, 0.26), (0.36, 0.24, 0.10))
    return dict(colour=blend(cut * 0.93, colour, (0.020, 0.016, 0.012)),
                roughness=0.20 + 0.18 * tarnish + 0.12 * brushed + 0.35 * cut,
                metallic=1.0 - 0.8 * cut, height=0.7 + 0.05 * brushed - 0.6 * cut)


def paint_koi(patch, second, seed: int):
    """A koi unrolled: u from the nose to the tail, v round it from the back
    over the belly to the back again."""
    def paint(n: int):
        x, y = pixel_grid(n, 1.0)
        back = np.abs(2.0 * y - 1.0)
        broad = fbm(n, (5, 3), 4, seed)
        colour = blend(back, (0.78, 0.74, 0.66), (0.82, 0.76, 0.66))
        colour = blend(step(broad + 0.18 * back, 0.58, 0.63) * step(back, 0.25, 0.40),
                       colour, patch)
        dark = fbm(n, (7, 5), 4, seed + 1)
        colour = blend(step(dark + 0.10 * back, 0.72, 0.76) * step(back, 0.3, 0.5),
                       colour, second)
        px, py = x * 34.0, y * 30.0
        column = np.floor(px)
        a, b = px % 1.0, (py + 0.5 * (column % 2)) % 1.0 - 0.5
        rim = np.hypot(a - 0.15, b * 1.5)
        scale = step(abs(rim - 0.72), 0.0, 0.16)
        body = step(x, 0.20, 0.26) * (1 - step(x, 0.92, 0.97))
        colour = colour * (1.0 - 0.38 * (1 - scale) * body)[..., None]
        eye = np.minimum(np.hypot(x - 0.10, (y - 0.21) * 0.6),
                         np.hypot(x - 0.10, (y - 0.79) * 0.6))
        colour = blend(1 - step(eye, 0.016, 0.020), colour, (0.01, 0.01, 0.01))
        return dict(colour=colour, roughness=0.20 + 0.12 * (1 - scale) * body,
                    metallic=0.25 * body, height=0.5 + 0.4 * body * scale * (1 - rim))
    return paint


def spline(points, steps: int, closed: bool = False):
    """A Catmull-Rom curve through points, of any dimension."""
    points = [Vector(p) for p in points]
    count, result = len(points), []
    pick = (lambda k: points[k % count]) if closed else \
        (lambda k: points[min(max(k, 0), count - 1)])
    for k in range(count if closed else count - 1):
        a, b, c, d = (pick(k + j) for j in (-1, 0, 1, 2))
        for s in range(steps):
            t = s / steps
            result.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                                 + (3 * b - a - 3 * c + d) * t ** 3))
    return result if closed else result + [points[-1]]


# A butterfly's right wings: (outwards from the body, forwards), in the cell.
WING_ROOT = (0.03, 0.50)
WING_OUTLINE = spline([(0.03, 0.54), (0.24, 0.79), (0.52, 0.94), (0.82, 0.97),
                       (0.95, 0.89), (0.89, 0.72), (0.80, 0.57), (0.66, 0.48),
                       (0.75, 0.37), (0.71, 0.18), (0.55, 0.06), (0.36, 0.08),
                       (0.20, 0.24), (0.04, 0.46)], 4, closed=True)


def paint_wing(inner, outer, border: float, veined: float, seed: int):
    def paint(n: int):
        x, y = pixel_grid(n, 1.0)
        margin = line_distance(n, WING_OUTLINE, True)
        dust = fbm(n, 40, 4, seed, 0.7)
        reach = np.hypot(x - WING_ROOT[0], y - WING_ROOT[1])
        colour = blend(step(reach + 0.2 * (dust - 0.5), 0.1, 0.75), inner, outer)
        colour = colour * (0.75 + 0.5 * dust)[..., None]
        veins = np.full((n, n), 9.0)
        for k in range(3, len(WING_OUTLINE) - 2, 4):
            veins = np.minimum(veins, line_distance(
                n, spline([WING_ROOT, (0.6 * WING_OUTLINE[k][0], 0.5 + 0.7
                                       * (WING_OUTLINE[k][1] - 0.5)),
                           WING_OUTLINE[k]], 4)))
        dark = np.maximum(1 - step(margin + 0.03 * (dust - 0.5), border, border + 0.03),
                          veined * (1 - step(veins, 0.005, 0.010)))
        colour = blend(dark, colour, (0.012, 0.009, 0.010))
        spots, tone = cells(n, 22, seed + 5)
        pearls = (1 - step(spots, 0.22, 0.34)) * step(tone, 0.45, 0.5) \
            * (1 - step(margin, border * 0.62, border * 0.75)) * step(margin, 0.012, 0.02)
        colour = blend(pearls, colour, (0.80, 0.78, 0.72))
        return dict(colour=colour, roughness=0.34 + 0.25 * dark, metallic=0.0,
                    height=0.5 + 0.3 * (1 - step(veins, 0.0, 0.012)))
    return paint


PRINT_CELLS = (paint_plate, paint_page, paint_newspaper, paint_cloth, paint_willow,
               paint_packets, paint_engraved,
               paint_koi((0.72, 0.13, 0.025), (0.60, 0.09, 0.02), 1451),
               paint_koi((0.80, 0.34, 0.03), (0.02, 0.02, 0.025), 1461),
               paint_wing((0.02, 0.16, 0.50), (0.05, 0.36, 0.80), 0.055, 0.35, 1471),
               paint_wing((0.70, 0.22, 0.02), (0.82, 0.36, 0.04), 0.060, 1.0, 1481))


def prints(size: int):
    n = size // ATLAS_CELLS
    colour = np.full((size, size, 3), 0.5)
    roughness, metallic = np.full((size, size), 0.8), np.zeros((size, size))
    height = np.full((size, size), 0.5)
    for index, paint in enumerate(PRINT_CELLS):
        x, y = index % ATLAS_CELLS * n, index // ATLAS_CELLS * n
        area = np.s_[y:y + n, x:x + n]
        cell = paint(n)
        colour[area], roughness[area] = cell["colour"], cell["roughness"]
        metallic[area], height[area] = cell["metallic"], cell["height"]
    return dict(colour=colour, roughness=roughness, metallic=metallic, height=height)


RECIPES = [
    Recipe("Oak", 1024, 512, 0.6, 0.002, 0.0016, aged_oak),
    Recipe("Terracotta", 512, 256, 0.3, 0.002, 0.0010, terracotta),
    Recipe("Brass", 512, 256, 0.25, 0.001, 0.0004,
           aged_metal((0.86, 0.62, 0.27), (0.30, 0.185, 0.070), (0.10, 0.21, 0.13),
                      0.22, 1501)),
    Recipe("Copper", 512, 256, 0.25, 0.001, 0.0004,
           aged_metal((0.90, 0.46, 0.30), (0.25, 0.095, 0.050), (0.13, 0.36, 0.29),
                      0.38, 1511)),
    Recipe("Prints", 2048, 1024, 0.8, 0.002, 0.0008, prints),
    Recipe("LeafWaxy", 2048, 1024, 1.0, 0.004, 0.0050,
           leaf_atlas(WAXY_LEAVES, 2000)),
    Recipe("LeafSoft", 1024, 512, 1.0, 0.004, 0.0050,
           leaf_atlas(SOFT_LEAVES, 3000)),
    Recipe("LeafCut", 2048, 1024, 1.0, 0.004, 0.0040, cut_atlas(CUT_LEAVES, 5000)),
    Recipe("Petals", 1024, 512, 1.0, 0.004, 0.0040, leaf_atlas(PETALS, 4000)),
    Recipe("Bark", 1024, 512, 0.5, 0.010, 0.0080, bark),
    Recipe("Moss", 512, 256, 0.4, 0.020, 0.0150, moss),
    Recipe("Gravel", 512, 256, 1.0, 0.010, 0.0100, gravel),
    Recipe("Lawn", 512, 256, 1.5, 0.020, 0.0150, lawn),
    Recipe("ClippedBox", 512, 256, 0.8, 0.030, 0.0250, clipped_box),
    Recipe("Floor", 2048, 1024, FLOOR_TILE, 0.0045, 0.0020, floor_tiles, True),
    Recipe("IronTrim", 2048, 1024, TRIM_TILE, 0.002, 0.0020, iron_trim),
    Recipe("Limestone", 2048, 1024, 1.2, 0.010, 0.0060, limestone, True),
    Recipe("IronCast", 1024, 512, 0.5, 0.002, 0.0014, iron_cast),
    Recipe("Brick", 1024, 512, BRICK_TILE, 0.012, 0.0070, brick, True),
    Recipe("PoolMosaic", 1024, 512, POOL_TILE, 0.003, 0.0020, pool_mosaic),
    Recipe("OldGlass", 1024, 512, 2.0, 0.004, 0.0030, old_glass),
    Recipe("Soil", 512, 256, 0.8, 0.030, 0.0200, soil),
]


def srgb_from_linear(colour: np.ndarray) -> np.ndarray:
    colour = np.clip(colour, 0.0, 1.0)
    return np.where(colour <= 0.0031308, colour * 12.92,
                    1.055 * np.power(colour, 1.0 / 2.4) - 0.055)


def box_blur(values: np.ndarray, radius: int) -> np.ndarray:
    for axis in (0, 1):
        total = np.zeros_like(values)
        for offset in range(-radius, radius + 1):
            total += np.roll(values, offset, axis=axis)
        values = total / (2 * radius + 1)
    return values


def normal_from_height(height: np.ndarray, recipe: Recipe) -> np.ndarray:
    texel = recipe.tile / height.shape[0]
    scale = recipe.relief / (2.0 * texel)
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * scale
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * scale
    return np.stack([-du, -dv, np.ones_like(height)], axis=-1)


def cavity_occlusion(height: np.ndarray) -> np.ndarray:
    around = box_blur(height, max(2, height.shape[0] // 160))
    return np.clip(1.0 - 1.5 * np.maximum(around - height, 0.0), 0.35, 1.0)


def averaged_down(values: np.ndarray, size: int) -> np.ndarray:
    factor = values.shape[0] // size
    if factor == 1:
        return values
    shape = (size, factor, size, factor) + values.shape[2:]
    return values.reshape(shape).mean(axis=(1, 3))


def save_texture(name: str, rgb: np.ndarray, colour: bool, alpha=None):
    """Writes the texture as a JPEG, or with alpha a PNG, and loads it back, so
    the exporter copies the file as it is."""
    size = rgb.shape[0]
    cutout = alpha is not None
    image = bpy.data.images.new(name, size, size, alpha=cutout)
    rgba = np.concatenate([rgb, alpha[..., None] if cutout
                           else np.ones((size, size, 1))], axis=2)
    if cutout:
        image.alpha_mode = "CHANNEL_PACKED"
    image.pixels.foreach_set(rgba.astype(np.float32).ravel())
    path = TEXTURE_DIRECTORY / f"{name}.{'png' if cutout else 'jpg'}"
    image.file_format = "PNG" if cutout else "JPEG"
    image.save(filepath=str(path), quality=JPEG_QUALITY)
    bpy.data.images.remove(image)

    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    if cutout:
        loaded.alpha_mode = "CHANNEL_PACKED"
    loaded.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    return loaded, path


def make_texture_set(recipe: Recipe) -> TextureSet:
    name, size = recipe.name, recipe.detail_size
    channels = recipe.build(recipe.size)
    colour = np.clip(channels["colour"], 0.0, 1.0)
    full = np.ones((recipe.size, recipe.size))
    height = np.clip(channels["height"], 0.0, 1.0)

    normal = normal_from_height(height, recipe)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    normal = averaged_down(normal, size)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    orm = np.stack([cavity_occlusion(height), channels["roughness"] * full,
                    channels["metallic"] * full], axis=-1)
    orm = np.clip(averaged_down(orm, size), 0.0, 1.0)

    alpha = channels.get("alpha")
    if alpha is None:
        record_ktx2_source(f"{name}_Albedo", colour, "albedo")
    else:
        record_ktx2_source(f"{name}_Albedo", np.dstack([colour, alpha]), "cutout")
    record_ktx2_source(f"{name}_Normal", normal, "normal")
    record_ktx2_source(f"{name}_ORM", orm, "data")
    albedo, _ = save_texture(f"{name}_Albedo", srgb_from_linear(colour), True, alpha)
    normal_image, _ = save_texture(f"{name}_Normal", normal * 0.5 + 0.5, False)
    orm_image, _ = save_texture(f"{name}_ORM", orm, False)
    result = TextureSet(name, recipe.tile, recipe.depth, albedo, normal_image,
                        orm_image, cutout=alpha is not None)

    if "glow" in channels:
        glow = averaged_down(channels["glow"], 512)
        record_ktx2_source(f"{name}_Glow", glow, "albedo")
        result.glow, result.glow_path = save_texture(f"{name}_Glow",
                                                     srgb_from_linear(glow), True)

    if recipe.parallax:
        grey = np.repeat(averaged_down(height, size // 2)[..., None], 3, axis=2)
        record_ktx2_source(f"{name}_Height", grey, "height")
        result.height, result.height_path = save_texture(f"{name}_Height", grey,
                                                         False)
    return result


# --- KTX2 encoding ------------------------------------------------------------

BASISU_EXTENSION = "KHR_texture_basisu"
BASISU_ENVIRONMENT = "EACP_MODELS_BASISU"
BASISU_VERSION_ENVIRONMENT = "EACP_MODELS_BASISU_VERSION"

# basisu's arguments per kind. Albedo and ORM are ETC1S, the smallest; normals
# (x in RGB, y in alpha) and height UASTC with rate-distortion optimisation.
BASISU_ARGUMENTS = {
    "albedo": ["-etc1s", "-srgb", "-quality", "100", "-effort", "5"],
    "cutout": ["-etc1s", "-srgb", "-quality", "100", "-effort", "5"],
    "normal": ["-uastc", "-uastc_level", "2", "-linear", "-normal_map",
               "-separate_rg_to_color_alpha", "-uastc_rdo_l", "4.0"],
    "data": ["-etc1s", "-linear", "-quality", "100", "-effort", "5"],
    "height": ["-uastc", "-uastc_level", "2", "-linear", "-uastc_rdo_l", "4.0"],
}

# The channel layout a UASTC image's data format descriptor names
# (KHR_DF_CHANNEL_UASTC_*): RRRG two channels (BC5), RRR one (BC4).
KHR_DF_MODEL_UASTC = 166
UASTC_CHANNELS = {"normal": 5, "height": 4}

KTX2_LEVEL_COUNT_OFFSET = 40
KTX2_DFD_OFFSET = 48
DFD_COLOUR_MODEL = 12
DFD_FIRST_CHANNEL = 31

DXGI_FORMAT_R8G8B8A8_UNORM = 28
DDS_FLAGS = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000
DDS_CAPS = 0x8 | 0x1000 | 0x400000
DDS_TEXTURE_2D = 3

# Image name -> (pixels with rows top first, kind) for encode_ktx2.
KTX2_SOURCES = {}


def record_ktx2_source(name: str, pixels: np.ndarray, kind: str) -> None:
    KTX2_SOURCES[name] = (np.ascontiguousarray(pixels[::-1]), kind)


def mip_chain(level0: np.ndarray, kind: str) -> list:
    """Every level down to 1x1, each a 2x2 box filter of the one before:
    colour averaged as linear light, normals averaged and renormalised."""
    levels = [level0]
    while max(levels[-1].shape[:2]) > 1:
        top = levels[-1]
        h, w = max(top.shape[0] // 2, 1), max(top.shape[1] // 2, 1)
        smaller = top[:h * 2, :w * 2].reshape(h, 2, w, 2, -1).mean(axis=(1, 3))
        if kind == "normal":
            smaller /= np.maximum(np.linalg.norm(smaller, axis=-1, keepdims=True),
                                  1e-8)
        levels.append(smaller)
    if kind == "cutout":
        keep_coverage(levels)
    return levels


ALPHA_CUTOFF = 0.5


def keep_coverage(levels: list) -> None:
    """Each cut-out cell's alpha is scaled level by level, so that as much of
    it passes the cut-off as at full size and leaves do not thin out far off."""
    originals =[level[..., 3].copy() for level in levels]
    for entry in CUT_LEAVES:
        x, y, w, h = entry.area
        y = CUT_UNITS - y - h
        area = lambda level: np.s_[
            y * level.shape[0] // CUT_UNITS:(y + h) * level.shape[0] // CUT_UNITS,
            x * level.shape[0] // CUT_UNITS:(x + w) * level.shape[0] // CUT_UNITS]
        wanted = float((originals[0][area(levels[0])] > ALPHA_CUTOFF).mean())
        for level, alpha in zip(levels[1:], originals[1:]):
            if level.shape[0] < CUT_UNITS * 4:
                break
            values = alpha[area(level)]
            threshold = max(float(np.quantile(values, 1.0 - wanted)), 0.02) \
                if wanted < 0.995 else ALPHA_CUTOFF
            level[area(level) + (3,)] = np.clip(
                values * ALPHA_CUTOFF / threshold, 0.0, 1.0)


def rgba8(level: np.ndarray, kind: str) -> np.ndarray:
    if kind in ("albedo", "cutout"):
        level = np.dstack([srgb_from_linear(level[..., :3]), level[..., 3:]])
    elif kind == "normal":
        level = level * 0.5 + 0.5
    values = np.rint(np.clip(level, 0.0, 1.0) * 255.0).astype(np.uint8)
    if values.shape[2] == 3:
        alpha = np.full(values.shape[:2] + (1,), 255, dtype=np.uint8)
        values = np.concatenate([values, alpha], axis=2)
    return np.ascontiguousarray(values)


def dds_file(levels: list) -> bytes:
    """An uncompressed RGBA8 .dds holding the whole chain, rows top first:
    the form in which basisu takes a chain rather than building its own."""
    height, width = levels[0].shape[:2]
    header = struct.pack("<7I", 124, DDS_FLAGS, height, width, width * 4, 0,
                         len(levels)) + bytes(44)
    pixel_format = struct.pack("<2I4s5I", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    caps = struct.pack("<4I", DDS_CAPS, 0, 0, 0) + bytes(4)
    dx10 = struct.pack("<5I", DXGI_FORMAT_R8G8B8A8_UNORM, DDS_TEXTURE_2D, 0, 1, 0)
    texels = b"".join(level.tobytes() for level in levels)
    return b"DDS " + header + pixel_format + caps + dx10 + texels


@cache
def basisu_executable() -> str:
    path = os.environ.get(BASISU_ENVIRONMENT, "")
    if not path or not Path(path).is_file():
        raise RuntimeError(
            f"Conservatory.py encodes its textures with Basis Universal's basisu: "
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


def set_uastc_channels(ktx2: bytearray, channels: int) -> None:
    dfd = struct.unpack_from("<I", ktx2, KTX2_DFD_OFFSET)[0]
    if ktx2[dfd + DFD_COLOUR_MODEL] != KHR_DF_MODEL_UASTC:
        raise RuntimeError("basisu wrote no UASTC data format descriptor")
    at = dfd + DFD_FIRST_CHANNEL
    ktx2[at] = (ktx2[at] & 0xF0) | channels


def encode_ktx2(pixels: np.ndarray, kind: str) -> bytes:
    levels = [rgba8(level, kind) for level in mip_chain(pixels, kind)]

    with tempfile.TemporaryDirectory(prefix="conservatory-basisu-") as directory:
        source = Path(directory) / "source.dds"
        output = Path(directory) / "texture.ktx2"
        source.write_bytes(dds_file(levels))
        result = subprocess.run(
            [basisu_executable(), "-ktx2", "-output_file", str(output),
             *BASISU_ARGUMENTS[kind], str(source)],
            capture_output=True, text=True)
        if result.returncode != 0 or not output.is_file():
            raise RuntimeError(f"basisu failed ({result.returncode}):\n"
                               f"{result.stdout}\n{result.stderr}")
        ktx2 = bytearray(output.read_bytes())

    written = struct.unpack_from("<I", ktx2, KTX2_LEVEL_COUNT_OFFSET)[0]
    if written != len(levels):
        raise RuntimeError(f"basisu wrote {written} levels of {len(levels)}")

    if kind in UASTC_CHANNELS:
        set_uastc_channels(ktx2, UASTC_CHANNELS[kind])

    return bytes(ktx2)


# --- Materials --------------------------------------------------------------

# Material name -> the TextureSet whose height EACP_materials_height carries.
HEIGHT_MAPS = {}

# Material name -> (factor, linear colour, TextureSet) for
# KHR_materials_diffuse_transmission, which Blender has no equivalent of: the
# set's glow map tints it, or without a set the base colour map.
DIFFUSE_TRANSMISSION = {}

# Names of the materials whose alpha is cut off at ALPHA_CUTOFF.
MASKED = set()

# Material name -> (factor, film thickness in nanometres) for
# KHR_materials_iridescence, and -> strength along u for
# KHR_materials_anisotropy: the export hook writes both.
IRIDESCENCE = {}
ANISOTROPY = {}


def gltf_output_group() -> bpy.types.NodeTree:
    """The node group the glTF exporter reads its extra settings from."""
    name = "glTF Material Output"

    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]

    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.interface.new_socket("Thickness", socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


def make_material(name: str, colour=(0.8, 0.8, 0.8), roughness: float = 0.5,
                  metallic: float = 0.0, textures: TextureSet = None,
                  inputs=None, volume=None,
                  double_sided: bool = False,
                  masked: bool = False) -> bpy.types.Material:
    """volume: (thickness, attenuation colour, attenuation distance)."""
    material = bpy.data.materials.new(name)
    material.use_backface_culling = not double_sided
    if material.node_tree is None:
        material.use_nodes = True

    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic

    for key, value in (inputs or {}).items():
        socket = shader.inputs[key]
        if isinstance(value, tuple) and len(socket.default_value) == 4:
            value = (*value, 1.0)
        socket.default_value = value

    group = None
    if textures is not None or volume is not None:
        group = nodes.new("ShaderNodeGroup")
        group.node_tree = gltf_output_group()

    def image_colour(image):
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        return node.outputs["Color"]

    if textures is not None:
        base = image_colour(textures.albedo)
        links.new(base, shader.inputs["Base Color"])
        if masked:
            cutoff = nodes.new("ShaderNodeMath")
            cutoff.operation = "GREATER_THAN"
            cutoff.inputs[1].default_value = ALPHA_CUTOFF
            links.new(base.node.outputs["Alpha"], cutoff.inputs[0])
            links.new(cutoff.outputs[0], shader.inputs["Alpha"])
            MASKED.add(name)
        channels = nodes.new("ShaderNodeSeparateColor")
        links.new(image_colour(textures.orm), channels.inputs["Color"])
        links.new(channels.outputs["Red"], group.inputs["Occlusion"])
        links.new(channels.outputs["Green"], shader.inputs["Roughness"])
        links.new(channels.outputs["Blue"], shader.inputs["Metallic"])
        normal_map = nodes.new("ShaderNodeNormalMap")
        links.new(image_colour(textures.normal), normal_map.inputs["Color"])
        links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
        if textures.height is not None:
            HEIGHT_MAPS[name] = textures

    if volume is not None:
        thickness, attenuation_colour, attenuation_distance = volume
        absorption = nodes.new("ShaderNodeVolumeAbsorption")
        absorption.inputs["Color"].default_value = (*attenuation_colour, 1.0)
        absorption.inputs["Density"].default_value = 1.0 / attenuation_distance
        links.new(absorption.outputs[0],
                  nodes.get("Material Output").inputs["Volume"])
        group.inputs["Thickness"].default_value = thickness

    return material


# Slots of an iron mesh: sections and flat bars take strips of the trim sheet,
# turned and modelled pieces the cast texture, ornament the gilding.
TRIM, CAST, GILT = 0, 1, 2


class Materials:
    def __init__(self, sets: dict):
        self.trim = make_material("PaintedIron", textures=sets["IronTrim"])
        self.cast = make_material("CastIron", textures=sets["IronCast"])
        self.gilt = make_material("AgedGilding", (0.74, 0.50, 0.21), 0.36, 1.0)
        self.iron = [self.trim, self.cast, self.gilt]
        self.floor = make_material("EncausticTile", textures=sets["Floor"])
        self.stone = make_material("Limestone", textures=sets["Limestone"])
        self.brick = make_material("PlanterBrick", textures=sets["Brick"])
        self.mosaic = make_material("PoolMosaic", textures=sets["PoolMosaic"])
        self.soil = make_material("Soil", textures=sets["Soil"])
        self.glass = make_material(
            "GreenhouseGlass", textures=sets["OldGlass"], double_sided=True,
            inputs={"Transmission Weight": 1.0, "IOR": 1.5, "Thin Wall": True,
                    "Specular IOR Level": 0.12})
        self.pit = make_material("DrainPit", (0.008, 0.008, 0.008), 0.95)
        self.water = make_material(
            "Water", (1.0, 1.0, 1.0), 0.03,
            inputs={"Transmission Weight": 1.0, "IOR": 1.33},
            volume=(0.14, (0.22, 0.62, 0.60), 0.25))
        self.bowl_water = make_material(
            "FountainWater", (1.0, 1.0, 1.0), 0.02,
            inputs={"Transmission Weight": 1.0, "IOR": 1.33},
            volume=(0.03, (0.75, 0.93, 0.92), 0.5))
        self.lantern_glass = make_material(
            "LanternGlass", (1.0, 0.80, 0.52), 0.28, double_sided=True,
            inputs={"Transmission Weight": 1.0, "IOR": 1.5, "Thin Wall": True,
                    "Emission Color": WARM, "Emission Strength": 1.6})
        self.mantle = make_material(
            "LanternMantle", (0.0, 0.0, 0.0), 0.5,
            inputs={"Emission Color": (1.0, 0.66, 0.34),
                    "Emission Strength": 45.0})
        self.glow_glass = make_material(
            "DoorwayGlass", (0.30, 0.24, 0.16), 0.35,
            inputs={"Emission Color": (1.0, 0.62, 0.30),
                    "Emission Strength": 5.0})
        self.leaf_waxy = make_material(
            "LeafWaxy", textures=sets["LeafWaxy"], double_sided=True,
            inputs={"Coat Weight": 0.30, "Coat Roughness": 0.22})
        self.leaf_soft = make_material(
            "LeafSoft", textures=sets["LeafSoft"], double_sided=True)
        self.petals = make_material(
            "Petals", textures=sets["Petals"], double_sided=True)
        self.leaf_cut = make_material(
            "LeafCut", textures=sets["LeafCut"], double_sided=True, masked=True)
        self.leaf_cut_waxy = make_material(
            "LeafCutWaxy", textures=sets["LeafCut"], double_sided=True, masked=True,
            inputs={"Coat Weight": 0.40, "Coat Roughness": 0.18})
        self.petal_cut = make_material(
            "PetalCut", textures=sets["LeafCut"], double_sided=True, masked=True,
            inputs={"Sheen Weight": 0.10, "Sheen Roughness": 0.5,
                    "Sheen Tint": (1.0, 0.88, 0.85)})
        self.leaf_velvet = make_material(
            "LeafVelvet", textures=sets["LeafCut"], double_sided=True,
            inputs={"Sheen Weight": 0.22, "Sheen Roughness": 0.40,
                    "Sheen Tint": (0.55, 0.90, 0.45)})
        self.bract = make_material(
            "WaxyBract", textures=sets["Petals"], double_sided=True,
            inputs={"Coat Weight": 0.45, "Coat Roughness": 0.16})
        self.bark = make_material("Bark", textures=sets["Bark"])
        self.moss = make_material("Moss", textures=sets["Moss"])
        self.planting = [self.leaf_waxy, self.leaf_soft, self.petals, self.bark,
                         self.moss, self.cast, self.leaf_cut, self.leaf_cut_waxy,
                         self.petal_cut, self.leaf_velvet, self.bract]
        white, cut, petals = (1.0, 1.0, 1.0), sets["LeafCut"], sets["Petals"]
        DIFFUSE_TRANSMISSION.update({
            "LeafWaxy": (0.40, white, sets["LeafWaxy"]),
            "LeafSoft": (0.36, white, sets["LeafSoft"]),
            "LeafCut": (0.38, white, cut),
            "LeafCutWaxy": (0.36, white, cut),
            "LeafVelvet": (0.34, white, cut),
            "PetalCut": (0.45,(1.0, 0.95, 0.90), cut),
            "Petals": (0.50, (1.0, 0.92, 0.86), petals),
            "WaxyBract": (0.40, (1.0, 0.90, 0.82), petals)})
        self.gravel = make_material("Gravel", textures=sets["Gravel"])
        self.lawn = make_material("Lawn", textures=sets["Lawn"])
        self.clipped_box = make_material("ClippedBox", textures=sets["ClippedBox"],
                                         double_sided=True)
        self.garden = [self.clipped_box, self.bark]
        self.make_props(sets)

    def make_props(self, sets: dict) -> None:
        """The slots WOOD to CARVED of a prop's mesh follow the iron's."""
        prints = sets["Prints"]
        clear_coat = {"Coat Weight": 1.0, "Coat Roughness": 0.04}
        thin_film = lambda thickness: {"Thin Film Thickness": thickness,
                                       "Thin Film IOR": 1.56}
        self.props = [
            *self.iron,
            make_material("AgedOak", textures=sets["Oak"],
                          inputs={"Anisotropic": 0.55}),
            make_material("AgedBrass", textures=sets["Brass"],
                          inputs={"Coat Weight": 0.35, "Coat Roughness": 0.12}),
            make_material("AgedCopper", textures=sets["Copper"]),
            make_material("Terracotta", textures=sets["Terracotta"]),
            make_material("PrintedPaper", textures=prints, double_sided=True),
            make_material("GlazedChina", textures=prints, inputs=clear_coat),
            make_material("BlownGlass", (0.96, 1.0, 0.98), 0.02,
                          inputs={"Transmission Weight": 1.0, "IOR": 1.5},
                          volume=(0.004, (0.70, 0.92, 0.84), 0.05)),
            make_material("BottleGlass", (0.62, 0.90, 0.70), 0.04,
                          inputs={"Transmission Weight": 1.0, "IOR": 1.5},
                          volume=(0.012, (0.10, 0.48, 0.24), 0.02)),
            self.soil, self.mantle,
            make_material("HoseRubber", (0.020, 0.060, 0.032), 0.42),
            make_material("CandleWax", (0.80, 0.70, 0.50), 0.38),
            self.stone]
        self.koi = make_material("KoiScale", textures=prints, double_sided=True,
                                 inputs=clear_coat | thin_film(420.0))
        self.wing = make_material("ButterflyWing", textures=prints, double_sided=True,
                                  inputs=thin_film(360.0))
        DIFFUSE_TRANSMISSION["ButterflyWing"] = (0.22, (1.0, 0.95, 0.90), None)
        IRIDESCENCE.update({"KoiScale": (0.55, 420.0), "ButterflyWing": (1.0, 360.0)})
        ANISOTROPY.update({"AgedOak": 0.55})


# --- Geometry ---------------------------------------------------------------

SHARP = math.radians(38.0)

# UVs lie on this grid, so that their floats end in zeros and pack small.
UV_GRID = 4096


def facing(position, direction) -> Matrix:
    """Local z turned to direction, at position."""
    rotation = Vector(direction).to_track_quat("Z", "Y").to_matrix().to_4x4()
    return Matrix.Translation(position) @ rotation


def turned(angle: float) -> Matrix:
    return Matrix.Rotation(angle, 4, "Z")


def moved(x: float, y: float, z: float = 0.0) -> Matrix:
    return Matrix.Translation((x, y, z))


class Builder:
    """A bmesh built vertex by vertex (so the export is the same every run).
    A quad in the TRIM slot takes a strip of the trim sheet along its longer
    side; other faces the UVs they are given, or a box projection tiling every
    `tile` metres. Edges sharper than SHARP shade hard."""

    def __init__(self, tile: float = 1.0, material: int = 0, trim: bool = False):
        self.bm = bmesh.new()
        self.uv_layer = self.bm.loops.layers.uv.new("UVMap")
        self.material = material
        self.tile = tile
        self.has_trim = trim

    def use(self, slot: int, tile: float = None):
        self.material = slot
        if tile is not None:
            self.tile = tile
        return self

    @property
    def trimmed(self) -> bool:
        return self.has_trim and self.material == TRIM

    def vert(self, co, matrix=None):
        position = Vector(co) if matrix is None else matrix @ Vector(co)
        return self.bm.verts.new(position)

    def face(self, verts, uvs=None):
        face = self.bm.faces.new(verts)
        face.material_index = self.material
        face.smooth = True
        face.normal_update()
        if uvs is None:
            strip = self.trimmed and len(verts) == 4
            uvs = self.trim_uvs(verts) if strip else self.box_uvs(face)
        for loop, uv in zip(face.loops, uvs):
            loop[self.uv_layer].uv = [round(c * UV_GRID) / UV_GRID for c in uv]
        return face

    def trim_uvs(self, verts):
        a, b, c, d = (v.co for v in verts)
        along, across = (b - a).length, (c - b).length
        low = RANDOM.randrange(TRIM_BANDS) / TRIM_BANDS
        high = low + 1.0 / TRIM_BANDS
        start = RANDOM.random()
        end = start + max(along, across) / TRIM_TILE
        if along >= across:
            return [(start, low), (end, low), (end, high), (start, high)]
        return [(start, high), (start, low), (end, low), (end, high)]

    def box_uvs(self, face):
        n = face.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        uvs = []
        for loop in face.loops:
            x, y, z = loop.vert.co
            if az >= ax and az >= ay:
                uv = (x if n.z >= 0 else -x, y)
            elif ax >= ay:
                uv = (y if n.x >= 0 else -y, z)
            else:
                uv = (-x if n.y >= 0 else x, z)
            uvs.append((uv[0] / self.tile, uv[1] / self.tile))
        return uvs

    def quad(self, a, b, c, d, matrix=None, uvs=None):
        return self.face([self.vert(p, matrix) for p in (a, b, c, d)], uvs)

    def box(self, centre, size, matrix=Matrix()):
        """Each face has corners of its own, for its own strip of trim."""
        half = Vector(size) * 0.5
        centre = Vector(centre)
        corner = [centre + Vector((sx * half.x, sy * half.y, sz * half.z))
                  for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]
        for indices in ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
                        (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
            self.quad(*(corner[i] for i in indices), matrix)

    def lathe(self, profile, segments: int, matrix=Matrix(), shape=None,
              cap_bottom: bool = False, cap_top: bool = False):
        """profile: (radius, z), outside surface from bottom to top, turned
        about z; shape(angle, index) scales a ring's radius round the turn."""
        mean = sum(p[0] for p in profile) / len(profile)
        repeats = max(1, round(TAU * mean / self.tile))
        rings, along = [], [0.0]
        for a, b in zip(profile, profile[1:]):
            along.append(along[-1] + math.dist(a, b))

        for index, (radius, z) in enumerate(profile):
            if radius < 1e-6:
                rings.append([self.vert((0.0, 0.0, z), matrix)])
                continue
            ring = []
            for s in range(segments):
                angle = TAU * s / segments
                r = radius * (shape(angle, index) if shape else 1.0)
                ring.append(self.vert((r * math.cos(angle), r * math.sin(angle), z),
                                      matrix))
            rings.append(ring)

        for k, (lower, upper) in enumerate(zip(rings, rings[1:])):
            v0, v1 = along[k] / self.tile, along[k + 1] / self.tile
            for s in range(segments):
                t = (s + 1) % segments
                u0, u1 = repeats * s / segments, repeats * (s + 1) / segments
                if len(lower) == 1 and len(upper) == 1:
                    continue
                if len(lower) == 1:
                    self.face((lower[0], upper[t], upper[s]),
                              [((u0 + u1) / 2, v0), (u1, v1), (u0, v1)])
                elif len(upper) == 1:
                    self.face((lower[s], lower[t], upper[0]),
                              [(u0, v0), (u1, v0), ((u0 + u1) / 2, v1)])
                else:
                    self.face((lower[s], lower[t], upper[t], upper[s]),
                              [(u0, v0), (u1, v0), (u1, v1), (u0, v1)])

        for wanted, ring in ((cap_bottom, rings[0][::-1]), (cap_top, rings[-1])):
            if wanted and len(ring) > 1:
                self.face([self.bm.verts.new(v.co) for v in ring])

    def sphere(self, centre, radius: float, segments: int = 12, rings: int = 6,
               stretch: float = 1.0, matrix=Matrix()):
        profile = [(radius * math.sin(math.pi * k / rings),
                    -radius * stretch * math.cos(math.pi * k / rings))
                   for k in range(rings + 1)]
        self.lathe(profile, segments, matrix @ Matrix.Translation(centre))

    def rivet(self, position, normal, radius: float = 0.011):
        self.lathe([(radius, 0.0), (radius * 0.74, radius * 0.58),
                    (0.0, radius * 0.85)], 7, facing(position, normal))

    def rod(self, start, end, radius: float, segments: int = 8, matrix=Matrix()):
        start, end = Vector(start), Vector(end)
        self.lathe([(radius, 0.0), (radius, (end - start).length)], segments,
                   matrix @ facing(start, end - start), cap_bottom=True,
                   cap_top=True)

    def sweep(self, points, section, normal, closed: bool = False,
              smooth: bool = False, matrix=Matrix(), taper=None):
        """section: a polygon (across, up), counter-clockwise seen from ahead;
        up follows normal, a vector or a function of the point's index, and
        across is up x ahead. smooth joins the section's faces."""
        points = [Vector(p) for p in points]
        count = len(points)
        sides = len(section)
        rings, along = [], [0.0]

        for i, point in enumerate(points):
            before = points[(i - 1) % count] if closed or i > 0 else point
            after = points[(i + 1) % count] if closed or i < count - 1 else point
            ahead = (after - before).normalized()
            up = Vector(normal(i) if callable(normal) else normal)
            up = (up - ahead * up.dot(ahead)).normalized()
            across = up.cross(ahead)
            size = taper(i / (count - 1)) if taper else 1.0
            rings.append([point + (across * a + up * b) * size for a, b in section])

        for i in range(count if closed else count - 1):
            along.append(along[-1] + (points[(i + 1) % count] - points[i]).length)

        lengths = [math.dist(section[k], section[(k + 1) % sides])
                   for k in range(sides)]
        around = [sum(lengths[:k]) for k in range(sides + 1)]
        start = RANDOM.random()
        shared = [[self.vert(p, matrix) for p in ring] for ring in rings] \
            if smooth else None

        for k in range(sides):
            m = (k + 1) % sides
            if self.trimmed and not smooth:
                low = RANDOM.randrange(TRIM_BANDS) / TRIM_BANDS
                v0, v1 = low, low + 1.0 / TRIM_BANDS
                scale = TRIM_TILE
            else:
                v0, v1 = around[k] / self.tile, around[k + 1] / self.tile
                scale = self.tile
            if smooth:
                left = [ring[k] for ring in shared]
                right = [ring[m] for ring in shared]
            else:
                left = [self.vert(ring[k], matrix) for ring in rings]
                right = [self.vert(ring[m], matrix) for ring in rings]
            for i in range(count if closed else count - 1):
                j = (i + 1) % count
                u0, u1 = start + along[i] / scale, start + along[i + 1] / scale
                self.face((left[i], right[i], right[j], left[j]),
                          [(u0, v0), (u0, v1), (u1, v1), (u1, v0)])

        if not closed:
            self.face([self.vert(p, matrix) for p in rings[0][::-1]])
            self.face([self.vert(p, matrix) for p in rings[-1]])

    def rectangle(self, profile, centre, hx: float, hy: float):
        """A moulding run round a rectangle with mitred corners. profile:
        (outwards from the rectangle, z), up the outside, in over the top and
        down the inside."""
        cx, cy = centre[0], centre[1]
        signs = ((1, -1), (1, 1), (-1, 1), (-1, -1))
        along = [0.0]
        for a, b in zip(profile, profile[1:]):
            along.append(along[-1] + math.dist(a, b))

        def corner(k, d, z):
            sx, sy = signs[k % 4]
            return Vector((cx + sx * (hx + d), cy + sy * (hy + d), z))

        for k in range(4):
            axis = 1 if k % 2 == 0 else 0
            rows = [(self.vert(corner(k, d, z)), self.vert(corner(k + 1, d, z)))
                    for d, z in profile]
            for i, (low, high) in enumerate(zip(rows, rows[1:])):
                corners = (low[0], low[1], high[1], high[0])
                heights = (along[i], along[i], along[i + 1], along[i + 1])
                sign = 1.0 if k < 2 else -1.0
                self.face(corners, [((v.co[axis] * sign + 0.37 * k) / self.tile,
                                     h / self.tile)
                                    for v, h in zip(corners, heights)])

    def finish(self, name: str) -> bpy.types.Mesh:
        """The exporter's tangents need triangles and quads only."""
        polygons = [face for face in self.bm.faces if len(face.verts) > 4]
        bmesh.ops.triangulate(self.bm, faces=polygons)
        for edge in self.bm.edges:
            if len(edge.link_faces) == 2 and edge.calc_face_angle(0.0) > SHARP:
                edge.smooth = False
        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.update()
        return mesh


def make_mesh(name: str, builder: Builder, materials) -> bpy.types.Mesh:
    mesh = builder.finish(name)
    for material in materials:
        mesh.materials.append(material)
    return mesh


def place(name: str, data, matrix=Matrix(), parent=None) -> bpy.types.Object:
    obj = bpy.data.objects.new(name, data)
    obj.matrix_local = matrix
    if parent is not None:
        obj.parent = parent
        obj.matrix_parent_inverse = Matrix()
    bpy.context.scene.collection.objects.link(obj)
    return obj


def place_all(name: str, data, matrices) -> None:
    for index, matrix in enumerate(matrices):
        place(f"{name}_{index + 1:02d}", data, matrix)


def iron_builder(slot: int = TRIM) -> Builder:
    return Builder(0.5, slot, trim=True)


# --- Sections and curves --------------------------------------------------------

# How many times the steps they are asked for scrollwork curves are drawn with.
CURVE_DETAIL = 1.7


def flat(width: float, height: float):
    x, y = width / 2, height / 2
    return [(-x, -y), (x, -y), (x, y), (-x, y)]


def round_section(radius: float, sides: int = 6):
    return [(radius * math.cos(TAU * k / sides), radius * math.sin(TAU * k / sides))
            for k in range(sides)]


def i_section(width: float, height: float, web: float, flange: float):
    w, h, t = width / 2, height / 2, web / 2
    f = h - flange
    return [(-w, -h), (w, -h), (w, -f), (t, -f), (t, f), (w, f), (w, h), (-w, h),
            (-w, f), (-t, f), (-t, -f), (-w, -f)]


def tee_section(width: float, height: float, web: float, flange: float):
    """The bar's table inside, its web standing up between two panes."""
    w, h, t = width / 2, height, web / 2
    return [(-w, 0.0), (w, 0.0), (w, flange), (t, flange), (t, h), (-t, h),
            (-t, flange), (-w, flange)]


def coping_section(width: float, height: float):
    w = width / 2
    return [(-w, 0.0), (w, 0.0), (w, height * 0.55), (w - 0.018, height * 0.84),
            (0.0, height), (-w + 0.018, height * 0.84), (-w, height * 0.55)]


def bezier(points, steps: int):
    """A quadratic or cubic Bezier's points."""
    steps = round(steps * CURVE_DETAIL)
    result = []
    for index in range(steps + 1):
        level = [Vector(p) for p in points]
        while len(level) > 1:
            level = [a.lerp(b, index / steps) for a, b in zip(level, level[1:])]
        result.append(level[0])
    return result


def scroll(centre, radius: float, start: float, turns: float, steps: int = 30,
           inner: float = 0.16):
    """A volute in the plane, from its outer end winding in; turns below zero
    wind clockwise."""
    points = []
    for index in range(steps + 1):
        t = index / steps
        r = radius * ((1.0 - t) ** 1.15 * (1.0 - inner) + inner)
        angle = start + TAU * turns * t
        points.append((centre[0] + r * math.cos(angle),
                       centre[1] + r * math.sin(angle)))
    return points


def arc(radius: float, start: float, end: float, steps: int):
    return [(radius * math.cos(start + (end - start) * k / steps),
             radius * math.sin(start + (end - start) * k / steps))
            for k in range(steps + 1)]


def upright(points, y: float = 0.0):
    """Points of the plane stood up in x and z."""
    return [Vector((p[0], y, p[1])) for p in points]


def densified(points, spacing: float = 0.012) -> np.ndarray:
    points = np.asarray([(p[0], p[1]) for p in points], dtype=float)
    pieces = []
    for a, b in zip(points, points[1:]):
        count = max(2, math.ceil(np.linalg.norm(b - a) / spacing) + 1)
        pieces.append(a + (b - a) * np.linspace(0.0, 1.0, count)[:, None])
    return np.concatenate(pieces)


class Filigree:
    """Wrought scrollwork in the local xz plane: flat bars on edge, scrolls
    ending in gilded buttons."""

    def __init__(self, builder: Builder, width: float = 0.024,
                 thickness: float = 0.008, matrix=Matrix()):
        self.b = builder
        self.section = flat(thickness, width)
        self.width = width
        self.matrix = matrix
        self.pieces = []

    def join(self, frame=(), reach: float = 0.35) -> None:
        """Forges every piece that touches nothing onto the nearest one that
        leads back to the first bar, with a short collared stay. frame: lines
        in the plane that other ironwork already draws."""
        dense = [densified(points) for points in [*frame, *self.pieces]]
        touching = 0.6 * self.width
        fixed = max(1, len(frame))
        held, loose = dense[:fixed], dense[fixed:]

        while loose:
            iron = np.concatenate(held)
            gaps = [np.linalg.norm(piece[:, None] - iron[None], axis=2)
                    for piece in loose]
            nearest = min(range(len(loose)), key=lambda k: gaps[k].min())
            gap = gaps[nearest]
            here, there = np.unravel_index(gap.argmin(), gap.shape)
            piece = loose.pop(nearest)
            if touching < gap.min() < reach:
                a, b = piece[here], iron[there]
                self.bar([tuple(a), tuple((a + b) / 2), tuple(b)])
                self.button(tuple(b), self.width * 0.42)
            held.append(piece)

    def bar(self, points, closed: bool = False, section=None):
        flat_points = [(p[0], p[1]) for p in points]
        self.pieces.append(flat_points + flat_points[:1] if closed else flat_points)
        self.b.use(TRIM)
        self.b.sweep(upright(points), section or self.section, (0, 1, 0), closed,
                     matrix=self.matrix)

    def volute(self, centre, radius, start, turns, steps: int = 26):
        points = scroll(centre, radius, start, turns, round(steps * CURVE_DETAIL))
        self.bar(points)
        self.button(points[-1], self.width * 0.62)
        return points[0]

    def button(self, at, radius: float):
        self.b.use(GILT)
        self.b.sphere((at[0], 0.0, at[1]), radius, 12, 6, matrix=self.matrix)

    def ring(self, centre, radius: float, steps: int = 20):
        steps = round(steps * CURVE_DETAIL)
        self.bar([(centre[0] + p[0], centre[1] + p[1])
                  for p in arc(radius, 0.0, TAU, steps)[:-1]], closed=True)

    def rosette(self, centre, radius: float, petals: int = 8):
        """Two-sided flower on both faces of the panel."""
        self.b.use(GILT)
        for side in (-1, 1):
            at = Vector((centre[0], side * self.width * 0.45, centre[1]))
            rosette(self.b, self.matrix @ facing(at, (0, side, 0)), radius, petals)


def rosette(builder: Builder, matrix, radius: float, petals: int = 8):
    """A flower facing local z."""
    profile = [(radius, 0.0), (radius * 0.92, radius * 0.16),
               (radius * 0.55, radius * 0.30), (radius * 0.30, radius * 0.16),
               (radius * 0.26, radius * 0.34), (0.0, radius * 0.46)]
    weights = (1.0, 1.0, 0.7, 0.0, 0.0, 0.0)

    def shape(angle, index):
        wave = 0.5 - 0.5 * abs(math.cos(angle * petals / 2.0)) ** 0.6
        return 1.0 - 0.52 * weights[index] * wave

    builder.lathe(profile, petals * 6, matrix, shape)


def acanthus_ring(builder: Builder, profile, count: int, low: float, height: float,
                  width: float, curl: float) -> None:
    """Leaves round a turned body from z = low, lying on its (radius, z)
    profile."""
    radii, heights = zip(*profile)
    radius = lambda z: float(np.interp(z, heights, radii))
    for k in range(count):
        acanthus(builder, turned(TAU * k / count) @ moved(radius(low), 0, low), height,
                 width, curl, lambda rise: radius(low + rise) - radius(low))


def acanthus(builder: Builder, matrix, height: float, width: float, curl: float,
             surface=lambda rise: 0.0):
    """A leaf standing on the local origin against a surface facing +x, its tip
    curling out; ribbed, lobed at the edges, closed at the back."""
    rows, columns = 9, 6
    grids = []
    for back in (0.0, 0.010):
        grid = []
        for i in range(rows + 1):
            t = i / rows
            bend = max(0.0, t - 0.55) / 0.45
            out = 0.012 + 0.10 * height * t + curl * bend ** 1.8
            rise = height * (t - 0.30 * bend ** 2.4)
            out += surface(rise)
            lobe = 0.80 + 0.20 * abs(math.sin(math.pi * t * 3.5))
            half = width * 0.5 * lobe * (1.0 - t ** 3.2) ** 0.6 + 0.004
            line = []
            for j in range(columns + 1):
                s = j / columns * 2.0 - 1.0
                ridge = 0.016 * (1.0 - abs(s)) + 0.007 * math.cos(s * math.pi * 3.0)
                line.append(builder.vert((out + ridge - back - 0.35 * width * s * s,
                                          s * half, rise), matrix))
            grid.append(line)
        grids.append(grid)

    for grid, flip in ((grids[0], False), (grids[1], True)):
        for i in range(rows):
            for j in range(columns):
                corners = (grid[i][j], grid[i][j + 1], grid[i + 1][j + 1],
                           grid[i + 1][j])
                uvs = [((c.co.y + c.co.x) / builder.tile, c.co.z / builder.tile)
                       for c in corners]
                if flip:
                    corners, uvs = corners[::-1], uvs[::-1]
                builder.face(corners, uvs)


# --- Shell: frames ----------------------------------------------------------------


def on_vault(angle: float, y: float = 0.0, radius: float = VAULT_RADIUS) -> Vector:
    return Vector((radius * math.cos(angle), y, SPRING + radius * math.sin(angle)))


def on_aisle(t: float, y: float = 0.0, lift: float = 0.0) -> Vector:
    """Up the aisle's quarter vault: 0 at the wall, 1 at the arcade."""
    angle = t * math.pi / 2
    width, height = WALL_X - COLUMN_X - 0.08, CAPITAL_TOP + 0.2 - WALL_TOP
    return Vector((COLUMN_X + 0.08 + (width + lift) * math.cos(angle), y,
                   WALL_TOP + (height + lift) * math.sin(angle)))


def aisle_up(t: float) -> Vector:
    ahead = on_aisle(t + 1e-3) - on_aisle(t - 1e-3)
    return Vector((ahead.z, 0.0, -ahead.x)).normalized()


def vault_up(angle: float) -> Vector:
    return Vector((math.cos(angle), 0.0, math.sin(angle)))


def half_rib_mesh(m: Materials) -> bpy.types.Mesh:
    """From the clerestory to the crown: a riveted I section with splice
    plates and a cast foot."""
    b = iron_builder()
    steps = 40
    angles = [math.pi / 2 * k / steps for k in range(steps + 1)]
    b.sweep([on_vault(a) for a in angles], i_section(0.11, 0.20, 0.018, 0.018),
            lambda i: vault_up(angles[i]))

    b.use(CAST)
    count = 46
    for k in range(count):
        angle = math.pi / 2 * (k + 0.5) / count
        up = vault_up(angle)
        for side in (-1, 1):
            for row in (-0.058, 0.058):
                b.rivet(on_vault(angle, side * 0.009) + up * row, (0, side, 0))
            b.rivet(on_vault(angle, side * 0.034) - up * 0.10, -up)

    b.use(TRIM)
    for splice in (0.32, 0.72, 1.12):
        run = [splice + (k - 2) * 0.012 for k in range(5)]
        for side in (-1, 1):
            b.sweep([on_vault(a, side * 0.014) for a in run], flat(0.012, 0.15),
                    lambda i: vault_up(run[i]))
        b.sweep([on_vault(a, 0.0, VAULT_RADIUS - 0.106) for a in run],
                flat(0.125, 0.012), lambda i: vault_up(run[i]))

    b.box((VAULT_RADIUS, 0.0, SPRING + 0.03), (0.30, 0.20, 0.06))
    b.box((VAULT_RADIUS, 0.0, SPRING + 0.09), (0.25, 0.15, 0.06))
    b.use(GILT)
    for angle in (0.32, 0.72, 1.12):
        rosette(b, facing(on_vault(angle, 0.0, VAULT_RADIUS - 0.112),
                          -vault_up(angle)), 0.045)
    return make_mesh("HalfRib", b, m.iron)


def aisle_rib_mesh(m: Materials) -> bpy.types.Mesh:
    b = iron_builder()
    steps = 20
    b.sweep([on_aisle(k / steps) for k in range(steps + 1)],
            i_section(0.08, 0.13, 0.014, 0.014), lambda i: aisle_up(i / steps))
    b.use(CAST)
    for k in range(18):
        t = (k + 0.5) / 18
        for side in (-1, 1):
            b.rivet(on_aisle(t, side * 0.007), (0, side, 0), 0.010)
            b.rivet(on_aisle(t, side * 0.025) - aisle_up(t) * 0.065, -aisle_up(t),
                    0.008)
    panel = Filigree(b, 0.022, 0.007, moved(WALL_X - 0.06, 0.0, WALL_TOP))
    panel.bar(bezier([(-0.03, -0.80), (-0.12, 0.05), (-0.55, 0.97)], 18))
    panel.volute((-0.112, -0.02), 0.058, math.pi, -1.5)
    panel.volute((-0.135, 0.145), 0.080, 0.2, 1.6)
    panel.volute((-0.200, 0.365), 0.098, math.pi * 0.9, -1.7)
    panel.volute((-0.305, 0.600), 0.078, 0.3, 1.6)
    panel.join()

    b.use(TRIM)
    post = WALL_X - 0.02
    b.box((post, 0.0, (PLINTH_HEIGHT + WALL_TOP) / 2),
          (0.12, 0.10, WALL_TOP - PLINTH_HEIGHT))
    b.box((post - 0.065, 0.0, (PLINTH_HEIGHT + WALL_TOP) / 2),
          (0.02, 0.05, WALL_TOP - PLINTH_HEIGHT - 0.3))
    for z, grow in ((PLINTH_HEIGHT + 0.05, 0.05), (PLINTH_HEIGHT + 0.12, 0.025),
                    (WALL_TOP - 0.10, 0.03), (WALL_TOP - 0.03, 0.06)):
        b.box((post, 0.0, z), (0.12 + grow, 0.10 + grow, 0.06))
    return make_mesh("AisleRib", b, m.iron)


def column_mesh(m: Materials) -> bpy.types.Mesh:
    """Pedestal, moulded base, fluted shaft, leafy capital with corner volutes;
    the clerestory's pilaster stands on it."""
    b = iron_builder(CAST)
    b.lathe([(0.265, 0.0), (0.265, 0.07), (0.235, 0.10), (0.215, 0.13),
             (0.215, 0.40), (0.235, 0.43), (0.255, 0.45), (0.255, 0.49)], 8,
            turned(math.pi / 8), cap_top=True)
    for k in range(8):
        angle = TAU * k / 8
        rosette(b.use(GILT), facing((0.200 * math.cos(angle), 0.200 * math.sin(angle),
                                     0.265), (math.cos(angle), math.sin(angle), 0)),
                0.05)
    b.use(CAST)
    b.lathe([(0.205, 0.49), (0.222, 0.51), (0.226, 0.535), (0.215, 0.565),
             (0.185, 0.58), (0.170, 0.60), (0.168, 0.62), (0.182, 0.635),
             (0.186, 0.655), (0.175, 0.68), (0.150, 0.69)], 32)

    flutes = 16

    def fluted(angle, index):
        if index in (0, 5):
            return 1.0
        return 1.0 - 0.13 * abs(math.sin(angle * flutes / 2))

    shaft = [(0.138, 0.69), (0.137, 0.74), (0.133, 1.6), (0.124, 2.7),
             (0.116, 3.66), (0.116, 3.70)]
    b.lathe(shaft, flutes * 6, shape=fluted)
    for z in (1.22, 1.38):
        b.lathe([(0.128, z - 0.022), (0.150, z - 0.014), (0.156, z),
                 (0.150, z + 0.014), (0.128, z + 0.022)], 28)
    b.lathe([(0.128, 1.24), (0.144, 1.25), (0.144, 1.35), (0.128, 1.36)], 28)
    for k in range(10):
        angle = TAU * k / 10
        out = Vector((math.cos(angle), math.sin(angle), 0.0))
        rosette(b.use(GILT), facing(out * 0.143 + Vector((0, 0, 1.30)), out), 0.030, 6)

    b.use(GILT)
    b.lathe([(0.112, 3.70), (0.134, 3.71), (0.140, 3.73), (0.134, 3.75),
             (0.112, 3.76)], 28)
    b.use(CAST)
    b.lathe([(0.113, 3.75), (0.118, 3.90), (0.135, 4.02), (0.172, 4.12),
             (0.205, 4.15)], 28)
    for k in range(8):
        acanthus(b, turned(TAU * k / 8) @ moved(0.108, 0, 3.76), 0.21, 0.105, 0.055)
    for k in range(8):
        acanthus(b, turned(TAU * (k + 0.5) / 8) @ moved(0.108, 0, 3.77), 0.34, 0.11,
                 0.075)
    for k in range(4):
        corner = Filigree(b, 0.036, 0.011, turned(TAU * (k + 0.5) / 4))
        corner.volute((0.228, 4.095), 0.055, math.pi * 0.55, -1.7, 22)

    b.use(TRIM)
    b.box((0, 0, 4.170), (0.37, 0.37, 0.04))
    b.box((0, 0, 4.205), (0.41, 0.41, 0.03))
    b.box((0, 0, (4.22 + CAPITAL_TOP) / 2), (0.30, 0.30, CAPITAL_TOP - 4.22))
    b.box((0, 0, (CAPITAL_TOP + SPRING) / 2), (0.17, 0.20, SPRING - CAPITAL_TOP))
    for side in (-1, 1):
        b.box((side * 0.092, 0, (GIRDER_TOP + SPRING) / 2), (0.016, 0.10, 0.34))
        rosette(b.use(GILT), facing((side * 0.100, 0, 4.96), (side, 0, 0)), 0.045)
        rosette(b, facing((side * 0.088, 0, 4.53), (side, 0, 0)), 0.07)
        b.use(TRIM)
    return make_mesh("Column", b, m.iron)


BRACKET_REACH = 1.0


def bracket_mesh(m: Materials) -> bpy.types.Mesh:
    """A spandrel of scrollwork reaching +x from a column's axis, its top at
    z = 0."""
    b = iron_builder()
    panel = Filigree(b, 0.030, 0.009)
    heavy = flat(0.014, 0.05)
    panel.bar(bezier([(0.135, -1.24), (0.40, -0.38), (BRACKET_REACH, -0.035)], 22),
              section=heavy)
    panel.bar([(0.128, -1.28), (0.128, -0.95), (0.128, -0.62)], section=heavy)
    panel.bar([(0.20, -0.012), (0.6, -0.012), (BRACKET_REACH + 0.03, -0.012)],
              section=heavy)
    panel.volute((0.405, -0.205), 0.150, math.radians(-140), 1.9, 34)
    panel.volute((0.405, -0.205), 0.095, math.radians(40), 1.4, 22)
    panel.volute((0.670, -0.105), 0.075, math.radians(200), -1.6)
    panel.volute((0.815, -0.066), 0.040, math.radians(200), 1.4, 18)
    panel.volute((0.215, -0.605), 0.068, math.radians(-90), 1.6)
    panel.volute((0.182, -0.80), 0.045, math.radians(90), -1.5, 20)
    panel.volute((0.163, -0.945), 0.028, math.radians(-90), 1.3, 14)
    panel.bar(bezier([(0.300, -0.315), (0.20, -0.40), (0.255, -0.555)], 10))
    panel.join()
    panel.rosette((0.405, -0.205), 0.042)
    b.use(GILT)
    b.sphere((BRACKET_REACH + 0.03, 0, -0.030), 0.026, 10, 6)
    b.lathe([(0.0, -1.375), (0.020, -1.355), (0.026, -1.335), (0.014, -1.31),
             (0.022, -1.29), (0.022, -1.27), (0.0, -1.265)], 10, moved(0.128, 0))
    return make_mesh("SpandrelBracket", b, m.iron)


def stretched_bracket(reach: float, width: float, drop: float) -> Matrix:
    """The bracket scaled, its strap kept against the column's shaft."""
    strap = 0.130
    return moved(strap * (1.0 - reach), 0) @ Matrix.Diagonal((reach, width, drop, 1))


def arcade_bay_mesh(m: Materials) -> bpy.types.Mesh:
    """One bay between columns, on the plane x = 0: a lattice girder, the
    clerestory's tracery and the gutter beam the ribs stand on."""
    b = iron_builder()
    half = BAY / 2 - 0.08
    ends = lambda z, x=0.0: [(x, -half, z), (x, 0, z), (x, half, z)]
    middle = (CAPITAL_TOP + GIRDER_TOP) / 2
    for z, lean in ((CAPITAL_TOP + 0.02, 1), (GIRDER_TOP - 0.02, -1)):
        b.sweep(ends(z), flat(0.15, 0.022), (0, 0, 1))
        for side in (-1, 1):
            b.sweep(ends(z + lean * 0.036, side * 0.022), flat(0.010, 0.05),
                    (0, 0, 1))
    lattice = Filigree(b, 0.016, 0.022, turned(math.pi / 2))
    count = 8
    pitch = 2 * half / count
    low, high = CAPITAL_TOP + 0.03, GIRDER_TOP - 0.03
    for k in range(count):
        left = -half + k * pitch
        lattice.bar([(left, low), (left + pitch, high)])
        lattice.bar([(left, high), (left + pitch, low)])
        lattice.rosette((left + pitch / 2, middle), 0.034, 6)
        b.use(CAST)
        for side in (-1, 1):
            for z in (CAPITAL_TOP + 0.056, GIRDER_TOP - 0.056):
                b.rivet((side * 0.027, left + pitch / 2, z), (side, 0, 0), 0.009)

    tracery = Filigree(b, 0.030, 0.012, turned(math.pi / 2))
    window_low, window_high = GIRDER_TOP + 0.02, SPRING - 0.10
    tall = window_high - window_low
    lights = 5
    wide = 2 * half / lights
    for k in range(lights + 1):
        tracery.bar([(-half + k * wide, window_low), (-half + k * wide, window_high)])
    for k in range(lights):
        x = -half + (k + 0.5) * wide
        z = window_low + tall / 2
        tracery.ring((x, z), tall * 0.44, 22)
        for quarter in range(4):
            angle = math.pi / 4 + quarter * math.pi / 2
            centre = (x + 0.075 * math.cos(angle), z + 0.075 * math.sin(angle))
            tracery.ring(centre, 0.062, 12)
        tracery.rosette((x, z), 0.030, 6)

    b.use(TRIM)
    b.sweep(ends(SPRING - 0.05), i_section(0.20, 0.11, 0.05, 0.025), (0, 0, 1))
    b.use(GILT)
    dentils = 24
    for k in range(dentils):
        y = -half + (k + 0.5) * 2 * half / dentils
        b.sphere((-0.085, y, SPRING - 0.118), 0.014, 6, 4)
    return make_mesh("ArcadeBay", b, m.iron)


def vault_bay_mesh(m: Materials) -> bpy.types.Mesh:
    """The +x half of a bay of the vault: three glazing bars and the purlins,
    every third one a riveted angle on cleats."""
    b = iron_builder()
    steps = 26
    span = CURB_ANGLE - FIRST_PANE_ANGLE
    angles = [FIRST_PANE_ANGLE + span * k / steps for k in range(steps + 1)]
    inner = VAULT_RADIUS + 0.030
    for y in (-0.5, 0.0, 0.5):
        b.sweep([on_vault(a, y, inner) for a in angles],
                tee_section(0.034, 0.045, 0.008, 0.008), lambda i: vault_up(angles[i]))
    half = BAY / 2 - 0.012
    for row in range(VAULT_ROWS):
        angle = FIRST_PANE_ANGLE + span * row / VAULT_ROWS
        up = vault_up(angle)
        if row % 3 == 0 and row > 0:
            run = [on_vault(angle, y, VAULT_RADIUS - 0.025) for y in (-half, 0, half)]
            b.sweep(run, i_section(0.055, 0.10, 0.010, 0.012), up)
            b.use(CAST)
            for y in (-0.93, -0.88, 0.88, 0.93, -0.5, 0.0, 0.5):
                for side in (-1, 1):
                    ahead = Vector((-up.z, 0, up.x)) * side
                    b.rivet(on_vault(angle, y, VAULT_RADIUS - 0.025) + ahead * 0.005,
                            ahead, 0.010)
            b.use(TRIM)
        else:
            run = [on_vault(angle, y, inner) for y in (-half, 0, half)]
            b.sweep(run, tee_section(0.026, 0.040, 0.007, 0.007), up)
    return make_mesh("VaultBay", b, m.iron)


def aisle_bay_mesh(m: Materials) -> bpy.types.Mesh:
    """The aisle's roof and wall for one bay: glazing bars, purlins, the wall
    plate and two arched windows with tracery."""
    b = iron_builder()
    steps = 14
    half = BAY / 2 - 0.012
    for y in (-0.5, 0.0, 0.5):
        b.sweep([on_aisle(k / steps, y, 0.02) for k in range(steps + 1)],
                tee_section(0.03, 0.04, 0.008, 0.008), lambda i: aisle_up(i / steps))
    for t in (0.2, 0.4, 0.6, 0.8):
        b.sweep([on_aisle(t, y, 0.02) for y in (-half, 0, half)],
                tee_section(0.026, 0.036, 0.007, 0.007), aisle_up(t))
    b.sweep([on_aisle(1.0, y, 0.03) + Vector((-0.02, 0, 0)) for y in (-half, 0, half)],
            flat(0.07, 0.11), (0, 0, 1))
    b.sweep([(WALL_X, y, WALL_TOP) for y in (-half, 0, half)],
            i_section(0.16, 0.10, 0.03, 0.02), (0, 0, 1))
    b.box((WALL_X, 0, PLINTH_HEIGHT + 0.02), (0.08, 2 * half, 0.04))

    inner = 0.95
    window = Filigree(b, 0.045, 0.030, moved(WALL_X, 0) @ turned(math.pi / 2))
    slim = Filigree(b, 0.030, 0.014, moved(WALL_X, 0) @ turned(math.pi / 2))
    top = WALL_TOP - 0.06
    arch_base = top - inner / 2
    window.bar([(0, PLINTH_HEIGHT + 0.04), (0, arch_base)])
    for centre in (-inner / 2, inner / 2):
        radius = inner / 2 - 0.01
        window.bar([(centre + p[0], arch_base + p[1])
                    for p in arc(radius, 0.0, math.pi, 18)])
        slim.bar([(centre, PLINTH_HEIGHT + 0.04), (centre, arch_base + radius)])
        for z in (1.25, 1.80, 2.32, arch_base):
            slim.bar([(centre - radius, z), (centre + radius, z)])
        slim.ring((centre, arch_base + 0.20), 0.13, 18)
        slim.rosette((centre, arch_base + 0.20), 0.035, 6)
    slim.bar([(0.0, arch_base), (0.0, top - 0.12), (0.0, WALL_TOP - 0.04)])
    for side, start in ((-1, 0.0), (1, math.pi)):
        slim.volute((side * 0.062, top - 0.100), 0.058, start, side * 1.4, 18)
        slim.volute((side * 0.040, top - 0.205), 0.036, start, -side * 1.3, 14)
    slim.join(window.pieces)
    return make_mesh("AisleBay", b, m.iron)


def tie_mesh(m: Materials) -> bpy.types.Mesh:
    """Half a tie across the nave with its turnbuckle and clevis; the hanger
    from the crown is a mesh of its own."""
    b = iron_builder(CAST)
    z = SPRING + 0.16
    b.rod((0.10, 0, z), (1.52, 0, z), 0.012)
    b.rod((1.84, 0, z), (VAULT_RADIUS - 0.18, 0, z), 0.012)
    for x in (1.52, 1.84):
        b.lathe([(0.012, -0.045), (0.026, -0.04), (0.026, 0.04), (0.012, 0.045)], 6,
                facing((x, 0, z), (1, 0, 0)))
    b.use(TRIM)
    for side in (-1, 1):
        b.sweep([(x, side * o, z) for x, o in
                 ((1.50, 0.018), (1.56, 0.034), (1.68, 0.036), (1.80, 0.034),
                  (1.86, 0.018))], flat(0.012, 0.028), (0, 0, 1))
        b.box((VAULT_RADIUS - 0.16, side * 0.020, z), (0.20, 0.010, 0.05))
    b.use(CAST)
    b.rod((VAULT_RADIUS - 0.20, -0.04, z), (VAULT_RADIUS - 0.20, 0.04, z), 0.012)
    return make_mesh("TieRod", b, m.iron)


def tie_hanger_mesh(m: Materials) -> bpy.types.Mesh:
    b = iron_builder(CAST)
    z = SPRING + 0.16
    ring = [(0.105 * math.cos(TAU * k / 28), 0, z + 0.105 * math.sin(TAU * k / 28))
            for k in range(28)]
    b.sweep(ring, round_section(0.015, 8), (0, 1, 0), closed=True, smooth=True)
    b.rod((0, 0, z + 0.105), (0, 0, SPRING + VAULT_RADIUS - 0.10), 0.010)
    for height in (z + 0.16, z + 1.8, SPRING + VAULT_RADIUS - 0.14):
        b.use(GILT)
        b.lathe([(0.010, -0.035), (0.026, -0.015), (0.030, 0.0), (0.026, 0.015),
                 (0.010, 0.035)], 12, moved(0, 0, height))
    for side in (-1, 1):
        rosette(b, facing((0, side * 0.006, z), (0, side, 0)), 0.075, 8)
    b.lathe([(0.0, z - 0.25), (0.012, z - 0.235), (0.020, z - 0.20),
             (0.028, z - 0.17), (0.012, z - 0.135), (0.018, z - 0.12),
             (0.0, z - 0.105)], 12)
    return make_mesh("TieHanger", b, m.iron)


# --- Shell: ridge, apse and ends --------------------------------------------------


def ridge_bay_mesh(m: Materials) -> bpy.types.Mesh:
    """The +x half of a bay of the ridge lantern: curb, posts, louvres and the
    bars of its little roof."""
    b = iron_builder()
    half = BAY / 2
    curb = SPRING + VAULT_RADIUS * math.sin(CURB_ANGLE)
    run = lambda x, z: [(x, -half, z), (x, 0, z), (x, half, z)]
    b.sweep(run(CURB_X, curb + 0.02), flat(0.10, 0.16), (0, 0, 1))
    b.sweep(run(CURB_X, LANTERN_TOP - 0.03), flat(0.08, 0.07), (0, 0, 1))
    b.sweep(run(CURB_X + 0.10, LANTERN_TOP), flat(0.10, 0.03), (0, 0, 1))
    b.sweep(run(0.02, RIDGE_TOP), flat(0.04, 0.10), (0, 0, 1))
    slope = Vector((RIDGE_TOP - LANTERN_TOP, 0, CURB_X)).normalized()
    for k in range(4):
        y = -half + (k + 0.5) * BAY / 4
        b.box((CURB_X, y - BAY / 8, (curb + LANTERN_TOP) / 2),
              (0.05, 0.04, LANTERN_TOP - curb - 0.1))
        b.sweep([(CURB_X, y - BAY / 8, LANTERN_TOP + 0.01), (0.03, y - BAY / 8,
                                                             RIDGE_TOP - 0.01)],
                tee_section(0.03, 0.035, 0.008, 0.008), slope)
        for slat in range(3):
            z = curb + 0.16 + slat * 0.10
            tilt = moved(CURB_X, y, z) @ Matrix.Rotation(math.radians(38), 4, "Y")
            b.box((0, 0, 0), (0.10, BAY / 4 - 0.05, 0.006), tilt)
    return make_mesh("RidgeBay", b, m.iron)


def cresting_mesh(m: Materials) -> bpy.types.Mesh:
    """Half a metre of ridge cresting along x: scrolls and an anthemion."""
    b = iron_builder()
    panel = Filigree(b, 0.020, 0.010)
    panel.bar([(-0.25, 0.0), (0.25, 0.0)])
    for side in (-1, 1):
        start = 0.0 if side > 0 else math.pi
        panel.volute((side * 0.115, 0.085), 0.078, start - side * math.pi / 2,
                     side * 1.6, 22)
        panel.bar(bezier([(0.0, 0.02), (side * 0.05, 0.16), (side * 0.105, 0.225)], 8))
        panel.button((side * 0.105, 0.225), 0.016)
    panel.bar([(0.0, 0.0), (0.0, 0.27)])
    panel.join()
    b.use(GILT)
    b.lathe([(0.0, 0.25), (0.018, 0.27), (0.026, 0.30), (0.012, 0.35),
             (0.0, 0.40)], 8)
    b.lathe([(0.0, 0.0), (0.016, 0.02), (0.010, 0.11), (0.0, 0.16)], 8,
            moved(-0.25, 0))
    return make_mesh("RidgeCresting", b, m.iron)


def finial_mesh(m: Materials) -> bpy.types.Mesh:
    b = iron_builder(GILT)
    b.lathe([(0.07, 0.0), (0.075, 0.03), (0.035, 0.06), (0.028, 0.14),
             (0.055, 0.17), (0.060, 0.20), (0.028, 0.23), (0.022, 0.32),
             (0.060, 0.38), (0.075, 0.44), (0.055, 0.51), (0.020, 0.56),
             (0.012, 0.66), (0.022, 0.70), (0.010, 0.76), (0.0, 0.95)], 20)
    return make_mesh("Finial", b, m.iron)


def in_gore(angle: float, across: float, radius: float = VAULT_RADIUS) -> Vector:
    """On the flat-faced apse dome, in a frame whose x faces out through the
    gore's middle; across runs from -1 to 1 between its ribs."""
    level = radius * math.cos(angle)
    return Vector((level * math.cos(GORE_ANGLE / 2),
                   level * math.sin(GORE_ANGLE / 2) * across,
                   SPRING + radius * math.sin(angle)))


APSE_TOP_ANGLE = math.radians(84.0)


def gore_mesh(m: Materials) -> bpy.types.Mesh:
    b = iron_builder()
    steps = 26
    inner = VAULT_RADIUS + 0.030
    span = APSE_TOP_ANGLE - FIRST_PANE_ANGLE
    angles = [FIRST_PANE_ANGLE + span * k / steps for k in range(steps + 1)]
    b.sweep([in_gore(a, 0.0, inner) for a in angles],
            tee_section(0.034, 0.045, 0.008, 0.008), lambda i: vault_up(angles[i]))
    for row in range(1, VAULT_ROWS + 1):
        angle = FIRST_PANE_ANGLE + span * row / VAULT_ROWS
        heavy = row % 3 == 0
        radius = VAULT_RADIUS - 0.025 if heavy else inner
        section = (i_section(0.05, 0.09, 0.010, 0.012) if heavy
                   else tee_section(0.026, 0.040, 0.007, 0.007))
        b.sweep([in_gore(angle, t, radius) for t in (-0.99, 0.0, 0.99)], section,
                vault_up(angle))
    return make_mesh("ApseGore", b, m.iron)


def apse_window_mesh(m: Materials) -> bpy.types.Mesh:
    """From the plinth to the girder, on the plane x = 0: three tall lights
    under one arch, a wheel in its head."""
    b = iron_builder()
    window = Filigree(b, 0.055, 0.034, turned(math.pi / 2))
    slim = Filigree(b, 0.032, 0.015, turned(math.pi / 2))
    half = GORE_HALF_CHORD - 0.10
    base, spring = PLINTH_HEIGHT + 0.03, CAPITAL_TOP - half - 0.02
    window.bar([(-half, base), (-half, spring)]
               + [(-p[0], spring + p[1]) for p in arc(half, 0.0, math.pi, 28)]
               + [(half, base)])
    window.bar([(-half, base), (half, base)])
    window.bar([(-half, spring), (half, spring)])
    window.bar([(-half, 1.65), (half, 1.65)])
    for x in (-half / 3, half / 3):
        window.bar([(x, base), (x, spring)])
    for k in range(6):
        x = -half + (k + 0.5) * half / 3
        if k % 2 == 0:
            centre = x + half / 6
            slim.bar([(centre + p[0], spring - half / 3 + p[1])
                      for p in arc(half / 3 - 0.01, 0.0, math.pi, 12)])
    for z in (1.17, 2.15, 2.65):
        slim.bar([(-half, z), (half, z)])
    wheel = (0.0, spring + half * 0.48)
    slim.ring(wheel, half * 0.42, 28)
    slim.ring(wheel, half * 0.16, 16)
    for k in range(8):
        angle = TAU * k / 8
        ray = (math.cos(angle), math.sin(angle))
        slim.bar([(wheel[0] + ray[0] * half * r, wheel[1] + ray[1] * half * r)
                  for r in (0.16, 0.42)])
    slim.rosette(wheel, 0.07, 8)
    for side in (-1, 1):
        slim.volute((side * half * 0.68, spring + half * 0.22), half * 0.17,
                    math.pi / 2, side * 1.6, 24)
        slim.volute((side * (half - 0.05), CAPITAL_TOP - 0.20), 0.13,
                    math.pi / 2, side * 1.6, 24)
        slim.volute((side * (half + 0.01), CAPITAL_TOP - 0.42), 0.065,
                    math.pi / 2, -side * 1.5, 18)
    slim.join(window.pieces)
    return make_mesh("ApseWindow", b, m.iron)


def doorway_mesh(m: Materials) -> bpy.types.Mesh:
    """The glowing door, on the plane x = 0 facing -x: an iron arch, two
    glazed leaves with scrolls, a fanlight."""
    b = iron_builder()
    turn = turned(math.pi / 2)
    heavy = Filigree(b, 0.16, 0.07, turn)
    leaf = Filigree(b, 0.055, 0.075, turn)
    slim = Filigree(b, 0.035, 0.016, turn)
    half, spring = 0.82, 2.35
    heavy.bar([(-half, 0.0), (-half, spring)]
              + [(-p[0], spring + p[1]) for p in arc(half, 0.0, math.pi, 26)]
              + [(half, 0.0)])
    heavy.bar([(-half, spring), (half, spring)])
    outer = Filigree(b, 0.10, 0.03, turn)
    outer.bar([(-p[0], spring + p[1]) for p in arc(half + 0.09, 0.0, math.pi, 26)])
    for side in (-1, 1):
        outer.bar([(side * (half + 0.09), 0.0), (side * (half + 0.09), spring)])
        inner, edge = side * 0.045, side * 0.75
        for x in (inner, edge):
            leaf.bar([(x, 0.03), (x, spring - 0.04)])
        for z in (0.07, 0.75, 1.45, spring - 0.08):
            leaf.bar([(inner, z), (edge, z)])
        middle = side * 0.40
        slim.bar([(middle, 0.75), (middle, spring - 0.08)])
        slim.bar([(inner, 1.88), (edge, 1.88)])
        slim.volute((middle, 0.52), 0.13, math.pi / 2, 1.7, 26)
        slim.volute((middle, 0.28), 0.13, -math.pi / 2, 1.7, 26)
        slim.volute((middle - 0.2, 0.41), 0.07, 0.0, 1.5, 18)
        slim.volute((middle + 0.2, 0.41), 0.07, math.pi, 1.5, 18)
        b.use(GILT)
        b.sphere((-0.075, side * 0.09, 1.10), 0.034, 14, 8)
        b.rod((-0.03, side * 0.09, 1.10), (-0.075, side * 0.09, 1.10), 0.012)
    for k in range(1, 8):
        angle = math.pi * k / 8
        slim.bar([(r * math.cos(angle), spring + r * math.sin(angle))
                  for r in (0.26, half)])
    slim.bar([(p[0], spring + p[1]) for p in arc(0.26, 0.0, math.pi, 14)])
    slim.bar([(p[0], spring + p[1]) for p in arc(0.55, 0.0, math.pi, 20)])
    slim.rosette((0.0, spring + 0.10), 0.09, 10)
    slim.join(heavy.pieces + leaf.pieces)
    b.use(TRIM)
    for z in (CAPITAL_TOP - 0.45,):
        b.sweep([(0, -GORE_HALF_CHORD + 0.05, z), (0, GORE_HALF_CHORD - 0.05, z)],
                flat(0.06, 0.06), (0, 0, 1))
    for y in (-GORE_HALF_CHORD + 0.10, GORE_HALF_CHORD - 0.10):
        b.box((0, y, CAPITAL_TOP / 2), (0.06, 0.05, CAPITAL_TOP))
    return make_mesh("Doorway", b, m.iron)


def front_gable_mesh(m: Materials) -> bpy.types.Mesh:
    """The entrance end, on the plane y = NAVE_START: a glazed screen, double
    doors, and a fan of bars filling the vault above."""
    b = iron_builder()
    at = moved(0, NAVE_START)
    heavy = Filigree(b, 0.12, 0.08, at)
    bars = Filigree(b, 0.05, 0.03, at)
    slim = Filigree(b, 0.03, 0.014, at)
    half = VAULT_RADIUS - 0.10
    heavy.bar([(-half, SPRING), (half, SPRING)])
    heavy.bar([(-half, 2.75), (half, 2.75)])
    for side in (-1, 1):
        for x in (1.1, 2.2, 3.3):
            foot = 0.0 if x == 1.1 else PLINTH_HEIGHT
            bars.bar([(side * x, foot), (side * x, SPRING)])
        for x in (0.55, 1.65, 2.75, 3.85):
            slim.bar([(side * x, 2.75 if x < 1 else PLINTH_HEIGHT),
                      (side * x, SPRING)])
        for z in (1.4, 2.1, 3.55, 4.4):
            near = 1.1 if z < 2.75 else 0.0
            slim.bar([(side * near, z), (side * half, z)])
        for x in (0.05, 1.05):
            bars.bar([(side * x, 0.0), (side * x, 2.72)])
        for z in (0.06, 0.9, 1.8, 2.66):
            bars.bar([(side * 0.05, z), (side * 1.05, z)])
        slim.volute((side * 0.55, 0.66), 0.17, math.pi / 2, side * 1.7)
        slim.volute((side * 0.55, 0.30), 0.17, -math.pi / 2, side * 1.7)
    for k in range(1, 16):
        angle = math.pi * k / 16
        inner = 0.9 if k % 2 == 0 else 2.0
        bars.bar([(r * math.cos(angle), SPRING + r * math.sin(angle))
                  for r in (inner, half)])
    for radius in (0.9, 2.0, 3.2, half):
        bars.bar([(p[0], SPRING + p[1]) for p in arc(radius, 0, math.pi, 40)])
    for k in range(5):
        angle = math.pi * (k + 0.5) / 5
        slim.volute((0.56 * math.cos(angle), SPRING + 0.56 * math.sin(angle)), 0.15,
                    angle, 1.6 if k % 2 else -1.6, 24)
    slim.rosette((0.0, SPRING + 0.10), 0.16, 12)
    slim.join(heavy.pieces + bars.pieces)
    return make_mesh("FrontGable", b, m.iron)


def aisle_end_mesh(m: Materials) -> bpy.types.Mesh:
    """The bars closing an aisle's end, on the plane y = 0 and the +x side."""
    b = iron_builder()
    bars = Filigree(b, 0.045, 0.024)
    curve = [on_aisle(k / 14) for k in range(15)]
    columns = [curve[0].x - 0.04, 5.95, 5.44, 4.93, COLUMN_X + 0.10]
    tops = [np.interp(-x, [-p.x for p in curve], [p.z for p in curve])
            for x in columns]
    for x, top in zip(columns, tops):
        bars.bar([(x, PLINTH_HEIGHT), (x, float(top))])
    for z in (PLINTH_HEIGHT + 0.03, 1.5, 2.3, WALL_TOP):
        bars.bar([(columns[-1], z), (columns[0], z)])
    ring = Filigree(b, 0.03, 0.014)
    ring.ring((5.19, 3.50), 0.22, 22)
    ring.ring((5.19, 3.50), 0.10, 14)
    ring.rosette((5.19, 3.50), 0.05)
    ring.join(bars.pieces)
    return make_mesh("AisleEnd", b, m.iron)


def ridge_end_mesh(m: Materials) -> bpy.types.Mesh:
    b = iron_builder()
    bars = Filigree(b, 0.05, 0.035)
    curb = SPRING + VAULT_RADIUS * math.sin(CURB_ANGLE)
    bars.bar([(-CURB_X, LANTERN_TOP), (0.0, RIDGE_TOP), (CURB_X, LANTERN_TOP)])
    bars.bar([(-CURB_X, LANTERN_TOP), (CURB_X, LANTERN_TOP)])
    bars.bar([(-CURB_X, curb), (CURB_X, curb)])
    for x in (-CURB_X, -0.48, 0.0, 0.48, CURB_X):
        bars.bar([(x, curb), (x, LANTERN_TOP)])
    bars.rosette((0.0, LANTERN_TOP + 0.16), 0.10, 10)
    return make_mesh("RidgeEnd", b, m.iron)


# --- Shell: glass -----------------------------------------------------------------


def pane(b: Builder, a, c, d, e, matrix=Matrix()):
    """One pane, very slightly out of plane as hand-set glass is, showing one
    of the glass texture's cells."""
    corners = [Vector(p) for p in (a, c, d, e)]
    normal = (corners[1] - corners[0]).cross(corners[3] - corners[0])
    if normal.length < 1e-9:
        normal = (corners[2] - corners[1]).cross(corners[3] - corners[2])
    normal.normalize()
    lean, tip = (RANDOM.uniform(-0.0022, 0.0022) for _ in range(2))
    offsets = (-lean - tip, lean - tip, lean + tip, -lean + tip)
    corners = [p + normal * o for p, o in zip(corners, offsets)]
    column, row = RANDOM.randrange(GLASS_CELLS), RANDOM.randrange(GLASS_CELLS)
    low, high = (0.012, 0.988) if RANDOM.random() < 0.5 else (0.988, 0.012)
    uvs = [((column + u) / GLASS_CELLS, (row + v) / GLASS_CELLS)
           for u, v in ((low, 0.012), (high, 0.012), (high, 0.988), (low, 0.988))]
    b.quad(*corners, matrix, uvs)


def glass_grid(b: Builder, xs, zs, point, matrix=Matrix()):
    for x0, x1 in zip(xs, xs[1:]):
        for z0, z1 in zip(zs, zs[1:]):
            pane(b, point(x0, z0), point(x1, z0), point(x1, z1), point(x0, z1),
                 matrix)


def steps_between(low: float, high: float, count: int):
    return [low + (high - low) * k / count for k in range(count + 1)]


def glaze(name: str, m: Materials, build) -> None:
    builder = Builder()
    build(builder)
    place(name, make_mesh(name, builder, [m.glass]))


def build_glass(m: Materials) -> None:
    radius = VAULT_RADIUS + 0.058
    vault_rows = steps_between(FIRST_PANE_ANGLE, CURB_ANGLE, VAULT_ROWS)
    apse_rows = steps_between(FIRST_PANE_ANGLE, APSE_TOP_ANGLE, VAULT_ROWS)
    columns = [-0.94, -0.5, 0.0, 0.5, 0.94]
    clerestory = [GIRDER_TOP + 0.02, SPRING - 0.10]

    def bay_glass(matrix):
        def build(b):
            glass_grid(b, columns, vault_rows, lambda y, a: on_vault(a, y, radius),
                       matrix)
            glass_grid(b, columns, steps_between(0.02, 0.98, 5),
                       lambda y, t: on_aisle(t, y, 0.045), matrix)
            glass_grid(b, columns, [PLINTH_HEIGHT + 0.03, 1.25, 1.80, 2.32,
                                    WALL_TOP - 0.05],
                       lambda y, z: (WALL_X, y, z), matrix)
            glass_grid(b, steps_between(-0.92, 0.92, 5), clerestory,
                       lambda y, z: (COLUMN_X, y, z), matrix)
            glass_grid(b, steps_between(-1.0, 1.0, 4), [0.0, 1.0],
                       lambda y, t: (CURB_X * (1.0 - t) + 0.012, y, LANTERN_TOP + 0.035
                                     + (RIDGE_TOP - LANTERN_TOP) * t), matrix)
        return build

    for index, y in enumerate(BAY_CENTRES):
        for side, turn in (("R", 0.0), ("L", math.pi)):
            glaze(f"Glass_Bay{index + 1:02d}{side}", m,
                  bay_glass(moved(0, y) @ turned(turn)))

    def gore_glass(index):
        matrix = gore_frame(index)

        def build(b):
            glass_grid(b, [-0.97, 0.0, 0.97], apse_rows,
                       lambda t, a: in_gore(a, t, radius), matrix)
            glass_grid(b, steps_between(-0.9, 0.9, 5), clerestory,
                       lambda y, z: (GORE_X, y, z), matrix)
            half = GORE_HALF_CHORD - 0.05
            if index != DOOR_GORE:
                glass_grid(b, steps_between(-half, half, 3),
                           [PLINTH_HEIGHT + 0.03, 1.65, 2.65, 3.45, CAPITAL_TOP],
                           lambda y, z: (GORE_X, y, z), matrix)
            else:
                for low, high in ((-half, -0.92), (0.92, half)):
                    glass_grid(b, [low, high], [0.02, 1.3, 2.4, 3.3],
                               lambda y, z: (GORE_X, y, z), matrix)
                glass_grid(b, steps_between(-half, half, 3),
                           [3.3, CAPITAL_TOP - 0.45, CAPITAL_TOP],
                           lambda y, z: (GORE_X, y, z), matrix)
        return build

    for index in range(GORES):
        glaze(f"Glass_Apse{index + 1}", m, gore_glass(index))

    def front(b):
        y = NAVE_START
        flat_point = lambda x, z: (x, y, z)
        for side in (-1, 1):
            glass_grid(b, [side * x for x in (1.1, 1.65, 2.2, 2.75, 3.3, 3.85, 4.25)],
                       [PLINTH_HEIGHT, 1.4, 2.1, 2.75], flat_point)
            glass_grid(b, [side * x for x in (0.05, 0.55, 1.05)], [0.9, 1.8, 2.66],
                       flat_point)
        glass_grid(b, [-4.25] + steps_between(-3.85, 3.85, 14) + [4.25],
                   [2.75, 3.55, 4.4, SPRING], flat_point)
        glass_grid(b, steps_between(0.02, math.pi - 0.02, 16), [0.1, 0.9, 2.0, 3.2, 4.3],
                   lambda a, r: (r * math.cos(a), y, SPRING + r * math.sin(a)))

    glaze("Glass_Front", m, front)

    def ends(b):
        xs = [COLUMN_X + 0.10, 4.93, 5.44, 5.95, WALL_X - 0.05]
        curve = [on_aisle(k / 20) for k in range(21)]
        top = lambda x: float(np.interp(-x, [-p.x for p in curve],
                                        [p.z for p in curve]))
        for y in (NAVE_START, NAVE_END):
            for side in (-1, 1):
                glass_grid(b, xs, [PLINTH_HEIGHT, 1.5, 2.3, WALL_TOP],
                           lambda x, z: (side * x, y, z))
                glass_grid(b, xs, [0.0, 1.0],
                           lambda x, t: (side * x, y, WALL_TOP
                                         + (top(x) - WALL_TOP) * t + 0.004 * t))
        curb = SPRING + VAULT_RADIUS * math.sin(CURB_ANGLE)
        for y in (NAVE_START, NAVE_END):
            glass_grid(b, [-CURB_X, -0.48, 0.0, 0.48, CURB_X], [curb, LANTERN_TOP],
                       lambda x, z: (x, y, z))
            pane(b, (-CURB_X, y, LANTERN_TOP), (0, y, LANTERN_TOP),
                 (0, y, RIDGE_TOP), (-CURB_X / 2, y, (LANTERN_TOP + RIDGE_TOP) / 2))
            pane(b, (0, y, LANTERN_TOP), (CURB_X, y, LANTERN_TOP),
                 (CURB_X / 2, y, (LANTERN_TOP + RIDGE_TOP) / 2), (0, y, RIDGE_TOP))

    glaze("Glass_Ends", m, ends)


# --- Shell: walls, gallery and stair ------------------------------------------------


def gore_frame(index: int) -> Matrix:
    return moved(0, NAVE_END) @ turned(GORE_ANGLE * (index + 0.5))


def wall_run(bricks: Builder, stone: Builder, start, end, top: float,
             thickness: float) -> None:
    """A brick wall from start to end in plan with a stone coping."""
    start, end = Vector((*start, 0.0)), Vector((*end, 0.0))
    ahead = (end - start).normalized()
    side = Vector((-ahead.y, ahead.x, 0.0)) * thickness / 2
    up = Vector((0, 0, top))
    length = (end - start).length
    offset = RANDOM.randrange(6) / 6
    u0, u1, v1 = offset, offset + length / BRICK_TILE, top / BRICK_TILE
    face = [(u0, 0.0), (u1, 0.0), (u1, v1), (u0, v1)]
    bricks.quad(start - side, end - side, end - side + up, start - side + up,
                uvs=face)
    bricks.quad(end + side, start + side, start + side + up, end + side + up,
                uvs=face)
    w = thickness / BRICK_TILE
    for a, b in ((start + side, start - side), (end - side, end + side)):
        bricks.quad(a, b, b + up, a + up, uvs=[(0, 0), (w, 0), (w, v1), (0, v1)])
    pieces = max(1, round(length / 1.0))
    for k in range(pieces):
        a = start.lerp(end, k / pieces) + ahead * 0.002 + up
        b = start.lerp(end, (k + 1) / pieces) - ahead * 0.002 + up
        stone.sweep([a, b], coping_section(thickness + 0.10, 0.09), (0, 0, 1))
    if thickness > 0.2:
        for face_side in (-side, side):
            stone.sweep([start + face_side, end + face_side],
                        [(-0.03, 0.0), (0.03, 0.0), (0.03, 0.12), (0.012, 0.16),
                         (-0.012, 0.16), (-0.03, 0.12)], (0, 0, 1))


def build_plinths(m: Materials) -> None:
    bricks, stone = Builder(BRICK_TILE), Builder(1.2)
    top, thick = PLINTH_HEIGHT - 0.09, 0.30
    runs = [((WALL_X, NAVE_START - 0.15), (WALL_X, NAVE_END + 0.15)),
            ((-WALL_X, NAVE_END + 0.15), (-WALL_X, NAVE_START - 0.15))]
    for side in (-1, 1):
        runs.append(((side * 1.16, NAVE_START), (side * (WALL_X - 0.15), NAVE_START)))
        runs.append(((side * (COLUMN_X + 0.05), NAVE_END),
                     (side * (WALL_X - 0.15), NAVE_END)))
    for start, end in runs:
        wall_run(bricks, stone, start, end, top, thick)
    for index in range(GORES):
        if index != DOOR_GORE:
            frame = gore_frame(index)
            a = frame @ Vector((GORE_X, -GORE_HALF_CHORD, 0))
            b = frame @ Vector((GORE_X, GORE_HALF_CHORD, 0))
            wall_run(bricks, stone, a.xy, b.xy, top, 0.26)
    place("PlinthWalls", make_mesh("PlinthWalls", bricks, [m.brick]))
    place("PlinthCoping", make_mesh("PlinthCoping", stone, [m.stone]))


def balustrade_mesh(m: Materials) -> bpy.types.Mesh:
    """A metre of balustrade along x: moulded rail, twisted bars, a wheel of
    scrolls; a newel at its left end."""
    b = iron_builder()
    rail = [(-0.030, -0.012), (0.030, -0.012), (0.034, 0.004), (0.022, 0.022),
            (0.0, 0.028), (-0.022, 0.022), (-0.034, 0.004)]
    b.use(CAST).sweep([(-0.5, 0, 0.98), (0.5, 0, 0.98)], rail, (0, 0, 1), smooth=True)
    b.use(TRIM)
    for z in (0.09, 0.90):
        b.sweep([(-0.5, 0, z), (0.5, 0, z)], flat(0.030, 0.014), (0, 0, 1))
    for x in (-0.43, -0.35, 0.35, 0.43):
        steps = 36
        turn = lambda i: (math.cos(i / steps * 2.5 * math.pi),
                          math.sin(i / steps * 2.5 * math.pi), 0)
        b.sweep([(x, 0, 0.097 + 0.796 * i / steps) for i in range(steps + 1)],
                flat(0.012, 0.012), turn)
        b.use(GILT).sphere((x, 0, 0.5), 0.016, 8, 5, 1.5)
        b.use(TRIM)
    panel = Filigree(b, 0.018, 0.007)
    panel.ring((0.0, 0.50), 0.115, 24)
    panel.rosette((0.0, 0.50), 0.055)
    for sx in (-1, 1):
        for sz in (-1, 1):
            panel.volute((sx * 0.155, 0.50 + sz * 0.265), 0.112,
                         math.pi / 2 * sz, -sx * sz * 1.8, 26)
            panel.volute((sx * 0.225, 0.50 + sz * 0.075), 0.062,
                         0.0 if sx > 0 else math.pi, sx * sz * 1.5, 18)
    panel.join([[(-0.5, z), (0.5, z)] for z in (0.09, 0.90)]
               + [[(x, 0.09), (x, 0.90)] for x in (-0.35, 0.35)])
    b.use(CAST)
    b.lathe([(0.034, 0.0), (0.034, 0.05), (0.020, 0.07), (0.017, 0.12),
             (0.026, 0.40), (0.030, 0.46), (0.018, 0.52), (0.017, 0.86),
             (0.030, 0.90), (0.030, 1.0), (0.018, 1.02)], 12, moved(-0.5, 0))
    b.use(GILT).sphere((-0.5, 0, 1.045), 0.032, 12, 8)
    return make_mesh("BalustradePanel", b, m.iron)


def gallery_bay_mesh(m: Materials) -> bpy.types.Mesh:
    """Two metres of walkway: an open grating on channels and joists."""
    b = iron_builder()
    x0, x1 = GALLERY_X
    half = BAY / 2
    for x, side in ((x0, -1), (x1, 1)):
        b.sweep([(x, -half, GALLERY_Z - 0.07), (x, 0, GALLERY_Z - 0.07),
                 (x, half, GALLERY_Z - 0.07)], i_section(0.05, 0.16, 0.012, 0.014),
                (0, 0, 1))
        for k in range(8):
            y = -half + (k + 0.5) * BAY / 8
            rosette(b.use(GILT), facing((x + side * 0.006, y, GALLERY_Z - 0.07),
                                        (side, 0, 0)), 0.045, 8)
            b.use(TRIM)
    for y in (-half + 0.03, 0.0):
        b.sweep([(x0, y, GALLERY_Z - 0.09), (x1, y, GALLERY_Z - 0.09)],
                i_section(0.05, 0.10, 0.010, 0.012), (0, 0, 1))
    bars = 44
    for k in range(bars):
        y = -half + (k + 0.5) * BAY / bars
        b.box(((x0 + x1) / 2, y, GALLERY_Z - 0.013), (x1 - x0, 0.007, 0.024))
    for k in range(1, 6):
        x = x0 + (x1 - x0) * k / 6
        b.box((x, 0, GALLERY_Z - 0.016), (0.007, BAY, 0.018))
    return make_mesh("GalleryBay", b, m.iron)


def stair_tread_mesh(m: Materials) -> bpy.types.Mesh:
    """One tread about the stair's axis, from angle 0, its top at z = 0."""
    b = iron_builder()
    sweep_angle = TAU / STAIR_TREADS
    inner, outer = 0.055, STAIR_RADIUS
    curve = lambda r, z: [(r * math.cos(sweep_angle * k / 6),
                           r * math.sin(sweep_angle * k / 6), z) for k in range(7)]
    b.sweep(curve(outer, -0.02), flat(0.012, 0.05), (0, 0, 1))
    b.sweep(curve(0.32, -0.018), flat(0.012, 0.03), (0, 0, 1))
    b.sweep(curve(0.60, -0.018), flat(0.012, 0.03), (0, 0, 1))
    rays = 13
    for k in range(rays):
        angle = sweep_angle * k / (rays - 1)
        ray = Vector((math.cos(angle), math.sin(angle), 0))
        edge = k in (0, rays - 1)
        near = inner if edge or k % 3 == 0 else (0.32 if k % 2 else 0.60)
        b.sweep([ray * near + Vector((0, 0, -0.014)),
                 ray * outer + Vector((0, 0, -0.014))],
                flat(0.012 if edge else 0.008, 0.045 if edge else 0.024), (0, 0, 1))
    rise = GALLERY_Z / (STAIR_TREADS + 1)
    riser = Filigree(b, 0.014, 0.007)
    for k in range(5):
        x = 0.16 + k * 0.155
        riser.ring((x + 0.06, -rise / 2 - 0.01), 0.068, 14)
    riser.bar([(inner, -rise + 0.012), (outer, -rise + 0.012)])
    b.use(CAST)
    b.lathe([(0.062, -rise), (0.062, -0.03), (0.075, -0.02), (0.075, 0.0),
             (0.062, 0.004)], 16)
    middle = turned(sweep_angle / 2) @ moved(outer - 0.02, 0)
    b.lathe([(0.018, -0.06), (0.018, 0.02), (0.009, 0.04), (0.010, 0.40),
             (0.020, 0.45), (0.010, 0.50), (0.009, 0.90)], 8, middle)
    b.use(GILT).sphere((0, 0, 0.45), 0.024, 10, 6, 1.0, middle)
    b.sphere((0, 0, -0.075), 0.022, 10, 6, 1.0, middle)
    return make_mesh("StairTread", b, m.iron)


def build_gallery(m: Materials, bracket) -> None:
    place_all("GalleryBay", gallery_bay_mesh(m), [moved(0, y) for y in GALLERY_BAYS])
    start, end = GALLERY_BAYS[0] - 1.0, GALLERY_BAYS[-1] + 1.0
    x0, x1 = GALLERY_X
    rails = []
    for k in range(round(end - start)):
        for x in (x0, x1):
            rails.append(moved(x, start + k + 0.5, GALLERY_Z) @ turned(math.pi / 2))
    across = Matrix.Diagonal((x1 - x0, 1, 1, 1))
    rails.append(moved((x0 + x1) / 2, start, GALLERY_Z) @ across)
    landing = STAIR_CENTRE.y
    for x in (x0, STAIR_CENTRE.x + 0.0):
        rails.append(moved(x, (end + landing) / 2, GALLERY_Z) @ turned(math.pi / 2)
                     @ Matrix.Diagonal((landing - end - 0.06, 1, 1, 1)))
    rails.append(moved((STAIR_CENTRE.x + x1) / 2, end, GALLERY_Z)
                 @ Matrix.Diagonal((x1 - STAIR_CENTRE.x, 1, 1, 1)))
    place_all("Balustrade", balustrade_mesh(m), rails)
    place_all("GalleryBracket", bracket,
              [moved(-COLUMN_X, y, GALLERY_Z - 0.15)
               @ stretched_bracket(1.26, 1.2, 1.1)
               for y in FRAMES if start <= y <= end])

    b = iron_builder()
    for k in range(22):
        y = end + (k + 0.5) * (landing - end) / 22
        b.box(((x0 + STAIR_CENTRE.x) / 2, y, GALLERY_Z - 0.013),
              (STAIR_CENTRE.x - x0, 0.008, 0.024))
    for x in (x0, STAIR_CENTRE.x):
        b.box((x, (end + landing) / 2, GALLERY_Z - 0.05), (0.03, landing - end, 0.10))
    b.box(((x0 + STAIR_CENTRE.x) / 2, landing, GALLERY_Z - 0.05),
          (STAIR_CENTRE.x - x0, 0.03, 0.10))
    b.use(CAST)
    b.lathe([(0.12, 0.0), (0.12, 0.03), (0.07, 0.07), (0.058, 0.10),
             (0.058, GALLERY_Z + 0.95), (0.075, GALLERY_Z + 0.97),
             (0.075, GALLERY_Z + 1.0), (0.03, GALLERY_Z + 1.03)], 20,
            Matrix.Translation(STAIR_CENTRE))
    b.use(GILT).sphere(STAIR_CENTRE + Vector((0, 0, GALLERY_Z + 1.10)), 0.075, 18, 10)
    rise = GALLERY_Z / (STAIR_TREADS + 1)
    steps = STAIR_TREADS * 9
    helix = []
    for k in range(steps + 1):
        angle = -math.pi + TAU * k / steps
        z = rise * (0.75 + STAIR_TREADS * k / steps) + 0.90
        helix.append(STAIR_CENTRE + Vector(((STAIR_RADIUS - 0.02) * math.cos(angle),
                                            (STAIR_RADIUS - 0.02) * math.sin(angle),
                                            z)))
    b.use(CAST).sweep(helix, round_section(0.024, 14), (0, 0, 1), smooth=True)
    place("SpiralStair", make_mesh("SpiralStair", b, m.iron))
    place_all("StairTread", stair_tread_mesh(m),
              [Matrix.Translation(STAIR_CENTRE + Vector((0, 0, rise * (k + 1))))
               @ turned(-math.pi + TAU * k / STAIR_TREADS)
               for k in range(STAIR_TREADS)])


def build_shell(m: Materials) -> None:
    sides = (Matrix(), turned(math.pi))
    frames = [moved(0, y) @ side for y in FRAMES for side in sides]
    bays = [moved(0, y) @ side for y in BAY_CENTRES for side in sides]
    gores = [gore_frame(index) for index in range(GORES)]
    apse_ribs = [moved(0, NAVE_END) @ turned(GORE_ANGLE * k) for k in range(1, GORES)]
    out_to_column = moved(COLUMN_X, 0)

    place_all("HalfRib", half_rib_mesh(m), frames + apse_ribs)
    place_all("AisleRib", aisle_rib_mesh(m), frames)
    place_all("Column", column_mesh(m),
              [frame @ out_to_column for frame in frames + apse_ribs])
    place_all("VaultBay", vault_bay_mesh(m), bays)
    place_all("AisleBay", aisle_bay_mesh(m), bays)

    fit = Matrix.Diagonal((1, GORE_HALF_CHORD / (BAY / 2), 1, 1))
    place_all("ArcadeBay", arcade_bay_mesh(m),
              [bay @ out_to_column for bay in bays]
              + [gore @ moved(GORE_X, 0) @ fit for gore in gores])

    bracket = bracket_mesh(m)
    top = CAPITAL_TOP
    spandrels = []
    for bay in bays:
        for end in (-1, 1):
            spandrels.append(bay @ moved(COLUMN_X, end * BAY / 2, top)
                             @ turned(-end * math.pi / 2)
                             @ stretched_bracket(0.94, 1.0, 1.0))
    place_all("ArcadeBracket", bracket, spandrels)
    place_all("BasketBracket", bracket,
              [moved(COLUMN_X, y, 3.32) @ turned(math.pi)
               @ stretched_bracket(0.68, 0.9, 0.72) for y in FRAMES[1:-1]])
    place_all("TieRod", tie_mesh(m),
              [moved(0, y) @ side for y in TIE_FRAMES for side in sides])
    place_all("TieHanger", tie_hanger_mesh(m), [moved(0, y) for y in TIE_FRAMES])

    place_all("RidgeBay", ridge_bay_mesh(m), bays)
    count = round((NAVE_END - NAVE_START) / 0.5)
    place_all("RidgeCresting", cresting_mesh(m),
              [moved(0, NAVE_START + (k + 0.5) * 0.5, RIDGE_TOP + 0.05)
               @ turned(math.pi / 2) for k in range(count)])
    place_all("Finial", finial_mesh(m),
              [moved(0, y, RIDGE_TOP + 0.04) for y in (NAVE_START, NAVE_END)])
    place_all("RidgeEnd", ridge_end_mesh(m), [moved(0, NAVE_START), moved(0, NAVE_END)])

    place_all("ApseGore", gore_mesh(m), gores)
    place_all("ApseWindow", apse_window_mesh(m),
              [gore @ moved(GORE_X, 0) for index, gore in enumerate(gores)
               if index != DOOR_GORE])
    door = gores[DOOR_GORE] @ moved(GORE_X, 0)
    place("Doorway", doorway_mesh(m), door)
    build_door_glass(m, door)
    place("FrontGable", front_gable_mesh(m))
    place_all("AisleEnd", aisle_end_mesh(m),
              [moved(0, y) @ side for y in (NAVE_START, NAVE_END) for side in sides])

    build_plinths(m)
    build_gallery(m, bracket)
    build_glass(m)
    build_fans(m)


def build_door_glass(m: Materials, door: Matrix) -> None:
    """The lit room beyond, seen as glowing glass in the leaves and fanlight."""
    b = Builder()
    spring, half = 2.35, 0.80
    for side in (-1, 1):
        y0, y1 = sorted((side * 0.05, side * 0.74))
        b.quad((0.012, y1, 0.05), (0.012, y0, 0.05), (0.012, y0, spring - 0.05),
               (0.012, y1, spring - 0.05), door)
    rim = arc(half, 0.0, math.pi, 24)
    for p, q in zip(rim, rim[1:]):
        b.face([b.vert(c, door) for c in
                ((0.012, 0.0, spring), (0.012, q[0], spring + q[1]),
                 (0.012, p[0], spring + p[1]))])
    place("DoorwayGlass", make_mesh("DoorwayGlass", b, [m.glow_glass]))


# --- Fans -------------------------------------------------------------------------

FAN_CENTRES = [Vector((0.0, -5.0, 7.35)), Vector((0.0, 7.0, 7.35))]


def build_fans(m: Materials) -> None:
    """Two slow circulation fans hung from the ribs' crowns."""
    fixed = iron_builder(CAST)
    crown = SPRING + VAULT_RADIUS - 0.10
    drop = crown - FAN_CENTRES[0].z
    fixed.rod((0, 0, 0.16), (0, 0, drop), 0.018, 10)
    fixed.lathe([(0.0, 0.10), (0.05, 0.105), (0.095, 0.13), (0.105, 0.17),
                 (0.085, 0.22), (0.040, 0.26), (0.030, 0.30), (0.0, 0.305)], 24)
    fixed.lathe([(0.018, drop - 0.14), (0.05, drop - 0.10), (0.085, drop - 0.03),
                 (0.09, drop)], 20)
    fixed_mesh = make_mesh("FanMotor", fixed, m.iron)

    b = iron_builder(CAST)
    b.lathe([(0.0, -0.13), (0.018, -0.12), (0.024, -0.09), (0.05, -0.06),
             (0.09, -0.03), (0.10, 0.02), (0.09, 0.07), (0.0, 0.095)], 24)
    for k in range(5):
        turn = turned(TAU * k / 5)
        arm = Filigree(b, 0.030, 0.012, turn)
        arm.bar([(0.08, 0.02), (0.22, 0.015), (0.42, 0.0)])
        arm.volute((0.22, -0.035), 0.045, math.pi / 2, 1.4, 16)
        arm.join()
        b.use(TRIM)
        pitch = turn @ Matrix.Rotation(math.radians(13), 4, "X")
        outline = [(0.36, 0.05), (0.55, 0.080), (0.85, 0.095), (1.05, 0.090),
                   (1.15, 0.055), (1.18, 0.0)]
        for (r0, w0), (r1, w1) in zip(outline, outline[1:]):
            for z, order in ((0.006, 1), (-0.006, -1)):
                corners = [(r0, -w0, z), (r1, -w1, z), (r1, w1, z), (r0, w0, z)]
                if w1 == 0.0:
                    corners = [(r0, -w0, z), (r1, 0.0, z), (r0, w0, z)]
                b.face([b.vert(c, pitch) for c in corners[::order]],
                       [(c[0] / TRIM_TILE, (0.5 + c[1] / 0.2) / TRIM_BANDS)
                        for c in corners[::order]])
    blades = make_mesh("FanBlades", b, m.iron)
    for index, centre in enumerate(FAN_CENTRES):
        place(f"FanMotor_{index + 1}", fixed_mesh, Matrix.Translation(centre))
        fan = place(f"Fan_{index + 1}", blades, Matrix.Translation(centre))
        LOOP.spin(fan, 7 if index == 0 else -6)


# --- Floor ------------------------------------------------------------------------


def grid_rectangle(x0, y0, x1, y1):
    """The floor cells a rectangle in plan covers: columns and rows."""
    return (round((x0 - FLOOR_ORIGIN[0]) / CELL), round((y0 - FLOOR_ORIGIN[1]) / CELL),
            round((x1 - FLOOR_ORIGIN[0]) / CELL), round((y1 - FLOOR_ORIGIN[1]) / CELL))


def pool_opening():
    hx, hy = POOL_HALF[0] + POOL_KERB, POOL_HALF[1] + POOL_KERB
    return (-hx, POOL_CENTRE.y - hy, hx, POOL_CENTRE.y + hy)


GRATE_RUN = (NAVE_START + 0.6, NAVE_END - 0.6)


def lay_out_floor():
    """What each cell of the floor holds: "field", "along" (border running
    along y), "across" (along x), "corner", or None for an opening."""
    plan = {(i, j): "field" for i in range(FLOOR_CELLS[0])
            for j in range(FLOOR_CELLS[1])}

    def ring(rectangle):
        i0, j0, i1, j1 = rectangle
        for i in range(i0 - 1, i1 + 1):
            for j in range(j0 - 1, j1 + 1):
                on_x, on_y = i in (i0 - 1, i1), j in (j0 - 1, j1)
                if on_x or on_y:
                    plan[i, j] = ("corner" if on_x and on_y
                                  else "along" if on_x else "across")

    def clear(rectangle):
        i0, j0, i1, j1 = rectangle
        for i in range(i0, i1):
            for j in range(j0, j1):
                plan[i, j] = None

    for side in (-1, 1):
        x0, x1 = sorted((side * 3.2, side * 3.6))
        i0, j0, i1, j1 = grid_rectangle(x0, -12.8, x1, 9.2)
        for j in range(j0, j1):
            plan[i0, j] = "along"
        for j in (j0, j1 - 1):
            plan[i0, j] = "corner"
        x0, x1 = sorted((side * (GRATE_X - 0.2), side * (GRATE_X + 0.2)))
        clear(grid_rectangle(x0, *(GRATE_RUN[0], x1, GRATE_RUN[1])))

    ring(grid_rectangle(*pool_opening()))
    clear(grid_rectangle(*pool_opening()))
    return plan


CELL_CORNERS = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]


def cell_uvs(kind: str):
    """One cell of the floor texture, turned: any of the twelve of the field,
    one of three of the border or its corner."""
    if kind == "field":
        column, row, turn = RANDOM.randrange(4), RANDOM.randrange(3), RANDOM.randrange(4)
    elif kind == "corner":
        column, row, turn = 3, 3, RANDOM.randrange(4)
    else:
        column, row = RANDOM.randrange(3), 3
        turn = RANDOM.choice((0, 2)) if kind == "across" else RANDOM.choice((1, 3))
    corners = CELL_CORNERS[turn:] + CELL_CORNERS[:turn]
    return [((column + u) / 4, (row + v) / 4) for u, v in corners]


def grate_mesh(m: Materials) -> bpy.types.Mesh:
    """An openwork floor grate, 0.4 by 0.8, along y."""
    b = iron_builder()
    hx, hy = 0.195, 0.395
    for x in (-hx + 0.014, hx - 0.014):
        b.box((x, 0, -0.012), (0.028, 2 * hy, 0.024))
    for y in (-hy + 0.014, 0.0, hy - 0.014):
        b.box((0, y, -0.012), (2 * hx - 0.056, 0.028, 0.024))
    flat_turn = Matrix.Rotation(math.pi / 2, 4, "X")
    for centre in (-0.2, 0.2):
        lie = moved(0, centre, -0.013) @ flat_turn
        work = Filigree(b, 0.020, 0.010, lie)
        work.ring((0, 0), 0.155, 26)
        work.ring((0, 0), 0.055, 14)
        for k in range(8):
            angle = TAU * k / 8
            ray = (math.cos(angle), math.sin(angle))
            work.bar([(ray[0] * r, ray[1] * r) for r in (0.055, 0.155)])
            half = angle + TAU / 16
            work.ring((0.112 * math.cos(half), 0.112 * math.sin(half)), 0.026, 10)
        for sx in (-1, 1):
            for sz in (-1, 1):
                work.ring((sx * 0.137, sz * 0.153), 0.026, 10)
    return make_mesh("FloorGrate", b, m.iron)


def build_floor(m: Materials) -> None:
    b = Builder(FLOOR_TILE)
    for (i, j), kind in lay_out_floor().items():
        if kind is None:
            continue
        x, y = FLOOR_ORIGIN[0] + i * CELL, FLOOR_ORIGIN[1] + j * CELL
        b.quad((x, y, 0), (x + CELL, y, 0), (x + CELL, y + CELL, 0), (x, y + CELL, 0),
               uvs=cell_uvs(kind))
    place("Floor", make_mesh("Floor", b, [m.floor]))

    start, end = GRATE_RUN
    pit = Builder()
    for side in (-1, 1):
        x0, x1 = side * GRATE_X - 0.2, side * GRATE_X + 0.2
        z = -GRATE_PIT
        pit.quad((x0, start, z), (x1, start, z), (x1, end, z), (x0, end, z))
        pit.quad((x0, start, 0), (x0, start, z), (x0, end, z), (x0, end, 0))
        pit.quad((x1, end, 0), (x1, end, z), (x1, start, z), (x1, start, 0))
        pit.quad((x1, start, 0), (x1, start, z), (x0, start, z), (x0, start, 0))
        pit.quad((x0, end, 0), (x0, end, z), (x1, end, z), (x1, end, 0))
    place("GratePits", make_mesh("GratePits", pit, [m.pit]))
    count = round((end - start) / 0.8)
    length = (end - start) / count
    place_all("FloorGrate", grate_mesh(m),
              [moved(side * GRATE_X, start + (k + 0.5) * length)
               @ Matrix.Diagonal((1, length / 0.8, 1, 1))
               for side in (-1, 1) for k in range(count)])

    build_beds(m)
    build_grounds(m)


def build_beds(m: Materials) -> None:
    """Brick walls with a moulded coping round each soil rectangle."""
    bricks, stone = Builder(BRICK_TILE), Builder(1.2)
    top = BED_WALL_TOP
    half = BED_WALL / 2
    for name, (x0, y0, x1, y1) in BEDS.items():
        centre = ((x0 + x1) / 2, (y0 + y1) / 2)
        hx, hy = (x1 - x0) / 2, (y1 - y0) / 2
        bricks.rectangle([(BED_WALL, 0.0), (BED_WALL, top)], centre, hx, hy)
        stone.rectangle([(BED_WALL + 0.025, 0.0), (BED_WALL + 0.025, 0.055),
                         (BED_WALL + 0.012, 0.075), (BED_WALL, 0.080)],
                        centre, hx, hy)
        stone.rectangle([(BED_WALL, top - 0.030), (BED_WALL + 0.018, top - 0.022),
                         (BED_WALL + 0.022, top), (BED_WALL + 0.040, top + 0.010),
                         (BED_WALL + 0.045, top + 0.030),
                         (BED_WALL + 0.032, top + 0.055), (BED_WALL + 0.010, top + 0.064),
                         (0.0, top + 0.066), (-0.022, top + 0.058),
                         (-0.030, top + 0.035), (-0.030, SOIL_Z - 0.10)],
                        centre, hx, hy)
        for sx in (-1, 1):
            for sy in (-1, 1):
                at = moved(centre[0] + sx * (hx + half), centre[1] + sy * (hy + half))
                stone.box((0, 0, (top + 0.09) / 2), (0.21, 0.21, top + 0.09), at)
                stone.lathe([(0.115, 0.0), (0.118, 0.022), (0.085, 0.045),
                             (0.060, 0.060), (0.052, 0.075)], 4,
                            at @ moved(0, 0, top + 0.09) @ turned(math.pi / 4))
                stone.sphere((0, 0, top + 0.09 + 0.125), 0.062, 16, 10, matrix=at)
        build_soil(name, m, (x0, y0, x1, y1))
    place("BedWalls", make_mesh("BedWalls", bricks, [m.brick]))
    place("BedCoping", make_mesh("BedCoping", stone, [m.stone]))


def soil_height(x: float, y: float) -> float:
    return (0.022 * math.sin(3.1 * x + 1.3 * y) * math.cos(2.3 * y - 0.7 * x)
            + 0.012 * math.sin(7.7 * x + 2.0) * math.sin(6.3 * y))


def build_soil(name: str, m: Materials, rectangle) -> None:
    x0, y0, x1, y1 = rectangle
    x0, y0, x1, y1 = x0 + 0.02, y0 + 0.02, x1 - 0.02, y1 - 0.02
    b = Builder(0.8)
    columns, rows = round((x1 - x0) / 0.17), round((y1 - y0) / 0.17)
    grid = []
    for j in range(rows + 1):
        for i in range(columns + 1):
            x = x0 + (x1 - x0) * i / columns
            y = y0 + (y1 - y0) * j / rows
            rim = min(i, columns - i, j, rows - j)
            mound = 0.05 * min(rim, 3) / 3
            grid.append(b.vert((x, y, SOIL_Z - 0.02 + mound + soil_height(x, y))))
    wide = columns + 1
    for j in range(rows):
        for i in range(columns):
            corners = [grid[j * wide + i], grid[j * wide + i + 1],
                       grid[(j + 1) * wide + i + 1], grid[(j + 1) * wide + i]]
            b.face(corners, [(v.co.x / 0.8, v.co.y / 0.8) for v in corners])
    place(name, make_mesh(name, b, [m.soil]))


def build_grounds(m: Materials) -> None:
    """A walled garden outside: a gravel terrace round the floor, then lawn."""
    x0, y0 = FLOOR_ORIGIN
    x1, y1 = x0 + FLOOR_CELLS[0] * CELL, y0 + FLOOR_CELLS[1] * CELL
    inner = (x0, y0, x1, y1)
    terrace = (x0 - 2.6, y0 - 4.0, x1 + 2.6, y1 + 5.0)
    far = (-60.0, -60.0, 60.0, 60.0)
    for name, hole, rim, z, material, tile in (
            ("Terrace", inner, terrace, -0.02, m.gravel, 1.0),
            ("Lawn", terrace, far, 0.02, m.lawn, 1.5)):
        b = Builder(tile)
        for ax, ay, bx, by in ((rim[0], rim[1], rim[2], hole[1]),
                               (rim[0], hole[3], rim[2], rim[3]),
                               (rim[0], hole[1], hole[0], hole[3]),
                               (hole[2], hole[1], rim[2], hole[3])):
            b.quad((ax, ay, z), (bx, ay, z), (bx, by, z), (ax, by, z))
        place(name, make_mesh(name, b, [material]))

    kerb = Builder(1.2)
    centre = ((terrace[0] + terrace[2]) / 2, (terrace[1] + terrace[3]) / 2)
    kerb.rectangle([(0.09, -0.05), (0.09, 0.07), (0.07, 0.09), (-0.07, 0.09),
                    (-0.09, 0.07), (-0.09, -0.05)], centre,
                   (terrace[2] - terrace[0]) / 2, (terrace[3] - terrace[1]) / 2)
    place("TerraceKerb", make_mesh("TerraceKerb", kerb, [m.stone]))
    build_garden(m, terrace)


GARDEN_HALF = (20.0, 27.0)
GARDEN_WALL_TOP = 2.5


def build_garden(m: Materials, terrace) -> None:
    """Clipped hedges and cones along the terrace, a brick wall with lamps on
    its piers, and woodland behind it that closes the horizon."""
    rng = np.random.default_rng(1853)
    hx, hy = GARDEN_HALF
    brick, stone, lamps = Builder(BRICK_TILE), Builder(1.2), Builder()
    brick.rectangle([(0.17, 0.0), (0.17, GARDEN_WALL_TOP), (-0.17, GARDEN_WALL_TOP),
                     (-0.17, 0.0)], (0, 0), hx, hy)
    stone.rectangle([(0.17, GARDEN_WALL_TOP), (0.23, GARDEN_WALL_TOP),
                     (0.23, GARDEN_WALL_TOP + 0.05), (0.0, GARDEN_WALL_TOP + 0.13),
                     (-0.23, GARDEN_WALL_TOP + 0.05), (-0.23, GARDEN_WALL_TOP),
                     (-0.17, GARDEN_WALL_TOP)], (0, 0), hx, hy)
    piers = [(sx * hx, y) for sx in (-1, 1) for y in np.linspace(-hy, hy, 10)]
    piers += [(x, sy * hy) for sy in (-1, 1) for x in np.linspace(-hx, hx, 8)[1:-1]]
    for index, (x, y) in enumerate(piers):
        at = moved(float(x), float(y))
        brick.box((0, 0, 1.4), (0.52, 0.52, 2.8), at)
        stone.box((0, 0, 2.85), (0.64, 0.64, 0.10), at)
        stone.lathe([(0.40, 2.90), (0.12, 3.04), (0.09, 3.10), (0.0, 3.10)], 4,
                    at @ turned(math.pi / 4))
        if index % 2:
            stone.sphere((0, 0, 3.26), 0.20, 14, 8, matrix=at)
        else:
            lamps.sphere((0, 0, 3.20), 0.11, 12, 8, matrix=at)
    place("GardenWall", make_mesh("GardenWall", brick, [m.brick]))
    place("GardenWallCoping", make_mesh("GardenWallCoping", stone, [m.stone]))
    place("GardenLamps", make_mesh("GardenLamps", lamps, [m.mantle]))

    hedge, cone, ball = hedge_mesh(m, rng), cone_mesh(m, rng), clipped_ball_mesh(m, rng)
    runs, cones, balls = [], [], []
    x_line, y_low, y_high = terrace[2] + 0.75, terrace[1] - 0.75, terrace[3] + 0.75
    for side in (-1, 1):
        for index, y in enumerate(np.arange(-14.0, 17.0, 4.0)):
            runs.append(moved(side * x_line, float(y)) @ turned(math.pi / 2
                        + math.pi * (index % 2)))
            (cones if index % 2 else balls).append(
                moved(side * (x_line + 0.05), float(y) + 2.0) @ turned(index * 1.3))
        for y in (y_low, y_high):
            for k in range(2):
                runs.append(moved(side * (3.6 + 3.4 * k), y)
                            @ turned(math.pi * ((k + (side > 0)) % 2)))
            cones.append(moved(side * 1.7, y) @ turned(side))
    place_all("Hedge", hedge, runs)
    place_all("ClippedCone", cone, cones)
    place_all("ClippedBall", ball, balls)

    trees = [tree_mesh(m, rng, f"GardenTree_{k + 1}", *shape) for k, shape in
             enumerate(((5.6, 2.5, 0.42), (6.8, 2.8, 0.38), (8.6, 1.2, 0.16)))]
    sites = [[], [], []]
    for ring, count in ((1.0, 34), (1.28, 38)):
        for k in range(count):
            angle = TAU * (k + rng.uniform(-0.3, 0.3)) / count
            reach = 1.0 / max(abs(math.cos(angle)) / (hx + 3.2),
                              abs(math.sin(angle)) / (hy + 3.2))
            size = rng.uniform(0.82, 1.18)
            sites[int(rng.choice(3, p=(0.42, 0.40, 0.18)))].append(
                moved(ring * reach * math.cos(angle), ring * reach * math.sin(angle))
                @ turned(rng.uniform(0, TAU)) @ Matrix.Scale(size, 4))
    for mesh, matrices in zip(trees, sites):
        place_all(mesh.name, mesh, matrices)

    f = Foliage()
    angle = np.linspace(0.0, TAU, 181)
    height = 5.5 + 1.6 * np.sin(angle * 9) + 1.1 * np.sin(angle * 23 + 1) \
        + 0.6 * np.sin(angle * 47 + 2)
    height = height * 0.8
    height[-1] = height[0]
    rows = np.stack([np.stack([-52 * np.cos(angle), 52 * np.sin(angle), h], -1)
                     for h in (np.zeros(181), height * 0.6, height)])
    uvs = np.stack(np.broadcast_arrays(angle[None] * 22,
                                       np.array([0.0, 3.0, 6.0])[:, None]), -1)
    f.grids(rows[None], uvs[None], 0)
    place("FarWoods", f.mesh("FarWoods", m.garden))


# --- Pool -------------------------------------------------------------------------


def egg_and_dart_mesh(m: Materials) -> bpy.types.Mesh:
    """0.4 m of carved egg-and-dart along x, facing -y, centred on z = 0."""
    b = Builder(1.2)
    pitch = 0.08
    for k in range(5):
        x = -0.2 + (k + 0.5) * pitch
        lean = moved(x, 0.002, 0.004) @ Matrix.Diagonal((1.0, 0.8, 1.25, 1))
        b.sphere((0, 0, 0), 0.023, 12, 8, matrix=lean)
        shell = [(x + 0.031 * math.cos(a), -0.004, 0.012 + 0.045 * math.sin(a))
                 for a in steps_between(math.radians(155), math.radians(385), 14)]
        b.sweep(shell, round_section(0.0055, 5), (0, 1, 0), smooth=True)
        dart = facing((x + pitch / 2, -0.001, 0.035), (0, 0, -1))
        b.lathe([(0.004, 0.0), (0.0075, 0.02), (0.005, 0.045), (0.009, 0.052),
                 (0.0, 0.072)], 4, dart)
    return make_mesh("EggAndDart", b, [m.stone])


def urn_mesh(m: Materials) -> bpy.types.Mesh:
    """A gadrooned stone urn on a panelled pedestal, open and empty."""
    b = Builder(1.2)
    b.box((0, 0, 0.04), (0.50, 0.50, 0.08))
    b.box((0, 0, 0.26), (0.38, 0.38, 0.36))
    b.box((0, 0, 0.455), (0.46, 0.46, 0.045))
    for k in range(4):
        side = turned(math.pi / 2 * k)
        for x in (-0.14, 0.14):
            b.box((x, -0.196, 0.26), (0.02, 0.014, 0.28), side)
        for z in (0.13, 0.39):
            b.box((0, -0.196, z), (0.26, 0.014, 0.02), side)
        rosette(b, side @ facing((0, -0.189, 0.26), (0, -1, 0)), 0.09, 8)
    profile = [(0.13, 0.4775), (0.135, 0.50), (0.075, 0.53), (0.060, 0.56),
               (0.085, 0.585), (0.150, 0.62), (0.200, 0.68), (0.215, 0.74),
               (0.200, 0.80), (0.180, 0.83), (0.180, 0.92), (0.200, 0.97),
               (0.250, 1.02), (0.262, 1.045), (0.250, 1.06), (0.225, 1.05),
               (0.200, 1.01), (0.180, 0.96), (0.0, 0.95)]

    def gadroon(angle, index):
        weight = {5: 0.6, 6: 1.0, 7: 0.8, 8: 0.3}.get(index, 0.0)
        return 1.0 + weight * (0.09 * abs(math.cos(angle * 8)) - 0.045)

    b.lathe(profile, 64, shape=gadroon)
    for angle in (0, math.pi):
        handle = turned(angle)
        b.sweep([handle @ Vector(p) for p in
                 bezier([(0.18, 0, 0.90), (0.34, 0, 0.98), (0.36, 0, 0.72),
                         (0.205, 0, 0.71)], 14)], round_section(0.016, 8), (0, 1, 0),
                smooth=True)
    return make_mesh("StoneUrn", b, [m.stone])


def fountain_mesh(m: Materials) -> bpy.types.Mesh:
    """Two tiers in carved limestone: an octagonal foot, a vase of leaves, a
    broad lobed bowl, a baluster, a small bowl and a pineapple."""
    b = Builder(1.2)
    foot = -POOL_DEPTH
    b.lathe([(0.62, foot), (0.62, foot + 0.12), (0.56, foot + 0.17),
             (0.50, foot + 0.20), (0.50, foot + 0.52), (0.54, foot + 0.56),
             (0.58, foot + 0.59), (0.58, foot + 0.66), (0.50, foot + 0.70)], 8,
            turned(math.pi / 8), cap_top=True)
    base = foot + 0.70
    vase = [(0.36, base), (0.38, base + 0.03), (0.36, base + 0.07),
            (0.26, base + 0.10), (0.20, base + 0.16), (0.215, base + 0.26),
            (0.25, base + 0.38), (0.22, base + 0.50), (0.17, base + 0.58),
            (0.19, base + 0.61), (0.19, base + 0.65), (0.15, base + 0.67)]
    b.lathe(vase, 40)
    acanthus_ring(b, vase, 10, base + 0.15, 0.46, 0.17, 0.075)

    def lobes(count, depth, weights):
        def shape(angle, index):
            wave = abs(math.cos(angle * count / 2.0))
            return 1.0 + weights.get(index, 0.0) * depth * (wave - 0.6)
        return shape

    low = base + 0.66
    b.lathe([(0.16, low), (0.30, low + 0.035), (0.56, low + 0.09),
             (0.80, low + 0.17), (0.93, low + 0.255), (0.99, low + 0.30),
             (1.02, low + 0.325), (1.02, low + 0.350), (0.99, low + 0.368),
             (0.95, low + 0.362), (0.90, low + 0.31), (0.70, low + 0.23),
             (0.40, low + 0.18), (0.14, low + 0.17)], 144,
            shape=lobes(18, 0.10, {1: 0.4, 2: 0.9, 3: 1.0, 4: 0.7, 5: 0.4, 6: 0.35,
                                   7: 0.35, 8: 0.35, 9: 0.3}))
    stem = low + 0.17
    baluster = [(0.19, stem), (0.20, stem + 0.04), (0.14, stem + 0.08),
                (0.095, stem + 0.14), (0.10, stem + 0.20), (0.145, stem + 0.32),
                (0.155, stem + 0.40), (0.12, stem + 0.50), (0.085, stem + 0.56),
                (0.11, stem + 0.585), (0.11, stem + 0.62), (0.08, stem + 0.64)]
    b.lathe(baluster, 32)
    acanthus_ring(b, baluster, 8, stem + 0.14, 0.31, 0.11, 0.05)
    high = stem + 0.63
    b.lathe([(0.09, high), (0.20, high + 0.03), (0.38, high + 0.09),
             (0.49, high + 0.165), (0.53, high + 0.195), (0.53, high + 0.215),
             (0.505, high + 0.225), (0.47, high + 0.19), (0.34, high + 0.13),
             (0.08, high + 0.11)], 112,
            shape=lobes(14, 0.10, {1: 0.6, 2: 1.0, 3: 0.7, 4: 0.4, 5: 0.4, 6: 0.35}))
    top = high + 0.11
    b.lathe([(0.10, top), (0.11, top + 0.04), (0.065, top + 0.07),
             (0.055, top + 0.12), (0.085, top + 0.15), (0.09, top + 0.17)], 24)

    def scales(angle, index):
        lean = index * math.pi / 6
        return 0.93 + 0.17 * abs(math.cos(angle * 5 + lean)
                                 * math.cos(angle * 5 - lean))

    cone = [(0.095 * math.sin(math.pi * (0.22 + 0.76 * k / 30)) ** 0.8,
             top + 0.16 + 0.30 * k / 30) for k in range(31)]
    b.lathe(cone + [(0.0, top + 0.475)], 60, shape=scales)
    acanthus_ring(b, [(0.055, top + 0.12), (0.085, top + 0.15)] + cone[1:], 7,
                  top + 0.12, 0.15, 0.08, 0.045)
    return make_mesh("Fountain", b, [m.stone]), low, high


def build_pool(m: Materials) -> None:
    hx, hy = POOL_HALF
    centre = POOL_CENTRE
    kerb = Builder(1.2)
    kerb.rectangle([(0.300, 0.0), (0.300, 0.028), (0.328, 0.036), (0.334, 0.052),
                    (0.322, 0.068), (0.292, 0.076), (0.272, 0.082), (0.272, 0.178),
                    (0.290, 0.186), (0.316, 0.200), (0.334, 0.222), (0.336, 0.246),
                    (0.322, 0.264), (0.296, 0.270), (0.250, 0.270), (0.244, 0.262),
                    (0.080, 0.262), (0.074, 0.270), (0.026, 0.270), (0.004, 0.262),
                    (-0.010, 0.244), (-0.010, 0.220), (0.0, 0.205), (0.0, 0.0),
                    (0.0, -0.12)], centre, hx, hy)
    place("PoolKerb", make_mesh("PoolKerb", kerb, [m.stone]))

    carving = egg_and_dart_mesh(m)
    pieces = []
    for turn, half_length, out in ((0.0, hx, hy), (math.pi / 2, hy, hx),
                                   (math.pi, hx, hy), (-math.pi / 2, hy, hx)):
        length = 2 * (half_length + 0.272)
        count = round(length / 0.4)
        for k in range(count):
            pieces.append(Matrix.Translation(centre) @ turned(turn)
                          @ moved(-length / 2 + (k + 0.5) * length / count,
                                  -(out + 0.272), 0.128)
                          @ Matrix.Diagonal((length / count / 0.4, 1, 1, 1)))
    place_all("EggAndDart", carving, pieces)

    basin = Builder(POOL_TILE)
    floor = -POOL_DEPTH
    hx, hy = hx + POOL_TILE_SETBACK, hy + POOL_TILE_SETBACK
    x0, x1, y0, y1 = -hx, hx, centre.y - hy, centre.y + hy
    basin.quad((x0, y0, floor), (x1, y0, floor), (x1, y1, floor), (x0, y1, floor))
    basin.quad((x0, y1, 0), (x0, y0, 0), (x0, y0, floor), (x0, y1, floor))
    basin.quad((x1, y0, 0), (x1, y1, 0), (x1, y1, floor), (x1, y0, floor))
    basin.quad((x0, y0, 0), (x1, y0, 0), (x1, y0, floor), (x0, y0, floor))
    basin.quad((x1, y1, 0), (x0, y1, 0), (x0, y1, floor), (x1, y1, floor))
    for end in (-1, 1):
        y = centre.y + end * (hy - 0.18)
        basin.box((0, y, floor + 0.12), (2 * hx - 0.002, 0.36, 0.24))
    place("PoolBasin", make_mesh("PoolBasin", basin, [m.mosaic]))

    fountain, low, high = fountain_mesh(m)
    place("Fountain", fountain, Matrix.Translation(centre))
    place_all("StoneUrn", urn_mesh(m),
              [moved(x, y) @ turned(math.pi / 2 if y < centre.y else 0)
               for x, y in URNS])
    build_water(m, low, high)


def build_water(m: Materials, low: float, high: float) -> None:
    hx, hy = POOL_HALF
    surface = Builder(1.0)
    columns, rows = 34, 66
    grid = [[surface.vert((-hx + 2 * hx * i / columns, -hy + 2 * hy * j / rows, 0))
             for i in range(columns + 1)] for j in range(rows + 1)]
    for j in range(rows):
        for i in range(columns):
            surface.face((grid[j][i], grid[j][i + 1], grid[j + 1][i + 1],
                          grid[j + 1][i]))
    place("WaterSurface", make_mesh("WaterSurface", surface, [m.water]),
          Matrix.Translation(POOL_CENTRE + Vector((0, 0, WATER_Z))))

    b = Builder(1.0)
    for radius, z in ((0.905, low + 0.325), (0.462, high + 0.192)):
        b.lathe([(radius, z), (radius * 0.6, z + 0.001), (0.09, z + 0.002)], 72)
    place("FountainWater", make_mesh("FountainWater", b, [m.bowl_water]),
          Matrix.Translation(POOL_CENTRE))


# --- Animation --------------------------------------------------------------------


class Loop:
    """The one action every moving thing is keyed in."""

    def __init__(self):
        self.action = bpy.data.actions.new("Loop")
        self.action.use_frame_range = True
        self.action.frame_start = 0
        self.action.frame_end = LOOP_FRAMES
        self.action.use_cyclic = True

    def bind(self, owner):
        if owner.animation_data is None:
            owner.animation_data_create()
        owner.animation_data.action = self.action

    @staticmethod
    def interpolation(kind: str):
        bpy.context.preferences.edit.keyframe_new_interpolation_type = kind

    def spin(self, obj, turns: int):
        """A constant turn about z, `turns` times per loop."""
        self.bind(obj)
        self.interpolation("LINEAR")
        obj.rotation_mode = "XYZ"
        rotation = list(obj.rotation_euler)
        for frame, amount in ((0, 0.0), (LOOP_FRAMES, 1.0)):
            rotation[2] = TAU * turns * amount
            obj.rotation_euler = rotation
            obj.keyframe_insert("rotation_euler", index=2, frame=frame)

    def sway(self, obj, degrees: float, swings: int, phase: float):
        """A pendulum drifting round an ellipse that breathes, whole swings per
        loop."""
        self.bind(obj)
        self.interpolation("LINEAR")
        obj.rotation_mode = "XYZ"
        reach = math.radians(degrees)
        for frame in range(0, LOOP_FRAMES + 1, 4):
            t = TAU * frame / LOOP_FRAMES
            breath = 0.7 + 0.3 * math.sin(t + phase)
            obj.rotation_euler = (
                reach * breath * math.sin(swings * t + phase),
                0.6 * reach * breath * math.sin(swings * t + phase * 1.7 + 1.1),
                0.8 * reach * math.sin(2 * t + phase))
            obj.keyframe_insert("rotation_euler", frame=frame)

    def follow(self, obj, path, every: int = 4):
        """Along path(t), t from 0 to 1 over the loop, heading local +x where
        it goes and nosing up and down with it."""
        self.bind(obj)
        self.interpolation("LINEAR")
        obj.rotation_mode = "XYZ"
        heading = None
        for frame in range(0, LOOP_FRAMES + 1, every):
            t = frame / LOOP_FRAMES
            ahead = path(t + 1e-3) - path(t - 1e-3)
            turn = math.atan2(ahead.y, ahead.x)
            if heading is not None:
                turn = heading + (turn - heading + math.pi) % TAU - math.pi
            heading = turn
            pitch = -0.5 * math.atan2(ahead.z, math.hypot(ahead.x, ahead.y))
            obj.location = path(t)
            obj.rotation_euler = (0.0, pitch, turn)
            obj.keyframe_insert("location", frame=frame)
            obj.keyframe_insert("rotation_euler", frame=frame)

    def hinge(self, obj, axis: int, angle, every: int):
        """Turning about one local axis by angle(t)."""
        self.bind(obj)
        self.interpolation("LINEAR")
        obj.rotation_mode = "XYZ"
        for frame in range(0, LOOP_FRAMES + 1, every):
            rotation = [0.0, 0.0, 0.0]
            rotation[axis] = angle(frame / LOOP_FRAMES)
            obj.rotation_euler = rotation
            obj.keyframe_insert("rotation_euler", index=axis, frame=frame)


LOOP = None


# --- Lights -----------------------------------------------------------------------


def aim(obj, target) -> None:
    obj.rotation_mode = "QUATERNION"
    direction = Vector(target) - obj.location
    obj.rotation_quaternion = direction.to_track_quat("-Z", "Y")


def make_light(name: str, kind: str, colour, energy: float) -> bpy.types.Light:
    light = bpy.data.lights.new(name, kind)
    light.color = colour
    light.energy = energy
    return light


def mark_shadows(obj, casts: bool, radius: float) -> None:
    obj["castsShadows"] = casts
    obj["shadowRadius"] = radius


def watts_for_candela(candela: float) -> float:
    return candela * 4.0 * math.pi / LUMENS_PER_WATT


def watts_for_nits(nits: float, area: float) -> float:
    return nits * math.pi * area / LUMENS_PER_WATT


def chain_mesh(m: Materials, length: float) -> bpy.types.Mesh:
    """Oval links hanging from the origin, every other one turned, ending in a
    hook ring at -length."""
    b = iron_builder(CAST)
    pitch = 0.062
    count = round(length / pitch)
    pitch = length / count
    for k in range(count):
        centre = -(k + 0.5) * pitch
        turn = turned(math.pi / 2 * (k % 2))
        outline = []
        for s in range(10):
            angle = TAU * s / 10
            outline.append(turn @ Vector((0.017 * math.cos(angle), 0.0, centre
                                          + (pitch * 0.5 + 0.007) * math.sin(angle))))
        b.sweep(outline, round_section(0.0045, 4), turn @ Vector((0, 1, 0)),
                closed=True, smooth=True)
    b.use(GILT)
    b.lathe([(0.0, -0.05), (0.035, -0.04), (0.055, -0.01), (0.060, 0.02)], 16)
    return make_mesh("LanternChain", b, m.iron)


LAMP_SIDES = 6


def lamp_ring(radius: float, z: float):
    return [Vector((radius * math.cos(TAU * k / LAMP_SIDES),
                    radius * math.sin(TAU * k / LAMP_SIDES), z))
            for k in range(LAMP_SIDES)]


def lamp_frame_mesh(m: Materials) -> bpy.types.Mesh:
    """A six-sided lantern hanging from the origin: crown, cap, tapering
    leaded sides, scrolls at the corners and a drop below."""
    b = iron_builder()
    top, bottom = lamp_ring(0.215, -0.30), lamp_ring(0.135, -0.74)
    for ring, size in ((top, 0.026), (bottom, 0.022)):
        for k in range(LAMP_SIDES):
            b.sweep([ring[k], ring[(k + 1) % LAMP_SIDES]], flat(size, size), (0, 0, 1))
    for k in range(LAMP_SIDES):
        j = (k + 1) % LAMP_SIDES
        out = (top[k] - Vector((0, 0, top[k].z))).normalized()
        b.sweep([top[k], bottom[k]], flat(0.020, 0.020), out)
        middle_top, middle_low = (top[k] + top[j]) / 2, (bottom[k] + bottom[j]) / 2
        b.sweep([middle_top, middle_low], flat(0.007, 0.010), out)
        for t in (0.28, 0.74):
            b.sweep([top[k].lerp(bottom[k], t), top[j].lerp(bottom[j], t)],
                    flat(0.007, 0.010), (0, 0, 1))
        scrolls = Filigree(b, 0.018, 0.007, turned(TAU * k / LAMP_SIDES))
        scrolls.volute((0.262, -0.245), 0.050, math.radians(200), 1.5, 20)
        scrolls.volute((0.158, -0.778), 0.040, math.radians(118), -1.4, 16)
        scrolls.bar(bezier([(0.03, -0.05), (0.16, -0.09), (0.215, -0.23)], 10))
        b.use(TRIM)
    b.use(CAST)
    hexed = turned(0.0)
    b.lathe([(0.235, -0.30), (0.240, -0.285), (0.200, -0.255), (0.130, -0.215),
             (0.085, -0.185), (0.080, -0.150), (0.100, -0.140), (0.060, -0.105),
             (0.028, -0.080), (0.020, -0.045)], LAMP_SIDES, hexed)
    b.use(GILT)
    b.lathe([(0.0, -0.93), (0.016, -0.915), (0.026, -0.885), (0.014, -0.855),
             (0.022, -0.835), (0.060, -0.805), (0.100, -0.775), (0.140, -0.752)], 18)
    ring = [(0.028 * math.cos(TAU * s / 14), 0.0, -0.018 + 0.028 * math.sin(
        TAU * s / 14)) for s in range(14)]
    b.sweep(ring, round_section(0.006, 6), (0, 1, 0), closed=True, smooth=True)
    return make_mesh("LanternFrame", b, m.iron)


def lamp_glass_mesh(m: Materials) -> bpy.types.Mesh:
    b = Builder()
    top, bottom = lamp_ring(0.207, -0.312), lamp_ring(0.130, -0.732)
    for k in range(LAMP_SIDES):
        j = (k + 1) % LAMP_SIDES
        b.quad(bottom[k], bottom[j], top[j], top[k])
    b.use(1)
    b.lathe([(0.0, -0.645), (0.026, -0.635), (0.045, -0.595), (0.048, -0.55),
             (0.036, -0.495), (0.014, -0.455), (0.0, -0.44)], 18)
    return make_mesh("LanternGlass", b, [m.lantern_glass, m.mantle])


def build_lanterns(m: Materials) -> None:
    frame, glass = lamp_frame_mesh(m), lamp_glass_mesh(m)
    chain = chain_mesh(m, LANTERN_DROP)
    long_chain = chain_mesh(m, LANTERN_DROP - 0.3)
    hang = SPRING + math.sqrt((VAULT_RADIUS - 0.10) ** 2 - LANTERN_X ** 2)
    sites = [(f"Lantern_{side}{index + 1}", Vector((x, y, hang)), chain, LANTERN_DROP,
              1.0, LANTERN_CANDELA)
             for index, y in enumerate(LANTERN_FRAMES)
             for side, x in (("L", -LANTERN_X), ("R", LANTERN_X))]
    sites.append(("Lantern_Apse", Vector((0, NAVE_END, SPRING + VAULT_RADIUS - 0.10)),
                  long_chain, LANTERN_DROP - 0.3, 1.7, CHANDELIER_CANDELA))

    for index, (name, at, links, drop, size, candela) in enumerate(sites):
        pivot = place(name, None, Matrix.Translation(at))
        pivot.empty_display_size = 0.1
        place(f"{name}_Chain", links, parent=pivot)
        lamp = moved(0, 0, -drop) @ Matrix.Scale(size, 4)
        place(f"{name}_Frame", frame, lamp, pivot)
        place(f"{name}_Glass", glass, lamp, pivot)
        light = make_light(f"{name}_Light", "POINT", WARM, watts_for_candela(candela))
        light.shadow_soft_size = 0.05 * size
        lit = place(f"{name}_Light", light, moved(0, 0, -drop - 0.55 * size), pivot)
        mark_shadows(lit, name == "Lantern_Apse", 0.05 * size)
        LOOP.sway(pivot, RANDOM.uniform(0.8, 1.3), 7 + index % 2, index * 2.4)


def rect_light(name: str, colour, nits: float, size, location, target,
               casts: bool) -> None:
    """An area lamp for Blender, and the extras the renderer reads."""
    width, height = size
    light = make_light(name, "AREA", colour, watts_for_nits(nits, width * height))
    light.shape = "RECTANGLE"
    light.size, light.size_y = width, height
    obj = place(name, light, Matrix.Translation(location))
    aim(obj, target)
    obj["eacpRectLight"] = {"width": width, "height": height, "color": list(colour),
                            "intensity": nits}
    mark_shadows(obj, casts, 0.0)


def cloud_gaps_mesh() -> bpy.types.Mesh:
    """Broken cloud across the moon: a flat sheet over the house with ragged
    gaps, each letting one shaft through the vault onto the spot it is aimed
    at. It faces up and is single-sided, so from the house only its shadow
    shows."""
    rng = np.random.default_rng(5)
    cell, half = 0.16, (24.0, 32.0)
    lean = SKY_KEY_TRAVEL.xy * (CLOUD_Z / SKY_KEY_TRAVEL.z)
    columns, rows = (int(2 * extent / cell) for extent in half)
    xs = lean.x - half[0] + cell * np.arange(columns + 1)
    ys = lean.y - half[1] + cell * np.arange(rows + 1)
    solid = np.full((rows + 1, columns + 1), 9.0)
    garden = [(side * rng.uniform(11.0, 22.0), y + rng.uniform(-2.0, 2.0),
               rng.uniform(0.7, 1.5)) for side in (-1, 1) for y in range(-26, 27, 5)]

    for x, y, radius in (*CLOUD_GAPS, *garden):
        turn = rng.uniform(0, math.pi)
        px, py = np.meshgrid(xs - lean.x - x, ys - lean.y - y)
        qx = (px * math.cos(turn) + py * math.sin(turn)) / 1.35
        qy = (py * math.cos(turn) - px * math.sin(turn)) * 1.1
        angle = np.arctan2(qy, qx)
        edge = np.ones_like(angle)
        for wave in (2, 3, 5, 8, 13):
            edge += rng.uniform(0.05, 0.30) / math.sqrt(wave) \
                * np.cos(wave * angle + rng.uniform(0, TAU))
        solid = np.minimum(solid, np.hypot(qx, qy) - radius * edge)

    points, faces = [], []

    def polygon(corners):
        faces.append(range(len(points), len(points) + len(corners)))
        points.extend((x, y, CLOUD_Z) for x, y in corners)

    def outside_gaps(corners):
        kept = []
        for (p, a), (q, b) in zip(corners, corners[1:] + corners[:1]):
            if a > 0:
                kept.append(p)
            if (a > 0) != (b > 0):
                kept.append(tuple(np.add(p, np.subtract(q, p) * (a / (a - b)))))
        if len(kept) > 2:
            polygon(kept)

    whole = np.minimum(np.minimum(solid[:-1, :-1], solid[:-1, 1:]),
                       np.minimum(solid[1:, :-1], solid[1:, 1:])) > 0
    lap = 0.002
    for row in range(rows):
        low, high = ys[row], ys[row + 1]
        for full, run in itertools.groupby(range(columns), lambda i: whole[row, i]):
            run = list(run)
            if full:
                left, right = xs[run[0]], xs[run[-1] + 1]
                polygon([(left, low - lap), (right, low - lap),
                         (right, high + lap), (left, high + lap)])
                continue
            for i in run:
                sw, se = ((xs[i], low), solid[row, i]), ((xs[i + 1], low), solid[row, i + 1])
                nw = ((xs[i], high), solid[row + 1, i])
                ne = ((xs[i + 1], high), solid[row + 1, i + 1])
                outside_gaps([sw, se, ne])
                outside_gaps([sw, ne, nw])

    mesh = bpy.data.meshes.new("CloudGaps")
    mesh.from_pydata(points, [], faces)
    mesh.materials.append(make_material(
        "Cloud", (0.0, 0.0, 0.0), 1.0,
        inputs={"Emission Color": COOL, "Emission Strength": 0.2}))
    return mesh


def build_lights(m: Materials) -> None:
    sun = make_light("SkyKey", "SUN", COOL, SKY_KEY_LUX / LUMENS_PER_WATT)
    sun.angle = math.radians(2.0)
    key = place("SkyKey", sun, moved(8, 4, 14))
    aim(key, key.location + SKY_KEY_TRAVEL)
    mark_shadows(key, True, 0.02)
    place("CloudGaps", cloud_gaps_mesh())

    build_lanterns(m)
    door = NAVE_END + GORE_X - 0.14
    rect_light("DoorwayGlow", (1.0, 0.66, 0.36), DOORWAY_NITS, (1.45, 2.6),
               (0, door, 1.6), (0, door - 1.0, 1.5), True)
    rect_light("RidgeSky", COOL, RIDGE_NITS, (1.5, 18.0), (0, -2, LANTERN_TOP - 0.1),
               (0, -2, 0), False)
    rect_light("GableSky", COOL, GABLE_NITS, (6.0, 2.6), (0, NAVE_START + 0.12, 6.6),
               (0, NAVE_START + 1.12, 6.35), False)
    light_beds(m)


UPLIGHT_CANDELA = 5.0
PALM_SPOT_CANDELA = 95.0
CANDLE_CANDELA = 3.0
UPLIGHT_WARM = (1.0, 0.72, 0.42)


def light_beds(m: Materials) -> None:
    """A small warm lamp among the leaves of every aisle bed, and three
    shadow-casting spots looking up into palm crowns."""
    sites = [(side * (4.98 if index % 2 else 5.05), y)
             for side, rows in ((-1, (-9.0, -3.0, 6.0)), (1, (-9.0, -3.0, 6.0)))
             for index, y in enumerate(rows)]
    for index, (x, y) in enumerate(sites):
        light = make_light(f"BedUplight_{index + 1}", "POINT", UPLIGHT_WARM,
                           watts_for_candela(UPLIGHT_CANDELA))
        light.shadow_soft_size = 0.05
        mark_shadows(place(f"BedUplight_{index + 1}", light, moved(x, y, 1.05)), False,
                     0.05)

    b = PropBuilder()
    b.use(BRASS).lathe([(0.0, -0.13), (0.030, -0.125), (0.052, -0.09), (0.060, -0.02),
                        (0.064, 0.0), (0.058, 0.0), (0.050, -0.03), (0.0, -0.05)], 24)
    b.use(CAST).rod((0, 0, -0.32), (0, 0, -0.12), 0.012)
    housing = make_mesh("SpotHousing", b, m.props)
    for index, (at, target) in enumerate((((-2.85, 3.95, 0.56), (-2.35, 4.75, 4.6)),
                                          ((2.98, 3.76, 0.56), (2.35, 4.75, 4.6)),
                                          ((1.50, 10.25, 0.56), (2.05, 11.05, 4.4)))):
        name = f"PalmSpot_{index + 1}"
        light = make_light(name, "SPOT", UPLIGHT_WARM,
                           watts_for_candela(PALM_SPOT_CANDELA))
        light.spot_size, light.spot_blend = math.radians(58.0), 0.6
        light.shadow_soft_size = 0.03
        lamp = place(name, light, Matrix.Translation(at))
        aim(lamp, target)
        mark_shadows(lamp, True, 0.03)
        way = Vector(target) - Vector(at)
        place(f"{name}_Housing", housing, facing(Vector(at) - way.normalized() * 0.02, way))


def candle_light(name: str, at) -> None:
    light = make_light(name, "POINT", (1.0, 0.56, 0.22), watts_for_candela(CANDLE_CANDELA))
    light.shadow_soft_size = 0.01
    mark_shadows(place(name, light, Matrix.Translation(at)), False, 0.01)


# --- Camera and scene ---------------------------------------------------------------


def build_camera() -> None:
    camera = bpy.data.cameras.new("ConservatoryCamera")
    camera.sensor_fit = "VERTICAL"
    camera.angle_y = math.radians(CAMERA_HEIGHT_OF_VIEW)
    camera.clip_start = 0.05
    camera.clip_end = 120.0
    obj = place("ConservatoryCamera", camera, Matrix.Translation(CAMERA_EYE))
    aim(obj, CAMERA_TARGET)
    bpy.context.scene.camera = obj


def configure_scene() -> None:
    scene = bpy.context.scene
    scene.render.fps = FPS
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    scene.frame_start = 0
    scene.frame_end = LOOP_FRAMES
    scene.frame_set(0)

    world = bpy.data.worlds.new("BlueHour")
    world.color = (0.012, 0.024, 0.060)
    scene.world = world


# --- Export hooks -------------------------------------------------------------------


def read_glb(path: Path) -> tuple[dict, bytes]:
    data = path.read_bytes()
    json_length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + json_length])
    binary = b""
    offset = 20 + json_length

    if offset < len(data):
        binary_length = struct.unpack_from("<I", data, offset)[0]
        binary = data[offset + 8:offset + 8 + binary_length]

    return document, binary


def write_glb(path: Path, document: dict, binary: bytes) -> None:
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary += b"\0" * (-len(binary) % 4)
    length = 12 + 8 + len(text) + 8 + len(binary)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, length)
                     + struct.pack("<II", len(text), 0x4E4F534A) + text
                     + struct.pack("<II", len(binary), 0x004E4942) + binary)


def add_image(document: dict, binary: bytearray, name: str, data: bytes,
              sampler) -> int:
    binary.extend(b"\0" * (-len(binary) % 4))
    views = document.setdefault("bufferViews", [])
    views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
    binary.extend(data)
    images = document.setdefault("images", [])
    images.append({"name": name, "mimeType": "image/jpeg",
                   "bufferView": len(views) - 1})
    texture = {"source": len(images) - 1}
    if sampler is not None:
        texture["sampler"] = sampler
    textures = document.setdefault("textures", [])
    textures.append(texture)
    return len(textures) - 1


def use_extension(document: dict, name: str, required: bool = False) -> None:
    used = document.setdefault("extensionsUsed", [])
    if name not in used:
        used.append(name)
    if required:
        needed = document.setdefault("extensionsRequired", [])
        if name not in needed:
            needed.append(name)


def compact_buffer(document: dict, binary: bytes, dropped: set) -> bytes:
    """The binary without the dropped buffer views, the rest renumbered."""
    kept = []
    renumbered = {}
    compacted = bytearray()

    for index, view in enumerate(document["bufferViews"]):
        if index in dropped:
            continue
        start = view.get("byteOffset", 0)
        compacted.extend(b"\0" * (-len(compacted) % 4))
        renumbered[index] = len(kept)
        kept.append(dict(view, byteOffset=len(compacted)))
        compacted.extend(binary[start:start + view["byteLength"]])

    document["bufferViews"] = kept

    for accessor in document.get("accessors", []):
        if "bufferView" in accessor:
            accessor["bufferView"] = renumbered[accessor["bufferView"]]

    for image in document.get("images", []):
        if "bufferView" in image:
            image["bufferView"] = renumbered[image["bufferView"]]

    return bytes(compacted)


def replace_images_with_ktx2(document: dict, binary: bytearray) -> bytes:
    """Each texture set's JPEG becomes a KTX2 image encoded from the values
    worked out here, which its textures reach through KHR_texture_basisu."""
    images = document.get("images", [])
    views = document["bufferViews"]
    dropped = set()
    replaced = set()

    for index, image in enumerate(images):
        source = KTX2_SOURCES.get(image.get("name"))
        if source is None:
            continue
        data = encode_ktx2(*source)
        print(f"Conservatory.py: {image['name']} {source[0].shape[0]} px, "
              f"{len(data) / 1024:.0f} KB")
        dropped.add(image["bufferView"])
        binary.extend(b"\0" * (-len(binary) % 4))
        views.append({"buffer": 0, "byteOffset": len(binary),
                      "byteLength": len(data)})
        binary.extend(data)
        images[index] = {"name": image["name"], "mimeType": "image/ktx2",
                         "bufferView": len(views) - 1}
        replaced.add(index)

    missing = set(KTX2_SOURCES) - {images[index]["name"] for index in replaced}
    if missing:
        raise RuntimeError(f"no exported image for {sorted(missing)}")

    for texture in document.get("textures", []):
        if texture.get("source") in replaced:
            texture.setdefault("extensions", {})[BASISU_EXTENSION] = {
                "source": texture.pop("source")}

    use_extension(document, BASISU_EXTENSION, required=True)
    return compact_buffer(document, bytes(binary), dropped)


def add_float_accessor(document: dict, binary: bytearray, rows: list) -> int:
    values = np.asarray(rows, dtype="<f4")
    binary.extend(b"\0" * (-len(binary) % 4))
    views = document["bufferViews"]
    views.append({"buffer": 0, "byteOffset": len(binary),
                  "byteLength": values.nbytes})
    binary.extend(values.tobytes())
    accessors = document["accessors"]
    accessors.append({"bufferView": len(views) - 1, "componentType": 5126,
                      "count": len(values), "type": f"VEC{values.shape[1]}"})
    return len(accessors) - 1


def round_positions(document: dict, binary: bytearray, mesh: int) -> None:
    """An instanced mesh keeps float positions when the file is quantised:
    on POSITION_GRID they pack nearly as small."""
    for primitive in document["meshes"][mesh]["primitives"]:
        accessor = document["accessors"][primitive["attributes"]["POSITION"]]
        view = document["bufferViews"][accessor["bufferView"]]
        if view.get("byteStride", 12) != 12:
            continue
        offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        values = np.frombuffer(binary, "<f4", accessor["count"] * 3, offset)
        values = (np.rint(values * POSITION_GRID) / POSITION_GRID).astype("<f4")
        binary[offset:offset + values.nbytes] = values.tobytes()
        rows = values.reshape(-1, 3)
        accessor["min"] = rows.min(axis=0).tolist()
        accessor["max"] = rows.max(axis=0).tolist()


def instance_repeated_meshes(document: dict, binary: bytearray) -> None:
    """Root nodes showing one mesh, that neither move nor carry anything else,
    become a single EXT_mesh_gpu_instancing node: one draw per primitive, its
    instances still culled one by one."""
    nodes, scene = document["nodes"], document["scenes"][0]
    animated = {channel["target"].get("node")
                for animation in document.get("animations", [])
                for channel in animation["channels"]}
    plain = {"mesh", "name", "translation", "rotation", "scale"}
    sharing = {}
    for index in scene["nodes"]:
        node = nodes[index]
        if "mesh" in node and index not in animated and set(node) <= plain:
            sharing.setdefault(node["mesh"], []).append(index)

    removed = set()
    for mesh, members in sharing.items():
        if len(members) < INSTANCED_FROM:
            continue
        round_positions(document, binary, mesh)
        attributes = {
            attribute: add_float_accessor(
                document, binary, [nodes[i].get(key, rest) for i in members])
            for attribute, key, rest in (("TRANSLATION", "translation", [0, 0, 0]),
                                         ("ROTATION", "rotation", [0, 0, 0, 1]),
                                         ("SCALE", "scale", [1, 1, 1]))}
        nodes[members[0]] = {
            "name": document["meshes"][mesh]["name"] + "_Instances", "mesh": mesh,
            "extensions": {INSTANCING_EXTENSION: {"attributes": attributes}}}
        removed.update(members[1:])

    kept = [index for index in range(len(nodes)) if index not in removed]
    renumbered = {old: new for new, old in enumerate(kept)}
    document["nodes"] = [nodes[index] for index in kept]
    scene["nodes"] = [renumbered[i] for i in scene["nodes"] if i not in removed]
    for node in document["nodes"]:
        if "children" in node:
            node["children"] = [renumbered[i] for i in node["children"]]
    for animation in document.get("animations", []):
        for channel in animation["channels"]:
            if "node" in channel["target"]:
                channel["target"]["node"] = renumbered[channel["target"]["node"]]
    use_extension(document, INSTANCING_EXTENSION, required=True)


def add_conservatory_extensions(path: Path) -> None:
    """What Blender's exporter cannot write: the height maps, the foliage's
    diffuse transmission, the instanced duplicates and the KTX2 images."""
    document, binary = read_glb(path)
    binary = bytearray(binary)
    materials = {material["name"]: material
                 for material in document.get("materials", [])}

    for name, textures in HEIGHT_MAPS.items():
        material = materials[name]
        base = material["pbrMetallicRoughness"]["baseColorTexture"]
        sampler = document["textures"][base["index"]].get("sampler")
        index = add_image(document, binary, f"{textures.name}_Height",
                          textures.height_path.read_bytes(), sampler)
        info = {"index": index}
        if "texCoord" in base:
            info["texCoord"] = base["texCoord"]
        material.setdefault("extensions", {})[HEIGHT_EXTENSION] = {
            "heightTexture": info, "heightScale": textures.depth,
        }
        use_extension(document, HEIGHT_EXTENSION)

    for name in MASKED:
        materials[name]["alphaMode"] = "MASK"
        materials[name]["alphaCutoff"] = ALPHA_CUTOFF

    glows = {}
    for name, (factor, colour, textures) in DIFFUSE_TRANSMISSION.items():
        material = materials[name]
        tint = dict(material["pbrMetallicRoughness"]["baseColorTexture"])
        if textures is not None:
            if textures.name not in glows:
                sampler = document["textures"][tint["index"]].get("sampler")
                glows[textures.name] = add_image(
                    document, binary, f"{textures.name}_Glow",
                    textures.glow_path.read_bytes(), sampler)
            tint["index"] = glows[textures.name]
        material.setdefault("extensions", {})[DIFFUSE_TRANSMISSION_EXTENSION] = {
            "diffuseTransmissionFactor": factor,
            "diffuseTransmissionColorFactor": list(colour),
            "diffuseTransmissionColorTexture": tint,
        }
        use_extension(document, DIFFUSE_TRANSMISSION_EXTENSION)

    for name, (factor, thickness) in IRIDESCENCE.items():
        materials[name].setdefault("extensions", {})[IRIDESCENCE_EXTENSION] = {
            "iridescenceFactor": factor, "iridescenceIor": 1.56,
            "iridescenceThicknessMinimum": thickness,
            "iridescenceThicknessMaximum": thickness}
        use_extension(document, IRIDESCENCE_EXTENSION)
    for name, strength in ANISOTROPY.items():
        materials[name].setdefault("extensions", {})[ANISOTROPY_EXTENSION] = {
            "anisotropyStrength": strength}
        use_extension(document, ANISOTROPY_EXTENSION)

    instance_repeated_meshes(document, binary)
    binary = replace_images_with_ktx2(document, binary)
    document["buffers"][0]["byteLength"] = len(binary)
    write_glb(path, document, binary)


class ConservatoryExportHooks:
    ran = False

    def post_export_hook(self, export_settings):
        try:
            add_conservatory_extensions(Path(export_settings["gltf_filepath"]))
            ConservatoryExportHooks.ran = True
        except Exception:
            # The exporter would only log it, leaving a .glb without them.
            traceback.print_exc()
            sys.stdout.flush()
            sys.stderr.flush()
            os._exit(1)


def exporting_in_this_run() -> bool:
    return "--" in sys.argv and any(
        argument.endswith(".glb") for argument in sys.argv[sys.argv.index("--"):])


def check_hooks_ran() -> None:
    if exporting_in_this_run() and not ConservatoryExportHooks.ran:
        print("Conservatory.py: the glTF exporter never ran its hook, so the .glb "
              "has no height maps or KTX2 images", file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module: this
    script's hooks join them as a module of their own."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = ConservatoryExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


# --- Foliage --------------------------------------------------------------------------

(WAXY, SOFT, PETAL, BARK, MOSS, WIRE, CUT, CUT_WAXY, CUT_PETAL, VELVET,
 BRACT) = range(11)
GOLDEN_ANGLE = math.pi * (3.0 - math.sqrt(5.0))
UP = np.array([0.0, 0.0, 1.0])
# Positions lie on this grid (per metre): float bytes that end in zeros pack.
POSITION_GRID = 4096
LEAF_UV_GRID = 2048


def unit(vectors) -> np.ndarray:
    length = np.linalg.norm(vectors, axis=-1, keepdims=True)
    return vectors / np.maximum(length, 1e-9)


def outwards(azimuth) -> np.ndarray:
    azimuth = np.asarray(azimuth, dtype=float)
    return np.stack([np.cos(azimuth), np.sin(azimuth), np.zeros_like(azimuth)], -1)


def beside(azimuth) -> np.ndarray:
    """The right-hand side of a leaf heading out at azimuth, its face up."""
    azimuth = np.asarray(azimuth, dtype=float)
    return np.stack([np.sin(azimuth), -np.cos(azimuth), np.zeros_like(azimuth)], -1)


def ahead_of(points) -> np.ndarray:
    return unit(np.gradient(points, axis=-2))


def sampled(values, t) -> np.ndarray:
    """A curve's rows at t, 0 to 1 along it."""
    grid = np.linspace(0.0, 1.0, len(values))
    return np.stack([np.interp(t, grid, values[:, k])
                     for k in range(values.shape[1])], -1)


def arches(base, azimuth, length, start, end, steps: int, power: float = 1.0,
           drift=0.0):
    """Curves leaving base at the polar angle start from the vertical, bending
    over to end. Returns their points (m, steps + 1, 3) and sides."""
    azimuth, length, start, end, drift = np.broadcast_arrays(
        *(np.atleast_1d(np.asarray(v, dtype=float))
          for v in (azimuth, length, start, end, drift)))
    t = (np.arange(steps) + 0.5) / steps
    polar = start[:, None] + (end - start)[:, None] * t ** power
    heading = azimuth[:, None] + drift[:, None] * t
    stride = outwards(heading) * np.sin(polar)[..., None] \
        + UP * np.cos(polar)[..., None]
    stride = np.concatenate([np.zeros((len(azimuth), 1, 3)),
                             np.cumsum(stride, axis=1)], axis=1)
    points = stride * (length / steps)[:, None, None] \
        + np.atleast_2d(np.asarray(base, dtype=float))[:, None, :]
    sides = beside(azimuth[:, None] + drift[:, None] * np.linspace(0, 1, steps + 1))
    return points, sides


def kept_within(reach, azimuth, *curves):
    """Curves of the same leaves shrunk about the z axis until none reaches
    further out than reach(azimuth); returns them and each leaf's scale."""
    extent = np.max([np.linalg.norm(c[..., :2], axis=-1).max(axis=1) for c in curves],
                    axis=0)
    allowed = np.array([reach(a) for a in np.atleast_1d(azimuth)])
    scale = np.minimum(1.0, allowed / np.maximum(extent, 1e-6))
    return [c * scale[:, None, None] for c in curves], scale


def ovate(t):
    return np.maximum(np.sin(np.pi * t ** 0.62) ** 0.85, 0.02)


def lance(t):
    return np.maximum(np.sin(np.pi * t ** 0.8) ** 0.9, 0.02)


def strap(t):
    return np.maximum(np.minimum(1.0, 0.55 + 3.0 * t) * (1.0 - t ** 4) ** 0.8, 0.02)


def heart(t):
    shoulder = np.clip((0.26 - t) / 0.26, 0.0, 1.0)
    taper = np.clip((t - 0.26) / 0.74, 0.0, 1.0)
    return np.maximum(np.sqrt(1.0 - 0.80 * shoulder ** 2)
                      * (1.0 - taper ** 1.7) ** 1.12, 0.02)


def spoon(t):
    return np.maximum((0.12 + 0.88 * step(t, 0.1, 0.65))
                      * (1.0 - step(t, 0.72, 1.0) ** 1.4), 0.03)


def ivy(t):
    return np.interp(t, *IVY_ENVELOPE)


def mallow(t):
    return np.maximum(np.minimum(1.0, 0.16 + 1.15 * t ** 0.9)
                      * (1.0 - np.maximum(t - 0.62, 0.0) ** 2 * 4.2), 0.02)


def moth(t):
    return np.maximum(np.sin(np.pi * np.clip(0.06 + 0.90 * t ** 0.85, 0, 1)) ** 0.62,
                      0.05)


def tongue(t):
    return np.interp(t, (0.0, 0.15, 0.32, 0.45, 0.60, 0.80, 0.93, 1.0),
                     (0.40, 0.95, 1.00, 0.66, 0.62, 0.92, 0.74, 0.30))


def pinna(t):
    return np.interp(t, (0.0, 0.10, 0.40, 0.70, 0.90, 1.0),
                     (0.72, 0.95, 1.00, 0.72, 0.34, 0.08))


def stem_of(slot: int):
    """The slot and cell of the stalks of a plant with leaves in slot."""
    return (WAXY, STALK) if slot in (WAXY, CUT_WAXY) else (SOFT, SOFT_STALK)


class Foliage:
    """Leaves, stems and petals gathered as arrays, one mesh for a plant.
    Leaves are single surfaces, creased at the midrib, for the double-sided
    materials; stems take the atlas' stalk cell."""

    def __init__(self):
        self.points, self.uvs, self.faces, self.slots = [], [], [], []
        self.count = 0

    def add(self, points, uvs, faces, slot: int) -> None:
        self.points.append(points.reshape(-1, 3))
        self.uvs.append(uvs.reshape(-1, 2))
        self.faces.extend((faces + self.count).tolist())
        self.slots.append(np.full(len(faces), slot))
        self.count += len(self.points[-1])

    def grids(self, points, uvs, slot: int) -> None:
        """points (m, rows, columns, 3): sheets facing columns x rows."""
        m, rows, columns = points.shape[:3]
        index = np.arange(rows * columns).reshape(rows, columns)
        quads = np.stack([index[:-1, :-1], index[:-1, 1:], index[1:, 1:],
                          index[1:, :-1]], -1).reshape(-1, 4)
        faces = (quads[None] + np.arange(m)[:, None, None] * rows * columns)
        self.add(points, np.broadcast_to(uvs, (m, rows, columns, 2)),
                 faces.reshape(-1, 4), slot)

    @staticmethod
    def cell_uvs(cell, s, t) -> np.ndarray:
        """cell (m,) or one, with s and t shaped (m or 1, rows, columns)."""
        cell = np.atleast_1d(np.asarray(cell))[:, None, None]
        s, t, cell = np.broadcast_arrays(s, t, cell)
        x, y, w, h = np.moveaxis(LEAF_AREAS[cell], -1, 0)
        u = x + w * (0.5 + 0.47 * s)
        v = y + h * (0.03 + 0.94 * np.clip(t, 0.0, 1.0))
        return np.stack([u, v], -1)

    def blades(self, points, sides, widths, cell, slot: int, across: int = 2,
               fold: float = 0.25, curl: float = 0.0, ripple: float = 0.0,
               waves: float = 2.0, lobe: float = 0.0, twist=0.0, rng=None,
               stations=None):
        """One leaf along every curve: widths its half width at each point,
        fold the crease's angle, curl the margins' droop, ripple their waves,
        lobe how far the base reaches back past the stalk, stations where along
        the leaf the points are when they are not even."""
        m, n = points.shape[:2]
        t = np.linspace(0, 1, n) if stations is None else stations
        s = np.linspace(-1, 1, across + 1)
        ahead = ahead_of(points)
        up = unit(np.cross(sides, ahead))
        sides = unit(np.cross(ahead, up))
        turn = (np.broadcast_to(np.asarray(twist, dtype=float), (m,))[:, None]
                * t)[..., None]
        sides, up = (sides * np.cos(turn) + up * np.sin(turn),
                     up * np.cos(turn) - sides * np.sin(turn))
        phase = rng.uniform(0, TAU, m) if rng is not None else np.zeros(m)
        wave = np.sin(waves * TAU * t[None, :, None] + phase[:, None, None] + 1.7 * s)
        wide = widths[..., None]
        out = wide * s * math.cos(fold)
        channel = np.abs(s) if across < 4 else (np.sqrt(s ** 2 + 0.09) - 0.3) / 0.744
        lift = wide * (channel * math.sin(fold) - curl * s ** 2
                       + ripple * s ** 2 * wave)
        length = np.linalg.norm(np.diff(points, axis=1), axis=-1).sum(axis=1)
        back = lobe * np.abs(s) ** 1.5 * (1 - t[:, None]) ** 2 * length[:, None, None]
        sheet = points[:, :, None] + sides[:, :, None] * out[..., None] \
            + up[:, :, None] * lift[..., None] - ahead[:, :, None] * back[..., None]
        self.grids(sheet, self.cell_uvs(cell, s[None, None], t[None, :, None]), slot)

    def lobed(self, points, sides, half: float, profile, lobes: int, slant,
              gaps, cell: int, slot: int, rng, columns: int = 6, fold: float = 0.18,
              curl: float = 0.10, loose: float = 0.12, rise: float = 0.0):
        """A big leaf torn or cut along its side veins. gaps(s) is how much of
        a lobe's width is missing at s; loose how far lobes hang apart."""
        ahead = ahead_of(points)
        up = unit(np.cross(sides, ahead))
        length = np.linalg.norm(np.diff(points, axis=0), axis=-1).sum()
        edges = np.linspace(0.0, 1.0, lobes + 1)
        edges[1:-1] += rng.uniform(-0.22, 0.22, lobes - 1) / lobes
        middle = (edges[1:] + edges[:-1]) / 2
        spread = (edges[1:] - edges[:-1]) / 2
        e = np.array([-1.0, 0.0, 1.0])[None, :, None]
        for sign in (-1, 1):
            s = np.linspace(0.0, 1.0, columns + 1)
            if sign < 0:
                s = s[::-1]
            keep = 1.0 - gaps(s)[None, None]
            lean = (slant(middle) if callable(slant) else np.full(lobes, slant))
            t = middle[:, None, None] + e * spread[:, None, None] * keep \
                + lean[:, None, None] * s ** 1.3
            wide = half * profile(np.clip(middle[:, None] + e[0, :, 0] * spread[:, None]
                                          * 0.9, 0.0, 1.0))[..., None] * (1 - 0.07 * e ** 2)
            hang = rng.normal(0.0, loose, lobes)[:, None, None]
            spine = sampled(points, np.clip(t, 0, 1))
            tangent = sampled(ahead, np.clip(t, 0, 1))
            spine = spine + tangent * (length * (np.minimum(t, 0)
                                                 + np.maximum(t - 1, 0)))[..., None]
            lift = wide * (s * math.sin(fold) - (curl + hang) * s ** 2
                           + rise * (1 - np.abs(e)) * s * keep)
            sheet = spine + sampled(sides, np.clip(t, 0, 1)) \
                * (sign * wide * s * math.cos(fold))[..., None] \
                + sampled(up, np.clip(t, 0, 1)) * lift[..., None]
            self.grids(sheet, self.cell_uvs(cell, sign * s[None, None], t), slot)

    def tubes(self, points, radii, corners: int, slot: int, cell: int = None,
              tile: float = 0.5) -> None:
        """Round stems along curves (m, n, 3), radii (m, n)."""
        m, n = points.shape[:2]
        ahead = ahead_of(points)
        chord = unit(points[:, -1] - points[:, 0])
        hint = np.where(np.abs(chord[:, 2:]) > 0.8, [[1.0, 0.0, 0.0]], [[0.0, 0.0, 1.0]])
        first = unit(np.cross(np.broadcast_to(hint[:, None], points.shape), ahead))
        second = np.cross(ahead, first)
        angle = np.linspace(0, TAU, corners + 1)
        ring = first[:, :, None] * np.cos(angle)[:, None] \
            + second[:, :, None] * np.sin(angle)[:, None]
        sheet = points[:, :, None] + ring * np.broadcast_to(radii, (m, n))[..., None, None]
        along = np.concatenate([np.zeros((m, 1)), np.cumsum(np.linalg.norm(
            np.diff(points, axis=1), axis=-1), axis=1)], axis=1)
        if cell is None:
            girth = max(1, round(TAU * float(np.mean(radii)) / tile))
            uvs = np.stack(np.broadcast_arrays(angle / TAU * girth,
                                               along[..., None] / tile), -1)
        else:
            t = 1.0 - np.abs(np.mod(along / 0.5, 2.0) - 1.0)
            uvs = self.cell_uvs(cell, np.linspace(-1, 1, corners + 1)[None, None],
                                t[..., None])
        self.grids(sheet, uvs, slot)

    def kites(self, base, heading, side, length, width, cell, slot: int,
              crease: float = 0.18, full: bool = False) -> None:
        """Tiny leaflets: two triangles creased along the midrib, or, full,
        four with a rounder outline."""
        length, width = (np.broadcast_to(np.asarray(v, dtype=float), len(base))[:, None]
                         for v in (length, width))
        up = unit(np.cross(side, heading))
        shoulder = base + heading * length * 0.42 + up * width * crease * 2
        corners = [base, shoulder + side * width, base + heading * length,
                   shoulder - side * width]
        places = [(0.0, 0.0), (0.9, 0.42), (0.0, 1.0), (-0.9, 0.42)]
        faces = [(0, 1, 2), (0, 2, 3)]
        if full:
            far = base + heading * length * 0.76 + up * width * crease * 1.2
            corners = [base, shoulder + side * width, far + side * width * 0.72,
                       base + heading * length, far - side * width * 0.72,
                       shoulder - side * width]
            places = [(0.0, 0.0), (0.9, 0.42), (0.65, 0.76), (0.0, 1.0),
                      (-0.65, 0.76), (-0.9, 0.42)]
            faces = [(0, 1, 2), (0, 2, 3), (0, 3, 4), (0, 4, 5)]
        each = len(corners)
        s, t = np.array(places).T
        uvs = np.broadcast_to(self.cell_uvs(cell, s[None, None], t[None, None])[:, 0],
                              (len(base), each, 2))
        index = np.array(faces)[None] + np.arange(len(base))[:, None, None] * each
        self.add(np.stack(corners, 1), uvs, index.reshape(-1, 3), slot)

    def blob(self, centre, radii, rows: int, columns: int, slot: int, tile: float,
             power: float = 1.0, bumps: float = 0.0, low: float = -1.0,
             phase: float = 0.0) -> None:
        """A bumpy superellipsoid, from height low (-1 the bottom) up."""
        polar = np.linspace(math.acos(max(low, -0.9999)), 1e-7, rows + 1)[:, None]
        angle = np.linspace(0, TAU, columns + 1)[None]
        flat_out = lambda v: np.sign(v) * np.abs(v) ** power
        shape = np.stack(np.broadcast_arrays(
            flat_out(np.sin(polar)) * flat_out(np.cos(angle)),
            flat_out(np.sin(polar)) * flat_out(np.sin(angle)),
            flat_out(np.cos(polar))), -1)
        sheet = shape * np.asarray(radii, dtype=float)
        swell = (np.sin(sheet[..., 0] * 9.1 + phase) * np.sin(sheet[..., 1] * 8.3 + 1.0)
                 + 0.7 * np.sin(sheet[..., 2] * 11.0 + sheet[..., 0] * 5.0 + phase))
        sheet = sheet + unit(shape) * (bumps * swell)[..., None]
        reach = float(max(radii))
        uvs = np.stack(np.broadcast_arrays(
            angle / TAU * max(1, round(TAU * reach / tile)),
            -polar * reach / tile), -1)
        self.grids((sheet + np.asarray(centre))[None], uvs[None], slot)

    def triangles(self) -> int:
        return sum(len(face) - 2 for face in self.faces)

    def mesh(self, name: str, materials, grid: int = POSITION_GRID) -> bpy.types.Mesh:
        points = np.rint(np.concatenate(self.points) * grid) / grid
        uvs = np.rint(np.concatenate(self.uvs) * LEAF_UV_GRID) / LEAF_UV_GRID
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(points.tolist(), [], self.faces, shade_flat=False)
        corners = np.empty(len(mesh.loops), dtype=np.int32)
        mesh.loops.foreach_get("vertex_index", corners)
        layer = mesh.uv_layers.new(name="UVMap")
        layer.data.foreach_set("uv", uvs[corners].astype(np.float32).ravel())
        mesh.polygons.foreach_set("material_index",
                                  np.concatenate(self.slots).astype(np.int32))
        for material in materials:
            mesh.materials.append(material)
        mesh.update()
        return mesh


def basis_along(axis) -> np.ndarray:
    """Rows x, y, z of a frame whose z is axis."""
    z = unit(np.asarray(axis, dtype=float))
    x = unit(np.cross([0.0, 0.0, 1.0] if abs(z[2]) < 0.9 else [1.0, 0.0, 0.0], z))
    return np.stack([x, np.cross(z, x), z])


# The cell of the paler young pinnae towards the tip of a frond of each.
FRESHER = {CUT_FERN: CUT_FERN_LIGHT, CUT_FERN_LIGHT: CUT_FERN,
           CUT_FERN_DARK: CUT_FERN, CUT_TREE_FERN: CUT_FERN, CUT_FERN_OLD: CUT_TREE_FERN}


def fern_frond(f: Foliage,points, side, pairs: int, half: float, cell: int,
               stalk: int, rng, thick: float = 0.007, steps: int = 4) -> None:
    """A frond along points: pinnae either side of the rachis, each a curved
    blade as wide as the cut-out pinnules on it, and one more at the tip."""
    count = len(points)
    f.tubes(points[None], (thick * (1.0 - 0.85 * np.linspace(0, 1, count)))[None], 4,
            SOFT, stalk)
    ahead = ahead_of(points)
    sides = np.broadcast_to(side, points.shape)
    face = unit(np.cross(sides, ahead))
    span = float(np.linalg.norm(np.diff(points, axis=0), axis=-1).sum())
    t = np.linspace(0.13, 0.975, pairs)
    reach = half * np.maximum(np.sin(np.pi * t ** 0.72), 0.09) ** 0.75
    u = np.linspace(0.0, 1.0, steps + 1)
    base, along = sampled(points, t), unit(sampled(ahead, t))
    up = unit(sampled(face, t))
    across = unit(np.cross(along, up))
    for sign in (-1, 1):
        stray = rng.normal(0.0, 1.0, (4, pairs))
        gust = np.sin(t * rng.uniform(5.0, 11.0) + rng.uniform(0, TAU))
        heading = unit(across * sign * 0.92
                       + along * (0.30 + 0.35 * t + 0.07 * stray[0])[:, None]
                       + up * (0.16 + 0.07 * stray[1] + 0.06 * gust)[:, None])
        length = reach * np.clip(0.97 + 0.07 * stray[2] + 0.05 * gust, 0.76, 1.12)
        droop = np.clip(0.27 + 0.10 * stray[3] - 0.10 * gust, 0.05, 0.58)[:, None] \
            * length[:, None] * u ** 2
        sweep = 0.12 * length[:, None] * u ** 2
        curves = base[:, None] + heading[:, None] * (length[:, None] * u)[..., None] \
            - UP * droop[..., None] + along[:, None] * sweep[..., None]
        breadth = np.minimum(0.60 * span * 0.845 / (pairs - 1), 0.22 * length)
        sides = np.broadcast_to(unit(np.cross(heading, up))[:, None], curves.shape)
        breadth = breadth * rng.uniform(0.86, 1.10, pairs)
        fresh = rng.uniform(0.0, 1.0, pairs) < 0.06 + 0.50 * t ** 3
        f.blades(curves, sides, breadth[:, None] * pinna(u),
                 np.where(fresh, FRESHER.get(cell, cell), cell), CUT, fold=0.16,
                 curl=0.10, twist=0.10 * gust + rng.normal(0.0, 0.24, pairs))
    tail = np.linspace(0.93, 1.0, 4)
    end = sampled(points, tail) + along[-1] * (np.linspace(0, 0.05, 4) * span)[:, None]
    f.blades(end[None], np.broadcast_to(side, (1, 4, 3)),
             0.022 * span * pinna(np.linspace(0, 1, 4))[None], cell, CUT)


def fiddlehead(f: Foliage, azimuth: float, height: float, rng) -> None:
    turn = np.linspace(0, 1, 26)
    coil = np.linspace(0, TAU * 1.6, 26)
    points = [np.zeros(3)]
    for t, angle in zip(turn[1:], np.maximum(coil - TAU * 0.55, 0) * 1.6):
        stride = outwards(azimuth) * math.sin(0.12 + angle) + UP * math.cos(0.12 + angle)
        points.append(points[-1] + stride * height / 15 * (1.0 - 0.80 * t))
    f.tubes(np.array(points)[None], (0.013 * (1.0 - 0.6 * turn))[None], 6, SOFT,
            FIDDLEHEAD)


def fern_mesh(m: Materials, rng, name: str, fronds: int, length: float, cell: int,
              pairs: int = 24, trunk: float = 0.0, reach=None) -> bpy.types.Mesh:
    f = Foliage()
    top = np.zeros(3)
    if trunk > 0.0:
        height = np.linspace(0, 1, 34)
        curve = np.stack([-0.10 * height ** 2, 0.03 * np.sin(height * 3), height * trunk
                          - 0.05], -1)
        shaggy = 0.085 + 0.045 * (1 - height) ** 3 + 0.012 * np.sin(height * 70) \
            + 0.02 * height ** 6
        f.tubes(curve[None], shaggy[None], 14, BARK)
        top = curve[-1]
        stubs = 46
        t = rng.uniform(0.25, 1.0, stubs)
        around = np.arange(stubs) * GOLDEN_ANGLE
        foot = sampled(curve, t) + outwards(around) * 0.08
        stub, _ = arches(foot, around, 0.13, 0.5, 0.95, 2)
        f.tubes(stub, np.array([[0.014, 0.012, 0.005]]), 5, SOFT, FIDDLEHEAD)
    k = np.arange(fronds)
    age = (k + 0.5) / fronds
    azimuth = k * GOLDEN_ANGLE + rng.normal(0, 0.12, fronds)
    lengths = length * (0.72 + 0.34 * np.sin(age * 2.4)) * rng.uniform(0.9, 1.1, fronds)
    base = outwards(azimuth) * 0.03
    curves, _ = arches(base, azimuth, lengths, 0.18 + 0.75 * age, 1.25 + 0.85 * age, 13,
                       0.9, rng.normal(0, 0.16, fronds))
    scale = np.ones(fronds)
    if reach is not None:
        (curves,), scale = kept_within(reach, azimuth, curves)
    for i in range(fronds):
        fern_frond(f, curves[i] + top, beside(azimuth[i]), pairs,
                   lengths[i] * scale[i] * (0.24 if trunk else 0.20),
                   CUT_FERN_OLD if age[i] > 0.9 else cell,
                   FIDDLEHEAD if trunk else SOFT_STALK, rng,
                   0.011 if trunk else 0.0036, 6 if trunk else 4)
    for _ in range(3 if trunk else 2):
        g = Foliage()
        fiddlehead(g, rng.uniform(0, TAU), 0.42 if trunk else length * 0.45, rng)
        f.add(g.points[0] + top + rng.normal(0, 0.02, 3) * (1, 1, 0), g.uvs[0],
              np.array(g.faces), SOFT)
    return f.mesh(name, m.planting, 2048)


def palm_frond(f: Foliage, points, side, leaflets: int, longest: float, wide: float,
               cells_used, rng, vee: float = 0.35) -> None:
    count = len(points)
    f.tubes(points[None], (0.017 * (1.0 - 0.86 * np.linspace(0, 1, count)))[None], 5,
            WAXY, STALK)
    ahead = ahead_of(points)
    face = unit(np.cross(np.broadcast_to(side, points.shape), ahead))
    t = np.linspace(0.20, 0.995, leaflets)
    along, up = unit(sampled(ahead, t)), unit(sampled(face, t))
    across = unit(np.cross(along, up))
    u = np.linspace(0, 1, 6)
    for sign in (-1, 1):
        shift = np.clip(t + rng.normal(0, 0.003, leaflets), 0, 1)
        length = longest * np.maximum(np.sin(np.pi * (0.14 + 0.80 * t)), 0.1) ** 0.7 \
            * rng.uniform(0.9, 1.08, leaflets)
        heading = unit(across * sign + along * (0.45 + 0.9 * t ** 2)[:, None]
                       + up * (vee + rng.normal(0, 0.07, leaflets))[:, None])
        fall = rng.uniform(0.30, 0.52, leaflets)
        curves = sampled(points, shift)[:, None] \
            + heading[:, None] * (length[:, None] * u)[..., None] \
            - UP * (fall[:, None] * length[:, None] * u ** 2.2)[..., None]
        sides = np.broadcast_to(unit(np.cross(heading, up))[:, None], curves.shape)
        f.blades(curves, sides, wide * np.sqrt(length / longest)[:, None]
                 * np.maximum((0.35 + 0.65 * step(u, -0.1, 0.45)) * (1 - u ** 2.6), 0.03),
                 rng.choice(cells_used, leaflets), WAXY, fold=0.42)


def ringed_trunk(f: Foliage, height: float, radius: float, lean: float, rings: int):
    t = np.linspace(0, 1, rings * 4 + 1)
    curve = np.stack([lean * t ** 1.8, 0.05 * np.sin(t * 4.0), height * t - 0.06], -1)
    ridge = np.mod(t * rings, 1.0)
    radii = radius * (1.0 + 0.55 * np.exp(-t * height / 0.16) - 0.16 * t) \
        * (1.0 + 0.10 * np.exp(-((ridge - 0.5) / 0.18) ** 2))
    f.tubes(curve[None], radii[None], 16, BARK)
    return curve[-1], unit(curve[-1] - curve[-5])


def palm_mesh(m: Materials, rng, name: str, height: float, fronds: int,
              length: float, leaflets: int, lean: float = 0.0, radius: float = 0.085,
              reach=None, dates: bool = False) -> bpy.types.Mesh:
    f = Foliage()
    top = np.zeros(3)
    if height > 0.0:
        top, _ = ringed_trunk(f, height, radius, lean, round(height / 0.105))
        shaft = np.linspace(0, 1, 9)
        sleeve = np.stack([top[0] + 0.05 * lean * shaft, 0 * shaft + top[1],
                           top[2] - 0.02 + 0.62 * shaft], -1)
        f.tubes(sleeve[None], (radius * np.interp(
            shaft, [0, 0.12, 0.5, 1], [0.95, 1.12, 0.84, 0.42]))[None], 14, WAXY, STALK)
        top = sleeve[-1] - (0, 0, 0.08)
    k = np.arange(fronds)
    age = (k + 0.5) / fronds
    azimuth = k * GOLDEN_ANGLE + rng.normal(0, 0.10, fronds)
    lengths = length * (0.80 + 0.25 * np.sin(age * 2.6)) * rng.uniform(0.94, 1.06, fronds)
    curves, _ = arches(outwards(azimuth) * 0.03, azimuth, lengths, 0.10 + 1.0 * age,
                       1.15 + 1.05 * age, 15, 1.15, rng.normal(0, 0.14, fronds))
    scale = np.ones(fronds)
    if reach is not None:
        (curves,), scale = kept_within(reach, azimuth, curves)
    for i in range(fronds):
        old = age[i] > 0.86
        palm_frond(f, curves[i] + top, beside(azimuth[i]), leaflets,
                   lengths[i] * scale[i] * 0.29, 0.019 * scale[i] ** 0.5 * length / 1.9,
                   [PALM_WARM] if old else [PALM, PALM, PALM, PALM_WARM], rng)
    if dates:
        around = rng.uniform(0, TAU, 5)
        sprays, _ = arches(np.repeat([top - (0, 0, 0.50)], 5, 0), around, 0.55, 1.1,
                           2.8, 8)
        f.tubes(sprays, 0.008 * np.ones((1, 9)), 5, WAXY, STALK)
        berries = np.concatenate([sampled(s, rng.uniform(0.35, 1.0, 34)) for s in sprays])
        berries += rng.normal(0, 0.028, berries.shape)
        way = unit(rng.normal(size=berries.shape))
        for turn in (0, 1):
            across = unit(np.cross(way, outwards(np.full(len(way), 1.7 * turn))
                                   + (0, 0, 0.3)))
            f.kites(berries, way, across, 0.030, 0.013, SEPAL_ORANGE, PETAL, full=True,
                    crease=0.6)
    return f.mesh(name, m.planting)


def fan_palm_mesh(m: Materials, rng, name: str, height: float, fans: int,
                  stalk: float, size: float, reach) -> bpy.types.Mesh:
    f = Foliage()
    top = np.zeros(3)
    if height > 0.0:
        top, _ = ringed_trunk(f, height, 0.075, -0.06, round(height / 0.08))
    k = np.arange(fans)
    age = (k + 0.5) / fans
    azimuth = k * GOLDEN_ANGLE + rng.normal(0, 0.15, fans)
    stalks, _ = arches(outwards(azimuth) * 0.03, azimuth, stalk * rng.uniform(
        0.8, 1.15, fans), 0.12 + 0.85 * age, 0.35 + 1.25 * age, 8)
    allowed = lambda a: max(0.12, reach(a) - 0.62 * size)
    (stalks,), _ = kept_within(allowed, azimuth, stalks)
    f.tubes(stalks + top, np.linspace(0.013, 0.007, 9)[None], 5, WAXY, STALK)
    segments = 26
    spread = np.linspace(-2.35, 2.35, segments)
    u = np.linspace(0, 1, 7)
    for i in range(fans):
        hub = stalks[i][-1] + top
        along = unit(ahead_of(stalks[i])[-1] + outwards(azimuth[i]) * 0.55)
        side = beside(azimuth[i])
        face = unit(np.cross(side, along))
        room = min(1.0, reach(azimuth[i]) / (np.linalg.norm(hub[:2]) + 0.8 * size))
        heading = unit(along * np.cos(spread)[:, None] + side * np.sin(spread)[:, None]
                       + face * 0.28)
        length = size * room * (0.78 + 0.22 * np.cos(spread * 0.75)) \
            * rng.uniform(0.95, 1.05, segments)
        curves = hub + heading[:, None] * (length[:, None] * u)[..., None] \
            - UP * (0.42 * length[:, None] * u ** 3.2)[..., None]
        sides = np.broadcast_to(unit(np.cross(heading, face))[:, None], curves.shape)
        joined = math.tan((spread[1] - spread[0]) / 2) * 1.02
        widths = length[:, None] * np.maximum(
            joined * np.minimum(u, 0.5) * (1 - step(u, 0.5, 1.02)), 0.0016)
        f.blades(curves, sides, widths,
                 PALM_WARM if age[i] > 0.85 else PALM, WAXY, fold=0.50)
    return f.mesh(name, m.planting)


def torn(s):
    return 0.05 + 0.10 * step(s, 0.35, 1.0)


def banana_mesh(m: Materials, rng, name: str, height: float, leaves: int,
                length: float, reach) -> bpy.types.Mesh:
    f = Foliage()
    t = np.linspace(0, 1, 12)
    curve = np.stack([-0.05 * t ** 2, 0.03 * t, height * t - 0.05], -1)
    f.tubes(curve[None], np.interp(t, [0, 0.1, 1], [0.105, 0.088, 0.048])[None], 14,
            WAXY, STALK)
    k = np.arange(leaves)
    age = (k + 0.5) / leaves
    azimuth = k * 2.55 + rng.normal(0, 0.18, leaves) + rng.uniform(0, TAU)
    base = np.repeat([[0.0, 0.0, 0.0]], leaves, 0)
    lengths = length * rng.uniform(0.86, 1.10, leaves)
    stalks, _ = arches(base, azimuth, 0.42, 0.10 + 0.25 * age, 0.20 + 0.6 * age, 6)
    curves, sides = arches(stalks[:, -1], azimuth, lengths, 0.25 + 0.6 * age,
                           1.05 + 1.25 * age, 16, 1.2, rng.normal(0, 0.25, leaves))
    (stalks, curves), scale = kept_within(reach, azimuth, stalks, curves)
    lower = curve[-1] - (0, 0, 0.10) - UP * (0.35 * age)[:, None]
    for i in range(leaves):
        shape = lambda t: np.maximum(np.minimum(1, 6 * t + 0.12) ** 0.6
                                     * (1 - t ** 3.2) ** 0.7, 0.05)
        points = curves[i] + lower[i]
        f.lobed(points, sides[i], 0.205 * lengths[i] / 1.5 * scale[i] ** 0.6, shape,
                int(rng.integers(12, 18)), 0.035, torn,
                BANANA_OLD if age[i] > 0.7 else BANANA, WAXY, rng, 5, 0.32, 0.30, 0.16)
        f.tubes(np.concatenate([stalks[i][:-1] + lower[i], points])[None],
                np.interp(np.linspace(0, 1, 23), [0, 0.3, 1], [0.024, 0.014, 0.004])[None],
                6, WAXY, STALK)
    spear, side = arches([curve[-1] - (0, 0, 0.1)], 1.0, length * 0.8, 0.03, 0.10, 8)
    f.blades(spear, side, 0.045 * lance(np.linspace(0, 1, 9))[None], BANANA, WAXY,
             across=4, fold=1.15)
    return f.mesh(name, m.planting)


def monstera_mesh(m: Materials, rng, name: str, leaves: int, stalk: float,
                  size: float, reach=None) -> bpy.types.Mesh:
    f = Foliage()
    k = np.arange(leaves)
    age = (k + 0.5) / leaves
    azimuth = k * GOLDEN_ANGLE + rng.normal(0, 0.2, leaves)
    stalks, _ = arches(outwards(azimuth) * 0.05, azimuth, stalk * rng.uniform(
        0.75, 1.2, leaves), 0.10 + 0.55 * age, 0.35 + 0.95 * age, 8)
    lengths = size * rng.uniform(0.78, 1.15, leaves)
    curves, sides = arches(stalks[:, -1], azimuth, lengths, 1.15 + 0.45 * age,
                           1.75 + 0.65 * age, 10, 1.0, rng.normal(0, 0.2, leaves))
    scale = np.ones(leaves)
    if reach is not None:
        (stalks, curves), scale = kept_within(reach, azimuth, stalks, curves)
    f.tubes(stalks, np.linspace(0.013, 0.007, 9)[None], 6, WAXY, STALK)
    shape = lambda t: np.maximum(np.minimum(1, 0.62 + 1.6 * t)
                                 * (1 - t ** 2.4) ** 0.90, 0.02)
    t = np.sin(np.linspace(0.0, 1.0, 13) * np.pi / 2)
    f.blades(np.stack([sampled(curve, t) for curve in curves]),
             np.stack([sampled(side, t) for side in sides]),
             (lengths * scale * 0.49)[:, None] * shape(t),
             np.where(age < 0.25, CUT_MONSTERA_YOUNG, CUT_MONSTERA), CUT_WAXY, 10, 0.24,
             0.20, 0.045, 1.6, 0.16, rng.normal(0, 0.16, leaves), rng, t)
    for i in range(leaves):
        f.tubes(curves[i][None], np.linspace(0.006, 0.0015, 11)[None], 4, WAXY, STALK)
    return f.mesh(name, m.planting)


def clump(f: Foliage, rng, leaves: int, stalk: float, length: float, width: float,
          profile, cells_used, slot: int, polar=(0.12, 0.95), kink: float = 0.55,
          bend: float = 0.6, lobe: float = 0.0, fold: float = 0.22, curl: float = 0.12,
          ripple: float = 0.05, across: int = 4, steps: int = 8, foot: float = 0.02,
          stem: float = 0.0045, twist: float = 0.25, reach=None, base=(0, 0, 0)):
    """Leaves from one crown, spiralling: the young upright, the old lying
    out. Returns each leaf's azimuth and tip."""
    k = np.arange(leaves)
    age = (k + 0.5) / leaves
    azimuth = k * GOLDEN_ANGLE + rng.normal(0, 0.16, leaves)
    leaning = polar[0] + (polar[1] - polar[0]) * age
    size = (0.72 + 0.36 * np.sin(age * 2.3)) * rng.uniform(0.88, 1.12, leaves)
    start = outwards(azimuth) * (foot * (0.3 + age))[:, None]
    curves = []
    if stalk > 0.0:
        stalks, _ = arches(start, azimuth, stalk * size, leaning * 0.55, leaning, 5)
        curves.append(stalks)
        start = stalks[:, -1]
    blade, sides = arches(start, azimuth, length * size, leaning + kink,
                          leaning + kink + bend, steps, 1.0,
                          rng.normal(0, 0.18, leaves))
    curves.append(blade)
    scale = np.ones(leaves)
    if reach is not None:
        curves, scale = kept_within(reach, azimuth, *curves)
    if stalk > 0.0:
        f.tubes(curves[0] + base, np.linspace(stem * 1.3, stem * 0.8, 6)[None], 5,
                *stem_of(slot))
    t = np.linspace(0, 1, steps + 1)
    f.blades(curves[-1] + base, sides, (width * size * scale)[:, None] * profile(t),
             rng.choice(cells_used, leaves), slot, across, fold, curl, ripple, 2.0, lobe,
             rng.normal(0, twist, leaves), rng)
    return azimuth, curves[-1][:, -1] + base


def blossom(f: Foliage, rng, centre, axis, petals: int, length: float, width: float,
            opening: float, bend: float, cell: int, profile=ovate, turn: float = 0.0,
            ripple: float = 0.10, steps: int = 4, across: int = 2, curl: float = 0.1,
            slot: int = None, fold: float = 0.12, lobe: float = 0.0):
    slot = slot if slot is not None else (CUT_PETAL if cell >= 16 else PETAL)
    azimuth = turn + np.arange(petals) * TAU / petals + rng.normal(0, 0.06, petals)
    curves, sides = arches(outwards(azimuth) * length * 0.05, azimuth,
                           length * rng.uniform(0.92, 1.08, petals), opening,
                           opening + bend, steps)
    frame = basis_along(axis)
    f.blades(curves @ frame + np.asarray(centre), sides @ frame,
             np.broadcast_to(width * profile(np.linspace(0, 1, steps + 1)),
                             (petals, steps + 1)),
             cell, slot, across, fold, curl, ripple, 1.5, lobe, rng=rng)


def pistil(f: Foliage, centre, axis, length: float, radius: float, cell: int,
           bend: float = 0.0, slot: int = PETAL, knobbly: float = 0.0) -> None:
    axis = unit(np.asarray(axis, dtype=float))
    t = np.sin(np.linspace(0, np.pi / 2, 21 if knobbly else 9))
    points = np.asarray(centre) + axis * (length * t)[:, None] \
        - UP * (bend * length * t ** 2)[:, None]
    girth = np.interp(t, (0.0, 0.2, 0.7, 0.92, 0.98, 1.0), (0.9, 1.05, 0.98, 0.72, 0.45, 0.05))
    girth = girth * (1.0 + knobbly * (-1.0) ** np.arange(len(t)))
    f.tubes(points[None], (radius * girth)[None], 9, slot, cell)


def shrub(f: Foliage, rng, stems: int, height: float, spread: float, nodes: int,
          length: float, width: float, cells_used, slot: int, profile=ovate,
          reach=None, polar: float = 1.05, across: int = 2):
    """Woody stems with spiralled leaves. Returns the stems' tips and
    headings."""
    azimuth = np.arange(stems) * GOLDEN_ANGLE + rng.normal(0, 0.2, stems)
    outer = (np.arange(stems) + 0.5) / stems
    curves, _ = arches(outwards(azimuth) * 0.03, azimuth,
                       height * rng.uniform(0.75, 1.1, stems) * (1.05 - 0.25 * outer),
                       spread * (0.2 + 0.8 * outer), spread * 0.8 * outer, 9)
    if reach is not None:
        (curves,), _ = kept_within(lambda a: max(0.1, reach(a) - 0.7 * length), azimuth,
                                   curves)
    f.tubes(curves, np.linspace(0.009, 0.0026, 10)[None], 6, *stem_of(slot))
    t = np.tile(np.linspace(0.24, 1.0, nodes), stems)
    foot = np.concatenate([sampled(c, np.linspace(0.24, 1.0, nodes)) for c in curves])
    total = stems * nodes
    around = np.arange(total) * GOLDEN_ANGLE + rng.normal(0, 0.25, total)
    size = rng.uniform(0.72, 1.12, total) * (1.08 - 0.45 * t ** 3)
    leaning = polar - 0.65 * t ** 4 + rng.normal(0, 0.14, total)
    leaves, sides = arches(foot, around, length * size, leaning, leaning + 0.75, 6)
    u = np.linspace(0, 1, 7)
    f.blades(leaves, sides, (width * size)[:, None] * profile(u),
             rng.choice(cells_used, total), slot, across, 0.28, 0.10, 0.08, 2.0,
             twist=rng.normal(0, 0.3, total), rng=rng)
    return curves[:, -1], ahead_of(curves)[:, -1]


def trailing_leaves(f: Foliage, rng, path, normals, count: int, size: float,
                    cells_used, slot: int, lobe: float = 0.22, start: float = 0.02,
                    width: float = 0.42, profile=heart) -> None:
    """Heart-shaped leaves on short stalks along a climbing stem."""
    t = np.sort(rng.uniform(start, 1.0, count))
    foot, normal = sampled(path, t), unit(sampled(normals, t))
    stem = unit(sampled(ahead_of(path), t))
    aside = unit(np.cross(normal, stem)) * rng.choice((-1, 1), count)[:, None]
    heading = unit(aside * rng.uniform(0.5, 1.0, (count, 1))
                   + normal * rng.uniform(0.15, 0.55, (count, 1))
                   + stem * rng.uniform(-0.2, 0.5, (count, 1))
                   - UP * rng.uniform(0.1, 0.55, (count, 1)))
    length = size * rng.uniform(0.6, 1.2, count) * (1.1 - 0.5 * t)
    first = foot + (heading + normal * 0.5) * (length * 0.32)[:, None]
    f.tubes(np.stack([foot, first], 1), np.array([[0.0022, 0.0016]]), 3, *stem_of(slot))
    if cells_used[0] == CUT_IVY:
        slot, profile, lobe, width = CUT_WAXY, ivy, 0.10, 0.50
    else:
        slot, profile = CUT_WAXY, lambda u: np.interp(u, *HEART_ENVELOPE)
        cells_used = [{HEARTLEAF: CUT_HEART, POTHOS: CUT_POTHOS}[k] for k in cells_used]
    u = np.array([0.0, 0.07, 0.24, 0.50, 0.78, 1.0])
    curves = first[:, None] + heading[:, None] * (length[:, None] * u)[..., None] \
        - UP * (0.30 * length[:, None] * u ** 2)[..., None]
    sides = unit(np.cross(heading, normal * 0.8 + UP * 0.55))
    f.blades(curves, np.broadcast_to(sides[:, None], curves.shape),
             (length * width)[:, None] * profile(u), rng.choice(cells_used, count), slot,
             2, 0.28, 0.12, 0.05, 1.5, lobe, rng=rng, stations=u)


def strand(f: Foliage, rng, start, azimuth: float, out: float, drop: float,
           leaves: int, size: float, cells_used, slot: int, radius: float = 0.0028):
    """A stem spilling over an edge and hanging."""
    t = np.linspace(0, 1, 14)
    away = outwards(azimuth)
    sway = beside(azimuth) * (0.035 * np.sin(t * 7 + rng.uniform(0, TAU)) * t)[:, None]
    fall = np.maximum(t - 0.12, 0)
    path = np.asarray(start) + away * (out * (1 - np.exp(-t * 7)))[:, None] + sway \
        + UP * (0.035 * np.sin(np.minimum(t * 8, np.pi)) - drop * fall ** 1.1)[:, None]
    f.tubes(path[None], np.linspace(radius, radius * 0.5, 14)[None], 4, *stem_of(slot))
    trailing_leaves(f, rng, path, np.broadcast_to(away, path.shape), leaves, size,
                    cells_used, slot)


# --- Planting: the species --------------------------------------------------------------


def alcove_reach(azimuth: float) -> float:
    """How far a plant 1.1 m behind the arcade may spread, wall towards +x:
    clear of the glass, wide between the columns, and out through the opening."""
    x, y = math.cos(azimuth), math.sin(azimuth)
    def edge(low, high, half):
        across = high / x if x > 1e-6 else (low / x if x < -1e-6 else 99.0)
        return min(across, half / abs(y) if abs(y) > 1e-6 else 99.0)
    return max(edge(-0.80, 0.82, 1.5), edge(-1.75, 0.82, 0.62))


def evenly(radius: float):
    return lambda azimuth: radius


def strelitzia_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 15, 0.72, 0.46, 0.105, ovate, [BANANA, BANANA_OLD, STRAP], WAXY,
          (0.05, 0.62), 0.10, 0.55, fold=0.34, foot=0.07, stem=0.010, steps=9,
          reach=evenly(0.72))
    for k in range(3):
        azimuth = rng.uniform(0, TAU)
        stalk, _ = arches([outwards(azimuth) * 0.04], azimuth, rng.uniform(0.95, 1.15),
                          0.06, 0.28, 8)
        f.tubes(stalk, np.linspace(0.011, 0.009, 9)[None], 6, WAXY, STALK)
        head = stalk[0, -1]
        away = outwards(azimuth)
        beak = np.stack([head + away * 0.21 * u + UP * 0.05 * u for u in
                         np.linspace(0, 1, 7)])
        f.tubes(beak[None], np.array([[0.011, 0.018, 0.019, 0.016, 0.011, 0.006,
                                       0.001]]), 7, WAXY, BROMELIAD)
        for j in range(4):
            foot = head + away * (0.03 + 0.028 * j) + UP * 0.012
            blossom(f, rng, foot, unit(UP + away * (0.25 * j - 0.25)), 3, 0.13, 0.016,
                    0.18, 0.18, SEPAL_ORANGE, lance, turn=azimuth + j)
            blossom(f, rng, foot, unit(UP * 0.8 + away), 2, 0.10, 0.009, 0.12, 0.1,
                    SEPAL_BLUE, lance, turn=azimuth)
    return f.mesh(name, m.planting)


def philodendron_mesh(m: Materials, rng, name: str, cells_used) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 26, 0.34, 0.27, 0.105, heart, cells_used, WAXY, (0.10, 1.10), 0.75,
          0.55, 0.15, 0.28, foot=0.05, across=6, steps=13, reach=evenly(0.52))
    return f.mesh(name, m.planting)


def calathea_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 24, 0.24, 0.25, 0.072, ovate, [CUT_CALATHEA], VELVET, (0.10, 0.85), 0.35,
          0.6, foot=0.05, ripple=0.12, steps=8, reach=evenly(0.42))
    return f.mesh(name, m.planting)


def begonia_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 26, 0.15, 0.15, 0.068, heart, [CUT_BEGONIA], CUT, (0.15, 1.15), 0.7,
          0.55, 0.32, foot=0.05, ripple=0.16, steps=7, reach=evenly(0.32))
    for _ in range(5):
        azimuth = rng.uniform(0, TAU)
        stalk, _ = arches([[0, 0, 0]], azimuth, 0.30, 0.15, 0.45, 5)
        f.tubes(stalk, 0.0025 * np.ones((1, 6)), 4, SOFT, SOFT_STALK)
        for _ in range(4):
            blossom(f, rng, stalk[0, -1] + rng.normal(0, 0.020, 3),
                    outwards(rng.uniform(0, TAU)) + UP * 0.7, 4, 0.022, 0.010, 1.0, 0.3,
                    BRACT_PINK, steps=2)
    return f.mesh(name, m.planting)


def coleus_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    shrub(f, rng, 11, 0.42, 0.55, 15, 0.13, 0.040, [CUT_COLEUS], CUT, across=4)
    return f.mesh(name, m.planting)


def croton_mesh(m: Materials, rng, name: str, height: float) -> bpy.types.Mesh:
    f = Foliage()
    shrub(f, rng, 11, height, 0.60, 24, 0.24, 0.036, [CROTON], WAXY, strap,
          evenly(0.55), 0.95)
    return f.mesh(name, m.planting)


def hibiscus_mesh(m: Materials, rng, name: str, cell: int) -> bpy.types.Mesh:
    f = Foliage()
    tips, headings = shrub(f, rng, 14, 1.15, 0.62, 24, 0.125, 0.046,
                           [CUT_HIBISCUS, CUT_HIBISCUS, CUT_HIBISCUS_YOUNG], CUT, ovate,
                           evenly(0.62))
    for tip, heading in list(zip(tips, headings))[::-1][:9]:
        axis = unit(heading * 0.7 + unit(tip * (1, 1, 0)) + UP * 0.15)
        centre = tip + axis * 0.035
        blossom(f, rng, centre, axis, 5, 0.085, 0.041, 0.62, 0.95, cell, mallow,
                ripple=0.16, steps=8, across=6, curl=0.02, fold=0.16)
        blossom(f, rng, centre - axis * 0.012, axis, 5, 0.030, 0.007, 0.35, 0.35,
                CUT_HIBISCUS_YOUNG, lance, 0.6, steps=3, slot=CUT)
        pistil(f, centre, axis, 0.095, 0.0024, cell - MALLOW_RED + HIBISCUS_RED, 0.22)
        t = rng.uniform(0.55, 1.0, 26)
        column = centre + axis * (0.095 * t)[:, None] - UP * (0.021 * t ** 2)[:, None]
        way = unit(rng.normal(size=(26, 3)) + axis * 0.8)
        f.tubes(np.stack([column, column + way * 0.007, column + way * 0.0095], 1),
                np.array([[0.0004, 0.0004, 0.0013]]), 3, PETAL, STAMEN)
    return f.mesh(name, m.planting)


def anthurium_mesh(m: Materials, rng, name: str, cell: int) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 18, 0.24, 0.21, 0.070, heart, [ANTHURIUM], WAXY, (0.15, 1.05), 0.75,
          0.45, 0.30, foot=0.05, steps=8, reach=evenly(0.38))
    for k in range(8):
        azimuth = k * GOLDEN_ANGLE
        stalk, _ = arches([outwards(azimuth) * 0.03], azimuth, rng.uniform(0.38, 0.50),
                          0.06, 0.50, 7)
        f.tubes(stalk, 0.0034 * np.ones((1, 8)), 5, WAXY, STALK)
        spathe, side = arches(stalk[:, -1], azimuth, 0.115, 1.05, 1.85, 12)
        f.blades(spathe, side, 0.048 * heart(np.linspace(0, 1, 13))[None], cell, BRACT, 8,
                 0.26, 0.14, 0.05, lobe=0.30, rng=rng)
        pistil(f, stalk[0, -1], outwards(azimuth) * 0.55 + UP, 0.070, 0.0056, SPADIX,
               0.10, knobbly=0.07)
    return f.mesh(name, m.planting)


def tucked_flower(f: Foliage, rng, foot, azimuth: float, length: float) -> None:
    """A bromeliad's flower in the axil of a bract: a slim violet tube, three
    small petals rolled back at its mouth and the anthers between them."""
    axis = unit(outwards(azimuth) * rng.uniform(0.75, 1.0) + UP)
    t = np.linspace(0, 1, 4)
    length = length * rng.uniform(0.75, 1.1)
    tube = foot + axis * (length * t)[:, None] + UP * (0.10 * length * t ** 2)[:, None]
    f.tubes(tube[None], np.array([[0.0016, 0.0020, 0.0024, 0.0027]]), 6, PETAL,
            SEPAL_BLUE)
    mouth = unit(tube[-1] - tube[-2])
    blossom(f, rng, tube[-1] - mouth * 0.001, mouth, 3, 0.0105, 0.0036, 0.25, 1.75,
            SEPAL_BLUE, ovate, rng.uniform(0, TAU), steps=5, fold=0.20)
    pistil(f, tube[-1] - mouth * 0.002, mouth, 0.0075, 0.0012, STAMEN)


def bromeliad_mesh(m: Materials, rng, name: str, cell: int) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 30, 0.0, 0.40, 0.022, strap, [BROMELIAD, STRAP], WAXY, (0.25, 1.15),
          0.0, 0.85, fold=0.50, foot=0.05, steps=9, reach=evenly(0.36))
    for layer in range(8):
        blossom(f, rng, (0, 0, 0.08 + 0.036 * layer), (0, 0, 1), max(4, 8 - layer // 2),
                0.165 - 0.013 * layer, 0.0165 - 0.0007 * layer, 0.34 - 0.030 * layer,
                0.95 - 0.04 * layer, cell, lance, turn=layer * 0.77, steps=9, across=4,
                curl=-0.12, fold=0.62, slot=BRACT, ripple=0.03)
        if layer > 1:
            bracts = max(4, 8 - layer // 2)
            for bract in rng.choice(bracts, 3, replace=False):
                azimuth = layer * 0.77 + bract * TAU / bracts + rng.normal(0, 0.10)
                tucked_flower(f, rng, np.array([0, 0, 0.094 + 0.036 * layer])
                              + outwards(azimuth) * 0.010, azimuth, 0.040 - 0.002 * layer)
    pistil(f, (0, 0, 0.03), (0, 0, 1), 0.36, 0.007, cell, slot=BRACT)
    return f.mesh(name, m.planting)


def orchid_flower(f: Foliage, rng, centre, axis, cell: int, size: float) -> None:
    """Three sepals behind two broad petals, a lobed lip hanging from the
    throat, and the column over it. cell is the petals'."""
    turn = -math.pi / 2
    kind = cell - MOTH_WHITE
    blossom(f, rng, centre, axis, 3, size, size * 0.27, 1.12, 0.62, MOTH_SEPAL + kind,
            ovate, turn + math.pi / 3, 0.04, 6, 4, -0.10, fold=0.10)
    blossom(f, rng, centre + axis * 0.0025, axis, 2, size * 1.06, size * 0.50, 1.18, 0.62,
            cell, moth, 0.0, 0.09, 7, 6, 0.05, fold=0.10)
    blossom(f, rng, centre + axis * 0.004, axis, 1, size * 0.74, size * 0.25, 0.42, 2.0,
            MOTH_LIP + kind, tongue, turn, 0.10, 10, 6, 0.0, fold=0.62)
    frame = basis_along(axis)
    t = np.linspace(0, 1, 6)
    column = centre + axis * (size * 0.30 * t)[:, None] \
        + frame[1] * (size * (0.10 * np.sin(np.pi * t) - 0.06 * t))[:, None]
    f.tubes(column[None], (size * np.array([0.050, 0.055, 0.062, 0.080, 0.070, 0.012]))[
        None], 7, PETAL, (ORCHID_WHITE, ORCHID_PURPLE, ORCHID_YELLOW)[kind])


def orchid_mesh(m: Materials, rng, name: str, cell: int) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 9, 0.0, 0.26, 0.036, strap, [STRAP], WAXY, (0.75, 1.15), 0.0, 0.6,
          fold=0.30, foot=0.02)
    for k in range(4):
        azimuth = k * TAU / 4 + rng.uniform(-0.4, 0.4)
        spray, _ = arches([[0, 0, 0]], azimuth, rng.uniform(0.62, 0.78), 0.10, 1.75, 14,
                          1.5)
        f.tubes(spray, np.linspace(0.0042, 0.0018, 15)[None], 5, WAXY, STALK)
        for j, t in enumerate(np.linspace(0.46, 0.97, 9)):
            point = sampled(spray[0], np.array([t]))[0]
            axis = unit(outwards(azimuth) * 0.8 + beside(azimuth) * (0.75 if j % 2
                        else -0.75) + UP * 0.10)
            centre = point + axis * 0.024 - UP * 0.004
            pedicel = np.stack([point, point + axis * 0.012 + UP * 0.003, centre])
            f.tubes(pedicel[None], np.array([[0.0014, 0.0012, 0.0016]]), 5, WAXY, STALK)
            orchid_flower(f, rng, centre, axis, cell, 0.046 - 0.011 * t)
    return f.mesh(name, m.planting)


def agave_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    shape = lambda t: np.maximum((0.55 + 0.45 * np.sin(np.pi * np.minimum(t * 1.35, 1)))
                                 * (1 - t ** 2.2), 0.015)
    clump(f, rng, 34, 0.0, 0.42, 0.046, shape, [AGAVE], WAXY, (0.10, 1.28), 0.0, 0.22,
          fold=0.42, curl=-0.1, ripple=0.0, foot=0.05, steps=9, twist=0.06,
          reach=evenly(0.40), base=(0, 0, 0.01))
    for k in range(9):
        strand(f, rng, outwards(k * TAU / 9) * 0.16, k * TAU / 9 + rng.normal(0, 0.15),
               0.15, rng.uniform(0.16, 0.42), 13, 0.060, [CUT_IVY], WAXY)
    return f.mesh(name, m.planting)


def topiary_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    t = np.linspace(0, 1, 12)
    stem = np.stack([0.012 * np.sin(t * 5), 0.010 * np.cos(t * 6), t * 1.05 - 0.03], -1)
    f.tubes(stem[None], np.linspace(0.021, 0.014, 12)[None], 8, BARK)
    for height, radius, count in ((0.44, 0.200, 700), (0.98, 0.150, 460)):
        f.blob((0, 0, height), (radius * 0.86,) * 3, 8, 14, MOSS, 0.4)
        k = np.arange(count) + 0.5
        polar, around = np.arccos(1 - 2 * k / count), k * GOLDEN_ANGLE
        normal = outwards(around) * np.sin(polar)[:, None] + UP * np.cos(polar)[:, None]
        way = unit(normal * 0.65 + rng.normal(0, 0.5, normal.shape))
        across = unit(np.cross(way, normal + rng.normal(0, 0.25, normal.shape)))
        f.kites((0, 0, height) + normal * radius * 0.84, way, across,
                rng.uniform(0.045, 0.070, count), 0.016,
                rng.choice([HIBISCUS, HIBISCUS, HIBISCUS_YOUNG], count), SOFT, full=True)
    for k in range(11):
        strand(f, rng, outwards(k * TAU / 11) * 0.15, k * TAU / 11 + rng.normal(0, 0.1),
               0.16, rng.uniform(0.14, 0.40), 12, 0.055, [POTHOS], WAXY)
    return f.mesh(name, m.planting)


def column_radius(z) -> np.ndarray:
    return np.interp(z, [0.0, 0.48, 0.60, 0.72, 0.80, 3.70, 4.15],
                     [0.285, 0.280, 0.240, 0.215, 0.165, 0.135, 0.200])


def column_vine_mesh(m: Materials, rng, name: str, top: float, cells_used,
                     flowers: bool) -> bpy.types.Mesh:
    """Stems out of the bed at (0.62, 0) winding up a column at the origin."""
    f = Foliage()
    for k in range(4):
        steps = 96
        t = np.linspace(0, 1, steps)
        climb = np.clip((t - 0.12) / 0.88, 0, 1)
        height = top * (1.0 - 0.17 * k) * rng.uniform(0.92, 1.0)
        z = 0.62 + (height - 0.62) * climb
        around = rng.uniform(-0.5, 0.5) + (-1) ** k * TAU * (1.0 + 0.30 * k) * climb \
            + 0.25 * np.sin(climb * 13)
        wall = outwards(around) * (column_radius(z) + 0.012)[:, None] + UP * z[:, None]
        root = np.array([0.62 + 0.03 * k, 0.10 * (k - 1.5), 0.36])
        lead = step(t, 0.0, 0.12)[:, None]
        path = root * (1 - lead) + wall * lead \
            + UP * (0.22 * np.sin(np.pi * np.clip(t / 0.12, 0, 1)))[:, None]
        f.tubes(path[None], np.linspace(0.0075, 0.0025, steps)[None], 7, WAXY, STALK)
        trailing_leaves(f, rng, path, outwards(around), int(105 * height / 3.6), 0.098,
                        cells_used, WAXY)
        if flowers:
            for spot in rng.uniform(0.3, 1.0, 9):
                foot = sampled(path, np.array([spot]))[0]
                away = unit(foot * (1, 1, 0))
                for _ in range(3):
                    blossom(f, rng, foot + away * 0.06 + rng.normal(0, 0.028, 3),
                            away + rng.normal(0, 0.4, 3), 3, 0.036, 0.018, 0.75, 0.4,
                            PAPERY, steps=5, across=4)
    return f.mesh(name, m.planting)


def rail_vine_mesh(m: Materials, rng, name: str, cells_used, flowers: bool):
    """Two metres along y at rail height: stems woven through a balustrade in
    the plane x = 0, and strands hanging below it on the +x side."""
    f = Foliage()
    t = np.linspace(0, 1, 80)
    for k in range(4):
        phase = rng.uniform(0, TAU)
        path = np.stack([0.030 * np.sin(t * 21 + phase),
                         -1.02 + 2.04 * t,
                         0.16 + 0.25 * k + 0.10 * np.sin(t * 7 + phase)
                         + 0.05 * np.sin(t * 17)], -1)
        f.tubes(path[None], np.full((1, 80), 0.0045), 7, WAXY, STALK)
        side = np.stack([np.where(np.sin(t * 9 + phase) > -0.4, 1.0, -1.0), 0 * t,
                         0.3 + 0 * t], -1)
        trailing_leaves(f, rng, path, side, 62, 0.085, cells_used, WAXY, start=0.0)
    for y in np.linspace(-0.92, 0.92, 9) + rng.normal(0, 0.06, 9):
        strand(f, rng, (0.0, y, rng.uniform(0.02, 0.35)), rng.normal(0, 0.25), 0.085,
               rng.uniform(0.35, 1.35), 24, 0.075, cells_used, WAXY)
    if flowers:
        for _ in range(26):
            foot = np.array([0.07, rng.uniform(-0.95, 0.95), rng.uniform(-0.25, 1.0)])
            for _ in range(3):
                blossom(f, rng, foot + rng.normal(0, 0.032, 3),
                        (1, 0, 0.3) + rng.normal(0, 0.4, 3), 3, 0.036, 0.018, 0.75, 0.4,
                        PAPERY, steps=5, across=4)
    return f.mesh(name, m.planting)


BASKET_DROP = 0.55


def basket_mesh(m: Materials, rng, name: str, kind: int) -> bpy.types.Mesh:
    """Hanging from the origin: chains, a wire bowl lined with moss, and a
    planting that spills over it."""
    f = Foliage()
    radius = 0.19
    rim = np.array([0, 0, -BASKET_DROP])
    angle = np.linspace(0, TAU, 25)
    f.tubes((outwards(angle) * radius + rim)[None], np.full((1, 25), 0.006), 6, WIRE)
    for level in (0.5, 0.85):
        ring = outwards(angle) * radius * math.cos(level) \
            + rim - UP * radius * math.sin(level)
        f.tubes(ring[None], np.full((1, 25), 0.0035), 4, WIRE)
    arc_angle = np.linspace(0, np.pi, 17)
    for k in range(6):
        hoop = outwards(k * np.pi / 6) * (radius * np.cos(arc_angle))[:, None] \
            - UP * (radius * np.sin(arc_angle))[:, None] + rim
        f.tubes(hoop[None], np.full((1, 17), 0.0035), 4, WIRE)
    for k in range(3):
        start = outwards(k * TAU / 3) * radius + rim
        f.tubes(np.linspace(start, (0, 0, -0.03), 12)[None],
                (0.0035 + 0.0022 * (np.arange(12) % 2))[None], 5, WIRE)
    f.tubes((np.stack([np.sin(angle), 0 * angle, np.cos(angle)], -1) * 0.026
             - (0, 0, 0.012))[None], np.full((1, 25), 0.005), 5, WIRE)
    f.blob(rim, (radius * 0.94, radius * 0.94, radius * 0.94), 12, 22, MOSS, 0.4,
           bumps=0.006)
    crown = rim + (0, 0, 0.08)
    trail = ([CUT_IVY], [POTHOS, HEARTLEAF], [HEARTLEAF, HEARTLEAF])[kind]
    for k in range(20):
        azimuth = k * GOLDEN_ANGLE
        strand(f, rng, crown + outwards(azimuth) * 0.12 - (0, 0, 0.05), azimuth, 0.13,
               rng.uniform(0.28, 0.95), 22, 0.066, trail, WAXY)
    if kind == 0:
        k = np.arange(15)
        azimuth = k * GOLDEN_ANGLE
        curves, _ = arches(crown + outwards(azimuth) * 0.04, azimuth,
                           rng.uniform(0.32, 0.46, 15), 0.3 + 0.04 * k, 1.7 + 0.04 * k, 10)
        for i in range(15):
            fern_frond(f, curves[i], beside(azimuth[i]), 30, 0.052, CUT_SWORD,
                       SOFT_STALK, rng, 0.0022, 3)
    else:
        shrub_part = Foliage()
        shrub(shrub_part, rng, 12, 0.24, 1.0, 12, 0.060, 0.019, [CUT_HIBISCUS_YOUNG],
              CUT)
        f.add(np.concatenate(shrub_part.points) + crown - (0, 0, 0.04),
              np.concatenate(shrub_part.uvs), np.array(shrub_part.faces),
              np.concatenate(shrub_part.slots))
        for k in range(38):
            azimuth, polar = k * GOLDEN_ANGLE, 0.2 + 1.5 * math.sqrt((k + 0.5) / 38)
            away = outwards(azimuth) * math.sin(polar) + UP * math.cos(polar)
            blossom(f, rng, crown + away * rng.uniform(0.17, 0.25), away, 5, 0.032, 0.019,
                    0.9, 0.55, MALLOW_PINK if kind == 1 else MOTH_PURPLE, mallow,
                    steps=5, across=4)
    return f.mesh(name, m.planting)


def lily_pad_mesh(m: Materials, rng, name: str, radius: float) -> bpy.types.Mesh:
    f = Foliage()
    ring = np.array([0.03, 0.40, 0.75, 0.95, 1.0])[:, None]
    angle = np.linspace(0.13, TAU - 0.13, 33)[None]
    wavy = 1.0 + 0.025 * np.sin(angle * 5 + rng.uniform(0, 6)) * ring ** 3
    x, y = ring * wavy * np.cos(angle), ring * wavy * np.sin(angle)
    lift = 0.002 + 0.004 * ring ** 2 * (1 + np.sin(angle * 3 + rng.uniform(0, 6))) \
        + np.where(ring > 0.97, 0.055 * radius / 0.2, 0.0) * 0.45
    sheet = np.stack([x * radius, y * radius, lift], -1)[::-1]
    f.grids(sheet[None], f.cell_uvs(LILY_PAD, x[None], (y[None] + 1) / 2)[:, ::-1], WAXY)
    return f.mesh(name, m.planting)


def water_lily_mesh(m: Materials, rng, name: str, cell: int) -> bpy.types.Mesh:
    f = Foliage()
    for petals, length, opening in ((9, 0.098, 1.12), (9, 0.092, 0.80), (8, 0.080, 0.48),
                                    (7, 0.062, 0.22)):
        blossom(f, rng, (0, 0, 0.012), (0, 0, 1), petals, length, 0.019, opening, -0.30,
                cell, lance, turn=opening * 3, steps=5, curl=-0.35, ripple=0.03)
    k = np.arange(40)
    way = unit(outwards(k * GOLDEN_ANGLE) * np.sqrt(k / 40)[:, None] + UP * 1.1)
    f.kites(np.zeros((40, 3)) + (0, 0, 0.016), way,
            unit(np.cross(way, outwards(k * GOLDEN_ANGLE + 1.5))), 0.036, 0.0028, STAMEN,
            PETAL)
    return f.mesh(name, m.planting)


def papyrus_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    stems = 26
    azimuth = np.arange(stems) * GOLDEN_ANGLE
    curves, _ = arches(outwards(azimuth) * np.sqrt(rng.uniform(0, 0.03, (stems, 1))),
                       azimuth, rng.uniform(0.75, 1.55, stems), 0.02,
                       rng.uniform(0.15, 0.55, stems), 8)
    f.tubes(curves, np.linspace(0.0065, 0.0035, 9)[None], 5, SOFT, SOFT_STALK)
    for i in range(stems):
        rays = 34
        k = np.arange(rays) + 0.5
        polar = 0.15 + 1.45 * np.sqrt(k / rays)
        rays_out, sides = arches(curves[i][-1], k * GOLDEN_ANGLE,
                                 rng.uniform(0.13, 0.21, rays), polar, polar + 0.75, 4)
        f.blades(rays_out, sides, np.broadcast_to(
            0.0028 * strap(np.linspace(0, 1, 5)), (rays, 5)), REED, SOFT, 1, fold=0.0)
    return f.mesh(name, m.planting)


def baby_tears_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    f.blob((0, 0, -0.03), (0.17, 0.15, 0.085), 5, 14, MOSS, 0.4, bumps=0.006, low=0.0,
           phase=rng.uniform(0, 6))
    count = 230
    k = np.arange(count) + 0.5
    polar, around = np.arccos(1 - 0.95 * k / count), k * GOLDEN_ANGLE
    normal = outwards(around) * np.sin(polar)[:, None] + UP * np.cos(polar)[:, None]
    foot = normal * (0.17, 0.15, 0.085) + (0, 0, -0.03) + rng.normal(0, 0.004, (count, 3))
    way = unit(outwards(rng.uniform(0, TAU, count)) + normal * 0.55)
    size = rng.uniform(0.018, 0.032, count)
    side = unit(np.cross(way, normal))
    f.blades(np.stack([foot, foot + way * size[:, None]], 1), np.stack([side, side], 1),
             np.stack([size, size], 1) * 0.5, CUT_TEARS, CUT, fold=0.35)
    return f.mesh(name, m.planting)


def lily_turf_mesh(m: Materials, rng, name: str) -> bpy.types.Mesh:
    f = Foliage()
    clump(f, rng, 46, 0.0, 0.30, 0.0055, strap, [REED, FERN_DARK], SOFT, (0.05, 0.85), 0.0,
          1.25, fold=0.35, across=2, steps=7, foot=0.05)
    for k in range(5):
        azimuth = k * GOLDEN_ANGLE
        spike, _ = arches([outwards(azimuth) * 0.03], azimuth, 0.26, 0.05, 0.3, 5)
        f.tubes(spike, 0.002 * np.ones((1, 6)), 4, SOFT, SOFT_STALK)
        t = 1.0 - 0.52 * np.sort(rng.uniform(0.0, 1.0, 34))
        way = unit(outwards(rng.uniform(0, TAU, 34)) + UP * 0.5)
        foot = sampled(spike[0], t)
        f.tubes(np.stack([foot, foot + way * 0.004, foot + way * 0.009], 1),
                np.outer(1.35 - 0.8 * t, (0.0012, 0.0042, 0.0008)), 5, PETAL,
                ORCHID_PURPLE)
    return f.mesh(name, m.planting)


def fallen_leaf_mesh(m: Materials, rng, name: str, length: float, width: float,
                     cell: int, slot: int, profile=ovate) -> bpy.types.Mesh:
    """Lying curled on the ground."""
    f = Foliage()
    t = np.linspace(0, 1, 8)
    points = np.stack([length * (t - 0.5), 0.03 * length * np.sin(t * 4),
                       0.003 + length * 0.10 * (2 * t - 1) ** 2], -1)
    f.blades(points[None], np.broadcast_to([0.0, -1.0, 0.0], (1, 8, 3)),
             width * profile(t)[None], cell, slot, 4, 0.30, 0.0, 0.10, rng=rng)
    if slot == SOFT:
        stem = np.linspace((-0.80 * length, 0, 0.002), points[0], 4)
        f.tubes(stem[None], np.full((1, 4), 0.0012), 3, SOFT, FIDDLEHEAD)
    return f.mesh(name, m.planting)


# --- Planting: the garden outside --------------------------------------------------------

BOX_LEAF, TREE_BARK = range(2)


def clipped_leaves(f: Foliage, rng, points, normals, size: float) -> None:
    count = len(points)
    way = unit(normals * 0.6 + rng.normal(0, 0.6, normals.shape))
    side = unit(np.cross(way, normals + rng.normal(0, 0.3, normals.shape)))
    before = len(f.uvs)
    f.kites(points, way, side, rng.uniform(0.7, 1.2, count) * size, 0.36 * size, 0,
            BOX_LEAF)
    f.uvs[before] = f.uvs[before] * 0.3 + np.repeat(rng.uniform(0, 1, (count, 2)), 4, 0)


def hedge_mesh(m: Materials, rng) -> bpy.types.Mesh:
    f = Foliage()
    f.blob((0, 0, 0.45), (1.62, 0.36, 0.62), 12, 40, BOX_LEAF, 0.8, 0.28, 0.022, -0.9)
    count = 620
    x, z = rng.uniform(-1.58, 1.58, count), rng.uniform(0.05, 1.05, count)
    side = rng.choice((-1.0, 1.0), count)
    top = rng.random(count) < 0.35
    points = np.stack([x, np.where(top, rng.uniform(-0.33, 0.33, count), side * 0.355),
                       np.where(top, 1.05, z)], -1)
    normals = np.stack([0 * x, np.where(top, 0, side), np.where(top, 1.0, 0)], -1)
    clipped_leaves(f, rng, points, normals, 0.055)
    return f.mesh("Hedge", m.garden)


def cone_mesh(m: Materials, rng) -> bpy.types.Mesh:
    f = Foliage()
    t, angle = np.linspace(0, 1, 15)[:, None], np.linspace(0, TAU, 23)[None]
    radius = 0.48 * (1.0 - 0.94 * t) ** 0.9 * (1 + 0.05 * np.sin(angle * 5 + t * 14))
    sheet = np.stack(np.broadcast_arrays(radius * np.cos(angle), radius * np.sin(angle),
                                         0.02 + 2.05 * t), -1)
    f.grids(sheet[None], np.stack(np.broadcast_arrays(angle / TAU * 4, t * 2.6), -1)[None],
            BOX_LEAF)
    u, around = rng.uniform(0, 0.95, 420) ** 1.4, rng.uniform(0, TAU, 420)
    points = outwards(around) * (0.47 * (1 - 0.94 * u) ** 0.9)[:, None] \
        + UP * (0.02 + 2.05 * u)[:, None]
    clipped_leaves(f, rng, points, outwards(around) + UP * 0.2, 0.055)
    return f.mesh("ClippedCone", m.garden)


def clipped_ball_mesh(m: Materials, rng) -> bpy.types.Mesh:
    f = Foliage()
    f.blob((0, 0, 0.60), (0.62, 0.62, 0.66), 12, 24, BOX_LEAF, 0.8, bumps=0.02, low=-0.9)
    normals = unit(rng.normal(size=(420, 3)) + (0, 0, 0.35))
    clipped_leaves(f, rng, normals * (0.62, 0.62, 0.66) + (0, 0, 0.60), normals, 0.055)
    return f.mesh("ClippedBall", m.garden)


def tree_mesh(m: Materials, rng, name: str, height: float, spread: float,
              trunk: float) -> bpy.types.Mesh:
    """A woodland tree for silhouette: a dark mass with ragged leafy edges."""
    f = Foliage()
    t = np.linspace(0, 1, 7)
    f.tubes(np.stack([0.2 * np.sin(t * 2), 0 * t, t * height * 0.7], -1)[None],
            (0.05 * height * 0.42 * (1.1 - t))[None], 7, TREE_BARK)
    clumps = 9
    k = np.arange(clumps)
    level = trunk + (0.92 - trunk) * (k + 0.5) / clumps
    size = spread * np.sqrt(np.maximum(1 - ((level - 0.55) / 0.55) ** 2, 0.08)) * 0.62
    centres = outwards(k * GOLDEN_ANGLE) * (size * 0.75)[:, None] \
        + UP * (level * height)[:, None]
    for centre, radius in zip(centres, size):
        f.blob(centre, (radius, radius, radius * 0.85), 6, 10, BOX_LEAF, 1.6,
               bumps=0.12 * radius, phase=rng.uniform(0, 6))
        normals = unit(rng.normal(size=(170, 3)))
        clipped_leaves(f, rng, centre + normals * (radius, radius, radius * 0.85)
                       * rng.uniform(0.94, 1.22, (170, 1)), normals, 0.34)
    return f.mesh(name, m.garden)


# --- Planting: the beds ------------------------------------------------------------------


def soil_top(x: float, y: float, rectangle) -> float:
    x0, y0, x1, y1 = rectangle
    rim = min(x - x0, x1 - x, y - y0, y1 - y) / 0.17
    return SOIL_Z - 0.02 + 0.05 * min(max(rim, 0.0), 3.0) / 3 + soil_height(x, y)


class Planter:
    """Gathers where each mesh stands, to place them as linked duplicates."""

    def __init__(self):
        self.rng = random.Random(1852)
        self.sites = {}
        self.turns = {}

    def next_of(self, kind: str, variants):
        """The variants in turn, so that neighbours differ."""
        index = self.turns.get(kind, self.rng.randrange(len(variants)))
        self.turns[kind] = index + 1
        return variants[index % len(variants)]

    def put(self, mesh, x, y, z, angle=None, size=(0.88, 1.12), lean=0.06) -> None:
        rng = self.rng
        angle = rng.uniform(0, TAU) if angle is None else angle
        tilt = Matrix.Rotation(rng.uniform(0, lean), 4,
                               outwards(rng.uniform(0, TAU)).tolist())
        self.sites.setdefault(mesh.name, (mesh, []))[1].append(
            Matrix.Translation((x, y, z)) @ tilt @ turned(angle)
            @ Matrix.Scale(rng.uniform(*size), 4))

    def finish(self) -> None:
        for name, (mesh, matrices) in self.sites.items():
            if not name.startswith(("ColumnVine", "RailVine")):
                points = np.empty(len(mesh.vertices) * 3, dtype=np.float32)
                mesh.vertices.foreach_get("co", points)
                points = points.reshape(-1, 3).astype(float)
                matrices = [clear_of_glass(points, matrix) for matrix in matrices]
            place_all(name, mesh, matrices)


GLASS_GAP = 0.05


def glass_breach(points) -> np.ndarray:
    """The push in plan that brings the point furthest out through the aisles'
    or the apse's glass back inside it."""
    x, y, z = points.T
    along = [on_aisle(k / 40) for k in range(41)]
    heights, widths = [p.z for p in along], [p.x for p in along]
    limit = np.where(z < WALL_TOP, WALL_X, np.interp(z, heights, widths)) - GLASS_GAP
    in_aisle = (np.abs(x) > COLUMN_X + 0.22) & (y < NAVE_END)
    across = np.where(in_aisle & (z < heights[-1]), np.abs(x) - limit, 0.0)
    middle = (NAVE_START + NAVE_END) / 2
    ends = np.where(in_aisle, np.abs(y - middle) - (NAVE_END - middle) + GLASS_GAP, 0.0)
    radius = np.hypot(x, y - NAVE_END)
    dome = np.sqrt(np.maximum((GORE_X - GLASS_GAP) ** 2
                              - np.maximum(z - SPRING, 0.0) ** 2, 0.01))
    round_apse = np.where(y > NAVE_END, radius - dome, 0.0)
    worst, k = max((float(d.max()), int(d.argmax())) for d in (across, ends, round_apse))
    if worst <= 0.0:
        return np.zeros(2)
    if across[k] >= worst:
        return np.array([-math.copysign(worst, x[k]), 0.0])
    if ends[k] >= worst:
        return np.array([0.0, -math.copysign(worst, y[k] - middle)])
    return -worst * np.array([x[k], y[k] - NAVE_END]) / radius[k]


def clear_of_glass(points, matrix) -> Matrix:
    """The plant's matrix moved in, and where that is not enough shrunk, until
    no leaf pokes through a pane."""
    if abs(matrix.translation.x) < COLUMN_X and matrix.translation.y < NAVE_END:
        return matrix
    for _ in range(12):
        turn = np.array(matrix.to_3x3())
        push = glass_breach(points @ turn.T + np.array(matrix.translation))
        if not push.any():
            break
        push *= min(1.0, 0.08 / np.linalg.norm(push))
        matrix = Matrix.Translation((*push, 0.0)) @ matrix @ Matrix.Scale(0.965, 4)
    return matrix


def species(m: Materials) -> dict:
    """Every plant's variants, by kind."""
    seeds = iter(np.random.SeedSequence(1851).spawn(200))
    grown = lambda: np.random.default_rng(next(seeds))

    def several(name, count, build, *varied):
        return [build(m, grown(), f"{name}_{'ABCDEF'[k]}", *(v[k] for v in varied))
                for k in range(count)]

    alcove = alcove_reach
    kinds = {
        "tall_palm": [palm_mesh(m, grown(), f"TallPalm_{k}", h, n, 1.95, 44, lean,
                                0.092, evenly(1.60), True)
                      for k, h, n, lean in (("A", 4.75, 15, 0.45), ("B", 4.25, 14, 0.30),
                                            ("C", 3.60, 14, 0.25))],
        "young_palm": [palm_mesh(m, grown(), f"YoungPalm_{k}", 0.0, n, 1.75, 36,
                                 reach=alcove) for k, n in (("A", 15), ("B", 13))],
        "fan_palm": [fan_palm_mesh(m, grown(), f"FanPalm_{k}", h, n, 0.85, 0.62, alcove)
                     for k, h, n in (("A", 1.25, 17), ("B", 0.75, 15))],
        "banana": [banana_mesh(m, grown(), f"Banana_{k}", h, n, 1.50, alcove)
                   for k, h, n in (("A", 1.35, 9), ("B", 1.05, 8), ("C", 1.55, 8))],
        "tree_fern": [fern_mesh(m, grown(), f"TreeFern_{k}", n, 1.70, CUT_TREE_FERN, 26,
                                h, alcove)
                      for k, h, n in (("A", 1.35, 17), ("B", 1.65, 16))],
        "fern": [fern_mesh(m, grown(), f"Fern_{k}", n, size, cell, pairs)
                 for k, n, size, cell, pairs in (
                     ("A", 18, 0.62, CUT_FERN, 25), ("B", 16, 0.52, CUT_FERN_LIGHT, 22),
                     ("C", 18, 0.56, CUT_FERN_DARK, 20))],
        "monstera": [monstera_mesh(m, grown(), f"Monstera_{k}", n, stalk, 0.44)
                     for k, n, stalk in (("A", 13, 0.62), ("B", 11, 0.75),
                                         ("C", 15, 0.55))],
        "strelitzia": several("Strelitzia", 2, strelitzia_mesh),
        "philodendron": several("Philodendron", 3, philodendron_mesh,
                                [[HEARTLEAF], [POTHOS, HEARTLEAF], [HEARTLEAF, STRAP]]),
        "calathea": several("Calathea", 2, calathea_mesh),
        "begonia": several("Begonia", 2, begonia_mesh),
        "coleus": several("Coleus", 2, coleus_mesh),
        "croton": several("Croton", 2, croton_mesh, (0.95, 0.75)),
        "hibiscus": several("Hibiscus", 2, hibiscus_mesh, (MALLOW_RED, MALLOW_PINK)),
        "anthurium": several("Anthurium", 3, anthurium_mesh,
                             (SPATHE_RED, SPATHE_PINK, SPATHE_RED)),
        "bromeliad": several("Bromeliad", 3, bromeliad_mesh,
                             (BRACT_SCARLET, BRACT_PINK, SEPAL_ORANGE)),
        "orchid": several("Orchid", 3, orchid_mesh,
                          (MOTH_WHITE, MOTH_PURPLE, MOTH_YELLOW)),
        "baby_tears": several("BabyTears", 3, baby_tears_mesh),
        "lily_turf": several("LilyTurf", 3, lily_turf_mesh),
    }
    return kinds


# What stands at each large spot, one between every two columns, and what grows
# at the columns, from the entrance to the apse.
LARGE_PLANTS = {
    1: ("banana", "tree_fern", "young_palm", "tree_fern", "banana", "fan_palm",
        "tree_fern", "banana", "young_palm"),
    -1: ("tree_fern", "young_palm", "banana", "fan_palm", "tree_fern", "young_palm",
         "banana", "tree_fern", "fan_palm")}
LARGE_ROWS = (-11.9, -10.0, -8.0, -4.0, -2.0, 0.0, 4.0, 6.0, 7.7)
MEDIUM_PLANTS = ("monstera", "hibiscus", "strelitzia", "philodendron", "croton",
                 "monstera", "strelitzia", "hibiscus", "croton")
COLUMN_ROWS = (-11.0, -9.0, -7.0, -5.0, -3.0, -1.0, 3.0, 5.0, 7.0)
EDGE_PLANTS = ("fern", "calathea", "bromeliad", "fern", "anthurium", "coleus", "fern",
               "orchid", "begonia", "philodendron", "fern", "anthurium", "bromeliad",
               "calathea", "orchid")
MIDDLE_PLANTS = ("philodendron", "fern", "coleus", "calathea", "fern", "hibiscus",
                 "philodendron", "monstera", "fern", "anthurium", "croton")


def build_planting(m: Materials) -> None:
    """Vegetation in BEDS, URNS, the pool and HANGING_POINTS, on the columns
    and the gallery, and what has fallen on the floor."""
    kinds = species(m)
    planter = Planter()
    rng = planter.rng

    def grow(kind, x, y, bed, **how):
        planter.put(planter.next_of(kind, kinds[kind]), x, y,
                    soil_top(x, y, BEDS[bed]) - 0.012, **how)

    def bed_at(side, y):
        return next(name for name, (x0, y0, x1, y1) in BEDS.items()
                    if x0 < side * 5.5 < x1 and y0 <= y <= y1)

    for side, facing_wall in ((1, 0.0), (-1, math.pi)):
        for kind, y in zip(LARGE_PLANTS[side], LARGE_ROWS):
            if side > 0 and ALCOVE[0] < y < ALCOVE[1] + 1.0:
                y = ALCOVE[1] + 1.0
            grow(kind, side * 5.5, y, bed_at(side, y), lean=0.02, size=(0.90, 1.0),
                 angle=facing_wall + rng.uniform(-0.06, 0.06))
        for index, y in enumerate(COLUMN_ROWS):
            if side > 0 and ALCOVE[0] < y < ALCOVE[1]:
                continue
            kind = MEDIUM_PLANTS[(index + (4 if side < 0 else 0)) % len(MEDIUM_PLANTS)]
            grow(kind, side * 5.62, y + rng.uniform(-0.1, 0.1), bed_at(side, y),
                 size=(0.85, 1.0))
        turn = 0 if side > 0 else 6
        for name, (x0, y0, x1, y1) in BEDS.items():
            if not name.startswith("Bed_Aisle") or (x0 + x1) * side < 0:
                continue
            near = x0 if side > 0 else x1
            count = round(11 * (y1 - y0) / 5.8)
            for k in range(count):
                y = y0 + 0.25 + (y1 - y0 - 0.5) * k / (count - 1)
                grow(EDGE_PLANTS[turn % len(EDGE_PLANTS)],
                     near + side * rng.uniform(0.20, 0.32), y + rng.uniform(-0.08, 0.08),
                     name, size=(0.80, 1.08))
                turn += 1
            for k in range(count - 2):
                y = y0 + 0.45 + (y1 - y0 - 0.9) * k / (count - 3)
                grow(MIDDLE_PLANTS[(k + turn) % len(MIDDLE_PLANTS)],
                     near + side * (0.68 + 0.26 * (k % 2)), y + rng.uniform(-0.1, 0.1),
                     name, size=(0.95, 1.25))

    corner_plants = {
        "Front": (("croton", 0.36, 0.30), ("strelitzia", 0.30, -0.28),
                  ("bromeliad", -0.42, -0.42), ("fern", -0.36, 0.05),
                  ("orchid", -0.40, 0.44), ("calathea", 0.02, 0.48),
                  ("anthurium", -0.02, -0.46), ("begonia", 0.0, 0.02)),
        "Back": (("fern", -0.38, -0.36), ("anthurium", -0.42, 0.10),
                 ("fern", 0.36, -0.40), ("philodendron", 0.40, 0.12),
                 ("bromeliad", 0.0, -0.46), ("calathea", -0.30, 0.46),
                 ("orchid", 0.22, -0.18)),
        "Apse": (("fern", -0.38, -0.36), ("monstera", 0.34, 0.24),
                 ("bromeliad", -0.05, -0.46), ("hibiscus", -0.26, 0.36),
                 ("fern", 0.40, -0.40), ("coleus", -0.42, 0.02))}
    for name, (x0, y0, x1, y1) in BEDS.items():
        area = next((key for key in corner_plants if key in name), None)
        if area is None:
            continue
        side = 1 if x0 > 0 else -1
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        for kind, dx, dy in corner_plants[area]:
            grow(kind, cx + side * dx, cy + dy, name, size=(0.82, 1.0))
        if area != "Front":
            palms = kinds["tall_palm"]
            palm = palms[0 if area == "Back" else 1 + (side > 0)]
            planter.put(palm, cx + side * 0.05, cy + 0.22, SOIL_Z, lean=0.0,
                        size=(0.97, 1.0), angle=math.pi / 2 - side * 0.25)

    fill_beds(planter, kinds, m)
    climb_columns(planter, m)
    plant_urns(planter, m)
    plant_pool(planter, m)
    scatter_litter(planter, m)
    planter.finish()
    hang_baskets(m)


def fill_beds(planter: Planter, kinds: dict, m: Materials) -> None:
    rng = planter.rng
    grown = np.random.default_rng(1854)
    patches = []
    for k in range(3):
        f = Foliage()
        f.blob((0, 0, -0.030), (0.21, 0.16, 0.075), 7, 20, MOSS, 0.4, bumps=0.013,
               low=0.0, phase=float(grown.uniform(0, 6)))
        patches.append(f.mesh(f"MossPatch_{'ABC'[k]}", m.planting))
    for name, bed in BEDS.items():
        x0, y0, x1, y1 = bed
        area = (x1 - x0) * (y1 - y0)
        for variants, density, inset in ((patches, 9.0, 0.20), (kinds["baby_tears"], 7.0,
                                                                0.12),
                                         (kinds["lily_turf"], 2.6, 0.16)):
            for _ in range(round(area * density)):
                x = rng.uniform(x0 + inset, x1 - inset)
                y = rng.uniform(y0 + inset, y1 - inset)
                planter.put(planter.next_of(variants[0].name, variants), x, y,
                            soil_top(x, y, bed) - 0.004, size=(0.7, 1.15))


def climb_columns(planter: Planter, m: Materials) -> None:
    grown = np.random.default_rng(1855)
    climbers = [column_vine_mesh(m, grown, "ColumnVine_A", 3.62, [CUT_IVY], False),
                column_vine_mesh(m, grown, "ColumnVine_B", 3.10, [HEARTLEAF, POTHOS],
                                 False),
                column_vine_mesh(m, grown, "ColumnVine_C", 3.62, [HEARTLEAF], True)]
    for side, rows in ((1, (-9.0, -5.0, -1.0, 5.0, 7.0)), (-1, (-7.0, -3.0, 3.0, 5.0))):
        for y in rows:
            planter.put(planter.next_of("column", climbers), side * COLUMN_X, y, 0.0,
                        0.0 if side > 0 else math.pi, (1.0, 1.0), 0.0)
    rails = [rail_vine_mesh(m, grown, "RailVine_A", [CUT_IVY], False),
             rail_vine_mesh(m, grown, "RailVine_B", [HEARTLEAF, POTHOS], False),
             rail_vine_mesh(m, grown, "RailVine_C", [HEARTLEAF], True)]
    for y, k in ((-8.0, 0), (-4.0, 2), (-2.0, 1), (2.0, 0), (4.0, 2)):
        planter.put(rails[k], GALLERY_X[1], y, GALLERY_Z, 0.0, (1.0, 1.0), 0.0)
    for y, k in ((-6.0, 1), (0.0, 2), (6.0, 0)):
        planter.put(rails[k], COLUMN_X - 0.085, y, CAPITAL_TOP + 0.02, math.pi,
                    (0.88, 0.88), 0.0)


def plant_urns(planter: Planter, m: Materials) -> None:
    grown = np.random.default_rng(1856)
    agave = agave_mesh(m, grown, "UrnAgave")
    topiary = topiary_mesh(m, grown, "UrnTopiary")
    f = Foliage()
    f.blob((0, 0, 0), (0.185, 0.185, 0.05), 5, 20, MOSS, 0.4, bumps=0.004, low=0.0)
    cushion = f.mesh("UrnMoss", m.planting)
    for x, y in URNS:
        planter.put(cushion, x, y, 0.955, size=(1.0, 1.0), lean=0.0)
        planter.put(agave if y < POOL_CENTRE.y else topiary, x, y, 0.985,
                    size=(0.97, 1.03), lean=0.0)


def plant_pool(planter: Planter, m: Materials) -> None:
    rng = planter.rng
    grown = np.random.default_rng(1857)
    pads = [lily_pad_mesh(m, grown, f"LilyPad_{'ABC'[k]}", radius)
            for k, radius in enumerate((0.20, 0.155, 0.115))]
    lilies = [water_lily_mesh(m, grown, "WaterLily_A", LILY_WHITE),
              water_lily_mesh(m, grown, "WaterLily_B", LILY_MAGENTA)]
    reeds = [papyrus_mesh(m, grown, "Papyrus_A"), papyrus_mesh(m, grown, "Papyrus_B")]
    hx, hy = POOL_HALF
    taken = []

    def claim(x, y, radius):
        from_fountain = math.hypot(x, y)
        if from_fountain < 1.22 + radius or abs(x) > hx - radius - 0.03 \
                or abs(y) > hy - radius - 0.03:
            return False
        if any(math.hypot(x - a, y - b) < radius + r for a, b, r in taken):
            return False
        taken.append((x, y, radius))
        return True

    reed_sites = [(-1.25, 2.95), (-0.80, 3.05), (1.20, 2.98), (0.72, 3.06)]
    taken.extend((x, y, 0.20) for x, y in reed_sites)
    for index, (x, y) in enumerate(reed_sites):
        planter.put(reeds[index % 2], x, POOL_CENTRE.y + y, WATER_Z - 0.28,
                    size=(0.85, 1.05), lean=0.03)
    rafts = [(-1.15, -2.55), (1.10, -2.35), (-1.35, 1.55), (1.30, 1.75), (0.15, -2.9),
             (0.1, 2.4)]
    for cx, cy in rafts:
        bloomed = False
        for _ in range(60):
            x, y = rng.gauss(cx, 0.34), rng.gauss(cy, 0.34)
            if not bloomed:
                if claim(x, y, 0.10):
                    planter.put(planter.next_of("lily", lilies), x, POOL_CENTRE.y + y,
                                WATER_Z + 0.004, lean=0.05, size=(0.95, 1.2))
                    bloomed = True
                continue
            pick = rng.choice((0, 0, 1, 1, 2))
            radius = (0.20, 0.155, 0.115)[pick]
            if claim(x, y, radius * 0.98):
                planter.put(pads[pick], x, POOL_CENTRE.y + y, WATER_Z + 0.004, lean=0.0,
                            size=(0.94, 0.98))


def scatter_litter(planter: Planter, m: Materials) -> None:
    """Leaves and petals on the tile, thickest against the beds."""
    rng = planter.rng
    grown = np.random.default_rng(1858)
    leaves = [fallen_leaf_mesh(m, grown, f"FallenLeaf_{k}", *shape) for k, shape in (
        ("A", (0.095, 0.026, FALLEN_YELLOW, SOFT)), ("B", (0.115, 0.030, FALLEN_BROWN,
                                                          SOFT)),
        ("C", (0.080, 0.028, FALLEN_RED, SOFT)), ("D", (0.150, 0.020, FALLEN_BROWN, SOFT,
                                                        lance)),
        ("E", (0.105, 0.030, HIBISCUS, SOFT)))]
    petals = [fallen_leaf_mesh(m, grown, f"FallenPetal_{k}", 0.050, 0.019, cell, PETAL)
              for k, cell in (("A", HIBISCUS_PINK), ("B", HIBISCUS_RED),
                              ("C", BOUGAINVILLEA))]
    hx, hy = POOL_HALF

    def covered(x, y):
        if abs(x) < hx + 0.42 and abs(y - POOL_CENTRE.y) < hy + 0.42:
            return True
        if any(math.hypot(x - a, y - b) < 0.40 for a, b in URNS):
            return True
        if any(math.hypot(abs(x) - COLUMN_X, y - f) < 0.32 for f in FRAMES):
            return True
        wall = BED_WALL + 0.05
        return any(x0 - wall < x < x1 + wall and y0 - wall < y < y1 + wall
                   for x0, y0, x1, y1 in BEDS.values())

    for x0, y0, x1, y1 in BEDS.values():
        for _ in range(42):
            out = BED_WALL + 0.06 + rng.expovariate(1 / 0.28)
            if x1 - x0 < y1 - y0 - 0.5:
                x = x0 - out if x0 > 0 else x1 + out
                y = rng.uniform(y0, y1)
            else:
                edge = rng.randrange(4)
                x = rng.uniform(x0, x1) if edge < 2 else (x0 - out, x1 + out)[edge - 2]
                y = rng.uniform(y0, y1) if edge >= 2 else (y0 - out, y1 + out)[edge]
            if covered(x, y) or abs(x) > 4.7:
                continue
            kind = ("petal", petals) if rng.random() < 0.36 else ("leaf", leaves)
            planter.put(planter.next_of(*kind), x, y, 0.001, size=(0.7, 1.15), lean=0.05)


def hang_baskets(m: Materials) -> None:
    grown = np.random.default_rng(1859)
    baskets = [basket_mesh(m, grown, f"HangingBasket_{'ABC'[k]}", k) for k in range(3)]
    for index, y in enumerate((-9.0, -7.0, -3.0, 1.0, 5.0)):
        x, _, z = next(point for point in HANGING_POINTS if abs(point[1] - y) < 0.01)
        pivot = place(f"Basket_{index + 1}", None, Matrix.Translation((x, y, z)))
        pivot.empty_display_size = 0.1
        place(f"Basket_{index + 1}_Planting", baskets[index % 3], turned(index * 1.9),
              pivot)
        LOOP.sway(pivot, 1.1 + 0.15 * (index % 3), 9 + index % 3, index * 1.7 + 0.6)


# --- Props ------------------------------------------------------------------------------

# Slots of a prop's mesh, after the iron's three (Materials.make_props).
(WOOD, BRASS, COPPER, CLAY, PRINT, CHINA, BLOWN, BOTTLE, EARTH, FLAME, RUBBER, TALLOW,
 CARVED) = range(3, 16)
PROP_TILES = {WOOD: 0.6, BRASS: 0.25, COPPER: 0.25, CLAY: 0.3, EARTH: 0.8, CARVED: 1.2}

BENCH_AT = Vector((5.90, 2.15, 0.0))
CAFE_AT = Vector((-2.70, -7.35, 0.0))
SUNDIAL_AT = Vector((2.65, 8.15, 0.0))
BIRDCAGE_AT = Vector((-1.75, 7.45, 0.0))
SEATS = ((4.36, -4.0, -1), (-4.36, -2.0, 1), (4.36, 6.0, -1))


class PropBuilder(Builder):
    """A Builder over the props' slots: boards take their grain along their
    longer side, and faces can show a cell of the prints."""

    def __init__(self):
        super().__init__(0.5, TRIM, trim=True)

    def use(self, slot: int, tile: float = None):
        return super().use(slot, tile or PROP_TILES.get(slot, 0.5))

    def quad(self, a, b, c, d, matrix=None, uvs=None):
        if uvs is None and not self.trimmed:
            corners = [Vector(p) for p in (a, b, c, d)]
            wide = (corners[1] - corners[0]).length / self.tile
            high = (corners[2] - corners[1]).length / self.tile
            u, v = RANDOM.random(), RANDOM.random()
            uvs = [(u, v), (u + wide, v), (u + wide, v + high), (u, v + high)] \
                if wide >= high else \
                [(u, v), (u, v + wide), (u + high, v + wide), (u + high, v)]
        return super().quad(a, b, c, d, matrix, uvs)

    @staticmethod
    def cell_uv(cell: int, u: float, v: float):
        return ((cell % ATLAS_CELLS + 0.01 + 0.98 * u) / ATLAS_CELLS,
                (cell // ATLAS_CELLS + 0.01 + 0.98 * v) / ATLAS_CELLS)

    def sheet(self, rows, cell: int, area=(0.0, 0.0, 1.0, 1.0), matrix=Matrix()):
        """A grid of points showing part of a cell: u along a row, v up the
        rows."""
        grid = [[self.vert(p, matrix) for p in row] for row in rows]
        x0, y0, x1, y1 = area
        high, wide = len(rows) - 1, len(rows[0]) - 1
        at = lambda i, j: self.cell_uv(cell, x0 + (x1 - x0) * i / wide,
                                       y0 + (y1 - y0) * j / high)
        for j in range(high):
            for i in range(wide):
                self.face((grid[j][i], grid[j][i + 1], grid[j + 1][i + 1],
                           grid[j + 1][i]),
                          [at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)])

    def printed_lathe(self, profile, segments: int, cell: int, matrix=Matrix(),
                      band=(0.0, 1.0)):
        """A turned body whose skin is one cell, wrapped once round."""
        along = [0.0]
        for a, b in zip(profile, profile[1:]):
            along.append(along[-1] + math.dist(a, b))
        rows = [[self.vert((r * math.cos(TAU * s / segments),
                            r * math.sin(TAU * s / segments), z), matrix)
                 for s in range(segments)] for r, z in profile]
        level = [band[0] + (band[1] - band[0]) * a / along[-1] for a in along]
        for j in range(len(rows) - 1):
            for s in range(segments):
                t = (s + 1) % segments
                self.face((rows[j][s], rows[j][t], rows[j + 1][t], rows[j + 1][s]),
                          [self.cell_uv(cell, s / segments, level[j]),
                           self.cell_uv(cell, (s + 1) / segments, level[j]),
                           self.cell_uv(cell, (s + 1) / segments, level[j + 1]),
                           self.cell_uv(cell, s / segments, level[j + 1])])

    def tube(self, points, radius: float, sides: int = 8, closed: bool = False,
             taper=None, matrix=Matrix()):
        """Round stock bent along any curve, without twisting."""
        points = [Vector(p) for p in points]
        count, ups, up = len(points), [], None
        for i in range(count):
            before = points[i - 1] if closed or i else points[0]
            after = points[(i + 1) % count] if closed or i < count - 1 else points[-1]
            ahead = (after - before).normalized()
            up = ahead.orthogonal() if up is None else up - ahead * up.dot(ahead)
            up = up.normalized()
            ups.append(up)
        self.sweep(points, round_section(radius, sides), lambda i: ups[i], closed,
                   smooth=True, matrix=matrix, taper=taper)

    def ring(self, radius: float, section, matrix=Matrix(), steps: int = 64):
        """A flat or round bar bent into a circle about local z."""
        self.sweep([(*p, 0.0) for p in arc(radius, 0.0, TAU, steps)[:-1]], section,
                   (0, 0, 1), closed=True, matrix=matrix)

    def done(self, name: str, m: Materials) -> bpy.types.Mesh:
        return make_mesh(name, self, m.props)


def tipped(angle: float, axis: str = "X") -> Matrix:
    return Matrix.Rotation(angle, 4, axis)


# The pots' profile: (radius, height) in parts of the pot's, up the outside,
# over the rim and down the inside.
POT_PROFILE = ((0.0, 0.03), (0.10, 0.03), (0.12, 0.0), (0.63, 0.0), (0.66, 0.03),
               (0.85, 0.72), (0.86, 0.745), (0.96, 0.755), (0.99, 0.775), (1.0, 0.95),
               (0.985, 0.985), (0.94, 1.0), (0.89, 0.985), (0.87, 0.93), (0.80, 0.70),
               (0.61, 0.07), (0.0, 0.06))


def flowerpot(b: PropBuilder, matrix, radius: float, height: float,
              filled: bool = False, segments: int = 32) -> None:
    b.use(CLAY).lathe([(r * radius, z * height) for r, z in POT_PROFILE], segments,
                      matrix)
    if filled:
        b.use(EARTH).lathe([(radius * 0.86, height * 0.86), (radius * 0.55, height * 0.90),
                            (radius * 0.2, height * 0.87), (0.0, height * 0.89)], 14, matrix)


def shard(b: PropBuilder, matrix, radius: float, height: float, start: float,
          turn: float, top, steps: int = 18, thick: float = 0.011) -> None:
    """A piece of a broken pot's wall, up to top(u) of its height."""
    b.use(CLAY)
    outer, inner = [], []
    levels = (0.0, 0.3, 0.6, 0.74, 0.76, 1.0)
    for i in range(steps + 1):
        u = i / steps
        angle, reach = start + turn * u, top(u)
        way = Vector((math.cos(angle), math.sin(angle), 0.0))
        column, back = [], []
        for level in levels:
            z = min(level, reach)
            wide = radius * (0.66 + 0.22 * z + (0.12 if z > 0.75 else 0.0))
            column.append(b.vert(way * wide + Vector((0, 0, z * height)), matrix))
            back.append(b.vert(way * (wide - thick) + Vector((0, 0, z * height)), matrix))
        outer.append(column)
        inner.append(back)
    last = len(levels) - 1
    for i in range(steps):
        for k in range(last):
            if (outer[i][k].co - outer[i][k + 1].co).length < 1e-6 \
                    and (outer[i + 1][k].co - outer[i + 1][k + 1].co).length < 1e-6:
                continue
            b.face((outer[i][k], outer[i + 1][k], outer[i + 1][k + 1], outer[i][k + 1]))
            b.face((inner[i][k], inner[i][k + 1], inner[i + 1][k + 1], inner[i + 1][k]))
        b.face((outer[i][last], outer[i + 1][last], inner[i + 1][last], inner[i][last]))
        b.face((outer[i][0], inner[i][0], inner[i + 1][0], outer[i + 1][0]))
    for i, order in ((0, 1), (steps, -1)):
        for k in range(last):
            if (outer[i][k].co - outer[i][k + 1].co).length > 1e-6:
                b.face((outer[i][k], outer[i][k + 1], inner[i][k + 1],
                        inner[i][k])[::order])


def handle_turning(b: PropBuilder, matrix, length: float, radius: float) -> None:
    """A turned ash handle along local z, a brass ferrule at its foot."""
    b.use(BRASS).lathe([(radius * 0.62, 0.0), (radius * 0.66, 0.004),
                        (radius * 0.72, 0.022), (radius * 0.6, 0.026)], 16, matrix)
    b.use(WOOD).lathe([(radius * 0.66, 0.020), (radius * 0.95, length * 0.30),
                       (radius, length * 0.50), (radius * 0.80, length * 0.72),
                       (radius * 0.86, length * 0.84), (radius * 1.10, length * 0.93),
                       (radius * 0.9, length * 0.985), (0.0, length)], 18, matrix)


def trowel(b: PropBuilder, matrix) -> None:
    """Lying along +x, its blade a scoop."""
    b.use(CAST)
    top, under = [], []
    for i in range(15):
        t = i / 14
        half = 0.036 * min(1.0, 3.5 * t + 0.42) * (1 - max(0.0, (t - 0.55) / 0.45) ** 2.2)
        row = []
        for j in range(9):
            s = 2 * j / 8 - 1
            row.append(Vector((0.02 + 0.165 * t, half * s,
                               0.010 + 0.016 * s * s * (1 - 0.6 * t) + 0.006 * t)))
        top.append(row)
        under.append([p - Vector((0, 0, 0.0018)) for p in row])
    b.sheet([row[::-1] for row in top], CLOTH, matrix=matrix)
    b.sheet(under, CLOTH, matrix=matrix)
    b.use(BRASS).tube(spline([(-0.075, 0, 0.030), (-0.045, 0, 0.032), (-0.015, 0, 0.018),
                              (0.03, 0, 0.012)], 6), 0.0055, 10, matrix=matrix)
    handle_turning(b, matrix @ facing((-0.065, 0, 0.030), (-1, 0, -0.10)), 0.125, 0.0155)


def secateurs(b: PropBuilder, matrix) -> None:
    """Open, lying flat, a coiled spring between the handles."""
    for side in (-1, 1):
        lean = matrix @ turned(side * 0.17)
        b.use(CAST).sweep(spline([(0.0, 0, 0.012 + 0.003 * side), (0.03, side * 0.006, 0.012),
                                  (0.062, side * 0.002, 0.012)], 8),
                          flat(0.020, 0.0035), (0, 0, 1), matrix=lean,
                          taper=lambda t: 1.0 - 0.86 * t ** 1.6)
        b.use(RUBBER).tube(spline([(0.0, 0.0, 0.012), (-0.03, -side * 0.014, 0.012),
                                   (-0.08, -side * 0.024, 0.012),
                                   (-0.135, -side * 0.015, 0.012)], 8), 0.0065, 10,
                           matrix=lean, taper=lambda t: 0.8 + 0.35 * math.sin(3 * t))
    b.use(BRASS).lathe([(0.010, 0.0), (0.010, 0.022), (0.007, 0.025), (0.0, 0.026)], 16,
                       matrix)
    coil = [(-0.035 + 0.006 * math.cos(TAU * k / 10), -0.017 + 0.034 * k / 70,
             0.012 + 0.006 * math.sin(TAU * k / 10)) for k in range(71)]
    b.use(CAST).tube(coil, 0.0009, 5, matrix=matrix)


def twine_ball(b: PropBuilder, matrix, radius: float) -> None:
    """One long string wound over and over, and its loose end."""
    points = []
    for k in range(760):
        t = k / 759
        angle, lean = TAU * 54 * t, TAU * 9.3 * t
        way = Vector((math.cos(angle), math.sin(angle) * 0.95, math.sin(angle) * 0.31))
        points.append(turned(lean) @ tipped(0.9 * math.sin(lean * 0.37)) @ way
                      * (radius * (0.93 + 0.09 * math.sin(k * 0.9)))
                      + Vector((0, 0, radius)))
    b.use(WOOD).sphere((0, 0, radius), radius * 0.93, 18, 10, matrix=matrix)
    b.use(TALLOW).tube(points, 0.0025, 5, matrix=matrix)
    b.tube(spline([(radius * 0.9, 0, radius * 0.7), (radius * 1.5, 0.02, 0.004),
                   (radius * 2.2, -0.03, 0.003), (radius * 3.0, 0.03, 0.003),
                   (radius * 3.3, 0.09, 0.003)], 8), 0.0021, 5, matrix=matrix)


def watering_can(b: PropBuilder, matrix) -> None:
    """A brass-bound copper can, its long spout towards +x."""
    b.use(COPPER).lathe([(0.0, 0.012), (0.118, 0.012), (0.122, 0.0), (0.128, 0.004),
                         (0.126, 0.022), (0.120, 0.028), (0.112, 0.21), (0.116, 0.218),
                         (0.116, 0.228), (0.106, 0.236), (0.072, 0.252), (0.070, 0.244),
                         (0.100, 0.226), (0.104, 0.20), (0.112, 0.03), (0.0, 0.02)], 44,
                        matrix)
    b.use(BRASS)
    for z, r in ((0.030, 0.1215), (0.120, 0.1175), (0.208, 0.1135)):
        b.ring(r, round_section(0.0035, 6), matrix @ moved(0, 0, z), 44)
    spout = spline([(0.105, 0, 0.055), (0.17, 0, 0.075), (0.26, 0, 0.17), (0.40, 0, 0.300),
                    (0.56, 0, 0.375)], 9)
    b.use(COPPER).tube(spout, 0.024, 18, matrix=matrix, taper=lambda t: 1.0 - 0.56 * t)
    b.use(BRASS)
    way = Vector((0.90, 0, 0.42))
    b.lathe([(0.012, -0.012), (0.014, 0.0), (0.030, 0.035), (0.040, 0.050), (0.042, 0.054),
             (0.038, 0.060), (0.020, 0.066), (0.0, 0.068)], 28,
            matrix @ facing((0.55, 0, 0.370), way))
    for ring in (0.012, 0.024, 0.033):
        for k in range(round(ring * 600)):
            angle = TAU * k / round(ring * 600)
            b.sphere((ring * math.cos(angle), ring * math.sin(angle), 0.062), 0.0018, 5, 3,
                     matrix=matrix @ facing((0.55, 0, 0.370), way))
    b.tube(spline([(0.10, 0, 0.236), (0.06, 0, 0.36), (-0.06, 0, 0.385), (-0.17, 0, 0.30),
                   (-0.19, 0, 0.17), (-0.115, 0, 0.09)], 9), 0.0085, 12, matrix=matrix)
    b.tube([(0.095, 0, 0.215), (0.20, 0, 0.225), (0.31, 0, 0.222)], 0.0045, 8,
           matrix=matrix)
    for at in ((0.10, 0, 0.238), (-0.118, 0, 0.09)):
        b.sphere(at, 0.014, 14, 8, matrix=matrix)


def mister(b: PropBuilder, matrix) -> None:
    b.use(COPPER).lathe([(0.0, 0.004), (0.036, 0.0), (0.040, 0.006), (0.043, 0.035),
                         (0.041, 0.075), (0.030, 0.105), (0.016, 0.122), (0.014, 0.132)],
                        32, matrix)
    b.use(BRASS).lathe([(0.017, 0.128), (0.019, 0.132), (0.019, 0.146), (0.012, 0.150),
                        (0.008, 0.156), (0.008, 0.185), (0.012, 0.188), (0.013, 0.198),
                        (0.0, 0.203)], 22, matrix)
    b.tube([(0.0, 0, 0.170), (0.05, 0, 0.170)], 0.0055, 10, matrix=matrix)
    b.lathe([(0.0055, 0.0), (0.011, 0.004), (0.011, 0.012), (0.004, 0.016), (0.0, 0.016)],
            16, matrix @ facing((0.048, 0, 0.170), (1, 0, 0)))
    b.tube(spline([(0.008, 0, 0.158), (0.035, 0, 0.150), (0.040, 0, 0.120),
                   (0.028, 0, 0.108)], 6), 0.0028, 8, matrix=matrix)
    b.tube(spline([(-0.012, 0, 0.140), (-0.055, 0, 0.135), (-0.068, 0, 0.085),
                   (-0.042, 0, 0.030)], 7), 0.0045, 10, matrix=matrix)


def open_book(b: PropBuilder, matrix, half: float = 0.165, height: float = 0.235) -> None:
    """Lying open: a cloth case, two swelling blocks of leaves and one leaf
    lifting."""
    b.use(PRINT)
    y0, y1 = -height / 2, height / 2
    swell = lambda t: 0.007 + 0.020 * math.sin(math.pi * min(1.0, 0.10 + 0.72 * t)) ** 0.8 \
        * (1 - 0.35 * t)
    for side, cell in ((-1, PLATE), (1, PAGE)):
        xs = [side * half * k / 14 for k in range(15)]
        lift = [swell(k / 14) if k else 0.010 for k in range(15)]
        order = slice(None, None, side)
        b.sheet([[Vector((x, y, z)) for x, z in list(zip(xs, lift))[order]]
                 for y in np.linspace(y0, y1, 3)], cell, matrix=matrix)
        edge = side * half
        for a, c in (((edge, y0), (edge, y1)),):
            for k in range(5):
                low, high = lift[-1] * k / 5, lift[-1] * (k + 0.8) / 5
                b.sheet([[Vector((a[0] - side * 0.001 * (k % 2), a[1], low)),
                          Vector((c[0], c[1], low))],
                         [Vector((a[0], a[1], high)), Vector((c[0], c[1], high))]],
                        PAGE, (0.02, 0.01, 0.98, 0.04), matrix)
        for y in (y0, y1):
            b.sheet([[Vector((x, y, 0.003)) for x in xs],
                     [Vector((x, y, z)) for x, z in zip(xs, lift)]], PAGE,
                    (0.02, 0.01, 0.98, 0.04), matrix)
        b.sheet([[Vector((side * (half + 0.006) * u, y, 0.0025)) for u in (0, 1)][order]
                 for y in (y0 - 0.006, y1 + 0.006)], CLOTH, matrix=matrix)
    b.sheet([[Vector((0.10 * math.sin(1.35 * t) * t ** 0.5 + 0.02 * t, y,
                      0.012 + 0.105 * math.sin(1.5 * t))) for t in np.linspace(0, 1, 9)]
             for y in np.linspace(y0, y1, 3)], PAGE, matrix=matrix)


def closed_book(b: PropBuilder, matrix, size=(0.17, 0.24, 0.035)) -> None:
    w, d, h = size
    b.use(PRINT)
    corner = lambda x, y, z: Vector((x * w / 2, y * d / 2, z))
    for z in (h, 0.0):
        b.sheet([[corner(-1, y, z), corner(1, y, z)] for y in (-1, 1)], CLOTH,
                matrix=matrix)
    b.sheet([[corner(-1 - 0.06 * math.sin(math.pi * t), y, h * t) for y in (-1, 1)]
             for t in np.linspace(0, 1, 7)], CLOTH, (0.02, 0.02, 0.05, 0.98), matrix)
    inner = 0.965
    for a, c in (((-1, -inner), (inner, -inner)), ((inner, -inner), (inner, inner)),
                 ((inner, inner), (-1, inner))):
        b.sheet([[corner(*a, z), corner(*c, z)] for z in (0.003, h - 0.003)], PAGE,
                (0.02, 0.01, 0.98, 0.04), matrix)


def glass_shell(b: PropBuilder, slot: int, profile, segments: int, matrix,
                thick: float = 0.0035) -> None:
    """Blown glass with an inside: profile up the outside, then back down."""
    foot = profile[0][1] + 2.0 * thick
    inside = [(max(r - thick, 0.0), max(z, foot) if r > thick or z < foot else z - thick)
              for r, z in profile]
    b.use(slot).lathe([*profile, *inside[::-1]], segments, matrix)


def bell_cloche(b: PropBuilder, matrix) -> None:
    profile = [(0.128, 0.0), (0.133, 0.003), (0.133, 0.009), (0.125, 0.014),
               (0.120, 0.05), (0.117, 0.13)]
    profile += [(0.117 * math.cos(a), 0.13 + 0.105 * math.sin(a))
                for a in np.linspace(0.15, 1.45, 10)]
    glass_shell(b, BLOWN, profile + [(0.0, 0.2352)], 48, matrix)
    b.use(BLOWN).lathe([(0.012, 0.234), (0.009, 0.243), (0.014, 0.252), (0.021, 0.264),
                        (0.018, 0.277), (0.0, 0.282)], 24, matrix)


def bottle(b: PropBuilder, matrix, slot: int, radius: float, height: float,
           corked: bool = True) -> None:
    r, h = radius, height
    glass_shell(b, slot, [(0.0, 0.006), (r * 0.72, 0.003), (r * 0.94, 0.0), (r, r * 0.12),
                          (r, h * 0.56), (r * 0.92, h * 0.64), (r * 0.62, h * 0.71),
                          (r * 0.36, h * 0.76), (r * 0.32, h * 0.94), (r * 0.42, h * 0.95),
                          (r * 0.42, h * 0.99), (r * 0.34, h)], 30, matrix, 0.0025)
    if corked:
        b.use(WOOD).lathe([(r * 0.24, h * 0.93), (r * 0.27, h * 1.04), (r * 0.24, h * 1.055),
                           (0.0, h * 1.055)], 14, matrix)


def candle_lantern_mesh(m: Materials) -> bpy.types.Mesh:
    """A small brass lantern standing on its base, its candle alight."""
    b = PropBuilder()
    b.use(BRASS)
    square = turned(math.pi / 4)
    b.lathe([(0.0, 0.004), (0.080, 0.0), (0.084, 0.004), (0.084, 0.016), (0.074, 0.022),
             (0.0, 0.022)], 4, square)
    b.lathe([(0.078, 0.196), (0.090, 0.198), (0.090, 0.206), (0.060, 0.232),
             (0.030, 0.246), (0.028, 0.262), (0.036, 0.264), (0.036, 0.270), (0.0, 0.286)],
            4, square)
    for sx in (-1, 1):
        for sy in (-1, 1):
            b.box((sx * 0.050, sy * 0.050, 0.108), (0.007, 0.007, 0.178))
    for k in range(4):
        side = turned(k * math.pi / 2)
        for z in (0.030, 0.190):
            b.box((0.050, 0, z), (0.006, 0.094, 0.007), side)
        b.tube([(0.052, -0.045, 0.034), (0.053, 0.0, 0.11), (0.052, 0.045, 0.186)], 0.0013,
               5, matrix=side)
        b.tube([(0.052, 0.045, 0.034), (0.053, 0.0, 0.11), (0.052, -0.045, 0.186)], 0.0013,
               5, matrix=side)
    b.ring(0.024, round_section(0.0022, 6), moved(0, 0, 0.306) @ tipped(math.pi / 2), 28)
    b.lathe([(0.024, 0.022), (0.030, 0.026), (0.024, 0.034), (0.0, 0.034)], 22)
    b.use(TALLOW).lathe([(0.0175, 0.032), (0.0185, 0.060), (0.0170, 0.098),
                         (0.0185, 0.104), (0.012, 0.102), (0.0, 0.099)], 20)
    b.tube([(0.018, 0.003, 0.100), (0.0195, 0.003, 0.080), (0.019, 0.004, 0.062)], 0.0032,
           6)
    b.use(CAST).tube([(0, 0, 0.098), (0.001, 0, 0.108)], 0.0008, 5)
    b.use(FLAME).lathe([(0.0, 0.106), (0.0040, 0.112), (0.0052, 0.119), (0.0036, 0.129),
                        (0.0012, 0.139), (0.0, 0.143)], 12)
    return b.done("CandleLantern", m)


def seedlings(m: Materials, name: str, sites, height: float, cell: int, seed: int):
    """Young plants, a pair or two of leaves each, standing at sites."""
    f, rng = Foliage(), np.random.default_rng(seed)
    for site in sites:
        site = np.asarray(site, dtype=float)
        tall = height * rng.uniform(0.7, 1.2)
        bend = rng.normal(0, 0.10, 2) * tall
        t = np.linspace(0, 1, 5)[:, None]
        stem = site + UP * tall * t + np.array([*bend, 0.0]) * t ** 2
        f.tubes(stem[None], np.linspace(0.05, 0.03, 5)[None] * height * 0.45, 5, SOFT,
                SOFT_STALK)
        turn = rng.uniform(0, TAU)
        for level, size in ((1.0, 0.55), (0.72, 0.72), (0.42, 0.62)):
            foot = sampled(stem, np.array([level]))[0]
            azimuth = turn + np.array([0.0, math.pi]) + level * 4.0
            curves, sides = arches(foot, azimuth, tall * size, 0.75, 1.75, 5)
            f.blades(curves, sides, np.broadcast_to(
                tall * size * 0.26 * ovate(np.linspace(0, 1, 6)), (2, 6)), cell, SOFT, 4,
                0.22, 0.10, 0.05, rng=rng)
    return f.mesh(name, m.planting)


def potting_bench_mesh(m: Materials) -> bpy.types.Mesh:
    """1.7 m along x, its front towards -y: a plank top with an upstand, a
    slatted shelf below, a hutch of two shelves behind."""
    b = PropBuilder()
    b.use(WOOD)
    for k in range(5):
        y = -0.235 + k * 0.1175
        b.box((RANDOM.uniform(-0.006, 0.006), y, 0.838 + RANDOM.uniform(-0.002, 0.002)),
              (1.70, 0.1135, 0.034))
    for x in (-0.79, 0.79):
        for y in (-0.25, 0.25):
            b.box((x, y, 0.41), (0.07, 0.07, 0.82))
        b.box((x, 0, 0.76), (0.034, 0.43, 0.10))
        b.box((x, 0, 0.20), (0.034, 0.43, 0.06))
        b.box((x, 0.262, 1.13), (0.05, 0.035, 0.56))
        b.box((x * 1.055, -0.01, 0.905), (0.022, 0.56, 0.10))
    for y in (-0.272, 0.272):
        b.box((0, y, 0.765), (1.51, 0.026, 0.11))
    for k in range(7):
        b.box((0, -0.222 + k * 0.074, 0.242), (1.60, 0.052, 0.022))
    b.box((0, 0.283, 0.915), (1.70, 0.022, 0.12))
    b.box((0, 0.200, 1.175), (1.64, 0.145, 0.024))
    b.box((0, 0.200, 1.420), (1.72, 0.165, 0.026))
    for k in range(9):
        b.box((-0.72 + 0.18 * k, 0.279, 1.21), (0.09, 0.012, 0.42))
    b.use(CAST)
    for x in (-0.79, 0.79):
        for z in (1.160, 1.404):
            b.tube(spline([(x, 0.245, z - 0.13), (x, 0.215, z - 0.10), (x, 0.17, z - 0.05),
                           (x, 0.145, z)], 5), 0.005, 8)
    b.use(BRASS)
    for x in (-0.55, -0.18, 0.18, 0.55):
        b.tube(spline([(x, 0.128, 1.162), (x, 0.118, 1.13), (x, 0.095, 1.125),
                       (x, 0.092, 1.150)], 5), 0.0028, 7)
    for x in (-0.79, 0.79):
        for z in (0.74, 0.79):
            b.rivet((x, -0.286, z), (0, -1, 0), 0.009)
    return b.done("PottingBench", m)


def seed_tray_mesh(m: Materials) -> bpy.types.Mesh:
    b = PropBuilder()
    b.use(WOOD)
    for y in (-0.112, 0.112):
        b.box((0, y, 0.034), (0.36, 0.011, 0.068))
    for x in (-0.175, 0.175):
        b.box((x, 0, 0.034), (0.011, 0.214, 0.068))
    for y in (-0.072, 0.0, 0.072):
        b.box((0, y, 0.005), (0.35, 0.066, 0.008))
    b.use(EARTH)
    rows = [[b.vert((-0.17 + 0.34 * i / 16, -0.107 + 0.214 * j / 10,
                     0.050 + 0.004 * math.sin(i * 2.1 + j) * math.cos(j * 1.7)))
             for i in range(17)] for j in range(11)]
    for j in range(10):
        for i in range(16):
            b.face((rows[j][i], rows[j][i + 1], rows[j + 1][i + 1], rows[j + 1][i]))
    b.use(WOOD).box((0.150, -0.02, 0.085), (0.002, 0.022, 0.09))
    return b.done("SeedTray", m)


def pot_mesh(m: Materials, name: str, radius: float, height: float, filled: bool):
    b = PropBuilder()
    flowerpot(b, Matrix(), radius, height, filled)
    return b.done(name, m)


def build_potting_bench(m: Materials) -> None:
    bench = Matrix.Translation(BENCH_AT) @ turned(-math.pi / 2)
    on = lambda x, y, z=0.855, turn=0.0: bench @ moved(x, y, z) @ turned(turn)
    place("PottingBench", potting_bench_mesh(m), bench)

    pot, planted = pot_mesh(m, "FlowerPot", 0.075, 0.130, False), \
        pot_mesh(m, "PlantedPot", 0.075, 0.130, True)
    empties = [on(-0.70, 0.10) @ moved(0, 0, 0.034 * k) @ turned(k * 1.3)
               @ tipped(0.012 * math.sin(k * 2.0)) for k in range(6)]
    empties += [on(-0.53, 0.13) @ moved(0, 0, 0.034 * k) @ turned(k * 2.3) for k in range(3)]
    empties += [on(-0.52, -0.10, 0.855 + 0.066) @ turned(0.5) @ tipped(math.pi / 2 + 0.115)]
    empties += [on(x, 0.02, 0.253) @ moved(0, 0, 0.055 * k) @ Matrix.Scale(1.6, 4)
                @ turned(k * 1.7) for x, count in ((-0.62, 3), (-0.30, 2)) for k in range(count)]
    empties += [on(-0.10, 0.04, 0.253 + 0.118) @ turned(1.35) @ tipped(math.pi / 2 + 0.115)
                @ Matrix.Scale(1.7, 4)]
    empties += [on(x, 0.20, 1.187, k) @ Matrix.Scale(0.62, 4)
                for k, x in enumerate((-0.70, -0.58, 0.60))]
    empties += [on(-0.58, 0.20, 1.187 + 0.022) @ Matrix.Scale(0.62, 4)]
    place_all("FlowerPot", pot, empties)
    filled = [on(-0.36, 0.17, turn=1.0) @ Matrix.Scale(0.85, 4),
              on(-0.42, 0.20, 1.187) @ Matrix.Scale(0.72, 4),
              on(-0.28, 0.20, 1.187, 2.0) @ Matrix.Scale(0.72, 4),
              on(0.30, 0.02, 0.253) @ Matrix.Scale(1.7, 4),
              on(-1.10, -0.32, 0.0) @ Matrix.Scale(2.1, 4),
              on(-1.12, 0.10, 0.0, 1.0) @ Matrix.Scale(1.7, 4)]
    place_all("PlantedPot", planted, filled)
    rooted = seedlings(m, "PottedCutting", [(0, 0, 0.114), (0.025, 0.02, 0.112)], 0.20,
                       COLEUS, 1902)
    place_all("PottedCutting", rooted, filled)

    tray = seed_tray_mesh(m)
    trays = [on(-0.16, -0.12, turn=0.06), on(0.66, 0.0, 0.253, 0.1)]
    place_all("SeedTray", tray, trays)
    sprouts = seedlings(m, "Seedlings", [(-0.14 + 0.047 * i, -0.075 + 0.05 * j, 0.050)
                                         for i in range(6) for j in range(4)], 0.052,
                        FERN_LIGHT, 1903)
    place_all("Seedlings", sprouts, trays)

    b = PropBuilder()
    trowel(b, moved(0.13, -0.20, 0.857) @ turned(-0.35))
    secateurs(b, moved(0.70, -0.21, 0.857) @ turned(2.7))
    twine_ball(b, moved(0.60, 0.02, 0.857), 0.036)
    mister(b, moved(0.12, 0.17, 0.857) @ turned(-2.2))
    open_book(b, moved(0.39, -0.10, 0.857) @ turned(0.16))
    closed_book(b, moved(0.45, 0.17, 0.857) @ turned(0.35))
    closed_book(b, moved(0.455, 0.168, 0.893) @ turned(0.12), (0.15, 0.215, 0.028))
    for k, (x, y, turn) in enumerate(((0.02, -0.235, 0.3), (0.06, -0.225, -0.5))):
        corner = (k % 2 * 0.5, k // 2 * 0.5)
        b.use(PRINT).sheet([[Vector((px, py, 0.859 + 0.0012 * k)) for px in (-0.036, 0.036)]
                            for py in (-0.045, 0.045)], PACKETS,
                           (*corner, corner[0] + 0.5, corner[1] + 0.5),
                           moved(x - 0.42, y, 0) @ turned(turn))
    for k in range(4):
        plant_label(b, moved(0.27 + 0.03 * k, 0.12 + 0.012 * k, 0.859 + 0.004 * k)
                    @ turned(1.35 + 0.22 * k) @ tipped(-math.pi / 2), k, 0.16)
    b.use(WOOD).box((0.02, 0.17, 0.863), (0.010, 0.13, 0.008), turned(0.0))
    place("BenchTools", b.done("BenchTools", m), bench)

    b = PropBuilder()
    bell_cloche(b, moved(0.0, 0.09, 0.864))
    for x, slot, radius, height in ((-0.12, BOTTLE, 0.030, 0.165), (-0.04, BLOWN, 0.024, 0.12),
                                    (0.04, BOTTLE, 0.036, 0.20), (0.13, BLOWN, 0.032, 0.150),
                                    (0.215, BOTTLE, 0.022, 0.10), (0.30, BLOWN, 0.028, 0.18),
                                    (0.40, BOTTLE, 0.033, 0.16)):
        bottle(b, moved(x, 0.20 + 0.01 * math.sin(x * 40), 1.187), slot, radius, height)
    bottle(b, moved(-0.20, 0.20, 1.434), BOTTLE, 0.055, 0.26)
    bottle(b, moved(0.62, 0.20, 1.434), BLOWN, 0.045, 0.21, False)
    place("BenchGlass", b.done("BenchGlass", m), bench)

    b = PropBuilder()
    b.use(WOOD).lathe([(0.0, 0.0), (0.138, 0.0), (0.142, 0.004), (0.140, 0.009),
                       (0.0, 0.009)], 40, moved(0.0, 0.09, 0.855))
    b.use(EARTH).lathe([(0.098, 0.865), (0.07, 0.880), (0.03, 0.886), (0.0, 0.887)], 24,
                       moved(0.0, 0.09, 0.0))
    b.use(CLAY)
    flowerpot(b, moved(-0.52, -0.62, 0.115) @ turned(0.7) @ tipped(1.45), 0.10, 0.17)
    ragged = lambda phase: lambda u: 0.55 + 0.22 * math.sin(7 * u + phase) \
        + 0.10 * math.sin(23 * u + phase)
    shard(b, moved(-0.78, -0.60, 0.0) @ turned(0.4), 0.11, 0.18, 0.0, 4.3, ragged(0.6), 30)
    b.use(CLAY).lathe([(0.0, 0.002), (0.072, 0.0), (0.072, 0.012), (0.0, 0.012)], 26,
                      moved(-0.78, -0.60, 0.0))
    for x, y, turn, lean in ((-0.62, -0.78, 1.0, 1.35), (-0.90, -0.82, 3.1, 1.7),
                             (-0.70, -0.44, 5.0, 1.3)):
        shard(b, moved(x, y, 0.028) @ turned(turn) @ tipped(lean, "Y") @ moved(-0.09, 0),
              0.11, 0.17, -0.4, 0.8, ragged(turn), 8)
    b.use(EARTH).lathe([(0.17, 0.0), (0.13, 0.010), (0.07, 0.030), (0.0, 0.036)], 20,
                       moved(-0.72, -0.62, 0.001))
    watering_can(b, moved(0.62, -0.46, 0.0) @ turned(-2.55))
    place("BenchFloor", b.done("BenchFloor", m), bench)
    place("ClocheSeedling", seedlings(m, "ClocheSeedling", [(0, 0, 0)], 0.115, FERN_LIGHT,
                                      1904), on(0.0, 0.09, 0.886))


def plant_label(b: PropBuilder, matrix, which: int, stake: float = 0.24) -> None:
    """An engraved brass plate on a stake, facing local -y, its foot at the
    origin."""
    b.use(BRASS)
    b.sweep([(0, 0.0025, -0.05), (0, 0.0025, stake)], flat(0.007, 0.002), (0, 1, 0),
            matrix=matrix)
    plate = matrix @ moved(0, 0, stake) @ tipped(-0.38)
    half, high = 0.052, 0.030
    b.sheet([[Vector((-half, -0.0015, -high)), Vector((half, -0.0015, -high))],
             [Vector((-half, -0.0015, high)), Vector((half, -0.0015, high))]], CLOTH,
            matrix=plate)
    b.box((0, 0.0002, 0), (2 * half, 0.0028, 2 * high), plate)
    b.use(PRINT).sheet([[Vector((-half, -0.0019, -high)), Vector((half, -0.0019, -high))],
                        [Vector((-half, -0.0019, high)), Vector((half, -0.0019, high))]],
                       ENGRAVED, (0.0, which / 4, 1.0, (which + 1) / 4), plate)


def build_labels(m: Materials) -> None:
    meshes = []
    for k in range(4):
        b = PropBuilder()
        plant_label(b, Matrix(), k)
        meshes.append(b.done(f"PlantLabel_{'ABCD'[k]}", m))
    sites = [[] for _ in meshes]
    turn = 0
    for name, (x0, y0, x1, y1) in BEDS.items():
        side = 1 if x0 > 0 else -1
        if name.startswith("Bed_Aisle"):
            near = x0 + 0.075 if side > 0 else x1 - 0.075
            for y in np.arange(y0 + 0.75, y1 - 0.3, 1.45):
                sites[turn % 4].append(moved(near, float(y), SOIL_Z)
                                       @ turned(-side * math.pi / 2 + 0.12 * math.sin(turn)))
                turn += 1
        else:
            for x in (x0 + 0.42, x1 - 0.40):
                sites[turn % 4].append(moved(x, y0 + 0.075, SOIL_Z)
                                       @ turned(0.10 * math.sin(turn * 2.0)))
                turn += 1
    for mesh, matrices in zip(meshes, sites):
        place_all(mesh.name, mesh, matrices)


def garden_seat_mesh(m: Materials) -> bpy.types.Mesh:
    """A park bench 1.35 m along y facing +x: scrolled iron ends, a middle
    leg, oak slats bolted across."""
    b = PropBuilder()
    for y in (-0.60, 0.60):
        end = Filigree(b, 0.042, 0.013, moved(0, y))
        end.bar(spline([(-0.25, 0.0), (-0.215, 0.10), (-0.19, 0.25), (-0.185, 0.40),
                        (-0.215, 0.62), (-0.275, 0.86)], 7))
        end.bar(spline([(0.255, 0.0), (0.215, 0.10), (0.20, 0.24), (0.235, 0.36),
                        (0.205, 0.415), (0.05, 0.395), (-0.185, 0.385)], 7))
        end.bar(spline([(-0.225, 0.655), (-0.05, 0.660), (0.14, 0.645), (0.235, 0.600),
                        (0.225, 0.530), (0.170, 0.535)], 7))
        end.bar(spline([(0.215, 0.55), (0.18, 0.48), (0.20, 0.41)], 6))
        end.bar(spline([(-0.195, 0.16), (0.0, 0.215), (0.208, 0.16)], 8))
        slim = Filigree(b, 0.026, 0.009, moved(0, y))
        slim.volute((0.075, 0.300), 0.068, math.radians(100), 1.7, 26)
        slim.volute((-0.080, 0.300), 0.068, math.radians(80), -1.7, 26)
        slim.volute((0.075, 0.525), 0.082, math.radians(-90), -1.8, 28)
        slim.volute((-0.085, 0.520), 0.082, math.radians(-90), 1.8, 28)
        slim.rosette((0.0, 0.205), 0.030, 8)
        slim.join(end.pieces)
        b.use(GILT).sphere((-0.278, y, 0.875), 0.021, 14, 8)
        b.use(CAST)
        for x in (-0.25, 0.255):
            b.lathe([(0.030, 0.0), (0.030, 0.008), (0.016, 0.022), (0.0, 0.024)], 14,
                    moved(x, y))
    b.use(TRIM)
    b.sweep(upright([(-0.19, 0.375), (0.0, 0.375), (0.205, 0.390)]), flat(0.010, 0.030),
            (0, 1, 0))
    for y in (-0.60, 0.60):
        b.sweep([(0.0, y, 0.21), (0.0, y * 0.5, 0.30), (0.0, 0.0, 0.375)],
                flat(0.014, 0.008), (1, 0, 0))
    b.use(WOOD)
    slats = [(-0.150 + 0.066 * k, 0.408 + 0.006 * math.sin(k * 0.8), 0.0) for k in range(6)]
    slats += [(-0.196 - 0.0195 * k, 0.505 + 0.078 * k, 1.36 + 0.03 * k) for k in range(5)]
    for x, z, lean in slats:
        b.box((0, 0, 0), (0.054, 1.34, 0.020),
              moved(x, RANDOM.uniform(-0.003, 0.003), z) @ tipped(lean, "Y"))
    b.use(BRASS)
    for x, z, lean in slats:
        way = Vector((math.sin(lean), 0, math.cos(lean)))
        for y in (-0.60, 0.60):
            b.rivet(Vector((x, y, z)) + way * 0.010, way, 0.0065)
    return b.done("GardenSeat", m)


def cafe_table_mesh(m: Materials) -> bpy.types.Mesh:
    b = PropBuilder()
    b.use(CARVED).lathe([(0.0, 0.708), (0.342, 0.708), (0.354, 0.714), (0.358, 0.722),
                         (0.354, 0.730), (0.342, 0.735), (0.17, 0.7352), (0.0, 0.7354)],
                        72)
    b.use(TRIM)
    b.ring(0.352, flat(0.010, 0.030), moved(0, 0, 0.690), 72)
    b.ring(0.150, flat(0.010, 0.022), moved(0, 0, 0.250), 48)
    for k in range(4):
        leg = Filigree(b, 0.026, 0.011, turned(TAU * k / 4 + math.pi / 4))
        leg.bar(spline([(0.325, 0.700), (0.200, 0.640), (0.085, 0.520), (0.070, 0.380),
                        (0.145, 0.250), (0.265, 0.130), (0.300, 0.020), (0.355, 0.012)], 8))
        slim = Filigree(b, 0.020, 0.007, turned(TAU * k / 4 + math.pi / 4))
        slim.volute((0.215, 0.545), 0.080, math.radians(60), -1.8, 28)
        slim.volute((0.165, 0.110), 0.070, math.radians(20), 1.7, 26)
        slim.volute((0.115, 0.660), 0.038, math.radians(-90), 1.5, 18)
        slim.join(leg.pieces)
        skirt = Filigree(b, 0.012, 0.005, turned(TAU * k / 4))
        skirt.ring((0.300, 0.655), 0.028, 16)
        b.use(CAST).lathe([(0.022, 0.0), (0.022, 0.006), (0.0, 0.012)], 12,
                          turned(TAU * k / 4 + math.pi / 4) @ moved(0.345, 0))
        b.use(TRIM)
    b.use(GILT).lathe([(0.0, 0.205), (0.020, 0.225), (0.032, 0.250), (0.020, 0.275),
                       (0.0, 0.292)], 20)
    return b.done("CafeTable", m)


def cafe_chair_mesh(m: Materials) -> bpy.types.Mesh:
    """Wrought round bar, facing +x: a hooped back with a heart of scrolls."""
    b = PropBuilder()
    b.use(CAST)
    b.ring(0.200, round_section(0.0085, 10), moved(0, 0, 0.445), 56)
    b.ring(0.150, round_section(0.0055, 8), moved(0, 0, 0.205), 48)
    b.tube(spline([(-0.235, -0.165, 0.0), (-0.165, -0.150, 0.20), (-0.135, -0.150, 0.445),
                   (-0.190, -0.170, 0.66), (-0.245, -0.110, 0.86), (-0.262, 0.0, 0.915),
                   (-0.245, 0.110, 0.86), (-0.190, 0.170, 0.66), (-0.135, 0.150, 0.445),
                   (-0.165, 0.150, 0.20), (-0.235, 0.165, 0.0)], 8), 0.0085, 10)
    for y in (-0.150, 0.150):
        b.tube(spline([(0.135, y, 0.445), (0.125, y * 0.95, 0.21), (0.200, y * 1.1, 0.0)],
                      9), 0.0085, 10)
    lean = moved(-0.165, 0, 0.445) @ turned(math.pi / 2) @ tipped(-0.20)
    back = Filigree(b, 0.012, 0.007, lean)
    for side in (-1, 1):
        back.volute((side * 0.052, 0.300), 0.050, math.radians(90 - side * 62), side * 1.7, 24)
        back.bar(bezier([(side * 0.098, 0.285), (side * 0.080, 0.16), (0.0, 0.020)], 12))
        back.volute((side * 0.045, 0.120), 0.030, math.radians(-90), -side * 1.5, 18)
    back.rosette((0.0, 0.215), 0.022, 7)
    b.use(WOOD)
    b.lathe([(0.0, 0.452), (0.186, 0.452), (0.192, 0.458), (0.188, 0.468), (0.150, 0.470),
             (0.0, 0.463)], 48)
    return b.done("CafeChair", m)


def tea_set_mesh(m: Materials) -> bpy.types.Mesh:
    """On the table top's plane: a pot, two cups on saucers, a jug, a plate."""
    b = PropBuilder()
    b.use(CHINA)
    pot = moved(-0.03, 0.10)
    b.printed_lathe([(0.040, 0.0), (0.043, 0.006), (0.039, 0.011), (0.062, 0.030),
                     (0.074, 0.058), (0.070, 0.085), (0.052, 0.104), (0.041, 0.110)], 48,
                    WILLOW, pot)
    b.printed_lathe([(0.044, 0.108), (0.043, 0.114), (0.028, 0.124), (0.008, 0.130),
                     (0.007, 0.134), (0.012, 0.142), (0.009, 0.150), (0.001, 0.153)], 36,
                    WILLOW, pot, (0.98, 0.02))
    spout = spline([(0.060, 0, 0.040), (0.090, 0, 0.050), (0.105, 0, 0.085),
                    (0.130, 0, 0.112)], 7)
    grip = spline([(-0.060, 0, 0.092), (-0.095, 0, 0.105), (-0.118, 0, 0.075),
                   (-0.098, 0, 0.040), (-0.066, 0, 0.038)], 7)
    turn = pot @ turned(0.6)
    before = len(b.bm.faces)
    b.tube(spout, 0.0165, 14, matrix=turn, taper=lambda t: 1.0 - 0.55 * t)
    b.tube(grip, 0.0052, 10, matrix=turn)
    cups = (moved(0.20, -0.06) @ turned(0.9), moved(-0.23, -0.05) @ turned(2.6))
    for cup in cups:
        b.tube(spline([(0.036, 0, 0.050), (0.056, 0, 0.055), (0.060, 0, 0.034),
                       (0.030, 0, 0.026)], 6), 0.0028, 8, matrix=cup)
    jug = moved(0.10, 0.17) @ turned(-0.8)
    b.tube(spline([(-0.028, 0, 0.068), (-0.055, 0, 0.070), (-0.056, 0, 0.035),
                   (-0.030, 0, 0.024)], 6), 0.0032, 8, matrix=jug)
    for face in list(b.bm.faces)[before:]:
        blank_glaze(b, face)
    for cup in cups:
        b.printed_lathe([(0.026, 0.0), (0.030, 0.003), (0.060, 0.009), (0.074, 0.016),
                         (0.075, 0.018), (0.060, 0.0125), (0.026, 0.006), (0.001, 0.006)],
                        40, WILLOW, cup, (0.35, 1.0))
        b.printed_lathe([(0.018, 0.006), (0.020, 0.011), (0.034, 0.022), (0.041, 0.042),
                         (0.045, 0.060), (0.0435, 0.0605), (0.039, 0.042), (0.030, 0.022),
                         (0.001, 0.014)], 40, WILLOW, cup, (0.1, 1.55))
    b.printed_lathe([(0.022, 0.0), (0.032, 0.012), (0.036, 0.034), (0.026, 0.062),
                     (0.031, 0.080), (0.029, 0.080), (0.024, 0.062), (0.033, 0.034),
                     (0.001, 0.008)], 32, WILLOW, jug, (0.1, 1.6))
    b.printed_lathe([(0.040, 0.0), (0.052, 0.004), (0.088, 0.013), (0.0885, 0.015),
                     (0.050, 0.007), (0.001, 0.006)], 48, WILLOW, moved(0.0, -0.17),
                    (0.35, 1.0))
    b.use(BRASS)
    for cup in cups:
        spoon = cup @ turned(-1.9) @ moved(0.055, 0, 0.018)
        b.tube([(0.0, -0.045, 0.004), (0.0, 0.0, 0.001), (0.0, 0.035, 0.002)], 0.0014, 6,
               matrix=spoon)
        b.sphere((0, 0, 0), 0.010, 12, 6, matrix=spoon @ moved(0, 0.044, 0.003)
                 @ Matrix.Diagonal((0.75, 1.2, 0.3, 1)))
    for k in range(5):
        b.use(WOOD).lathe([(0.0, 0.0), (0.021, 0.0), (0.022, 0.004), (0.019, 0.0075),
                           (0.0, 0.0085)], 18,
                          moved(0.018 * math.cos(k * 2.2), -0.17 + 0.018 * math.sin(k * 2.2),
                                0.007 + 0.0055 * k) @ tipped(0.12 * math.sin(k * 3.0)))
    for cup in cups:
        b.use(WOOD).lathe([(0.0385, 0.046), (0.0, 0.0462)], 28, cup)
    return b.done("TeaSet", m)


def blank_glaze(b: PropBuilder, face) -> None:
    """Plain white china: the faces shrunk into the blank glaze of WILLOW."""
    for k, loop in enumerate(face.loops):
        loop[b.uv_layer].uv = b.cell_uv(WILLOW, 0.03 + 0.01 * (k in (1, 2)),
                                        0.45 + 0.01 * (k > 1))


def newspaper(b: PropBuilder, matrix) -> None:
    """Folded twice, its corner lifting."""
    b.use(PRINT)
    for layer in range(5):
        shift = 0.0025 * math.sin(layer * 2.6)
        lift = lambda u, v: 0.0022 * layer + 0.0015 + (0.010 + 0.006 * layer) \
            * max(0.0, u + v - 1.15) ** 2 + 0.0015 * math.sin(5 * u + layer)
        area = (0.0, 0.45, 1.0, 1.0) if layer == 4 else (0.0, 0.0, 1.0, 0.5)
        b.sheet([[Vector((-0.15 + 0.30 * u + shift, -0.10 + 0.20 * v - shift, lift(u, v)))
                  for u in np.linspace(0, 1, 11)] for v in np.linspace(0, 1, 9)],
                NEWSPAPER, area, matrix)
    b.sheet([[Vector((-0.15 + 0.30 * u, -0.10 - 0.004 * math.sin(math.pi * t),
                      0.001 + 0.0105 * t)) for u in np.linspace(0, 1, 11)]
             for t in np.linspace(0, 1, 5)], NEWSPAPER, (0.0, 0.40, 1.0, 0.45), matrix)


def build_cafe(m: Materials) -> None:
    at = Matrix.Translation(CAFE_AT)
    place("CafeTable", cafe_table_mesh(m), at @ turned(0.2))
    chair = cafe_chair_mesh(m)
    chairs = [at @ turned(angle) @ moved(-reach, 0) @ turned(twist)
              for angle, reach, twist in ((-1.05, 0.60, 0.10), (2.35, 0.72, -0.35))]
    place_all("CafeChair", chair, chairs)
    top = at @ moved(0, 0, 0.7354)
    place("TeaSet", tea_set_mesh(m), top @ turned(-0.5))
    b = PropBuilder()
    newspaper(b, moved(0.02, 0.0, 0.4715) @ turned(-1.2))
    place("Newspaper", b.done("Newspaper", m), chairs[1])


def place_candles(m: Materials) -> None:
    lantern = candle_lantern_mesh(m)
    bench = Matrix.Translation(BENCH_AT) @ turned(-math.pi / 2)
    stands = [Matrix.Translation(CAFE_AT + Vector((-0.07, 0.25, 0.7354))) @ turned(0.5),
              bench @ moved(0.74, 0.03, 0.855) @ turned(0.3),
              Matrix.Translation((-4.40, -1.52, 0.425)) @ turned(0.8)]
    place_all("CandleLantern", lantern, stands)
    for index, stand in enumerate(stands):
        candle_light(f"Candle_{index + 1}", stand @ Vector((0, 0, 0.122)))


def armillary_mesh(m: Materials) -> bpy.types.Mesh:
    """Graduated brass rings about an arrow aimed at the pole, borne by a
    scrolled foot; the centre at the origin."""
    b = PropBuilder()
    radius = 0.36
    pole = tipped(math.radians(38.5), "Y")
    b.use(BRASS)
    b.ring(radius, flat(0.013, 0.040), tipped(math.pi / 2), 112)
    b.ring(radius * 1.02, flat(0.044, 0.010), Matrix(), 112)
    b.ring(radius * 0.935, flat(0.008, 0.052), pole, 112)
    b.ring(radius * 0.930, flat(0.008, 0.018), pole @ tipped(math.pi / 2), 96)
    b.ring(radius * 0.915, flat(0.008, 0.034), pole @ tipped(math.radians(23.5)), 112)
    for sign in (-1, 1):
        for lean in (23.5, 66.5):
            z = sign * radius * 0.90 * math.sin(math.radians(lean))
            b.ring(radius * 0.90 * math.cos(math.radians(lean)), flat(0.007, 0.012),
                   pole @ moved(0, 0, z), 80)
    b.use(CAST)
    for k in range(48):
        b.box((radius * 0.931, 0, 0), (0.0012, 0.0022, 0.040 if k % 4 == 0 else 0.020),
              pole @ turned(TAU * k / 48))
    b.use(BRASS)
    for k in range(72):
        b.box((radius * 1.02, 0, 0.0052), (0.036 if k % 6 == 0 else 0.018, 0.0018, 0.0012),
              turned(TAU * k / 72))
    b.rod((0, 0, -radius * 1.16), (0, 0, radius * 1.16), 0.0062, 14, pole)
    b.lathe([(0.0, 0.0), (0.026, 0.006), (0.0085, 0.060), (0.0, 0.092)], 20,
            pole @ moved(0, 0, radius * 1.14))
    for k in range(4):
        fletch = pole @ moved(0, 0, -radius * 1.16) @ turned(TAU * k / 4)
        b.sweep([(0.020, 0, 0.0), (0.020, 0, 0.085)], flat(0.030, 0.002), (0, 1, 0),
                matrix=fletch)
    b.use(COPPER).sphere((0, 0, 0), 0.048, 36, 20)
    b.use(GILT)
    for angle in (0.0, math.pi / 2, math.pi, 1.5 * math.pi):
        b.sphere((radius * 1.02 * math.cos(angle), radius * 1.02 * math.sin(angle), 0.0),
                 0.015, 14, 8)
    for k in range(3):
        arm = Filigree(b, 0.022, 0.010, turned(TAU * k / 3) @ moved(0, 0, -0.62))
        arm.bar(spline([(0.10, 0.0), (0.045, 0.08), (0.10, 0.20), (0.235, 0.28),
                        (0.31, 0.42), (0.345, 0.575)], 8))
        arm.volute((0.205, 0.185), 0.055, math.radians(100), -1.6, 24)
    b.use(BRASS).lathe([(0.115, -0.63), (0.115, -0.615), (0.085, -0.605), (0.040, -0.585),
                        (0.028, -0.54), (0.034, -0.50), (0.022, -0.45), (0.018, -0.385),
                        (0.026, -0.372), (0.0, -0.355)], 32)
    return b.done("ArmillarySphere", m)


def pedestal_mesh(m: Materials) -> bpy.types.Mesh:
    b = PropBuilder()
    b.use(CARVED)
    eight = turned(math.pi / 8)
    b.lathe([(0.0, 0.0), (0.34, 0.0), (0.34, 0.07), (0.32, 0.085), (0.29, 0.09),
             (0.29, 0.14), (0.27, 0.155)], 8, eight, cap_top=True)
    shaft = [(0.245, 0.150), (0.255, 0.172), (0.235, 0.195), (0.195, 0.205), (0.205, 0.225),
             (0.185, 0.245), (0.160, 0.29), (0.150, 0.42), (0.147, 0.56), (0.155, 0.66),
             (0.185, 0.70), (0.205, 0.715), (0.190, 0.735), (0.235, 0.755), (0.255, 0.785)]
    weights = {5: 0.2, 6: 1.0, 7: 1.0, 8: 1.0, 9: 1.0, 10: 0.2}
    b.lathe(shaft, 96, shape=lambda angle, index: 1.0 - 0.055 * weights.get(index, 0.0)
            * abs(math.cos(angle * 10)) ** 0.7)
    acanthus_ring(b, shaft, 10, 0.60, 0.17, 0.085, 0.045)
    b.use(CARVED).lathe([(0.255, 0.785), (0.285, 0.790), (0.290, 0.835), (0.270, 0.850),
                         (0.0, 0.852)], 8, eight)
    return b.done("SundialPedestal", m)


def birdcage_mesh(m: Materials) -> bpy.types.Mesh:
    """An empty brass cage on a tripod, its door ajar towards -y."""
    b = PropBuilder()
    b.use(CAST).lathe([(0.030, 0.10), (0.016, 0.13), (0.012, 0.24), (0.024, 0.30),
                       (0.012, 0.36), (0.011, 0.84), (0.024, 0.88), (0.014, 0.92),
                       (0.040, 0.972)], 20)
    for k in range(3):
        leg = Filigree(b, 0.026, 0.011, turned(TAU * k / 3 + 0.5))
        leg.bar(spline([(0.012, 0.345), (0.055, 0.30), (0.075, 0.18), (0.155, 0.085),
                        (0.235, 0.075), (0.272, 0.022), (0.245, 0.008)], 8))
        leg.volute((0.110, 0.225), 0.044, math.radians(-120), 1.6, 24)
    radius, base, spring, crown = 0.235, 0.975, 1.52, 0.27
    b.use(BRASS).lathe([(0.0, base), (0.250, base), (0.262, base + 0.008),
                        (0.252, base + 0.022), (0.256, base + 0.052), (0.246, base + 0.058),
                        (0.242, base + 0.020), (0.0, base + 0.014)], 64)
    b.use(WOOD).lathe([(0.238, base + 0.016), (0.0, base + 0.019)], 40)
    b.use(BRASS)
    bars = 40
    dome = [(math.cos(a) ** 0.8 if a < 1.55 else 0.06, math.sin(a))
            for a in np.linspace(0, 1.52, 12)]
    door = (-math.pi / 2 - 0.40, -math.pi / 2 + 0.40)
    for k in range(bars):
        angle = TAU * (k + 0.5) / bars
        lean = (angle + math.pi) % TAU - math.pi
        way = Vector((math.cos(angle), math.sin(angle), 0))
        gap = door[0] < lean < door[1]
        foot = base + 0.40 if gap else base + 0.05
        b.tube([way * radius + Vector((0, 0, z)) for z in (foot, (foot + spring) / 2)]
               + [way * (radius * max(r, 0.055)) + Vector((0, 0, spring + crown * h))
                  for r, h in dome], 0.0019, 6)
        if gap:
            b.tube([way * radius + Vector((0, 0, base + z)) for z in (0.05, 0.10)], 0.0019,
                   6)
    for z, r in ((base + 0.10, radius), (base + 0.40, radius), (spring, radius),
                 (spring + 0.7 * crown, radius * 0.765)):
        b.ring(r, round_section(0.0034, 8), moved(0, 0, z), 72)
    for k in range(20):
        crest = Filigree(b, 0.007, 0.004, turned(TAU * k / 20) @ moved(radius, 0)
                         @ turned(math.pi / 2))
        crest.ring((0.0, spring - 0.030), 0.026, 12)
    b.use(GILT)
    for k in range(20):
        b.sphere((radius * math.cos(TAU * k / 20), radius * math.sin(TAU * k / 20), spring),
                 0.0068, 10, 6)
    top = spring + crown
    b.use(BRASS).lathe([(0.030, top - 0.012), (0.034, top), (0.018, top + 0.010),
                        (0.011, top + 0.026), (0.022, top + 0.044), (0.020, top + 0.056),
                        (0.007, top + 0.068), (0.012, top + 0.085), (0.0, top + 0.112)], 24)
    b.ring(0.026, round_section(0.0032, 8), moved(0, 0, top + 0.135) @ tipped(math.pi / 2),
           36)
    hinge = Vector((radius * math.cos(door[1]), radius * math.sin(door[1]), 0))
    gate = Matrix.Translation(hinge) @ turned(-math.pi / 2 - 0.35)
    wide = 0.180
    for z in (base + 0.105, base + 0.395):
        b.tube([(0, 0, z), (wide, 0, z)], 0.0030, 8, matrix=gate)
    for k in range(8):
        x = wide * k / 7
        b.tube([(x, 0, base + 0.105), (x, 0, base + 0.395)],
               0.0030 if k in (0, 7) else 0.0019, 7, matrix=gate)
    b.sphere((wide + 0.006, 0, base + 0.25), 0.010, 14, 8, matrix=gate)
    b.use(WOOD).tube([(-0.228, 0.03, base + 0.27), (0, 0.03, base + 0.268),
                      (0.228, 0.03, base + 0.27)], 0.0065, 10)
    b.use(BRASS)
    for x in (-0.055, 0.055):
        b.tube([(x, -0.02, top - 0.03), (x, -0.02, spring - 0.09)], 0.0013, 5)
    b.use(WOOD).tube([(-0.065, -0.02, spring - 0.09), (0.065, -0.02, spring - 0.09)], 0.006,
                     10)
    b.use(CHINA)
    b.printed_lathe([(0.020, 0.0), (0.030, 0.004), (0.034, 0.030), (0.032, 0.030),
                     (0.028, 0.008), (0.001, 0.006)], 28, WILLOW,
                    moved(0.13, 0.10, base + 0.018), (0.1, 1.5))
    return b.done("Birdcage", m)


def spoked_wheel(b: PropBuilder, matrix, radius: float, spokes: int, rim: float) -> None:
    """About local z."""
    b.use(CAST)
    b.ring(radius, flat(rim * 0.45, rim), matrix, 56)
    b.lathe([(0.0, -rim), (radius * 0.14, -rim), (radius * 0.17, -rim * 0.6),
             (radius * 0.17, rim * 0.6), (radius * 0.14, rim), (0.0, rim)], 20, matrix)
    for k in range(spokes):
        way = Vector((math.cos(TAU * k / spokes), math.sin(TAU * k / spokes), 0))
        side = Vector((-way.y, way.x, 0))
        b.tube(spline([way * radius * 0.14, way * radius * 0.5 + side * radius * 0.07,
                       way * radius * 0.99], 6), radius * 0.028, 7, matrix=matrix)


def hose_reel_mesh(m: Materials) -> bpy.types.Mesh:
    """The reel's axle along y, half a metre up; the hose runs off over the
    floor towards +x to a brass nozzle."""
    b = PropBuilder()
    height, half = 0.40, 0.17
    for side in (-1, 1):
        spoked_wheel(b, moved(0, side * half, height) @ tipped(math.pi / 2), 0.29, 8, 0.028)
        stand = Filigree(b, 0.030, 0.012, moved(0, side * (half + 0.055)))
        for way in (-1, 1):
            stand.bar(spline([(0.0, height), (way * 0.10, 0.24), (way * 0.22, 0.03),
                              (way * 0.30, 0.012)], 7))
        stand.bar([(-0.13, 0.175), (0.0, 0.175), (0.13, 0.175)])
        b.use(BRASS).lathe([(0.030, 0.0), (0.030, 0.012), (0.018, 0.020), (0.0, 0.022)], 18,
                           facing((0, side * (half + 0.062), height), (0, side, 0)))
    b.use(CAST).rod((0, -half - 0.06, height), (0, half + 0.06, height), 0.014, 12)
    b.rod((0, -half, height), (0, half, height), 0.085, 28)
    b.tube([(0, half + 0.08, height), (0.0, half + 0.09, height), (0.10, half + 0.09,
           height + 0.10)], 0.009, 8)
    handle_turning(b, facing((0.10, half + 0.085, height + 0.10), (0, 1, 0)), 0.11, 0.015)
    b.use(RUBBER)
    pipe, points = 0.0125, []
    for layer in range(4):
        turns = 11 - (layer % 2)
        for k in range(turns * 16):
            t = k / (turns * 16)
            angle = TAU * k / 16
            y = (-1) ** layer * (half - 0.030) * (2 * t - 1)
            r = 0.099 + 0.0235 * layer
            points.append((r * math.sin(angle), y, height + r * math.cos(angle)))
    b.tube(points, pipe, 7)
    x, y, z = points[-1]
    tail = spline([(x, y, z), (0.21, y, height - 0.02), (0.235, y + 0.01, 0.12),
                   (0.36, y + 0.03, 0.014), (0.62, y - 0.10, 0.0128), (0.80, y - 0.36, 0.0128),
                   (0.58, y - 0.55, 0.0128), (0.40, y - 0.34, 0.0128),
                   (0.62, y - 0.12, 0.034), (0.98, y - 0.14, 0.0128),
                   (1.18, y - 0.30, 0.0128)], 12)
    b.tube(tail, pipe, 10)
    way = Vector(tail[-1]) - Vector(tail[-3])
    b.use(BRASS).lathe([(0.0145, -0.012), (0.018, -0.006), (0.018, 0.012), (0.014, 0.020),
                        (0.012, 0.060), (0.007, 0.120), (0.011, 0.128), (0.011, 0.142),
                        (0.0, 0.142)], 20, facing(tail[-1], (way.x, way.y, 0)))
    return b.done("HoseReel", m)


def wheelbarrow_mesh(m: Materials) -> bpy.types.Mesh:
    """Wheel towards +x: an oak tub with splayed sides, full of soil."""
    b = PropBuilder()
    b.use(WOOD)
    floor, rim = 0.30, 0.56
    low = [(-0.34, 0.20), (0.26, 0.17)]
    high = [(-0.46, 0.32), (0.44, 0.27)]

    def board(a, c, d, e, thick: float = 0.018):
        corners = [Vector(p) for p in (a, c, d, e)]
        out = (corners[1] - corners[0]).cross(corners[3] - corners[0]).normalized() * thick
        inside = [p - out for p in corners]
        b.quad(*corners)
        b.quad(*inside[::-1])
        for k in range(4):
            j = (k + 1) % 4
            b.quad(corners[k], inside[k], inside[j], corners[j])

    planks = 3
    for side in (-1, 1):
        for k in range(planks):
            s, t = k / planks + 0.006, (k + 1) / planks - 0.006
            corner = lambda end, u: (low[end][0] + (high[end][0] - low[end][0]) * u,
                                     side * (low[end][1] + (high[end][1] - low[end][1]) * u),
                                     floor + (rim - floor) * u)
            points = [corner(0, s), corner(1, s), corner(1, t), corner(0, t)]
            board(*(points if side < 0 else [points[1], points[0], points[3], points[2]]))
    for end, way in ((0, -1), (1, 1)):
        for k in range(planks):
            s, t = k / planks + 0.006, (k + 1) / planks - 0.006
            point = lambda y, u: (low[end][0] + (high[end][0] - low[end][0]) * u,
                                  y * (low[end][1] + (high[end][1] - low[end][1]) * u),
                                  floor + (rim - floor) * u)
            points = [point(-1, s), point(1, s), point(1, t), point(-1, t)]
            board(*(points if way > 0 else [points[1], points[0], points[3], points[2]]))
    board((-0.34, 0.20, floor), (0.26, 0.17, floor), (0.26, -0.17, floor),
          (-0.34, -0.20, floor))
    for side in (-1, 1):
        shaft = [(0.74, side * 0.065, 0.215), (0.20, side * 0.155, 0.275),
                 (-0.36, side * 0.235, 0.335), (-0.98, side * 0.290, 0.460)]
        b.use(WOOD).sweep(spline(shaft, 5), flat(0.042, 0.040), (0, 0, 1))
        b.tube([(-0.95, side * 0.288, 0.456), (-1.03, side * 0.294, 0.472),
                (-1.13, side * 0.302, 0.492)], 0.0185, 14)
        b.box((-0.36, side * 0.225, 0.160), (0.045, 0.040, 0.34),
              moved(0, 0, 0) @ tipped(0.0))
        b.use(CAST).sweep([(-0.36, side * 0.248, 0.06), (-0.36, side * 0.250, 0.30)],
                          flat(0.030, 0.005), (0, 1, 0))
        b.tube([(-0.35, side * 0.22, 0.07), (0.05, side * 0.18, 0.27)], 0.007, 8)
        for u in (0.08, 0.92):
            x = low[0][0] + (high[0][0] - low[0][0]) * u
            b.rivet((x + 0.02, side * (low[0][1] + (high[0][1] - low[0][1]) * u),
                     floor + (rim - floor) * u), (0, side, -0.4), 0.010)
    spoked_wheel(b, moved(0.66, 0, 0.205) @ tipped(math.pi / 2), 0.195, 7, 0.030)
    b.use(CAST).rod((0.66, -0.095, 0.205), (0.66, 0.095, 0.205), 0.011, 12)
    b.use(EARTH)
    rows = []
    for j in range(13):
        row = []
        for i in range(19):
            u, v = i / 18, 2 * j / 12 - 1
            x = -0.415 + 0.81 * u
            half = 0.292 - 0.045 * u
            hill = max(0.0, 1 - (2 * u - 0.95) ** 2) * max(0.0, 1 - v * v)
            z = rim - 0.055 + 0.15 * hill ** 0.8 + 0.014 * math.sin(i * 2.3 + j) \
                * math.cos(j * 1.9)
            row.append(b.vert((x, v * half, z)))
        rows.append(row)
    for j in range(12):
        for i in range(18):
            b.face((rows[j][i], rows[j][i + 1], rows[j + 1][i + 1], rows[j + 1][i]))
    fork = moved(-0.02, 0.06, 0.60) @ tipped(-1.12, "Y") @ turned(0.3)
    b.use(CAST).tube([(0, 0, -0.10), (0, 0, 0.02), (0, 0, 0.14)], 0.009, 10, matrix=fork)
    b.use(WOOD).tube([(0, 0, 0.12), (0, 0, 0.45), (0, 0, 0.82)], 0.0165, 14, matrix=fork)
    b.tube([(0, -0.055, 0.825), (0, 0, 0.83), (0, 0.055, 0.825)], 0.0165, 14, matrix=fork)
    return b.done("Wheelbarrow", m)


def ladder_mesh(m: Materials, length: float) -> bpy.types.Mesh:
    """Up local z, its rungs along y."""
    b = PropBuilder()
    b.use(WOOD)
    wide = lambda z: 0.235 - 0.055 * z / length
    for side in (-1, 1):
        b.sweep([(0, side * wide(z), z) for z in np.linspace(0, length, 6)],
                flat(0.034, 0.066), (1, 0, 0))
    count = round(length / 0.28)
    for k in range(count):
        z = 0.24 + k * (length - 0.45) / (count - 1)
        b.tube([(0, -wide(z), z), (0, 0, z - 0.002), (0, wide(z), z)], 0.0155, 12,
               taper=lambda t: 0.82 + 0.18 * math.sin(math.pi * t))
    b.use(CAST)
    for z in (0.40, length - 0.40):
        b.rod((0, -wide(z) - 0.03, z - 0.06), (0, wide(z) + 0.03, z - 0.06), 0.004, 8)
    for side in (-1, 1):
        b.box((0, side * wide(0), 0.035), (0.074, 0.042, 0.07))
    return b.done("Ladder", m)


def basket_of_cuttings(b: PropBuilder, matrix) -> None:
    """A wicker trug: weavers over and under upright rods."""
    b.use(WOOD)
    stakes = 26
    for level in range(13):
        t = level / 12
        reach = 0.135 + 0.040 * t
        points = []
        for k in range(stakes * 4):
            angle = TAU * k / (stakes * 4)
            weave = 0.0045 * math.sin(angle * stakes / 2 + math.pi * level)
            points.append(((reach + weave) * math.cos(angle) * 1.35,
                           (reach + weave) * math.sin(angle), 0.010 + 0.0115 * level))
        b.tube(points, 0.0056, 6, closed=True, matrix=matrix)
    for k in range(stakes):
        angle = TAU * k / stakes
        b.tube([(r * math.cos(angle) * 1.35, r * math.sin(angle), z)
                for r, z in ((0.133, 0.0), (0.155, 0.08), (0.176, 0.160))], 0.0034, 5,
               matrix=matrix)
    b.lathe([(0.0, 0.006), (0.135, 0.006), (0.135, 0.012), (0.0, 0.012)], 26,
            matrix @ Matrix.Diagonal((1.35, 1, 1, 1)))
    b.tube(spline([(0.0, -0.176, 0.13), (0.0, -0.165, 0.27), (0.0, 0.0, 0.36),
                   (0.0, 0.165, 0.27), (0.0, 0.176, 0.13)], 8), 0.0085, 8, matrix=matrix)


# --- Fish and butterflies -----------------------------------------------------------------


def koi_section(t: float):
    """Half width and half height of a koi of length 1, from nose to tail."""
    body = math.sin(math.pi * min(1.0, 0.04 + 0.93 * t) ** 0.62) ** 0.78
    snout = max(0.03, min(1.0, t / 0.06)) ** 0.5
    return (0.018 + 0.088 * body) * snout, (0.022 + 0.112 * body) * snout


def koi_meshes(m: Materials, name: str, cell: int):
    """A koi of length 1 heading +x, its nose at 0.45, and the tail behind its
    hinge at the origin of its own."""
    joint, nose = 0.74, 0.45

    def flank(b, start, end, steps, shift):
        rows = []
        for j in range(17):
            angle = math.pi / 2 + TAU * j / 16
            row = []
            for i in range(steps + 1):
                t = start + (end - start) * i / steps
                wide, high = koi_section(t)
                belly = 0.86 if math.sin(angle) < 0 else 1.0
                row.append(Vector((nose - t + shift, wide * math.cos(angle),
                                   high * belly * math.sin(angle))))
            rows.append(row)
        b.sheet(rows, cell, (start, 0.0, end, 1.0))

    def fin(b, root, tip, lift, u: float, folds: int = 7):
        """A pleated web between two edges."""
        rows = []
        for j in range(4):
            v = j / 3
            row = []
            for i in range(folds + 1):
                p = Vector(root[0]).lerp(Vector(root[1]), i / folds)
                q = Vector(tip[0]).lerp(Vector(tip[1]), i / folds)
                bow = Vector(lift) * (math.sin(math.pi * i / folds) * v
                                      + 0.10 * (i % 2) * v)
                row.append(p.lerp(q, v) + bow)
            rows.append(row)
        b.sheet(rows, cell, (u, 0.42, u + 0.10, 0.58))

    b = PropBuilder()
    b.use(TRIM)
    flank(b, 0.0, joint, 26, 0.0)
    fin(b, ((0.14, 0, 0.125), (-0.20, 0, 0.075)), ((0.06, 0, 0.215), (-0.27, 0, 0.125)),
        (0, 0, 0.018), 0.30, 9)
    for side in (-1, 1):
        fin(b, ((0.215, side * 0.085, -0.045), (0.150, side * 0.095, -0.055)),
            ((0.135, side * 0.250, -0.085), (0.045, side * 0.165, -0.090)),
            (-0.01, side * 0.012, 0.006), 0.30)
        fin(b, ((-0.03, side * 0.060, -0.090), (-0.08, side * 0.050, -0.085)),
            ((-0.09, side * 0.130, -0.125), (-0.15, side * 0.075, -0.115)),
            (-0.006, side * 0.008, 0), 0.30, 5)
        b.tube([(nose - 0.02, side * 0.018, -0.012), (nose + 0.012, side * 0.040, -0.034)],
               0.0035, 5)
    body = make_mesh(name, b, [m.koi])
    b = PropBuilder()
    b.use(TRIM)
    flank(b, joint, 0.99, 8, joint - nose)
    fin(b, ((-0.17, 0, 0.026), (-0.235, 0, 0.0)), ((-0.42, 0, 0.165), (-0.33, 0, 0.0)),
        (0, 0.012, 0.014), 0.74)
    fin(b, ((-0.235, 0, 0.0), (-0.17, 0, -0.026)), ((-0.33, 0, 0.0), (-0.42, 0, -0.150)),
        (0, 0.012, -0.014), 0.74)
    return body, make_mesh(f"{name}_Tail", b, [m.koi]), nose - joint


def build_koi(m: Materials) -> None:
    kinds = [koi_meshes(m, "Koi_Kohaku", KOI_RED), koi_meshes(m, "Koi_Showa", KOI_INK)]
    fish = ((0, 0.00, 1, 0.50, 1.00, -0.25), (1, 0.075, 1, 0.44, 0.90, -0.30),
            (0, 0.47, 1, 0.42, 1.06, -0.22), (1, 0.62, 1, 0.52, 0.96, -0.32),
            (0, 0.69, 1, 0.36, 0.86, -0.24))
    for index, (kind, start, turns, length, spread, depth) in enumerate(fish):
        def path(t, start=start, turns=turns, spread=spread, depth=depth, phase=index * 1.9):
            angle = TAU * (start + turns * t) + 0.16 * math.sin(TAU * 3 * t + phase)
            wander = 1.0 + 0.07 * math.sin(TAU * 4 * t + phase)
            return POOL_CENTRE + Vector((
                1.14 * spread * wander * math.cos(angle),
                2.20 * spread * wander * math.sin(angle),
                depth + 0.045 * math.sin(TAU * 3 * t + phase * 2)))

        body, tail, hinge = kinds[kind]
        swimmer = place(f"Koi_{index + 1}", None)
        swimmer.empty_display_size = 0.1
        LOOP.follow(swimmer, path, 4)
        place(f"Koi_{index + 1}_Body", body, Matrix.Scale(length, 4), swimmer)
        joint = place(f"Koi_{index + 1}_Tail", tail,
                      moved(hinge * length, 0) @ Matrix.Scale(length, 4), swimmer)
        beats = (44, 50, 47, 41, 58)[index]
        LOOP.hinge(joint, 2, lambda t, beats=beats: 0.34 * math.sin(TAU * beats * t)
                   * (0.7 + 0.3 * math.sin(TAU * 5 * t)), 3)


def butterfly_meshes(m: Materials):
    b = PropBuilder()
    lie = facing((0, 0, 0), (1, 0, 0))
    b.use(RUBBER).lathe([(0.0, -0.034), (0.0022, -0.030), (0.0034, -0.018), (0.0028, -0.006),
                         (0.0046, 0.001), (0.0048, 0.008), (0.0030, 0.014), (0.0036, 0.018),
                         (0.0030, 0.022), (0.0, 0.024)], 12, lie)
    for side in (-1, 1):
        b.tube(spline([(0.022, side * 0.001, 0.002), (0.034, side * 0.008, 0.008),
                       (0.046, side * 0.015, 0.009)], 5), 0.0004, 4)
        b.sphere((0.046, side * 0.015, 0.009), 0.0011, 6, 4)
    body = b.done("ButterflyBody", m)
    wings = []
    for name, cell in (("Morpho", MORPHO), ("Monarch", MONARCH)):
        pair = []
        for side in (-1, 1):
            w = Builder()
            rows = []
            for reach in (0.0, 0.25, 0.5, 0.75, 1.0):
                row = []
                for ox, oy in (Vector(WING_ROOT).lerp(p, reach) for p in WING_OUTLINE):
                    camber = 0.006 * math.sin(math.pi * min(ox, 1.0)) - 0.004 * ox
                    row.append((w.vert(((oy - 0.52) * 0.082, side * (ox - 0.02) * 0.075,
                                        camber)), PropBuilder.cell_uv(cell, ox, oy)))
                rows.append(row)
            count = len(WING_OUTLINE)
            for j in range(4):
                for i in range(count):
                    k = (i + 1) % count
                    ring = [rows[j][i], rows[j][k], rows[j + 1][k], rows[j + 1][i]]
                    if j == 0:
                        ring = [rows[0][i], rows[1][k], rows[1][i]]
                    if side > 0:
                        ring = ring[::-1]
                    w.face([v for v, _ in ring], [uv for _, uv in ring])
            pair.append(make_mesh(f"{name}Wing_{'R' if side < 0 else 'L'}", w, [m.wing]))
        wings.append(pair)
    return body, wings


# Where the butterflies drift: centre, reach and the kind.
BUTTERFLIES = (((1.75, -10.75, 1.18), (0.55, 0.35, 0.16), 0, 1.0),
               ((-1.55, -10.60, 1.05), (0.45, 0.35, 0.14), 1, 0.9),
               ((3.78, -8.0, 1.65), (0.18, 0.75, 0.18), 0, 1.0),
               ((-3.85, -6.0, 1.25), (0.20, 0.45, 0.15), 1, 0.95),
               ((1.55, -5.55, 0.95), (0.50, 0.40, 0.18), 1, 0.85),
               ((-0.75, -4.30, 0.62), (0.45, 0.50, 0.12), 0, 0.9),
               ((3.80, 2.1, 1.40), (0.20, 0.70, 0.20), 1, 1.0),
               ((-2.3, 3.10, 1.20), (0.50, 0.35, 0.18), 0, 1.05))


def build_butterflies(m: Materials) -> None:
    body, wings = butterfly_meshes(m)
    for index, (centre, reach, kind, size) in enumerate(BUTTERFLIES):
        def path(t, centre=Vector(centre), reach=reach, phase=index * 2.3):
            a = TAU * t
            return centre + Vector((
                reach[0] * (math.sin(2 * a + phase) + 0.30 * math.sin(7 * a + 2 * phase)),
                reach[1] * (math.cos(2 * a + phase * 1.3) + 0.28 * math.cos(5 * a + phase)),
                reach[2] * (math.sin(5 * a + phase) + 0.35 * math.sin(23 * a + phase))))

        flight = place(f"Butterfly_{index + 1}", None)
        flight.empty_display_size = 0.05
        LOOP.follow(flight, path, 4)
        place(f"Butterfly_{index + 1}_Body", body, Matrix.Scale(size, 4), flight)
        beats = 104 + 7 * (index % 5)
        for side, wing in zip((-1, 1), wings[kind]):
            hinge = place(f"Butterfly_{index + 1}_Wing{'R' if side < 0 else 'L'}", wing,
                          Matrix.Scale(size, 4), flight)

            def flap(t, side=side, beats=beats, phase=index * 1.1):
                glide = step(np.array(math.sin(TAU * 3 * t + phase)), 0.55, 0.85)
                return side * float(0.38 + (1 - glide) * 0.85 * math.sin(TAU * beats * t)
                                    + 0.1 * glide)

            LOOP.hinge(hinge, 0, flap, 1)


def build_props(m: Materials) -> None:
    """Furniture, tools, pots and the like, and what swims and flies."""
    build_potting_bench(m)
    build_labels(m)
    build_cafe(m)
    place_candles(m)
    seat = garden_seat_mesh(m)
    place_all("GardenSeat", seat, [moved(x, y) @ turned(0.0 if way > 0 else math.pi)
                                   for x, y, way in SEATS])
    place("SundialPedestal", pedestal_mesh(m), Matrix.Translation(SUNDIAL_AT))
    place("ArmillarySphere", armillary_mesh(m),
          Matrix.Translation(SUNDIAL_AT + Vector((0, 0, 1.48))) @ turned(math.pi / 2))
    place("Birdcage", birdcage_mesh(m), Matrix.Translation(BIRDCAGE_AT) @ turned(0.35))
    place("HoseReel", hose_reel_mesh(m), moved(-5.35, -5.72) @ turned(-0.15))
    place("Wheelbarrow", wheelbarrow_mesh(m), moved(3.05, -7.45) @ turned(1.95))
    foot, top = Vector((-2.02, 6.05, 0.0)), Vector((-3.0, 6.05, 3.62))
    lean = top - foot
    tilt = Matrix.Translation(foot) @ tipped(math.atan2(lean.x, lean.z), "Y")
    place("Ladder", ladder_mesh(m, lean.length + 0.35), tilt)
    b = PropBuilder()
    basket_of_cuttings(b, moved(-4.36, -2.35, 0.428) @ turned(1.4))
    place("Trug", b.done("Trug", m))
    build_koi(m)
    build_butterflies(m)


def main() -> None:
    global LOOP
    if exporting_in_this_run():
        basisu_executable()
    sets = {recipe.name: make_texture_set(recipe) for recipe in RECIPES}
    LOOP = Loop()
    m = Materials(sets)
    build_shell(m)
    build_floor(m)
    build_pool(m)
    build_planting(m)
    build_props(m)
    build_lights(m)
    build_camera()
    configure_scene()
    register_export_hooks()


main()
