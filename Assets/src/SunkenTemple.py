"""Generate Assets/SunkenTemple.glb: the Sunken Temple demo's scene (CC0).

An overgrown temple's flooded courtyard: a gateway with a broken arch, a
sunken pool, colonnades along both long sides (the east one partly
collapsed, so that the low sun reaches in) and a stepped shrine carrying a
colossal guardian mask whose mouth can pour a waterfall into the pool.

The renderer draws the water, the caustics, the sky and the fires itself.
What it needs to know is in empties, found by name:
- WaterSurface, the pool's centre at the water level, with the pool's
  extents in extras: eacpPool = {"width" (X), "length" (Z), "depth"};
- WaterfallSource, the middle of the guardian's lower lip, with
  eacpWaterfall = {"width", "drop"};
- BrazierLeft and BrazierRight, where the fires burn.

Stones. Every block is a convex solid cut from a box by planes: worn edges,
broken corners and faces a little out of true, with area-weighted normals so
that its worn edges shade round and its faces flat. Walls, arches, paving
and columns are modules placed many times, sharing their mesh data. The
guardian is a signed distance field meshed by surface nets.

Texel density. UVs run one unit every TILE metres everywhere, so a tiling
texture of 1024 texels gives 1024 / TILE per metre. Three things to know when
baking: the courses are modelled, so the stone textures are plain surfaces
without joints; the four ReliefPanel variants share a 2 x 2 atlas (relief_uv);
the PoolMosaic texture holds half of the pool's floor, which turned about its
centre gives the other half (mosaic_uv).

Reliefs, mosaic and glyphs. The reliefs are carved from signed distance shapes
(Shape, Ribbon, Carving), which give both the normal map and the panels' own
meshes, so that they cast shadows; they have no height map. GlyphGlow's
emission texture holds the turquoise alone, so its material's emissive
strength (GLYPH_STRENGTH by day) makes the glyphs and the guardian's eyes glow.
Its tile has rows of glyphs and a band of bare turquoise for the jewels.

Textures. Each recipe in RECIPES gives the material of its name a texture
set: a function painting colour, roughness, metallic and height (metres) as
arrays over a TILE square that wraps round, from Tile's noise, cells and
stamps. The normal map, the occlusion and the parallax depth are worked out
from the height, so they agree. To add a set, write its function, returning a
Surface, and add a Recipe; `add_moss`, `add_lichen`, `add_streaks`, `cracks`
and `pits` are there to weather it. A stone in TINTED also has a vertex
colour, so that every block takes a tint, and shows its own part of the
texture (Cut).

The export hook replaces the PNGs Blender's exporter writes with Basis
Universal KTX2 images (KHR_texture_basisu, required) encoded from the painted
values, mip chains included, as Vault.py does: ETC1S albedo, UASTC normals
with x in RGB and y in alpha, ETC1S ORM and UASTC height. It finds basisu
through EACP_MODELS_BASISU. Export with --quantize --meshopt, which takes the
geometry from 7 MB to under 2.

Everything is seeded by name, so every run builds the same scene. Its .glb is
the same too but for a few of the guardian's tangents, off by 0.0001: Blender
sums them on several threads.

blender_export_assets (CMake/BlenderExport.cmake) runs it in Blender's empty
scene and exports the result. To look at the scene in Blender:

    blender --factory-startup --python Assets/src/SunkenTemple.py

The scene is authored in Blender's Z-up axes; the exporter turns it Y-up, so
a Blender point (x, y, z) lands at glTF (x, z, -y): the gateway is at +Z and
the shrine at -Z.
"""

import atexit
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
import time
import traceback
import types
import zlib
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from functools import cache
from pathlib import Path

import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import SunkenTemplePlants

FPS = 24
LOOP_SECONDS = 60
LOOP_FRAMES = LOOP_SECONDS * FPS
TAU = 2.0 * math.pi
TILE = 2.0

WALK = 0.35
POOL_HALF_WIDTH = 4.5
POOL_NEAR = -5.0
POOL_FAR = 9.0
POOL_DEPTH = 1.8
POOL_LENGTH = POOL_FAR - POOL_NEAR
POOL_CENTRE = 0.5 * (POOL_NEAR + POOL_FAR)

COURT_HALF_WIDTH = 9.0
COURT_HALF_LENGTH = 12.0
BAY = 3.0
BAYS = 8
GALLERY_DEPTH = 3.2
WALL_THICKNESS = 0.5
WALL_TOP = 5.55

SPRING = 3.3
ARCH_RADIUS = 1.2
ARCH_THICKNESS = 0.7
FRIEZE = 5.1

GATE_Y = -13.2
GATE_HALF_OPENING = 1.9
PIER_WIDTH = 2.8
PIER_DEPTH = 2.0
GATE_SPRING = 5.2

GUARDIAN = Vector((0.0, 10.7, 3.95))
GUARDIAN_SCALE = 1.15
GUARDIAN_VOXEL = 0.04
GUARDIAN_DETAIL = 0.33
SPOUT_REACH = 1.86
SPOUT_HEIGHT = -1.3
SPOUT_WIDTH = 0.6

BRAZIER = Vector((5.7, 8.75))

SUN_LUX = 6.0
SUN_DIRECTION = Vector((-0.74, 0.47, -0.47))
LUMENS_PER_WATT = 683.0
GLYPH_STRENGTH = 0.25

CAMERA_HEIGHT_OF_VIEW = 45.0
CAMERA_KEY_STEP = 4

# UVs are rounded to this many steps a unit, a quarter of a millimetre, which
# lets meshopt pack them well.
UV_STEPS = 8192

HOOK_MODULE = "eacp_sunken_temple_gltf_hooks"
HEIGHT_EXTENSION = "EACP_materials_height"

TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="temple-textures-"))
atexit.register(shutil.rmtree, TEXTURE_DIRECTORY, ignore_errors=True)

# (eye, target), evenly spaced in time round the loop.
CAMERA_KEYS = [
    ((0.0, -19.5, 2.3), (0.0, 9.0, 3.3)),
    ((0.0, -14.5, 2.1), (0.0, 9.0, 3.4)),
    ((-0.6, -8.0, 1.9), (0.0, 9.0, 3.5)),
    ((-1.4, -2.5, 0.8), (0.2, 9.0, 3.2)),
    ((-0.9, 2.6, 0.7), (0.0, 9.5, 3.6)),
    ((0.8, 4.6, -0.7), (0.2, 9.0, 0.6)),
    ((-0.6, 1.2, -0.8), (3.0, -3.0, -0.2)),
    ((0.8, -2.4, 0.9), (8.5, 1.0, 2.2)),
    ((5.6, -3.4, 1.9), (9.5, 3.5, 2.4)),
    ((6.6, -8.6, 3.2), (-3.0, 6.0, 2.4)),
    ((2.0, -10.6, 3.6), (0.0, 9.0, 3.2)),
    ((0.0, -14.8, 3.4), (0.0, 9.0, 3.4)),
]


def seeded(*names) -> random.Random:
    return random.Random("/".join(str(name) for name in names))


# --- Texture fields ---------------------------------------------------------


def smooth(values, low: float, high: float):
    """0 at low, 1 at high (which may be the lower), smooth between."""
    share = np.clip((values - low) / (high - low), 0.0, 1.0)
    return share * share * (3.0 - 2.0 * share)


def blend(a, b, share):
    """a to b by share; colours blend by a share per texel."""
    a, b = np.asarray(a, np.float32), np.asarray(b, np.float32)
    if a.shape[-1:] == (3,) and np.ndim(share) == 2:
        share = share[..., None]
    return a + (b - a) * share


def ramp(values, stops):
    """stops: (value, linear colour), rising."""
    at = [stop[0] for stop in stops]
    return np.stack([np.interp(values, at, [stop[1][k] for stop in stops])
                     for k in range(3)], axis=-1).astype(np.float32)


@dataclass
class Cells:
    """A wrapping Voronoi pattern: per texel the distances to the nearest and
    the second nearest point, in cells, and the nearest one's number."""

    nearest: object
    second: object
    number: object
    count: int
    seed: tuple

    def pick(self, key: str):
        """A random number, 0 to 1, for each texel's cell."""
        return array_rng(*self.seed, key).random(self.count, np.float32)[self.number]


def array_rng(*names) -> np.random.Generator:
    return np.random.default_rng(zlib.crc32("/".join(map(str, names)).encode()))


class Tile:
    """A square of texture as arrays that wrap round its edges. Rows run up
    the texture (v), as Blender stores them. Its fields are seeded by the
    tile's name and a key each."""

    def __init__(self, name: str, size: int, metres=(TILE, TILE)):
        self.name = name
        self.size = size
        self.metres = metres
        self.texel = metres[0] / size
        self.texel_up = metres[1] / size
        steps = (np.arange(size, dtype=np.float32) + 0.5) / size
        self.u, self.v = np.meshgrid(steps, steps)

    def warp(self, reach: float, *fields):
        """The tile's coordinates moved by two fields, reach metres each."""
        return (self.u + fields[0] * (reach / self.metres[0]),
                self.v + fields[1] * (reach / self.metres[1]))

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
        """Fractal noise of mean 0 and deviation 1. cells: how many of its
        largest features cross the tile, or (across, up) for a stretched one."""
        across, up = cells if isinstance(cells, tuple) else (cells, cells)
        total = np.zeros((self.size, self.size), np.float32)
        for k in range(octaves):
            total += gain ** k * self.gradient_noise(across << k, up << k,
                                                     f"{key}/{k}", at)
        return (total - total.mean()) / total.std()

    def cells(self, across: int, key: str, at=None, jitter: float = 1.0) -> Cells:
        u, v = at if at is not None else (self.u, self.v)
        points = array_rng(self.name, key).random((across, across, 2), np.float32)
        points = 0.5 + (points - 0.5) * jitter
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
        """A wrapping Gaussian blur, metres in deviation."""
        u = np.fft.rfftfreq(self.size, self.texel)
        v = np.fft.fftfreq(self.size, self.texel_up)
        reach = np.exp(-2.0 * (math.pi * metres) ** 2 * (u[None, :] ** 2
                                                         + v[:, None] ** 2))
        return np.fft.irfft2(np.fft.rfft2(values) * reach,
                             s=values.shape).astype(np.float32)

    def hollow(self, height, metres: float):
        """How far each texel lies below its surroundings, in deviations."""
        depth = self.blur(height, metres) - height
        return depth / depth.std()

    def stamp(self, x: float, y: float, reach: float, turn: float):
        """The texels within reach metres of (x, y), as an index, and their
        coordinates in metres in axes turned by `turn`, for painting a shape."""
        span = int(reach / self.texel) + 1
        column, row = int(x / self.texel), int(y / self.texel)
        steps = np.arange(-span, span + 1)
        dx = (column + steps + 0.5) * self.texel - x
        dy = (row + steps + 0.5) * self.texel - y
        dx, dy = np.meshgrid(dx, dy)
        index = np.ix_((row + steps) % self.size, (column + steps) % self.size)
        c, s = math.cos(turn), math.sin(turn)
        return index, dx * c + dy * s, dy * c - dx * s


# --- Texture sets -----------------------------------------------------------


@dataclass
class Surface:
    """What a recipe paints, each an array over the tile or one number:
    colour and glow (what it emits, None for nothing) in linear light and
    height in metres."""

    colour: object
    roughness: object
    height: object
    metallic: object = 0.0
    glow: object = None


@dataclass
class Recipe:
    """The textures of the material called name: paint(tile) returns its
    Surface over a tile of `size` texels, from which the albedo, the normal
    map, and the ORM and height maps are brought down to their sizes. metres
    is how far the tile reaches along u and v. One that is not `deep` has no
    height map. The kinds pick basisu's arguments (BASISU_ARGUMENTS)."""

    name: str
    paint: object
    albedo_size: int
    normal_size: int
    data_size: int
    size: int = 2048
    metres: tuple = (TILE, TILE)
    deep: bool = True
    albedo_kind: str = "albedo"
    normal_kind: str = "normal"


@dataclass
class TextureSet:
    name: str
    depth: float
    albedo: object
    normal: object
    orm: object
    deep: bool = True
    glow: object = None


def limestone_colour(t: Tile, key: str):
    """Warm and cool greys in broad clouds, bedded and finely mottled."""
    clouds = t.noise(3, f"{key} clouds", 6, 0.55)
    beds = t.noise((2, 9), f"{key} beds", 5, 0.55)
    mottle = t.noise(24, f"{key} mottle", 6, 0.7)
    hue = t.noise(4, f"{key} hue", 5, 0.6)
    value = 0.62 * clouds + 0.38 * beds + 0.42 * mottle
    warm = ramp(value, [(-2.2, (0.24, 0.195, 0.135)), (-0.4, (0.40, 0.345, 0.255)),
                        (0.8, (0.50, 0.445, 0.345)), (2.4, (0.60, 0.555, 0.46))])
    cool = ramp(value, [(-2.2, (0.185, 0.185, 0.175)), (-0.4, (0.325, 0.325, 0.31)),
                        (0.8, (0.43, 0.43, 0.41)), (2.4, (0.55, 0.55, 0.53))])
    return blend(warm, cool, smooth(hue + 0.25 * mottle, -0.7, 0.9))


def pits(t: Tile, across: int, key: str, share: float, radius: float, depth: float,
         where=0.0):
    """Round-bottomed holes in a share of the cells, their rims frayed;
    `where`, a field, makes them more or less common."""
    fray = t.noise(across * 2, f"{key} fray", 3), t.noise(across * 2, f"{key} fray 2", 3)
    cells = t.cells(across, key, t.warp(0.16 * t.metres[0] / across, *fray), 0.7)
    present = smooth(share + 0.25 * where - cells.pick("present"), 0.0, 0.05)
    size = radius * (0.35 + 0.65 * cells.pick("size") ** 1.5)
    return -depth * present * size / radius * smooth(cells.nearest, size, 0.35 * size)


def cracks(t: Tile, across: int, key: str, width: float, share: float):
    """1 along the deepest part of a branching crack, 0 away from it. width in
    metres; share, in deviations, is how much of the network has opened."""
    bend = (t.noise(across * 2, f"{key} bend", 6, 0.46),
            t.noise(across * 2, f"{key} bend 2", 6, 0.46))
    cells = t.cells(across, key, t.warp(0.06 * t.metres[0] / across, *bend))
    opened = smooth(t.noise(across, f"{key} opened", 3), -share, 1.0 - share)
    gap = cells.second - cells.nearest
    slope = np.hypot(np.roll(gap, -1, 0) - np.roll(gap, 1, 0),
                     np.roll(gap, -1, 1) - np.roll(gap, 1, 1)) / (2.0 * t.texel)
    away = gap / np.maximum(slope, 0.7 * across / t.metres[0])
    return opened * np.clip(1.0 - away / (width * (0.3 + 0.7 * opened)), 0.0, 1.0)


def add_streaks(t: Tile, colour, key: str, strength: float):
    """Dark water stains running down v, in groups, with pale lime beside."""
    sway = 0.35 * t.noise(3, f"{key} sway", 3), np.zeros_like(t.u)
    runs = t.noise((26, 1), f"{key} runs", 5, 0.6, t.warp(0.03, *sway))
    groups = t.noise((4, 2), f"{key} groups", 4)
    dark = smooth(runs + 0.8 * groups, 0.7, 2.1) * strength
    lime = smooth(runs - 0.9 * groups, 1.6, 2.6) * 0.35 * strength
    stained = colour * blend((1.0, 1.0, 1.0), (0.34, 0.345, 0.33), dark)
    return blend(stained, (0.62, 0.60, 0.54), lime)


def add_lichen(t: Tile, colour, height, key: str, share: float):
    """Flat crusts, pale grey-green and a few ochre, with darker rims."""
    crowd = t.noise(3, f"{key} crowd", 3)
    grain = t.noise(90, f"{key} grain", 4, 0.7)
    for across, salt in ((9, "large"), (22, "small")):
        fray = (t.noise(across * 3, f"{key} {salt} fray", 5, 0.65),
                t.noise(across * 3, f"{key} {salt} fray 2", 5, 0.65))
        cells = t.cells(across, f"{key} {salt}",
                        t.warp(0.09 * t.metres[0] / across, *fray), 0.7)
        present = cells.pick("present") < share + 0.12 * crowd
        size = np.where(present, 0.13 + 0.3 * cells.pick("size") ** 2, -1.0)
        crust = smooth(cells.nearest, size, size - 0.07) * present
        crust = crust * smooth(grain + 5.0 * (size - cells.nearest) / 0.2, -0.6, 1.6)
        rim = smooth(np.abs(cells.nearest - size + 0.07), 0.05, 0.0) * present
        kind = cells.pick("kind")
        tone = blend((0.50, 0.52, 0.43), (0.66, 0.66, 0.60), smooth(kind, 0.2, 0.7))
        tone = blend(tone, (0.42, 0.27, 0.085), smooth(kind, 0.9, 0.91))
        tone = tone * (1.0 - 0.3 * rim + 0.14 * grain)[..., None]
        colour = blend(colour, tone, 0.72 * crust)
        height = height + 0.0008 * crust * (1.0 + 0.4 * grain)
    return colour, height


def add_moss(t: Tile, colour, roughness, height, key: str, amount: float,
             thickness: float = 0.007):
    """Cushions of moss, thickest in the hollows and in patches. amount, in
    deviations: about 0 covers a sixth of the surface."""
    patches = t.noise(3, f"{key} patches", 6, 0.6)
    fine = t.noise(48, f"{key} fine", 5, 0.75)
    low = 0.55 * t.hollow(height, 0.03) + 0.35 * t.hollow(height, 0.008)
    reach = 0.95 * patches + np.clip(low, -1.2, 1.8) + 0.4 * fine + amount
    cover = smooth(reach, 1.25, 1.8)
    film = smooth(reach, 0.2, 1.6)

    clumps = t.cells(56, f"{key} clumps", t.warp(0.006, fine, np.roll(fine, 97, 0)))
    cushion = 1.0 - np.clip(clumps.nearest / 0.85, 0.0, 1.0) ** 2
    fronds = t.noise(190, f"{key} fronds", 3, 0.75)
    pile = 0.62 * cushion + 0.13 * fronds + 0.35 * smooth(reach, 1.5, 3.2)

    hue = t.noise(7, f"{key} hue", 5, 0.6) + clumps.pick("hue") - 0.5
    green = ramp(pile + 0.1 * fronds, [(0.0, (0.016, 0.022, 0.007)),
                                       (0.45, (0.05, 0.075, 0.016)),
                                       (1.1, (0.135, 0.175, 0.04))])
    dry = ramp(pile + 0.1 * fronds, [(0.0, (0.026, 0.022, 0.008)),
                                     (0.45, (0.095, 0.088, 0.022)),
                                     (1.1, (0.215, 0.205, 0.06))])
    moss = blend(green, dry, smooth(hue, 0.1, 1.9))

    colour = colour * blend((1.0, 1.0, 1.0), (0.55, 0.62, 0.42), 0.75 * film)
    colour = blend(colour, moss, cover)
    roughness = blend(roughness, 0.96, cover)
    height = height + cover * thickness * (0.25 + 0.75 * pile)
    return colour, roughness, height


def stone_blocks(t: Tile) -> Surface:
    """Split limestone: spalled skins, solution pits and open cracks, stained
    by water and grown over with lichen and moss."""
    colour = limestone_colour(t, "stone")
    broad = t.noise(4, "broad", 4)
    rough = t.noise(20, "rough", 7, 0.62)
    grain = t.noise(200, "grain", 3, 0.7)

    skins = t.noise(4, "skins", 7, 0.56)
    lost = smooth(skins, 0.55, 0.66)
    deeper = smooth(skins, 1.25, 1.34)
    crowd = t.noise(4, "pit crowd", 4)
    holes = (pits(t, 26, "holes", 0.16, 0.36, 0.007, crowd)
             + pits(t, 70, "pores", 0.3, 0.38, 0.0028, crowd)
             + pits(t, 170, "pinholes", 0.35, 0.42, 0.0012, crowd))
    open_cracks = cracks(t, 3, "cracks", 0.0032,-0.1)
    hairlines = cracks(t, 9, "hairlines", 0.0018, -0.5)

    height = (0.0035 * broad + 0.0012 * rough * (1.0 + 0.6 * lost) + 0.00022 * grain
              - 0.0035 * lost - 0.003 * deeper + holes
              - 0.011 * open_cracks ** 0.7 - 0.003 * hairlines)

    fresh = colour * (1.12, 1.06, 0.95)
    colour = blend(colour, fresh, lost)
    grime = np.clip(t.hollow(height, 0.006), 0.0, 3.0) / 3.0
    colour = colour * (1.0 + 0.05 * rough + 0.045 * grain)[..., None]
    colour = blend(colour, colour * (0.42, 0.37, 0.30), np.clip(1.5 * grime, 0.0, 1.0))
    colour = add_streaks(t, colour, "streaks", 0.8)
    colour = blend(colour, (0.03, 0.027, 0.02), np.clip(open_cracks * 1.3, 0.0, 0.9))
    colour = blend(colour, colour * 0.35, 0.8 * hairlines)
    colour, height = add_lichen(t, colour, height, "lichen", 0.2)

    roughness = 0.86 + 0.03 * rough + 0.08 * grime
    return Surface(*add_moss(t, colour, roughness, height, "moss", -0.35))


def stone_paving(t: Tile) -> Surface:
    """Trodden slabs: high ground worn smooth and pale, the hollows silted
    and mossy."""
    colour = limestone_colour(t, "stone") * (0.9, 0.91, 0.92)
    broad = t.noise(5, "broad", 4)
    rough = t.noise(18, "rough", 7, 0.6)
    grain = t.noise(200, "grain", 3, 0.7)
    crowd = t.noise(5, "pit crowd", 4)

    chips = smooth(t.noise(6, "chips", 7, 0.6), 1.05, 1.16)
    holes = (pits(t, 30, "holes", 0.12, 0.36, 0.0055, crowd)
             + pits(t, 80, "pores", 0.28, 0.38, 0.0022, crowd))
    open_cracks = cracks(t, 3, "cracks", 0.003,0.0)
    hairlines = cracks(t, 7, "hairlines", 0.002, -0.4)

    worn = smooth(broad, -0.4, 0.8)
    height = (0.004 * broad + 0.0013 * rough * (1.0 - 0.65 * worn) + 0.0002 * grain
              - 0.004 * chips + holes
              - 0.01 * open_cracks ** 0.7 - 0.003 * hairlines)

    grime = np.clip(t.hollow(height, 0.006), 0.0, 3.0) / 3.0
    colour = colour * (1.0 + 0.05 * rough + 0.045 * grain)[..., None]
    colour = blend(colour, colour * (0.40, 0.36, 0.30), np.clip(1.5 * grime, 0.0, 1.0))
    silt = smooth(broad + 0.3 * rough, -0.5, -1.5)
    colour = blend(colour, (0.115, 0.095, 0.065), 0.6 * silt)
    colour = blend(colour, (0.03, 0.027, 0.02), np.clip(open_cracks * 1.3, 0.0, 0.9))
    colour = blend(colour, colour * 0.35, 0.8 * hairlines)
    colour, height = add_lichen(t, colour, height, "lichen", 0.16)

    roughness = 0.86 - 0.2 * worn + 0.03 * rough + 0.08 * grime
    return Surface(*add_moss(t, colour, roughness, height, "moss", 0.25))


def stone_carved(t: Tile) -> Surface:
    """Dressed fine-grained stone, softened by weather: shallow relief only,
    so that what is sculpted in it stays readable."""
    colour = limestone_colour(t, "stone") * (1.06, 1.05, 1.0)
    broad = t.noise(5, "broad", 4)
    rough = t.noise(26, "rough", 6, 0.6)
    grain = t.noise(150, "grain", 3, 0.7)
    crowd = t.noise(4, "pit crowd", 4)
    holes = (pits(t, 34, "holes", 0.05, 0.34, 0.0032, crowd)
             + pits(t, 90, "pores", 0.22, 0.36, 0.0014, crowd))
    hairlines = cracks(t, 4, "hairlines", 0.002, -0.55)
    height = (0.0009 * broad + 0.0005 * rough + 0.00016 * grain + holes
              - 0.0035 * hairlines)

    grime = np.clip(t.hollow(height, 0.006), 0.0, 3.0) / 3.0
    colour = colour * (1.0 + 0.04 * rough + 0.03 * grain)[..., None]
    colour = blend(colour, colour * (0.45, 0.41, 0.34), np.clip(1.4 * grime, 0.0, 1.0))
    colour = add_streaks(t, colour, "streaks", 0.75)
    colour = blend(colour, colour * 0.25, 0.85 * hairlines)
    colour, height = add_lichen(t, colour, height, "lichen", 0.13)
    roughness = 0.78 + 0.03 * rough + 0.1 * grime
    return Surface(*add_moss(t, colour, roughness, height, "moss", -0.85, 0.003))


LEAF_COLOURS = [(0.072, 0.040, 0.020), (0.105, 0.060, 0.028), (0.050, 0.030, 0.018),
                (0.150, 0.092, 0.042), (0.038, 0.026, 0.018), (0.080, 0.074, 0.028),
                (0.062, 0.037, 0.022), (0.165, 0.118, 0.066)]


def lay_leaf(t: Tile, rng: random.Random, colour, roughness, height, rot, age: float):
    """One fallen leaf; those of low age are old, dark and pressed flat. rot, a
    field, blotches it and eats into it."""
    length, slim = 0.5 * rng.uniform(0.06, 0.17), rng.uniform(0.24, 0.46)
    x0, y0 = rng.uniform(0.0, TILE), rng.uniform(0.0, TILE)
    index, x, y = t.stamp(x0, y0, length, rng.uniform(0.0, TAU))
    y = y + rng.uniform(-0.25, 0.25) * x * x / length
    along = np.clip(x / length, -1.0, 1.0)
    edge = length * slim * (1.0 - along ** 2) ** 0.8 * (1.0 - 0.3 * along)
    decay = np.roll(rot, rng.randrange(t.size), 0)[index]
    eaten = 0.95 + 0.75 * age
    inside = ((np.abs(y) < edge * (1.0 - 0.1 * np.maximum(decay, 0.0)))
              & (decay < eaten + 0.6))
    if not inside.any():
        return
    ground = height[index]
    across = np.abs(y) / np.maximum(edge, 1e-5)
    veins = smooth(np.abs((along + 0.45 * across) * 7.0 % 1.0 - 0.5), 0.12, 0.0)
    rib = smooth(np.abs(y), 0.0016, 0.0004)
    curl = rng.uniform(-0.006, 0.014) * age
    lift = (ground[inside].mean() + 0.003 + 0.006 * age
            + curl * (across ** 2 + rng.uniform(-0.5, 1.0) * along ** 2)
            + rng.uniform(-0.05, 0.05) * age * x
            + 0.0009 * rib - 0.0004 * veins * (1.0 - rib) + 0.0011 * decay)
    shown = inside & (lift > ground)
    tone = np.array(rng.choice(LEAF_COLOURS)) * rng.uniform(0.7, 1.25) * (0.45 + 0.65 * age)
    shade = 1.0 - 0.3 * across ** 3 + 0.25 * rib + 0.08 * veins
    shade = np.maximum(shade * (1.0 - 0.28 * decay), 0.25)
    height[index] = np.where(shown, lift, ground)
    colour[index] = np.where(shown[..., None], tone * shade[..., None], colour[index])
    roughness[index] = np.where(shown, 0.58 + 0.2 * (1.0 - age), roughness[index])


def lay_twig(t: Tile, rng: random.Random, colour, roughness, height):
    length, radius = rng.uniform(0.05, 0.19), rng.uniform(0.0012, 0.0038)
    index, x, y = t.stamp(rng.uniform(0.0, TILE), rng.uniform(0.0, TILE), length,
                          rng.uniform(0.0, TAU))
    y = y - rng.uniform(-0.2, 0.2) * length * np.sin(3.0 * x / length)
    thick = radius * (1.0 - 0.45 * np.clip(x / length, -1.0, 1.0))
    inside = (np.abs(y) < thick) & (np.abs(x) < length)
    round_top = np.sqrt(np.maximum(1.0 - (y / thick) ** 2, 0.0))
    ground = height[index]
    lift = ground[inside].mean() + 0.004 + thick * round_top
    shown = inside & (lift > ground)
    tone = np.array((0.105, 0.078, 0.052)) * rng.uniform(0.5, 1.5)
    height[index] = np.where(shown, lift, ground)
    colour[index] = np.where(shown[..., None], tone * (0.5 + 0.5 * round_top[..., None]),
                             colour[index])
    roughness[index] = np.where(shown, 0.85, roughness[index])


def jungle_soil(t: Tile) -> Surface:
    """Dark humid earth under a litter of leaves and twigs, mossy between."""
    broad = t.noise(4, "broad", 5)
    clods = t.noise(22, "clods", 7, 0.62)
    crumbs = t.cells(110, "crumbs", t.warp(0.004, t.noise(220, "fray", 2),
                                           t.noise(220, "fray 2", 2)))
    crumb = 1.0 - np.clip(crumbs.nearest / 0.8, 0.0, 1.0) ** 2
    height = 0.006 * broad + 0.0035 * clods + 0.003 * crumb * crumbs.pick("size")
    colour = ramp(0.6 * broad + 0.5 * clods + 0.9 * (crumbs.pick("tone") - 0.5),
                  [(-1.8, (0.014, 0.010, 0.007)), (0.0, (0.040, 0.029, 0.019)),
                   (1.8, (0.085, 0.064, 0.042))])
    roughness = np.clip(0.84 - 0.10 * smooth(broad, 0.3, -1.4) + 0.04 * clods, 0.0, 1.0)
    colour, roughness, height = add_moss(t, colour, roughness, height, "moss", 0.05, 0.012)

    rng = seeded("litter")
    rot = t.noise(40, "rot", 5, 0.65)
    leaves = 1300
    for k in range(leaves):
        lay_leaf(t, rng, colour, roughness, height, rot, (k / leaves) ** 1.8)
        if k % 12 == 0:
            lay_twig(t, rng, colour, roughness, height)

    dirt = smooth(0.8 * t.noise(9, "dirt", 7, 0.65) + 0.5 * t.hollow(height, 0.012),
                  0.5, 1.5)
    colour = blend(colour, (0.034, 0.025, 0.017), 0.8 * dirt)
    return Surface(colour * (1.0 + 0.1 * clods)[..., None],
                   blend(roughness, 0.9, dirt), height)


# --- Carving ------------------------------------------------------------------


@dataclass
class Shape:
    """A flat shape: distance(x, y), negative inside, and the box around it
    (x low, y low, x high, y high)."""

    distance: object
    box: tuple

    def __or__(self, other):
        a, b = self.box, other.box
        return Shape(lambda x, y: np.minimum(self.distance(x, y), other.distance(x, y)),
                     (min(a[0], b[0]), min(a[1], b[1]), max(a[2], b[2]), max(a[3], b[3])))

    def __sub__(self, other):
        return Shape(lambda x, y: np.maximum(self.distance(x, y),
                                             -other.distance(x, y)), self.box)

    def melted(self, other, soft: float):
        """The union with a fillet between."""
        def distance(x, y):
            a, b = self.distance(x, y), other.distance(x, y)
            share = np.maximum(soft - np.abs(a - b), 0.0) / soft
            return np.minimum(a, b) - share * share * soft * 0.25
        return Shape(distance, (self | other).box)

    def grown(self, reach: float):
        a = self.box
        return Shape(lambda x, y: self.distance(x, y) - reach,
                     (a[0] - reach, a[1] - reach, a[2] + reach, a[3] + reach))

    def outline(self, half: float, inset: float = 0.0):
        """The band within half of the line inset from the edge."""
        return Shape(lambda x, y: np.abs(self.distance(x, y) + inset) - half,
                     self.grown(half).box)

    def mirrored(self):
        """The shape and its reflection in x = 0."""
        a = self.box
        reach = max(abs(a[0]), abs(a[2]))
        return Shape(lambda x, y: np.minimum(self.distance(x, y), self.distance(-x, y)),
                     (-reach, a[1], reach, a[3]))


def ellipse(cx: float, cy: float, rx: float, ry: float, turn: float = 0.0) -> Shape:
    c, s, reach = math.cos(turn), math.sin(turn), max(rx, ry)

    def distance(x, y):
        dx, dy = x - cx, y - cy
        dx, dy = dx * c + dy * s, dy * c - dx * s
        k = np.hypot(dx / rx, dy / ry)
        return k * (k - 1.0) / np.maximum(np.hypot(dx / rx ** 2, dy / ry ** 2), 1e-3)

    return Shape(distance, (cx - reach, cy - reach, cx + reach, cy + reach))


def disc(cx: float, cy: float, radius: float) -> Shape:
    return Shape(lambda x, y: np.hypot(x - cx, y - cy) - radius,
                 (cx - radius, cy - radius, cx + radius, cy + radius))


def block(cx: float, cy: float, half_x: float, half_y: float, turn: float = 0.0,
          rounded: float = 0.0) -> Shape:
    c, s, reach = math.cos(turn), math.sin(turn), math.hypot(half_x, half_y)

    def distance(x, y):
        dx, dy = x - cx, y - cy
        dx, dy = (np.abs(dx * c + dy * s) - half_x + rounded,
                  np.abs(dy * c - dx * s) - half_y + rounded)
        return (np.hypot(np.maximum(dx, 0.0), np.maximum(dy, 0.0))
                + np.minimum(np.maximum(dx, dy), 0.0) - rounded)

    return Shape(distance, (cx - reach, cy - reach, cx + reach, cy + reach))


def polygon(*points, rounded: float = 0.0) -> Shape:
    xs, ys = [p[0] for p in points], [p[1] for p in points]

    def distance(x, y):
        nearest, sign = np.full(x.shape, 9.0, np.float32), np.ones(x.shape, np.float32)
        for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
            ex, ey, wx, wy = bx - ax, by - ay, x - ax, y - ay
            share = np.clip((wx * ex + wy * ey) / (ex * ex + ey * ey), 0.0, 1.0)
            nearest = np.minimum(nearest, np.hypot(wx - ex * share, wy - ey * share))
            left = ex * wy > ey * wx
            crossed = ((y >= ay) & (y < by) & left) | ((y < ay) & (y >= by) & ~left)
            sign = np.where(crossed, -sign, sign)
        return sign * nearest - rounded

    return Shape(distance, (min(xs) - rounded, min(ys) - rounded,
                            max(xs) + rounded, max(ys) + rounded))


def curved(points, steps: int = 8) -> list:
    """Points along a smooth curve through the given ones."""
    ends = [points[0], *points, points[-1]]
    line = []
    for a, b, c, d in zip(ends, ends[1:], ends[2:], ends[3:]):
        for k in range(steps):
            t = k / steps
            line.append(tuple(0.5 * (2.0 * q + (r - p) * t
                                     + (2.0 * p - 5.0 * q + 4.0 * r - s) * t * t
                                     + (3.0 * q - p - 3.0 * r + s) * t ** 3)
                              for p, q, r, s in zip(a, b, c, d)))
    return line + [tuple(points[-1])]


def flowing(*points, steps: int = 5) -> Shape:
    """The shape within a smooth closed curve through the points."""
    around = curved([points[-1], *points, points[0], points[1]], steps)
    return polygon(*around[steps:-2 * steps - 1])


def spiral(cx: float, cy: float, outer: float, inner: float, turns: float,
           start: float, steps: int = 40) -> list:
    """Points winding inwards from angle start, clockwise for turns < 0."""
    line = []
    for k in range(steps + 1):
        t = k / steps
        angle, radius = start + TAU * turns * t, outer + (inner - outer) * t ** 0.8
        line.append((cx + radius * math.cos(angle), cy + radius * math.sin(angle)))
    return line


class Ribbon:
    """A stroke along points whose half width runs through `widths`."""

    def __init__(self, points, widths):
        self.points = np.array(points, np.float64)
        steps = np.diff(self.points, axis=0)
        self.lengths = np.hypot(steps[:, 0], steps[:, 1])
        self.along = np.concatenate([[0.0], np.cumsum(self.lengths)])
        self.length = float(self.along[-1])
        widths = np.atleast_1d(np.asarray(widths, np.float64))
        self.widths = np.interp(self.along / self.length,
                                np.linspace(0.0, 1.0, len(widths)), widths)
        low, high = self.points.min(0), self.points.max(0)
        reach = self.widths.max()
        self.box = (low[0] - reach, low[1] - reach, high[0] + reach, high[1] + reach)

    def coordinates(self, x, y):
        """For each texel how far along the nearest point lies, the distance
        to the left of it, and the distance to the stroke's edge."""
        edge = np.full(x.shape, 99.0, np.float32)
        along, side = np.zeros_like(edge), np.zeros_like(edge)
        for k, length in enumerate(self.lengths):
            if length < 1e-9:
                continue
            (ax, ay), (bx, by) = self.points[k], self.points[k + 1]
            tx, ty = (bx - ax) / length, (by - ay) / length
            wx, wy = x - ax, y - ay
            share = np.clip((wx * tx + wy * ty) / length, 0.0, 1.0)
            away = np.hypot(wx - tx * length * share, wy - ty * length * share)
            d = away - (self.widths[k] + (self.widths[k + 1] - self.widths[k]) * share)
            closer = d < edge
            edge = np.where(closer, d, edge)
            along = np.where(closer, self.along[k] + length * share, along)
            side = np.where(closer, np.where(tx * wy > ty * wx, away, -away), side)
        return along, side, edge

    def shape(self) -> Shape:
        return Shape(lambda x, y: self.coordinates(x, y)[2], self.box)

    def at(self, distance: float):
        """The point that far along, the direction there and the half width."""
        k = int(np.clip(np.searchsorted(self.along, distance) - 1, 0,
                        len(self.lengths) - 1))
        step = (self.points[k + 1] - self.points[k]) / max(self.lengths[k], 1e-9)
        return (self.points[k] + step * (distance - self.along[k]), step,
                float(np.interp(distance, self.along, self.widths)))


def stroke(points, *widths) -> Shape:
    return Ribbon(points, widths).shape()


RED, TEAL, OCHRE, WHITE_LIME = 1, 2, 3, 4


class Carving:
    """A relief being carved: x to the right and y up in metres, height in
    metres above the ground, and where paint was laid, by number."""

    def __init__(self, x, y):
        self.x, self.y = x, y
        self.height = np.zeros(x.shape, np.float32)
        self.paint = np.full(x.shape, RED, np.int8)

    def window(self, box, margin: float):
        columns = np.searchsorted(self.x[0], (box[0] - margin, box[2] + margin))
        rows = np.searchsorted(self.y[:, 0], (box[1] - margin, box[3] + margin))
        index = (slice(*rows), slice(*columns))
        return index, self.x[index], self.y[index]

    def layer(self, shape: Shape, top: float, bevel: float = 0.018, dome: float = 0.0,
              gap: float = 0.012, paint=None) -> None:
        """Lays a shape over what is there: its top at that height, its edge
        rounded over bevel, swollen by dome towards the middle, and what
        passes under it cut back around it."""
        index, x, y = self.window(shape.box, gap)
        if x.size == 0:
            return
        d = shape.distance(x, y)
        under = self.height[index]
        if gap > 0.0:
            under = under - smooth(d, gap, 0.15 * gap) * np.minimum(under, 0.35 * top)
        rise = np.clip(-d / bevel, 0.0, 1.0)
        rise = rise * (2.0 - rise)
        floor = np.minimum(under, top - 0.012)
        swell = np.clip(-d / (4.0 * bevel), 0.0, 1.0)
        raised = floor + (top - floor) * rise + dome * swell * (2.0 - swell)
        self.height[index] = np.where(d < 0.0, raised, under)
        if paint is not None:
            self.paint[index] = np.where(d < 0.0, paint, self.paint[index])

    def swell(self, shape: Shape, rise: float, bevel: float, paint=None) -> None:
        """Raises (or, for rise < 0, sinks) what is there within a shape."""
        index, x, y = self.window(shape.box, 0.0)
        if x.size == 0:
            return
        d = shape.distance(x, y)
        share = np.clip(-d / bevel, 0.0, 1.0)
        self.height[index] += rise * share * (2.0 - share)
        if paint is not None:
            self.paint[index] = np.where(d < 0.0, paint, self.paint[index])

    def groove(self, points, half: float = 0.006, depth: float = 0.008) -> None:
        self.swell(stroke(points, half), -depth, half)

    def feather(self, points, width: float, top: float, paint=None,
                eye: bool = False) -> None:
        """A plume along points, with a quill and barbs."""
        path = Ribbon(curved(points, 6), [0.45 * width, 0.8 * width, width, 1.05 * width,
                                          0.95 * width, 0.55 * width, 0.1 * width])
        self.layer(path.shape(), top, 0.3 * width, 0.004, paint=paint)
        index, x, y = self.window(path.box, 0.0)
        if x.size == 0:
            return
        along, side, edge = path.coordinates(x, y)
        inside = smooth(edge, -0.12 * width, -0.35 * width)
        spacing = max(0.55 * width, 0.02)
        barb = np.abs((along - 1.1 * np.abs(side)) / spacing % 1.0 - 0.5) * 2.0
        lines = smooth(barb, 0.45, 0.05) * smooth(np.abs(side), 0.16 * width, 0.3 * width)
        quill = smooth(np.abs(side), 0.17 * width, 0.09 * width)
        shown = self.height[index] > top - 0.02
        self.height[index] += inside * shown * (0.005 * quill - 0.005 * lines)
        if eye:
            tip = path.at(0.8 * path.length)[0]
            self.layer(disc(*tip, 0.5 * width), top + 0.012, 0.2 * width, gap=0.006,
                       paint=OCHRE)

    def ring(self, cx: float, cy: float, radius: float, half: float, top: float,
             paint=None) -> None:
        self.layer(disc(cx, cy, radius).outline(half), top, 0.7 * half, gap=0.008,
                   paint=paint)

    def stud(self, cx: float, cy: float, radius: float, top: float, paint=None) -> None:
        """A disc in a ring."""
        self.layer(disc(cx, cy, radius), top, 0.3 * radius, paint=paint)
        self.swell(disc(cx, cy, 0.68 * radius).outline(0.13 * radius), -0.012,
                   0.12 * radius)
        self.swell(disc(cx, cy, 0.4 * radius), 0.008, 0.3 * radius)


def carved_face(c: Carving, cx: float, cy: float, s: float, top: float) -> None:
    """The guardian's face, s its half width: heavy brows over round eyes, a
    broad nose and a fanged mouth with its tongue out."""
    def at(shape_points):
        return [(cx + s * x, cy + s * y) for x, y in shape_points]

    def both(points, *widths):
        for side in (-1.0, 1.0):
            yield stroke([(cx + side * s * x, cy + s * y) for x, y in curved(points, 6)],
                         *[s * w for w in widths])

    skull = flowing(*at([(-0.9, 0.66), (0.0, 0.72), (0.9, 0.66), (0.99, 0.05),
                         (0.82, -0.6), (0.42, -0.98), (-0.42, -0.98), (-0.82, -0.6),
                         (-0.99, 0.05)]))
    c.layer(skull, top, 0.16 * s, 0.006, paint=OCHRE)
    for side in (-1.0, 1.0):
        ex, ey = cx + side * 0.46 * s, cy + 0.2 * s
        c.swell(ellipse(ex, ey, 0.31 * s, 0.25 * s), -0.02, 0.1 * s, RED)
        c.layer(disc(ex, ey, 0.19 * s), top + 0.012, 0.07 * s, gap=0.004, paint=WHITE_LIME)
        c.swell(disc(ex, ey, 0.09 * s), -0.012, 0.03 * s, TEAL)
        c.swell(ellipse(cx + side * 0.66 * s, cy - 0.22 * s, 0.2 * s, 0.16 * s),
                0.012, 0.16 * s)
    for brow in both([(0.1, 0.34), (0.3, 0.5), (0.6, 0.53), (0.88, 0.32), (0.86, 0.1)],
                     0.1, 0.12, 0.11, 0.08, 0.03):
        c.layer(brow, top + 0.024, 0.06 * s, gap=0.004, paint=TEAL)

    c.layer(block(cx, cy - 0.47 * s, 0.56 * s, 0.27 * s, rounded=0.15 * s),
            top + 0.02, 0.05 * s, gap=0.006, paint=RED)
    c.swell(block(cx, cy - 0.49 * s, 0.44 * s, 0.17 * s, rounded=0.1 * s), -0.045,
            0.03 * s, RED)
    for x in (-0.27, -0.09, 0.09, 0.27):
        c.layer(block(cx + x * s, cy - 0.37 * s, 0.078 * s, 0.075 * s, rounded=0.02 * s),
                top + 0.013, 0.03 * s, gap=0.0, paint=WHITE_LIME)
    for side in (-1.0, 1.0):
        c.layer(stroke([(cx + side * 0.42 * s, cy - 0.32 * s),
                        (cx + side * 0.44 * s, cy - 0.5 * s),
                        (cx + side * 0.37 * s, cy - 0.7 * s)],
                       0.075 * s, 0.06 * s, 0.008 * s),
                top + 0.026, 0.04 * s, gap=0.003, paint=WHITE_LIME)
    tongue = stroke(at(curved([(0.0, -0.52), (0.0, -0.75), (0.0, -1.06)], 5)),
                    0.13 * s, 0.17 * s, 0.13 * s)
    c.layer(tongue, top + 0.03, 0.06 * s, gap=0.004, paint=RED)
    c.groove(at([(0.0, -0.58), (0.0, -1.02)]), 0.025 * s, 0.01)

    nose = polygon(*at([(-0.1, 0.36), (0.1, 0.36), (0.2, -0.05), (0.0, -0.13),
                        (-0.2, -0.05)]), rounded=0.03 * s)
    for side in (-1.0, 1.0):
        nose = nose.melted(disc(cx + side * 0.2 * s, cy - 0.05 * s, 0.11 * s), 0.08 * s)
    c.layer(nose, top + 0.034, 0.1 * s, 0.004, gap=0.004, paint=OCHRE)
    for side in (-1.0, 1.0):
        c.swell(disc(cx + side * 0.18 * s, cy - 0.09 * s, 0.045 * s), -0.018, 0.03 * s)


def carved_volute(c: Carving, cx: float, cy: float, radius: float, start: float,
                  turns: float, top: float, tail=None, paint=TEAL) -> None:
    """A scroll of cloud, water or speech, whose tail comes from a point."""
    line = spiral(cx, cy, radius, 0.12 * radius, turns, start, 28)
    if tail is not None:
        (x0, y0), (x1, y1) = line[0], line[1]
        back = 0.7 * math.dist(tail, line[0]) / math.dist(line[0], line[1])
        pull = (x0 - back * (x1 - x0), y0 - back * (y1 - y0))
        line = [tuple((1.0 - t) ** 2 * a + 2.0 * t * (1.0 - t) * b + t * t * e
                      for a, b, e in zip(tail, pull, line[0]))
                for t in (k / 12 for k in range(12))] + line
    c.layer(stroke(line, 0.17 * radius, 0.2 * radius, 0.15 * radius, 0.15 * radius),
            top, 0.12 * radius, gap=0.01, paint=paint)


def border_cell(kind: str, a, b):
    """How far a point lies inside one repeat of a border's pattern: a along
    it and b across, each -1 to 1."""
    def box(x0, y0, x1, y1):
        return np.maximum(np.maximum(x0 - a, a - x1), np.maximum(y0 - b, b - y1))

    if kind == "fret":
        steps = [box(-1.0, -1.0, -0.62, 0.7), box(-0.7, -1.0, -0.3, 0.25),
                 box(-0.4, -1.0, 0.05, -0.25), box(-0.2, -1.0, 1.0, -0.68),
                 box(0.72, -1.0, 1.0, 0.85), box(0.02, 0.5, 1.0, 0.85),
                 box(0.02, 0.02, 0.3, 0.85), box(0.02, 0.02, 0.52, 0.28)]
        return np.minimum.reduce(steps)
    if kind == "steps":
        return b + np.floor(np.abs(a) * 3.999) * 0.5 - 0.76
    if kind == "rays":
        triangle = np.maximum(np.abs(a) * 0.86 + b * 0.5 - 0.42, -0.86 - b)
        return np.minimum(triangle, np.hypot(np.abs(a) - 1.0, b - 0.42) - 0.33)
    if kind == "zigzag":
        wave = b - (np.abs(a) * 1.5 - 0.75)
        return np.minimum(np.abs(wave) * 0.55 - 0.17,
                          np.minimum(np.hypot(a, b - 0.62), np.hypot(np.abs(a) - 1.0,
                                                                    b + 0.62)) - 0.2)
    angle, radius = np.arctan2(b + 0.05, a - 0.1), np.hypot(a - 0.1, b + 0.05)
    curl = np.abs((radius - 0.12 * (angle / math.pi + 1.0) * 1.9) % 0.456 - 0.228)
    curl = np.where(radius < 0.8, 0.1 - curl, 1.0)
    return np.minimum(curl, np.maximum(b + 0.68, -1.0 - b))


def carve_border(c: Carving, kind: str) -> None:
    """The panel's margin: a patterned band between two mouldings, with studs
    in the corners."""
    x, y = c.x, c.y
    across = np.maximum(np.abs(x), np.abs(y))
    low, high, top = 0.815, 0.955, 0.05
    vertical = np.abs(x) > np.abs(y)
    run = np.where(vertical, y * np.sign(x), -x * np.sign(y))
    repeats = 9
    a = (run / (2.0 * low) + 0.5) * repeats % 1.0 * 2.0 - 1.0
    b = (across - 0.5 * (low + high)) / (0.5 * (high - low)) * 1.12
    inside = border_cell(kind, a, b) * 0.5 * (high - low)
    band = smooth(np.abs(across - 0.5 * (low + high)), 0.5 * (high - low),
                  0.5 * (high - low) - 0.006)
    share = np.clip(-inside / 0.01, 0.0, 1.0)
    pattern = band * (0.008 + 0.034 * share * (2.0 - share))

    def moulding(centre, half):
        ratio = np.clip(np.abs(across - centre) / half, 0.0, 1.0)
        return top * np.sqrt(1.0 - ratio ** 2)

    c.height = np.maximum.reduce([c.height * (across < low - 0.03), pattern,
                                  moulding(0.792, 0.021), moulding(0.978, 0.021)])
    in_band = across > 0.771
    c.paint = np.where(in_band, np.where((inside < 0.0) & (band > 0.0), TEAL, RED),
                       c.paint).astype(np.int8)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            middle = 0.5 * (low + high) + 0.002
            c.layer(block(sx * middle, sy * middle, 0.07, 0.07, rounded=0.012), 0.03,
                    0.012, paint=RED)
            c.stud(sx * middle, sy * middle, 0.058, 0.056, OCHRE)


def carve_serpent(c: Carving) -> None:
    """A feathered serpent, winding up the panel to its open jaws."""
    body = Ribbon(curved([(-0.66, -0.3), (-0.67, -0.52), (-0.5, -0.63), (-0.2, -0.615),
                          (0.15, -0.6), (0.45, -0.58), (0.62, -0.42), (0.58, -0.2),
                          (0.36, -0.085), (0.05, -0.06), (-0.28, -0.04), (-0.53, 0.06),
                          (-0.61, 0.27), (-0.48, 0.46), (-0.22, 0.5), (0.0, 0.41),
                          (0.2, 0.33)], 7),
                  [0.012, 0.06, 0.085, 0.1, 0.11, 0.115, 0.115, 0.115, 0.115, 0.11])

    rng = seeded("serpent feathers")
    spacing = 0.074
    count = int((body.length - 0.45) / spacing)
    for k in range(count):
        centre, step, half = body.at(0.22 + spacing * k)
        for side in (-1.0, 1.0):
            normal = np.array((-step[1], step[0])) * side
            root = centre + normal * half * 0.7
            reach = (0.125 + 0.035 * (k % 2)) * rng.uniform(0.92, 1.08) + 0.4 * half
            middle = root + normal * reach * 0.62 - step * reach * 0.22
            tip = root + normal * reach * 0.85 - step * reach * 0.75
            if max(abs(tip[0]), abs(tip[1])) > 0.755:
                tip = np.clip(tip, -0.755, 0.755)
            c.feather([root, middle, tip], 0.036, 0.028 + 0.008 * (k % 2),
                      (TEAL, OCHRE)[k % 2])

    c.layer(body.shape(), 0.058, 0.03, 0.012, 0.014, TEAL)
    index, x, y = c.window(body.box, 0.0)
    along, side, edge = body.coordinates(x, y)
    half = np.interp(along, body.along, body.widths)
    ratio = side / np.maximum(half, 1e-3)
    size = 0.078
    p, q = along / size, ratio / 0.7
    lines = np.minimum(np.abs((p + q) % 1.0 - 0.5), np.abs((p - q) % 1.0 - 0.5))
    scales = smooth(lines, 0.15, 0.04)
    centres = smooth(np.abs(np.abs((p + q) % 1.0 - 0.5) + np.abs((p - q) % 1.0 - 0.5)
                            - 0.62), 0.07, 0.03)
    back = smooth(ratio, -0.42, -0.36) * smooth(edge, -0.006, -0.02)
    belly = smooth(ratio, -0.42, -0.5) * smooth(edge, -0.006, -0.016)
    plates = smooth(np.abs(along / 0.045 % 1.0 - 0.5), 0.4, 0.48)
    rail = smooth(np.abs(ratio + 0.42), 0.09, 0.03) * smooth(edge, -0.004, -0.01)
    c.height[index] += (-0.0085 * scales * back - 0.004 * centres * back
                        - 0.010 * plates * belly - 0.010 * rail)
    c.paint[index] = np.where((edge < 0.0) & (ratio < -0.42), OCHRE, c.paint[index])

    for k in range(4):
        c.layer(ellipse(-0.665 + 0.004 * k, -0.27 + 0.052 * k, 0.05 - 0.007 * k, 0.03),
                0.05 - 0.004 * k, 0.016, gap=0.006, paint=OCHRE)

    for k, (tip, bend) in enumerate((((-0.13, 0.735), (0.03, 0.66)),
                                     ((0.02, 0.75), (0.1, 0.66)),
                                     ((0.17, 0.755), (0.2, 0.68)),
                                     ((-0.2, 0.655), (-0.02, 0.6)))):
        c.feather([(0.26, 0.5), bend, tip], 0.045, 0.04 + 0.006 * (k % 2),
                  (TEAL, RED, OCHRE, TEAL)[k], eye=True)

    lower = flowing((0.14, 0.38), (0.17, 0.25), (0.28, 0.165), (0.45, 0.125), (0.62, 0.15),
                    (0.715, 0.225), (0.7, 0.262), (0.58, 0.248), (0.45, 0.24), (0.37, 0.3),
                    (0.25, 0.42))
    for k in range(4):
        carved = -1.9 + 0.42 * k
        c.feather([(0.24 + 0.05 * k, 0.17), (0.2 + 0.06 * k, 0.12),
                   (0.12 + 0.075 * k, 0.09 + 0.005 * carved)], 0.03, 0.036, OCHRE)
    c.layer(lower, 0.062, 0.022, 0.004, paint=TEAL)
    tongue = curved([(0.4, 0.31), (0.56, 0.31), (0.66, 0.29), (0.74, 0.32)], 6)
    c.layer(stroke(tongue, 0.026, 0.022, 0.018, 0.006), 0.05, 0.012, paint=RED)
    c.layer(stroke(curved([(0.64, 0.295), (0.7, 0.265), (0.75, 0.215)], 6), 0.016, 0.004),
            0.05, 0.01, gap=0.004, paint=RED)
    upper = flowing((0.1, 0.36), (0.12, 0.5), (0.21, 0.61), (0.34, 0.65), (0.46, 0.625),
                    (0.55, 0.555), (0.64, 0.53), (0.725, 0.49), (0.735, 0.415), (0.67, 0.375),
                    (0.55, 0.395), (0.46, 0.375), (0.38, 0.31), (0.26, 0.28), (0.15, 0.3))
    c.layer(upper, 0.075, 0.034, 0.008, 0.014, TEAL)
    c.swell(flowing((0.55, 0.46), (0.66, 0.47), (0.7, 0.44), (0.62, 0.415), (0.52, 0.425)),
            0.007, 0.02)
    carved_volute(c, 0.655, 0.58, 0.085, -1.9, 1.5, 0.084, (0.52, 0.5), RED)
    for x, length in ((0.64, 0.115), (0.45, 0.075), (0.53, 0.06), (0.585, 0.05)):
        c.layer(stroke([(x, 0.395), (x - 0.005, 0.395 - 0.6 * length),
                        (x - 0.022, 0.395 - length)], 0.022, 0.017, 0.003), 0.078,
                0.012, gap=0.006, paint=WHITE_LIME)
    for x in (0.47, 0.55):
        c.layer(stroke([(x, 0.245), (x - 0.006, 0.3)], 0.017, 0.003), 0.07, 0.01,
                gap=0.004, paint=WHITE_LIME)
    c.groove(curved([(0.67, 0.42), (0.52, 0.44), (0.4, 0.39), (0.3, 0.335)], 6), 0.008,
             0.013)
    c.swell(ellipse(0.35, 0.5, 0.088, 0.072), -0.024, 0.02, RED)
    c.layer(disc(0.35, 0.495, 0.05), 0.085, 0.022, gap=0.0, paint=WHITE_LIME)
    c.swell(disc(0.36, 0.495, 0.02), -0.018, 0.008, RED)
    c.layer(stroke(curved([(0.5, 0.52), (0.42, 0.585), (0.32, 0.59), (0.24, 0.53),
                           (0.23, 0.44)], 6), 0.018, 0.028, 0.03, 0.022, 0.01),
            0.095, 0.018, gap=0.004, paint=OCHRE)
    c.stud(0.19, 0.4, 0.045, 0.092, OCHRE)

    carved_volute(c, 0.33, -0.335, 0.085, 0.6, -1.5, 0.032, (0.1, -0.32), OCHRE)
    carved_volute(c, -0.3, -0.325, 0.085, 2.6, 1.5, 0.032, (-0.05, -0.33), OCHRE)
    carved_volute(c, -0.26, 0.225, 0.075, 2.6, 1.5, 0.032, (0.0, 0.2), OCHRE)
    c.stud(0.62, 0.02, 0.055, 0.036, OCHRE)
    c.stud(0.44, 0.075, 0.03, 0.03, OCHRE)
    c.stud(-0.66, 0.66, 0.05, 0.036, OCHRE)


def carve_sun(c: Carving) -> None:
    """The sun with the guardian's face, in rings and rays."""
    def polar(radius, angle):
        return radius * math.cos(angle), radius * math.sin(angle)

    for k in range(8):
        angle = TAU * (k + 0.5) / 8
        for turn, extent, top, paint in ((-0.13, 0.755, 0.026, TEAL),
                                         (0.13, 0.755, 0.026, TEAL),
                                         (0.0, 0.8, 0.036, OCHRE)):
            c.feather([polar(0.48, angle + 0.6 * turn), polar(0.68, angle + 0.95 * turn),
                       polar(extent, angle + 1.25 * turn)], 0.052, top, paint,
                      eye=turn == 0.0)
    for k in range(8):
        angle = TAU * k / 8
        width = 0.185
        reach = 0.755 if k % 2 == 0 else 1.0
        if k % 2:
            for turn in (-1.0, 1.0):
                carved_volute(c, *polar(0.86, angle + 0.185 * turn), 0.088,
                              angle + math.pi - 0.5 * turn, -1.6 * turn, 0.034)
        ray = polygon(polar(0.46, angle - width * 1.2), polar(0.46, angle + width * 1.2),
                      polar(reach, angle), rounded=0.004)
        c.layer(ray, 0.05, 0.02, 0.004, 0.016, RED)
        inner = polygon(polar(0.48, angle - 0.1), polar(0.48, angle + 0.1),
                        polar(reach - 0.13, angle))
        c.swell(inner, -0.02, 0.012, TEAL)
        c.layer(disc(*polar(0.545, angle), 0.024), 0.046, 0.012, gap=0.0, paint=OCHRE)

    c.layer(disc(0.0, 0.0, 0.5), 0.056, 0.02, paint=OCHRE)
    c.swell(disc(0.0, 0.0, 0.468), -0.022, 0.01, RED)
    for k in range(32):
        angle = TAU * (k + 0.5) / 32
        if k % 4 in (1, 2):
            c.layer(disc(*polar(0.425, angle), 0.027), 0.056, 0.016, gap=0.0, paint=TEAL)
    for k in range(8):
        angle = TAU * k / 8
        c.layer(block(*polar(0.425, angle), 0.03, 0.05, angle, 0.008), 0.058, 0.012,
                gap=0.0, paint=OCHRE)
        c.groove([polar(0.4, angle - 0.05), polar(0.45, angle - 0.05)], 0.006, 0.012)
        c.groove([polar(0.4, angle + 0.05), polar(0.45, angle + 0.05)], 0.006, 0.012)
    c.ring(0.0, 0.0, 0.372, 0.016, 0.064, OCHRE)
    c.swell(disc(0.0, 0.0, 0.354), -0.012, 0.01, TEAL)

    for side in (-1.0, 1.0):
        c.stud(side * 0.302, -0.02, 0.05, 0.07, OCHRE)
        c.layer(stroke([(side * 0.3, -0.08), (side * 0.285, -0.16)], 0.022, 0.012), 0.06,
                0.012, gap=0.006, paint=TEAL)
    c.layer(polygon((-0.235, 0.15), (0.235, 0.15), (0.205, 0.265), (0.0, 0.32),
                    (-0.205, 0.265), rounded=0.01), 0.074, 0.02, paint=TEAL)
    for x in (-0.15, -0.075, 0.075, 0.15):
        c.layer(block(x, 0.215, 0.024, 0.03, rounded=0.008), 0.084, 0.01, gap=0.005,
                paint=OCHRE)
    c.stud(0.0, 0.235, 0.05, 0.094, OCHRE)
    carved_face(c, 0.0, -0.045, 0.255, 0.066)


def carve_jaguar(c: Carving) -> None:
    """A jaguar pacing under a sun, its face turned to the viewer."""
    for k in range(11):
        angle = math.radians(180.0 * k / 10)
        root = (0.3 + 0.17 * math.cos(angle), 0.44 + 0.17 * math.sin(angle))
        tip = (0.3 + 0.31 * math.cos(angle), 0.44 + 0.31 * math.sin(angle))
        if tip[1] < 0.75:
            c.layer(stroke([root, tip], 0.034, 0.004), 0.03, 0.014, paint=OCHRE)
    c.layer(disc(0.3, 0.44, 0.185), 0.04, 0.02, 0.004, paint=OCHRE)
    c.swell(disc(0.3, 0.44, 0.135).outline(0.014), -0.014, 0.012)
    c.stud(0.3, 0.44, 0.075, 0.05, TEAL)

    for k in range(7):
        x = -0.77 + 0.22 * k
        c.layer(polygon((x, -0.77), (x + 0.22, -0.77), (x + 0.22, -0.735),
                        (x + 0.17, -0.735), (x + 0.17, -0.69), (x + 0.115, -0.69),
                        (x + 0.115, -0.645), (x + 0.06, -0.645), (x + 0.06, -0.69),
                        (x + 0.005, -0.69), (x + 0.005, -0.735), (x, -0.735)), 0.034,
                0.01, gap=0.0, paint=TEAL)

    def leg(points, widths, top, paw):
        c.layer(stroke(curved(points, 6), *widths), top, 0.03, 0.006, 0.014, OCHRE)
        x, y = points[-1]
        c.layer(ellipse(x - 0.035, y - 0.012, 0.095, 0.05), top + 0.006, 0.026, 0.004,
                0.006, OCHRE)
        for k in range(3):
            claw = x - 0.1 + 0.045 * k
            c.groove([(claw + 0.018, y + 0.018), (claw + 0.012, y - 0.035)], 0.005, 0.01)
            c.layer(stroke([(claw - 0.008, y - 0.03), (claw - 0.018, y - 0.066)], 0.013,
                           0.003), top + 0.01, 0.008, gap=0.004, paint=WHITE_LIME)

    leg([(-0.02, -0.12), (-0.12, -0.32), (-0.05, -0.56)], (0.12, 0.075, 0.055), 0.034, 0)
    leg([(0.4, -0.1), (0.3, -0.3), (0.39, -0.42), (0.3, -0.56)],
        (0.14, 0.085, 0.055, 0.05), 0.034, 0)

    tail = Ribbon(curved([(0.55, -0.02), (0.69, -0.1), (0.71, 0.1), (0.62, 0.22),
                          (0.6, 0.36), (0.69, 0.43), (0.735, 0.34)], 7),
                  [0.05, 0.042, 0.04, 0.038, 0.036, 0.034])
    c.layer(tail.shape(), 0.045, 0.02, 0.006, paint=OCHRE)
    for k in range(9):
        centre, step, half = tail.at(0.12 + 0.075 * k)
        across = np.array((-step[1], step[0])) * half * 0.9
        c.groove([centre - across, centre + across], 0.007, 0.011)

    body = ellipse(0.4, -0.05, 0.24, 0.195).melted(ellipse(0.1, -0.03, 0.4, 0.165), 0.12)
    body = body.melted(ellipse(-0.24, 0.0, 0.24, 0.205), 0.12)
    c.layer(body, 0.056, 0.05, 0.014, 0.016, OCHRE)
    leg([(-0.3, -0.08), (-0.42, -0.26), (-0.4, -0.42), (-0.47, -0.56)],
        (0.14, 0.09, 0.065, 0.055), 0.064, 1)
    leg([(0.45, -0.1), (0.56, -0.3), (0.63, -0.42), (0.57, -0.56)],
        (0.17, 0.1, 0.06, 0.055), 0.064, 1)

    spots = [(0.06, 0.06, 0.05), (0.2, 0.05, 0.052), (0.34, 0.07, 0.05),
             (0.48, 0.04, 0.05), (0.02, -0.07, 0.046), (0.15, -0.08, 0.05),
             (0.29, -0.06, 0.05), (0.43, -0.09, 0.052), (0.56, -0.07, 0.042),
             (0.51, -0.21, 0.038), (-0.08, -0.13, 0.034), (0.21, -0.165, 0.03),
             (0.57, -0.31, 0.028), (-0.35, -0.24, 0.034), (-0.42, -0.36, 0.026),
             (-0.27, -0.17, 0.034), (0.6, -0.41, 0.022), (0.1, 0.125, 0.026),
             (0.27, 0.125, 0.026), (0.42, 0.125, 0.026)]
    for k, (x, y, r) in enumerate(spots):
        petals = 5 if r > 0.045 else 3
        for spoke in range(petals):
            angle = TAU * spoke / petals + 0.7 * k
            petal = ellipse(x + 0.82 * r * math.cos(angle), y + 0.76 * r * math.sin(angle),
                            0.27 * r, 0.36 * r, angle)
            c.swell(petal, -0.016, 0.16 * r, RED)
        c.swell(disc(x, y, 0.3 * r), 0.005, 0.25 * r)

    hx, hy, s = -0.38, 0.2, 0.29
    for k in range(9):
        angle = math.radians(200.0 - 27.5 * k)
        reach = 0.47 + 0.05 * (k % 2)
        tip = (hx + reach * math.cos(angle), hy + 0.02 + reach * math.sin(angle))
        tip = (max(tip[0], -0.755), min(tip[1], 0.755))
        c.feather([(hx + 0.2 * math.cos(angle), hy + 0.2 * math.sin(angle)),
                   (hx + 0.36 * math.cos(angle + 0.04), hy + 0.36 * math.sin(angle + 0.04)),
                   tip], 0.058, 0.04 + 0.01 * (k % 2), (TEAL, RED)[k % 2], eye=True)
    for side in (-1.0, 1.0):
        c.layer(ellipse(hx + side * 0.75 * s, hy + 0.72 * s, 0.3 * s, 0.32 * s), 0.076,
                0.025, paint=OCHRE)
        c.swell(ellipse(hx + side * 0.75 * s, hy + 0.74 * s, 0.17 * s, 0.19 * s), -0.025,
                0.016, RED)
    skull = ellipse(hx, hy + 0.12 * s, 1.0 * s, 0.86 * s).melted(
        ellipse(hx, hy - 0.45 * s, 0.68 * s, 0.55 * s), 0.12)
    c.layer(skull, 0.08, 0.05, 0.008, 0.018, OCHRE)
    for side in (-1.0, 1.0):
        eye = (hx + side * 0.44 * s, hy + 0.24 * s)
        tilt = side * 0.38
        c.swell(ellipse(*eye, 0.31 * s, 0.21 * s, tilt), -0.024, 0.02, RED)
        c.layer(ellipse(*eye, 0.2 * s, 0.135 * s, tilt), 0.09, 0.02, gap=0.0,
                paint=WHITE_LIME)
        c.swell(ellipse(*eye, 0.05 * s, 0.11 * s), -0.016, 0.01, TEAL)
        c.layer(stroke(curved([(hx + side * 0.12 * s, hy + 0.2 * s),
                               (hx + side * 0.3 * s, hy + 0.52 * s),
                               (hx + side * 0.62 * s, hy + 0.56 * s),
                               (hx + side * 0.86 * s, hy + 0.36 * s)], 6),
                       0.022, 0.03, 0.028, 0.01), 0.1, 0.018, gap=0.004, paint=OCHRE)
        for x, y in ((0.2, 0.76), (0.78, 0.02), (0.84, -0.2), (0.5, 0.82)):
            c.swell(disc(hx + side * x * s, hy + y * s, 0.018), -0.013, 0.01, RED)
    muzzle = ellipse(hx - 0.26 * s, hy - 0.27 * s, 0.34 * s, 0.25 * s).melted(
        ellipse(hx + 0.26 * s, hy - 0.27 * s, 0.34 * s, 0.25 * s), 0.04)
    c.layer(ellipse(hx, hy - 0.6 * s, 0.47 * s, 0.34 * s), 0.092, 0.02, gap=0.006,
            paint=OCHRE)
    c.swell(ellipse(hx, hy - 0.57 * s, 0.37 * s, 0.25 * s), -0.052, 0.018, RED)
    c.layer(stroke([(hx, hy - 0.5 * s), (hx, hy - 0.78 * s)], 0.13 * s, 0.16 * s), 0.076,
            0.025, gap=0.0, paint=RED)
    c.groove([(hx, hy - 0.55 * s), (hx, hy - 0.86 * s)], 0.007, 0.01)
    for side in (-1.0, 1.0):
        c.layer(stroke([(hx + side * 0.27 * s, hy - 0.4 * s),
                        (hx + side * 0.25 * s, hy - 0.76 * s)], 0.026, 0.003), 0.1, 0.014,
                gap=0.004, paint=WHITE_LIME)
        c.layer(stroke([(hx + side * 0.18 * s, hy - 0.82 * s),
                        (hx + side * 0.18 * s, hy - 0.62 * s)], 0.02, 0.003), 0.094,
                0.012, gap=0.004, paint=WHITE_LIME)
    c.layer(muzzle, 0.102, 0.035, 0.005, 0.005, OCHRE)
    for side in (-1.0, 1.0):
        for k in range(3):
            c.swell(disc(hx + side * (0.2 + 0.12 * k) * s, hy - (0.24 + 0.05 * (k % 2)) * s,
                         0.008), -0.012, 0.006)
    c.layer(polygon((hx - 0.2 * s, hy + 0.02 * s), (hx + 0.2 * s, hy + 0.02 * s),
                    (hx + 0.1 * s, hy - 0.14 * s), (hx, hy - 0.2 * s),
                    (hx - 0.1 * s, hy - 0.14 * s), rounded=0.01), 0.113, 0.018,
            gap=0.004, paint=RED)
    c.layer(stroke([(hx, hy + 0.55 * s), (hx, hy + 0.05 * s)], 0.025, 0.04), 0.1, 0.022,
            gap=0.0, paint=OCHRE)
    c.stud(hx, hy + 0.66 * s, 0.05, 0.104, TEAL)

    carved_volute(c, -0.675, -0.2, 0.07, 0.3, 1.5, 0.036, (-0.56, -0.06), RED)
    for x, size in ((-0.655, 1.0), (0.145, 1.1), (0.7, 0.55)):
        for lean in (-1.0, 1.0):
            c.feather([(x, -0.6), (x + 0.04 * lean * size, -0.6 + 0.14 * size),
                       (x + 0.105 * lean * size, -0.6 + 0.13 * size)], 0.034 * size, 0.032,
                      TEAL)
        c.feather([(x, -0.62), (x, -0.6 + 0.14 * size), (x, -0.6 + 0.29 * size)],
                  0.04 * size, 0.04, TEAL)
        c.stud(x, -0.6 + 0.3 * size, 0.038 * size, 0.046, OCHRE)


def carve_rain_giver(c: Carving) -> None:
    """A standing figure pouring water from two bowls over fish and maize."""
    for row, (y, top) in enumerate(((-0.52, 0.02), (-0.61, 0.028), (-0.7, 0.036))):
        for k in range(-5, 6):
            x = 0.17 * (k + 0.5 * (row % 2))
            if abs(x) > 0.86:
                continue
            crest = curved([(x - 0.1, y - 0.08), (x - 0.06, y), (x, y + 0.045),
                            (x + 0.05, y + 0.02), (x + 0.045, y - 0.02),
                            (x + 0.015, y - 0.012)], 5)
            c.layer(stroke(crest, 0.022, 0.021, 0.017, 0.012), top, 0.012,
                    gap=0.008, paint=TEAL)
    for side in (-1.0, 1.0):
        x, y = side * 0.34, -0.63
        c.layer(ellipse(x, y, 0.13, 0.058), 0.054, 0.024, 0.004, paint=OCHRE)
        c.layer(polygon((x + side * 0.1, y), (x + side * 0.21, y + 0.06),
                        (x + side * 0.18, y), (x + side * 0.21, y - 0.06), rounded=0.006),
                0.05, 0.014, gap=0.006, paint=OCHRE)
        c.layer(disc(x - side * 0.075, y + 0.012, 0.015), 0.066, 0.008, gap=0.005,
                paint=WHITE_LIME)
        for k in range(3):
            c.groove(curved([(x + side * (0.04 * k - 0.03), y + 0.045),
                             (x + side * (0.04 * k - 0.01), y),
                             (x + side * (0.04 * k - 0.03), y - 0.045)], 5), 0.004, 0.008)

        stem = curved([(side * 0.65, -0.5), (side * 0.63, -0.1), (side * 0.655, 0.3),
                       (side * 0.64, 0.6)], 7)
        c.layer(stroke(stem, 0.02, 0.018, 0.014), 0.034, 0.014, paint=TEAL)
        for base, tip, lift in ((-0.34, (0.42, -0.3), 0.1), (-0.22, (0.755, -0.12), 0.08),
                                (0.38, (0.47, 0.42), 0.09), (0.44, (0.755, 0.52), 0.07)):
            root = (side * 0.64, base)
            middle = (side * (0.64 + tip[0]) / 2, max(base, tip[1]) + lift)
            c.feather([root, middle, (side * tip[0], tip[1])], 0.032, 0.036, TEAL)
        for y0, lean in ((0.06, 0.05), (0.64, 0.0)):
            ear = ellipse(side * (0.67 + lean * 0.3), y0, 0.048, 0.105, -side * lean * 3.0)
            c.layer(ear, 0.056, 0.022, 0.004, paint=OCHRE)
            for row in range(-3, 4):
                for column in (-1, 0, 1):
                    kernel = disc(side * (0.67 + lean * 0.3) + 0.026 * column,
                                  y0 + 0.027 * row, 0.0125)
                    if abs(row) < 3 or column == 0:
                        c.swell(kernel, 0.011, 0.01)

        for k, offset in enumerate((-0.05, 0.0, 0.05)):
            line = [(side * (0.47 + offset + 0.018 * math.sin(9.0 * t * TAU / 4 + k)),
                     0.05 - 0.56 * t) for t in np.linspace(0.0, 1.0, 24)]
            c.layer(stroke(line, 0.021), 0.044 - 0.004 * abs(k - 1), 0.012, gap=0.007,
                    paint=TEAL)
        carved_volute(c, side * 0.33, -0.43, 0.06, math.pi / 2 - side * 1.0, side * 1.4,
                      0.044, (side * 0.45, -0.42))

    for k in range(-6, 7):
        angle = math.pi / 2 - 0.235 * k
        reach = 0.45 - 0.006 * abs(k) + 0.03 * (k % 2)
        tip = (reach * math.cos(angle), 0.33 + reach * math.sin(angle))
        tip = (tip[0], min(tip[1], 0.755))
        c.feather([(0.14 * math.cos(angle), 0.33 + 0.14 * math.sin(angle)),
                   (0.3 * math.cos(angle), 0.33 + 0.3 * math.sin(angle)), tip],
                  0.047, 0.04 + 0.008 * (k % 2), (TEAL, RED)[k % 2], eye=True)

    for side in (-1.0, 1.0):
        c.layer(stroke([(side * 0.085, -0.2), (side * 0.1, -0.44)], 0.068, 0.05), 0.06,
                0.028, 0.005, paint=OCHRE)
        c.layer(block(side * 0.1, -0.37, 0.06, 0.022, rounded=0.008), 0.074, 0.01,
                gap=0.005, paint=TEAL)
        c.layer(ellipse(side * 0.13, -0.475, 0.095, 0.042), 0.066, 0.022, gap=0.006,
                paint=OCHRE)
        c.groove([(side * 0.16, -0.46), (side * 0.165, -0.5)], 0.005, 0.009)
        c.groove([(side * 0.19, -0.46), (side * 0.195, -0.495)], 0.005, 0.009)
    c.layer(polygon((-0.13, 0.13), (0.13, 0.13), (0.1, -0.12), (-0.1, -0.12),
                    rounded=0.045), 0.058, 0.035, 0.006, paint=OCHRE)
    c.layer(polygon((-0.13, -0.1), (0.13, -0.1), (0.19, -0.3), (-0.19, -0.3),
                    rounded=0.012), 0.068, 0.018, 0.004, paint=RED)
    for k in range(-3, 4):
        c.groove([(0.034 * k, -0.15), (0.052 * k, -0.27)], 0.006, 0.011)
        c.layer(disc(0.052 * k, -0.312, 0.019), 0.066, 0.01, gap=0.004, paint=OCHRE)
    c.layer(block(0.0, -0.105, 0.145, 0.03, rounded=0.01), 0.08, 0.012, gap=0.006,
            paint=TEAL)
    c.stud(0.0, -0.105, 0.045, 0.09, OCHRE)

    for side in (-1.0, 1.0):
        arm = curved([(side * 0.13, 0.12), (side * 0.27, 0.02), (side * 0.36, 0.05),
                      (side * 0.43, 0.13)], 6)
        c.layer(stroke(arm, 0.056, 0.046, 0.04, 0.036), 0.066, 0.026, 0.004, paint=OCHRE)
        c.layer(stroke([(side * 0.325, 0.075), (side * 0.375, 0.02)], 0.018), 0.08, 0.01,
                gap=0.005, paint=TEAL)
        bowl = polygon((side * 0.33, 0.24), (side * 0.61, 0.17), (side * 0.56, 0.06),
                       (side * 0.4, 0.08), rounded=0.02)
        c.layer(bowl, 0.078, 0.026, 0.004, paint=RED)
        c.groove([(side * 0.345, 0.205), (side * 0.595, 0.145)], 0.007, 0.012)
        for k in range(4):
            x = 0.4 + 0.05 * k
            c.swell(disc(side * x, 0.148 - 0.25 * (x - 0.4), 0.013), -0.012, 0.008, TEAL)

    for k in range(9):
        angle = math.pi * (1.0 + (k + 0.5) / 9)
        c.layer(disc(0.15 * math.cos(angle), 0.15 + 0.125 * math.sin(angle), 0.023), 0.078,
                0.014, gap=0.004, paint=(TEAL, OCHRE)[k % 2])
    c.stud(0.0, 0.0, 0.048, 0.086, TEAL)
    for side in (-1.0, 1.0):
        c.stud(side * 0.205, 0.26, 0.047, 0.076, OCHRE)
        c.layer(stroke([(side * 0.205, 0.2), (side * 0.2, 0.13)], 0.02, 0.01), 0.07, 0.01,
                gap=0.005, paint=TEAL)
    c.layer(polygon((-0.19, 0.36), (0.19, 0.36), (0.215, 0.44), (0.0, 0.485),
                    (-0.215, 0.44), rounded=0.012), 0.08, 0.018, paint=TEAL)
    for x in (-0.13, -0.075, 0.075, 0.13):
        c.layer(block(x, 0.405, 0.02, 0.026, rounded=0.006), 0.09, 0.009, gap=0.004,
                paint=OCHRE)
    c.stud(0.0, 0.415, 0.043, 0.1, OCHRE)
    carved_face(c, 0.0, 0.245, 0.18, 0.074)


RELIEFS = [(carve_serpent, "fret"), (carve_sun, "rays"), (carve_jaguar, "zigzag"),
           (carve_rain_giver, "waves")]

# Each relief has a square of a 2 x 2 atlas, a little wider than its panel.
RELIEF_SPAN = 2.08


def carved_relief(variant: int, x, y) -> Carving:
    carve, border = RELIEFS[variant]
    c = Carving(x, y)
    carve(c)
    carve_border(c, border)
    c.height *= smooth(np.maximum(np.abs(x), np.abs(y)), 1.004, 0.99)
    return c


def relief_uv(variant: int, x: float, y: float) -> tuple:
    """Where the panel's (x, y), metres from its middle, is in the atlas."""
    return (0.5 * (variant % 2 + 0.5 + x / RELIEF_SPAN),
            0.5 * (variant // 2 + 0.5 + y / RELIEF_SPAN))


PIGMENTS = [(0.0, 0.0, 0.0), (0.30, 0.052, 0.026), (0.03, 0.20, 0.185),
            (0.42, 0.235, 0.065), (0.66, 0.62, 0.53)]


def weathered_relief(variant: int, size: int) -> Surface:
    """One relief as it stands today: edges worn round and pale, chips gone,
    paint left where the rain does not reach, moss in the hollows."""
    t = Tile(f"ReliefPanel{variant}", size, (RELIEF_SPAN, RELIEF_SPAN))
    c = carved_relief(variant, (t.u - 0.5) * RELIEF_SPAN, (t.v - 0.5) * RELIEF_SPAN)
    broad = t.noise(4, "broad", 5)
    rough = t.noise(24, "rough", 5, 0.62)
    grain = t.noise(110, "grain", 2, 0.7)

    softened = t.blur(c.height, 0.0045)
    height = blend(c.height, softened, smooth(broad + 0.3 * rough, -1.4, 0.9))
    edges = height - t.blur(height, 0.014)
    chipped = smooth(edges / 0.012 + 0.8 * t.noise(13, "chips", 6, 0.6), 2.3, 2.7)
    height = height - 0.007 * chipped
    crowd = t.noise(4, "pit crowd", 4)
    holes = (pits(t, 34, "holes", 0.07, 0.34, 0.004, crowd)
             + pits(t, 90, "pores", 0.22, 0.36, 0.0016, crowd))
    hairlines = cracks(t, 4, "hairlines", 0.0022, -0.35)
    height = height + 0.0008 * rough + 0.0002 * grain + holes - 0.005 * hairlines

    colour = limestone_colour(t, "stone") * (0.98, 0.94, 0.86)
    colour = colour * (1.0 + 0.05 * rough + 0.03 * grain)[..., None]
    sunk = np.clip((t.blur(c.height, 0.04) - c.height) / 0.02, -1.0, 1.0)
    kept = smooth(0.9 * t.noise(5, "paint", 7, 0.62) + 0.55 * sunk
                  - 1.4 * np.maximum(edges, 0.0) / 0.006 + 0.25 * rough, -0.15, 1.1)
    pigment = np.array(PIGMENTS, np.float32)[c.paint]
    colour = blend(colour, pigment * (1.0 + 0.12 * rough)[..., None], 0.62 * kept)

    proud = smooth(edges, 0.0008, 0.007)
    colour = blend(colour, np.minimum(colour * 1.22 + 0.05, 0.72), 0.65 * proud)
    colour = blend(colour, (0.60, 0.55, 0.45), 0.7 * chipped)
    shut = np.clip((t.blur(height, 0.014) - height) / 0.011, 0.0, 1.0)
    fine = np.clip((t.blur(height, 0.004) - height) / 0.003, 0.0, 1.0)
    colour = blend(colour, colour * (0.24, 0.205, 0.16), np.maximum(0.85 * shut, 0.7 * fine))
    colour = add_streaks(t, colour, "streaks", 0.55)
    colour = blend(colour, colour * 0.25, 0.85 * hairlines)
    colour, height = add_lichen(t, colour, height, "lichen", 0.09)
    roughness = 0.8 + 0.03 * rough + 0.1 * shut - 0.08 * proud
    return Surface(*add_moss(t, colour, roughness, height, "moss", -0.62, 0.004))


def relief_panels(t: Tile) -> Surface:
    """The four reliefs, in the squares relief_uv names."""
    half = t.size // 2
    colour = np.zeros((t.size, t.size, 3), np.float32)
    roughness, height = np.zeros_like(t.u), np.zeros_like(t.u)
    for variant in range(4):
        row, column = half * (variant // 2), half * (variant % 2)
        index = slice(row, row + half), slice(column, column + half)
        panel = weathered_relief(variant, half)
        colour[index], roughness[index] = panel.colour, panel.roughness
        height[index] = panel.height
    return Surface(colour, roughness, height)


# --- Mosaic -------------------------------------------------------------------

TURQUOISE, AQUA, LAPIS = (0.018, 0.33, 0.33), (0.17, 0.62, 0.56), (0.010, 0.040, 0.23)
MIDNIGHT, CREAM = (0.005, 0.014, 0.065), (0.76, 0.68, 0.50)
TERRACOTTA, GOLD = (0.52, 0.105, 0.03), (0.95, 0.60, 0.17)
SMALTI = np.array([MIDNIGHT, LAPIS, TURQUOISE, AQUA, CREAM, TERRACOTTA, GOLD], np.float32)
M_MIDNIGHT, M_LAPIS, M_TURQUOISE, M_AQUA, M_CREAM, M_TERRACOTTA, M_GOLD = range(7)

MEDALLION = 3.84
TESSERA = 0.039
MOSAIC_MARGIN = 0.1
MOSAIC_METRES = (2.0 * (POOL_HALF_WIDTH + MOSAIC_MARGIN),
                 0.5 * POOL_LENGTH + 2.0 * MOSAIC_MARGIN)


def mosaic_uv(x: float, y: float) -> tuple:
    """Where a point of the pool's floor, metres from its centre with y >= 0,
    is in the mosaic's texture. The other half of the floor is the same half
    turned about the centre."""
    return 0.5 + x / MOSAIC_METRES[0], (y + MOSAIC_MARGIN) / MOSAIC_METRES[1]


def mosaic_serpents(x, y, colour, turned: bool):
    """One of the two feathered serpents that chase each other round the
    middle of the medallion."""
    if turned:
        x, y = -x, -y
    points = []
    for k in range(41):
        t = k / 40
        angle = math.radians(-9.0 + 142.0 * t)
        radius = 1.72 + 0.15 * math.sin(TAU * 1.75 * t + 0.4)
        points.append((radius * math.cos(angle), radius * math.sin(angle)))
    body = Ribbon(points, [0.03, 0.12, 0.18, 0.21, 0.22, 0.22, 0.21])
    along, side, edge = body.coordinates(x, y)

    comb = np.abs(along / 0.26 % 1.0 - 0.5) * 2.0
    fringe = (edge < 0.05 + 0.17 * comb) & (along > 0.35)
    colour = np.where(fringe, np.where(comb > 0.42, M_TERRACOTTA, M_GOLD), colour)
    colour = np.where(edge < 0.045, M_MIDNIGHT, colour)
    colour = np.where(edge < 0.0, M_AQUA, colour)
    half = np.interp(along, body.along, body.widths)
    ratio = side / half
    diamond = np.abs(along / 0.4 % 1.0 - 0.5) * 2.0 + np.abs(ratio) * 0.75
    inside = edge < -0.035
    colour = np.where(inside & (diamond < 0.95), M_TURQUOISE, colour)
    colour = np.where(inside & (diamond < 0.72), M_MIDNIGHT, colour)
    colour = np.where(inside & (diamond < 0.46), M_CREAM, colour)

    end, step, _ = body.at(body.length)
    across = np.array((-step[1], step[0]))
    p = ((x - end[0]) * step[0] + (y - end[1]) * step[1]) / 1.3
    q = ((x - end[0]) * across[0] + (y - end[1]) * across[1]) / 1.3
    for k in range(5):
        crest = stroke(curved([(0.0, -0.1), (-0.12 - 0.05 * k, -0.34 + 0.05 * k),
                               (-0.42 - 0.03 * k, -0.52 + 0.1 * k)], 5), 0.05, 0.06, 0.01)
        colour = np.where(crest.distance(p, q) < 0.0,
                          (M_TERRACOTTA, M_GOLD, M_TURQUOISE, M_GOLD, M_TERRACOTTA)[k],
                          colour)
    skull = polygon((-0.12, -0.2), (0.12, -0.27), (0.46, -0.16), (0.56, -0.02),
                    (0.3, -0.0), (0.16, 0.05), (0.4, 0.1), (0.46, 0.17), (0.2, 0.24),
                    (-0.1, 0.18), rounded=0.03).distance(p, q)
    mouth = polygon((0.18, 0.04), (0.6, 0.0), (0.6, 0.1)).distance(p, q)
    colour = np.where(skull < 0.045, M_MIDNIGHT, colour)
    colour = np.where(skull < 0.0, M_AQUA, colour)
    jaw = (skull < 0.0) & (q > 0.04) & (p > -0.02)
    colour = np.where(jaw | ((skull < 0.0) & (p > 0.34)), M_CREAM, colour)
    colour = np.where((skull < 0.045) & (mouth < 0.0), M_TERRACOTTA, colour)
    colour = np.where(np.hypot(p - 0.1, q + 0.1) < 0.1, M_CREAM, colour)
    colour = np.where(np.hypot(p - 0.1, q + 0.1) < 0.052, M_MIDNIGHT, colour)
    tongue = stroke(curved([(0.34, 0.045), (0.56, 0.05), (0.72, -0.01)], 5), 0.026)
    return np.where(tongue.distance(p, q) < 0.0, M_TERRACOTTA, colour)


def mosaic_design(x, y):
    """The colour, by number, of the tessera centred at each (x, y)."""
    r, angle = np.hypot(x, y), np.arctan2(y, x)

    def sector(count, shift=0.0):
        """-1 to 1 across each of count sectors."""
        return ((angle / TAU + shift) * count % 1.0) * 2.0 - 1.0

    def within(low, high):
        return (r >= low) & (r < high)

    sun = np.abs(sector(16))
    colour = np.where(r < 0.86, M_MIDNIGHT, M_LAPIS)
    colour = np.where((r < 0.44 + 0.38 * (1.0 - sun)) & (r < 0.84), M_GOLD, colour)
    colour = np.where((r < 0.40 + 0.2 * np.abs(sector(16, 1 / 32))), M_TERRACOTTA, colour)
    colour = np.where(r < 0.42, M_CREAM, colour)
    colour = np.where(r < 0.36, M_TURQUOISE, colour)
    colour = np.where(r < 0.24, M_GOLD, colour)
    colour = np.where(r < 0.10, M_TERRACOTTA, colour)
    colour = np.where(within(0.86, 0.96), M_CREAM, colour)
    colour = np.where(within(0.96, 1.06), M_TERRACOTTA, colour)
    colour = np.where(within(1.06, 2.36), M_LAPIS, colour)
    for turned in (False, True):
        serpent = mosaic_serpents(x, y, colour, turned)
        colour = np.where(within(1.06, 2.36), serpent, colour)

    colour = np.where(within(2.32, 2.36), M_CREAM, colour)
    colour = np.where(within(2.36, 2.44), M_GOLD, colour)
    petals = np.abs(sector(24))
    height = (r - 2.44) / 0.72
    colour = np.where(within(2.44, 3.2), M_MIDNIGHT, colour)
    behind = np.abs(sector(24, 1 / 48))
    colour = np.where(within(2.44, 3.2) & (behind < 0.9 * (1.0 - height)), M_TERRACOTTA,
                      colour)
    leaf = np.clip(1.0 - height, 0.0, 1.0) ** 0.62
    colour = np.where(within(2.44, 3.2) & (petals < 0.92 * leaf), M_CREAM, colour)
    colour = np.where(within(2.44, 3.12) & (petals < 0.66 * leaf - 0.05), M_AQUA, colour)
    colour = np.where(within(2.44, 3.0) & (petals < 0.40 * leaf - 0.08), M_TURQUOISE,
                      colour)
    colour = np.where(within(3.2, 3.28), M_GOLD, colour)
    colour = np.where(within(3.28, 3.7), M_TURQUOISE, colour)
    fret = border_cell("steps", sector(32), (r - 3.49) / 0.2)
    colour = np.where(within(3.29, 3.69) & (fret < 0.0), M_CREAM, colour)
    colour = np.where(within(3.7, 3.76), M_TERRACOTTA, colour)
    colour = np.where(within(3.76, MEDALLION), M_CREAM, colour)

    # Rows of overlapping scales, each with a pale rim.
    field = np.full_like(colour, M_LAPIS)
    size = 0.46
    row = np.floor(np.abs(y) / (0.5 * size))
    for step in (1, 0):
        k = row + step
        centre = np.round(x / size - 0.5 * (k % 2)) + 0.5 * (k % 2)
        d = np.hypot(x - centre * size, np.abs(y) - (k - 0.5) * 0.5 * size) / (0.5 * size)
        scale = np.where(d > 0.8, M_AQUA, np.where(d < 0.34, M_TURQUOISE, M_LAPIS))
        field = np.where(d < 1.0, scale, field)
    side = np.where(x < 0.0, -1.0, 1.0)
    p, q = 2.05 - np.abs(x), np.abs(y) - 5.0
    q = q - 0.1 * np.sin(2.2 * p)
    fish = ellipse(0.0, 0.0, 0.86, 0.36).distance(p, q)
    tail = polygon((-0.68, 0.0), (-1.28, 0.42), (-1.12, 0.0), (-1.28, -0.42),
                   rounded=0.02).distance(p, q)
    fins = np.minimum(polygon((0.3, 0.3), (-0.2, 0.58), (-0.4, 0.2)).distance(p, q),
                      polygon((0.2, -0.3), (-0.2, -0.54), (-0.3, -0.2)).distance(p, q))
    whole = np.minimum(np.minimum(fish, tail), fins)
    field = np.where(whole < 0.075, M_MIDNIGHT, field)
    field = np.where(np.minimum(tail, fins) < 0.0,
                     np.where((p * 9.0 + np.abs(q) * 5.0) % 1.0 < 0.5, M_TERRACOTTA, M_GOLD),
                     field)
    bands = np.where((p * 3.4 + 1.2 * np.abs(q)) % 1.0 < 0.5, M_TERRACOTTA, M_CREAM)
    bands = np.where(p > 0.42, M_CREAM, bands)
    field = np.where(fish < 0.0, bands, field)
    field = np.where((fish < 0.0) & (np.abs(p - 0.4 + 0.25 * q * q) < 0.045), M_GOLD, field)
    field = np.where(np.hypot(p - 0.58, q - 0.07) < 0.085, M_MIDNIGHT, field)
    lily = np.hypot(x, np.abs(y) - 5.0)
    lobe = np.abs(np.arctan2(np.abs(y) - 5.0, x) / TAU * 8.0 % 1.0 - 0.5) * 2.0
    field = np.where(lily < 0.62 - 0.16 * lobe, M_MIDNIGHT, field)
    field = np.where(lily < 0.54 - 0.18 * lobe, M_CREAM, field)
    field = np.where(lily < 0.32 - 0.1 * lobe, M_TERRACOTTA, field)
    field = np.where(lily < 0.14, M_GOLD, field)
    colour = np.where(r < MEDALLION, colour, field)

    rim = np.minimum(POOL_HALF_WIDTH - np.abs(x), 0.5 * POOL_LENGTH - np.abs(y))
    beside = POOL_HALF_WIDTH - np.abs(x) < 0.5 * POOL_LENGTH - np.abs(y)
    run = np.where(beside, y * side, -x * np.sign(y))
    edge = np.where(rim < 0.6, M_CREAM, colour)
    edge = np.where(rim < 0.55, M_TERRACOTTA, edge)
    edge = np.where(rim < 0.48, M_MIDNIGHT, edge)
    fret = border_cell("steps", (run / 0.5 % 1.0) * 2.0 - 1.0, 1.0 - (rim - 0.1) / 0.18)
    edge = np.where((rim < 0.46) & (rim > 0.1) & (fret < 0.0), M_AQUA, edge)
    edge = np.where(rim < 0.09, M_GOLD, edge)
    return np.where((rim < 0.6) & (r >= MEDALLION - 0.0), edge, colour)


def pool_mosaic(t: Tile) -> Surface:
    """Half of the pool's floor, laid in tesserae: rings of them round the
    medallion and straight rows in the field, some lost, silted over in
    patches. Turning it about the centre gives the other half, so that every
    field agrees with itself turned along y = 0."""
    x = (t.u - 0.5) * t.metres[0]
    y = t.v * t.metres[1] - MOSAIC_MARGIN

    def field(across, key, octaves=5, gain=0.5):
        values = t.noise(across, key, octaves, gain)
        return blend(values, 0.7 * (values + values[:, ::-1]), smooth(np.abs(y), 0.9, 0.05))

    sway = smooth(np.abs(y), 0.0, 0.3) * 0.006
    px = x + sway * t.noise(12, "sway x", 3)
    py = y + sway * t.noise(12, "sway y", 3)
    flipped = py < 0.0
    px, py = np.where(flipped, -px, px), np.abs(py)

    r, angle = np.hypot(px, py), np.arctan2(py, px)
    ring = np.floor(r / TESSERA)
    middle = (ring + 0.5) * TESSERA
    count = 2.0 * np.maximum(np.round(math.pi * middle / TESSERA), 3.0)
    shift = array_rng("mosaic", "rings").random(400)[ring.astype(np.int32)]
    place_ = angle / TAU * count + shift
    spoke = np.floor(place_)
    turn = (spoke + 0.5 - shift) / count * TAU
    polar = r < MEDALLION
    half = count / 2.0

    i, j = np.floor(px / TESSERA), np.floor(py / TESSERA)
    cx = np.where(polar, middle * np.cos(turn), (i + 0.5) * TESSERA)
    cy = np.where(polar, middle * np.sin(turn), (j + 0.5) * TESSERA)
    a = np.where(polar, (place_ - spoke - 0.5) * TAU * middle / count, px - cx)
    b = np.where(polar, r - middle, py - cy)
    wide = np.where(polar, TAU * middle / count, TESSERA)
    number = np.where(polar, ring * 600 + spoke % half,
                      62000 + (i + 130) * 320 + j).astype(np.int32)

    def pick(key):
        return array_rng("mosaic", key).random(150000, np.float32)[number]

    lean = 0.14 * (pick("lean") - 0.5)
    a, b = a + lean * b, b - lean * a
    half_a = 0.5 * wide - 0.0025 - 0.004 * pick("width")
    half_b = 0.5 * TESSERA - 0.0025 - 0.004 * pick("height")
    a = a - (pick("off a") - 0.5) * 0.004
    b = b - (pick("off b") - 0.5) * 0.004
    qx, qy = np.abs(a) - half_a + 0.005, np.abs(b) - half_b + 0.005
    edge = (np.hypot(np.maximum(qx, 0.0), np.maximum(qy, 0.0))
            + np.minimum(np.maximum(qx, qy), 0.0) - 0.005)
    edge = np.where(polar, np.maximum(edge, r - MEDALLION + 0.002),
                    np.maximum(edge, MEDALLION + 0.002 - r))

    kind = mosaic_design(cx, cy)
    colour = SMALTI[kind] * (0.68 + 0.64 * pick("value"))[..., None]
    hue = (pick("hue") - 0.5)[..., None]
    colour = colour * (1.0 + hue * np.array((0.5, 0.0, -0.4), np.float32))
    strays = pick("stray") < 0.035
    colour = np.where(strays[..., None], colour * 0.6 + 0.4 * np.roll(SMALTI, 1, 0)[kind],
                      colour)

    patches = field(7, "loss", 5, 0.55)
    lost = pick("lost") < 0.006 + 0.75 * smooth(patches, 1.75, 2.5)
    stone = smooth(edge, 0.0012, -0.0016) * ~lost
    grout = np.array((0.19, 0.17, 0.13), np.float32) * (
        1.0 + 0.14 * field(60, "grout", 3))[..., None]
    grout = np.where(lost[..., None], grout * 1.25, grout)
    colour = blend(grout, np.clip(colour, 0.0, 1.0), stone)

    silt = field(6, "silt", 7, 0.62)
    cover = smooth(silt, 0.55, 2.3) * (0.72 + 0.28 * (1.0 - stone))
    cover = np.maximum(cover, 0.5 * lost)
    colour = blend(colour, (0.155, 0.150, 0.098), 0.78 * cover)
    algae = smooth(field(9, "algae", 6, 0.6), 1.3, 2.6)
    colour = blend(colour, (0.035, 0.085, 0.030), 0.55 * algae)

    gold = (kind == M_GOLD) * stone * (1.0 - cover)
    roughness = blend(0.92, 0.2 + 0.18 * pick("gloss") + 0.08 * (kind == M_GOLD), stone)
    roughness = blend(roughness, 0.95, np.maximum(cover, algae))
    tilt = (a * (pick("tilt a") - 0.5) + b * (pick("tilt b") - 0.5)) * 0.16
    height = (stone * (0.004 + 0.0025 * smooth(edge, 0.0, -0.007) + tilt)
              - 0.004 * lost + 0.0015 * cover)
    return Surface(colour, roughness, height, 0.85 * gold)


# --- Metals and glyphs --------------------------------------------------------


def bronze(t: Tile) -> Surface:
    """Old dark bronze, hammered, green and blue in its hollows and where the
    rain ran, bright where hands and wear have polished it."""
    broad = t.noise(3, "broad", 5, 0.55)
    rough = t.noise(18, "rough", 6, 0.6)
    grain = t.noise(120, "grain", 3, 0.7)
    dents = t.cells(17, "dents", t.warp(0.006, t.noise(12, "bend", 2),
                                        t.noise(12, "bend 2", 2)), 0.85)
    bowl = np.clip(dents.nearest / 0.75, 0.0, 1.0) ** 2
    pocks = pits(t, 60, "pocks", 0.2, 0.36, 0.0018, broad)
    height = 0.0016 * bowl + 0.0005 * broad + 0.00018 * rough + pocks

    sway = t.warp(0.035, t.noise(5, "sway", 4), t.noise(5, "sway 2", 4))
    runs = t.noise((11, 2), "runs", 6, 0.62, sway)
    eaten = smooth(0.6 * broad + 0.45 * runs + 0.5 * rough + 0.2 * grain - 0.4 * bowl
                   + 0.3 * t.hollow(height, 0.008), -0.35, 1.5)
    crust = eaten * (0.75 + 0.25 * smooth(grain, -1.0, 1.0))
    metal = ramp(0.6 * broad + 0.5 * rough + 0.7 * bowl,
                 [(-1.2, (0.105, 0.058, 0.028)), (0.4, (0.23, 0.128, 0.056)),
                  (1.6, (0.46, 0.285, 0.13))])
    patina = ramp(t.noise(9, "patina", 6, 0.62) + 0.3 * grain,
                  [(-1.8, (0.025, 0.075, 0.062)), (-0.2, (0.062, 0.215, 0.175)),
                   (0.9, (0.115, 0.32, 0.29)), (2.0, (0.24, 0.45, 0.37))])
    colour = blend(metal, (0.045, 0.030, 0.020), 0.6 * smooth(eaten, 0.0, 0.35))
    colour = blend(colour, patina, smooth(crust, 0.2, 0.85))
    polish = smooth(bowl + 0.25 * broad, 0.35, 1.1) * (1.0 - eaten)
    roughness = blend(blend(0.46 + 0.05 * rough, 0.22, polish), 0.88, crust)
    height = height + 0.0011 * crust * (1.0 + 0.35 * grain)
    return Surface(colour, roughness, height, 1.0 - smooth(crust, 0.25, 0.7))


def gold_inlay(t: Tile) -> Surface:
    """Beaten gold leaf: shallow planished dents, scratches, and dark grime
    left in what is low."""
    broad = t.noise(4, "broad", 5, 0.55)
    rough = t.noise(24, "rough", 5, 0.6)
    grain = t.noise(140, "grain", 2, 0.7)
    dents = t.cells(26, "dents", t.warp(0.004, t.noise(18, "bend", 2),
                                        t.noise(18, "bend 2", 2)))
    bowl = np.clip(dents.nearest / 0.8, 0.0, 1.0) ** 2
    creases = cracks(t, 7, "creases", 0.0022, -0.4)
    height = 0.0011 * bowl + 0.0007 * broad + 0.0001 * rough - 0.0012 * creases
    scratches = np.maximum(smooth(t.noise((9, 150), "scratches", 3), 1.7, 2.6),
                           smooth(t.noise((130, 8), "scratches 2", 3), 1.9, 2.7))

    grime = smooth(0.8 * t.noise(5, "grime", 7, 0.62) + 0.45 * rough - 0.7 * bowl
                   + 1.5 * creases, -0.3, 2.2)
    colour = ramp(0.5 * broad + 0.4 * rough + 0.8 * bowl,
                  [(-1.0, (0.62, 0.34, 0.088)), (0.4, (0.86, 0.53, 0.16)),
                   (1.5, (1.0, 0.71, 0.29))])
    colour = blend(colour, (0.075, 0.043, 0.016), 0.88 * grime)
    roughness = blend(0.26 + 0.05 * rough + 0.03 * grain, 0.72, grime) + 0.12 * scratches
    return Surface(colour, np.clip(roughness, 0.12, 1.0), height, 1.0 - 0.6 * grime)


# The glyphs' tile is GLYPH_SPAN metres across: three rows of five glyphs, and
# above them a band of bare turquoise for the guardian's eyes and jewels.
GLYPH_SPAN = 1.0
GLYPH_ROW = 0.25
GLYPH_ROWS = 3
GLYPHS_PER_ROW = 5
TURQUOISE_BAND = (0.77, 0.98)


def glyph_strokes(index: int) -> list:
    """The strokes of an invented glyph in a square of -1 to 1, as lines of
    points: a frame, a sign within it, and sometimes a number beside it."""
    def arc(cx, cy, radius, low=0.0, high=360.0, steps=20):
        return [(cx + radius * math.cos(math.radians(low + (high - low) * k / steps)),
                 cy + radius * math.sin(math.radians(low + (high - low) * k / steps)))
                for k in range(steps + 1)]

    def square(x, y, corner=0.3):
        return [(-x + corner, -y), (x - corner, -y), (x, -y + corner), (x, y - corner),
                (x - corner, y), (-x + corner, y), (-x, y - corner), (-x, -y + corner),
                (-x + corner, -y)]

    def dot(cx, cy):
        return [(cx, cy), (cx + 0.02, cy)]

    signs = [
        [spiral(0.0, 0.0, 0.52, 0.06, 1.6, 0.6)],
        [arc(-0.27, 0.2, 0.15), arc(0.27, 0.2, 0.15), [(-0.35, -0.3), (0.35, -0.3)],
         [(-0.18, -0.3), (-0.18, -0.52)], [(0.18, -0.3), (0.18, -0.52)]],
        [[(-0.55, -0.45), (-0.55, -0.12), (-0.28, -0.12), (-0.28, 0.2), (0.0, 0.2),
          (0.0, 0.5), (0.0, 0.2), (0.28, 0.2), (0.28, -0.12), (0.55, -0.12),
          (0.55, -0.45)]],
        [[(-0.55 + 0.22 * k, y + 0.15 * (k % 2)) for k in range(6)]
         for y in (-0.5, -0.1, 0.3)],
        [curved([(-0.58, 0.0), (0.0, 0.4), (0.58, 0.0), (0.0, -0.4), (-0.58, 0.0)], 5),
         arc(0.0, 0.0, 0.14)],
        [curved([(-0.5, -0.4), (0.05, -0.5), (0.35, -0.2), (0.0, 0.0), (-0.35, 0.2),
                 (-0.05, 0.5), (0.45, 0.4)], 6), dot(0.32, 0.2)],
        [arc(0.0, 0.0, 0.5, 40.0, 320.0), arc(0.12, 0.0, 0.18)],
        [[(0.0, -0.55), (0.0, 0.1)], curved([(0.0, -0.2), (0.3, 0.0), (0.5, 0.35)], 5),
         curved([(0.0, -0.2), (-0.3, 0.0), (-0.5, 0.35)], 5), arc(0.0, 0.32, 0.19)],
        [arc(0.0, 0.0, 0.2)] + [[(0.36 * math.cos(a), 0.36 * math.sin(a)),
                                 (0.6 * math.cos(a), 0.6 * math.sin(a))]
                                for a in (TAU * k / 8 for k in range(8))],
        [[(-0.5, 0.45), (0.5, 0.45), (0.5, -0.45), (-0.4, -0.45), (-0.4, 0.12),
          (0.15, 0.12), (0.15, -0.12)]],
        [[(-0.5, -0.5), (0.0, 0.5), (0.5, -0.5), (-0.5, -0.5)], arc(0.0, -0.18, 0.12)],
        [[(0.36 * k, -0.5), (0.36 * k, 0.2)] for k in (-1, 0, 1)]
        + [dot(0.36 * k, 0.48) for k in (-1, 0, 1)],
        [curved([(-0.55, 0.05), (-0.2, 0.35), (0.25, 0.0), (0.55, 0.35)], 5),
         curved([(0.25, 0.0), (0.0, -0.3), (-0.45, -0.25)], 5),
         [(0.25, 0.0), (0.5, -0.4)], dot(-0.3, 0.5)],
        [arc(0.0, 0.25, 0.27), [(0.0, 0.0), (0.0, -0.55)], [(-0.4, -0.2), (0.4, -0.2)]],
        [[(-0.5, 0.5), (0.5, -0.5)], [(0.5, 0.5), (-0.5, -0.5)], dot(0.0, 0.52),
         dot(0.0, -0.52), dot(0.52, 0.0), dot(-0.54, 0.0)],
    ]
    rng = seeded("glyph", index)
    sign = signs[(index * 7 + 3) % len(signs)]
    frames = [[square(0.88, 0.9)], [arc(0.0, 0.0, 0.9)],
              [[(-0.88, -0.6), (-0.88, 0.9), (0.88, 0.9), (0.88, -0.6)],
               [(-0.88, -0.9), (0.88, -0.9)]], None]
    frame = frames[(index * 3 + index // 5) % 4]
    if frame is not None:
        shrink = 0.92 if index % 4 else 0.86
        return frame + [[(x * shrink, y * shrink) for x, y in line] for line in sign]
    bars = [[(-0.85, 0.72), (0.85, 0.72)]]
    dots = [dot(-0.5 + 0.5 * k, 0.98) for k in range(rng.choice((2, 3)))]
    return bars + dots + [[(1.35 * x, 1.2 * y - 0.25) for x, y in line] for line in sign]


def glyph_glow(t: Tile) -> Surface:
    """Glyphs cut into dressed stone and inlaid with turquoise, a little worn
    out of its beds. What emits is the turquoise alone."""
    x, y = t.u * GLYPH_SPAN, t.v * GLYPH_SPAN
    d = np.full(t.u.shape, 9.0, np.float32)
    cell = GLYPH_SPAN / GLYPHS_PER_ROW

    for k in range(GLYPH_ROWS * GLYPHS_PER_ROW):
        cx = cell * (k % GLYPHS_PER_ROW + 0.5)
        cy = GLYPH_ROW * (k // GLYPHS_PER_ROW + 0.5)
        rows = slice(int(t.size * (cy - 0.1)), int(t.size * (cy + 0.1)))
        columns = slice(int(t.size * (cx - 0.5 * cell)), int(t.size * (cx + 0.5 * cell)))
        for line in glyph_strokes(k):
            placed = [(cx + 0.074 * a, cy + 0.074 * b) for a, b in line]
            strokes = stroke(placed, 0.0078 if len(line) > 2 or line[0][0] + 0.03 < line[1][0]
                             or line[0][1] != line[1][1] else 0.013)
            d[rows, columns] = np.minimum(d[rows, columns], strokes.distance(
                x[rows, columns], y[rows, columns]))
    in_row = np.abs(y % GLYPH_ROW - 0.5 * GLYPH_ROW)
    bare = y > GLYPH_ROW * GLYPH_ROWS
    d = np.minimum(d, np.abs(in_row - 0.111) - 0.0036)
    d = np.where(bare, -0.02, d)

    rough = t.noise(20, "rough", 6, 0.62)
    grain = t.noise(120, "grain", 3, 0.7)
    d = d + 0.0006 * rough
    colour = limestone_colour(t, "stone") * (0.94, 0.92, 0.88)
    holes = pits(t, 40, "holes", 0.12, 0.34, 0.0022) + pits(t, 90, "pores", 0.25, 0.36, 0.001)
    stone = 0.0005 * rough + 0.0001 * grain + holes

    gems = t.cells(30, "gems", t.warp(0.004, rough, np.roll(rough, 211, 1)))
    seam = smooth(gems.second - gems.nearest, 0.10, 0.02)
    gone = (gems.pick("gone") < 0.09) & ~bare
    inlay = smooth(d, 0.0003, -0.0012) * (1.0 - gone)
    veins = cracks(t, 9, "veins", 0.0028, -0.2)
    tone = 0.55 * t.noise(9, "tone", 5) + 1.6 * (gems.pick("tone") - 0.5) + 0.25 * grain
    turquoise = ramp(tone, [(-1.4, (0.018, 0.17, 0.155)), (0.0, (0.045, 0.33, 0.295)),
                            (1.4, (0.16, 0.52, 0.44))])
    turquoise = blend(turquoise, (0.06, 0.045, 0.025), np.maximum(0.75 * seam, 0.8 * veins))
    cut = smooth(d, 0.0015, -0.002)
    height = blend(stone, -0.011 + 0.0065 * (1.0 - gone) - 0.0012 * seam - 0.001 * veins
                   + 0.0002 * rough, cut)

    grime = np.clip((t.blur(height, 0.006) - height) / 0.0035, 0.0, 1.0) * (1.0 - inlay)
    around = smooth(d, 0.02, 0.0) * (1.0 - inlay)
    colour = colour * (1.0 + 0.05 * rough + 0.04 * grain)[..., None]
    colour = blend(colour, colour * (0.42, 0.42, 0.36), np.maximum(grime, 0.55 * around))
    colour = add_streaks(t, colour, "streaks", 0.5)
    colour = blend(colour, turquoise, inlay)

    bright = np.clip(0.78 + 0.16 * tone, 0.35, 1.15) * (1.0 - 0.75 * np.maximum(seam, veins))
    light = (inlay * bright)[..., None] * np.array((0.09, 0.80, 0.66), np.float32)
    roughness = blend(0.84 + 0.03 * rough, 0.34 + 0.05 * grain + 0.3 * seam, inlay)
    return Surface(colour, roughness, height, glow=np.clip(light, 0.0, 1.0))


RECIPES = [
    Recipe("ReliefPanel", relief_panels, 2048, 1024, 512, 2048,
           (2.0 * RELIEF_SPAN, 2.0 * RELIEF_SPAN), False, "light albedo", "light normal"),
    Recipe("PoolMosaic", pool_mosaic, 2048, 1024, 512, 2048, MOSAIC_METRES, False,
           "light albedo", "drowned normal"),
    Recipe("Bronze", bronze, 512, 256, 256, 1024, (1.0, 1.0), False,
           "light albedo", "light normal"),
    Recipe("GoldInlay", gold_inlay, 512, 256, 256, 1024, (1.0, 1.0), False,
           "light albedo", "light normal"),
    Recipe("GlyphGlow", glyph_glow, 1024, 512, 256, 2048, (GLYPH_SPAN, GLYPH_SPAN), True,
           "light albedo", "light normal"),
    Recipe("StoneBlocks", stone_blocks, 2048, 1024, 512),
    Recipe("StonePaving", stone_paving, 2048, 1024, 512),
    Recipe("StoneCarved", stone_carved, 1024, 1024, 512, deep=False),
    Recipe("JungleSoil", jungle_soil, 1024, 512, 512),
]


NORMAL_KINDS = ("normal", "light normal", "drowned normal")
ALBEDO_KINDS = ("albedo", "light albedo")


def normal_from_height(t: Tile, height):
    scale = 0.5 / t.texel
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * scale
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 / t.texel_up
    normal = np.stack([-du, -dv, np.ones_like(height)], axis=-1)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def cavity_occlusion(t: Tile, height):
    """Each texel's depth below its surroundings against how wide they are,
    from pores to broad hollows."""
    shut = np.zeros_like(height)
    for metres in (0.004, 0.012, 0.04):
        shut += np.maximum(t.blur(height, metres) - height, 0.0) / metres
    return np.clip(1.0 / (1.0 + 1.3 * shut), 0.2, 1.0)


def halved(values, kind: str):
    """The next smaller mip level, by a 2x2 box filter: colour averaged as
    linear light, normals averaged and renormalised."""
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
    if kind in ALBEDO_KINDS:
        return srgb_from_linear(values)
    return values * 0.5 + 0.5 if kind in NORMAL_KINDS else np.clip(values, 0.0, 1.0)


def bake_image(name: str, values, kind: str, size: int):
    """The image at size, recorded for encode_ktx2 and saved as a PNG that
    stands in for it until the export hook replaces it."""
    while values.shape[0] > size:
        values = halved(values, kind)
    KTX2_SOURCES[name] = (np.ascontiguousarray(values[::-1]), kind)

    image = bpy.data.images.new(name, size, size, alpha=False)
    rgba = np.concatenate([as_stored(values, kind), np.ones((size, size, 1))], axis=2)
    image.pixels.foreach_set(rgba.astype(np.float32).ravel())
    path = TEXTURE_DIRECTORY / f"{name}.png"
    image.file_format = "PNG"
    image.save(filepath=str(path))
    bpy.data.images.remove(image)

    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if kind in ALBEDO_KINDS else "Non-Color"
    return loaded


def painted(recipe: Recipe) -> dict:
    """Each map's values at the recipe's size, by kind, and the height's depth
    in metres."""
    t = Tile(recipe.name, recipe.size, recipe.metres)
    surface = recipe.paint(t)

    def whole(values):
        return np.broadcast_to(np.asarray(values, np.float32), t.u.shape)

    height = whole(surface.height)
    low, high = (float(v) for v in np.percentile(height, (0.02, 99.98)))
    depth = high - low
    height = np.clip(height, low, high)
    orm = np.stack([cavity_occlusion(t, height), whole(surface.roughness),
                    whole(surface.metallic)], axis=-1)
    grey = np.repeat(((height - low) / depth)[..., None], 3, axis=2)

    return {"albedo": whole_colour(surface.colour, t),
            "normal": normal_from_height(t, height), "data": orm, "height": grey,
            "depth": depth, "glow": surface.glow}


def whole_colour(colour, t: Tile):
    return np.broadcast_to(np.asarray(colour, np.float32), (*t.u.shape, 3))


def bake_texture_set(recipe: Recipe, maps: dict) -> TextureSet:
    name = recipe.name
    print(f"baked {name}, {1000.0 * maps['depth']:.1f} mm deep")
    if recipe.deep:
        bake_image(f"{name}_Height", maps["height"], "height", recipe.data_size)
    textures = TextureSet(
        name, maps["depth"],
        bake_image(f"{name}_Albedo", maps["albedo"], recipe.albedo_kind,
                   recipe.albedo_size),
        bake_image(f"{name}_Normal", maps["normal"], recipe.normal_kind,
                   recipe.normal_size),
        bake_image(f"{name}_ORM", maps["data"], "data", recipe.data_size),
        recipe.deep)
    if maps["glow"] is not None:
        textures.glow = bake_image(f"{name}_Emission", maps["glow"], recipe.albedo_kind,
                                   recipe.albedo_size)
    return textures


def bake_texture_sets() -> dict:
    began = time.monotonic()
    with ThreadPoolExecutor(4) as pool:
        sets = {recipe.name: bake_texture_set(recipe, maps)
                for recipe, maps in zip(RECIPES, pool.map(painted, RECIPES))}
    print(f"baked {len(sets)} texture sets in {time.monotonic() - began:.0f} s")
    return sets


# --- KTX2 encoding ------------------------------------------------------------

BASISU_EXTENSION = "KHR_texture_basisu"
BASISU_ENVIRONMENT = "EACP_MODELS_BASISU"
BASISU_VERSION_ENVIRONMENT = "EACP_MODELS_BASISU_VERSION"

# basisu's arguments per kind. Albedo: ETC1S at its best quality, or a lower
# one. Normals: UASTC tuned for normal maps, x in RGB and y in alpha;
# rate-distortion optimisation takes hardly anything off ones as rough as the
# stones'. Under moving water ETC1S will do, x, y and z in RGB: it is a quarter
# of the size, but in blocks close to. ORM: ETC1S. Height: UASTC with
# rate-distortion optimisation, which leaves Zstandard (basisu's default for
# UASTC in KTX2) more to take out.
UASTC_RDO = ["-uastc", "-uastc_level", "2", "-linear", "-uastc_rdo_l", "3.0",
             "-uastc_rdo_d", "32768"]
BASISU_ARGUMENTS = {
    SunkenTemplePlants.CUTOUT: ["-etc1s", "-srgb", "-quality", "60", "-effort", "5"],
    "albedo": ["-etc1s", "-srgb", "-quality", "100", "-effort", "5"],
    "light albedo": ["-etc1s", "-srgb", "-quality", "60", "-effort", "5"],
    "normal": ["-uastc", "-uastc_level", "3", "-linear", "-normal_map",
               "-separate_rg_to_color_alpha"],
    "light normal": ["-uastc", "-uastc_level", "2", "-linear", "-normal_map",
                     "-separate_rg_to_color_alpha", "-uastc_rdo_l", "4.0",
                     "-uastc_rdo_d", "32768"],
    "drowned normal": ["-etc1s", "-linear", "-quality", "100", "-effort", "5"],
    "data": ["-etc1s", "-linear", "-quality", "100", "-effort", "5"],
    "height": UASTC_RDO,
}

# The channel layout a UASTC image's data format descriptor names
# (KHR_DF_CHANNEL_UASTC_*), which a loader reads to pick what to transcode
# to: RRRG two channels (BC5), RRR one (BC4). basisu itself writes RGB or
# RGBA.
KHR_DF_MODEL_UASTC = 166
UASTC_CHANNELS = {"normal": 5, "light normal": 5, "height": 4}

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


def rgba8(level, kind: str):
    rgb = np.rint(np.clip(as_stored(level, kind), 0.0, 1.0) * 255.0).astype(np.uint8)
    alpha = np.full(rgb.shape[:2] + (1,), 255, dtype=np.uint8)
    return np.ascontiguousarray(np.concatenate([rgb, alpha], axis=2))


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
    """The basisu EACP_MODELS_BASISU names, checked against the version
    EACP_MODELS_BASISU_VERSION asks for when it is set."""
    path = os.environ.get(BASISU_ENVIRONMENT, "")
    if not path or not Path(path).is_file():
        raise RuntimeError(
            f"SunkenTemple.py encodes its textures with Basis Universal's basisu: "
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
    """Names the layout of a UASTC KTX2's first sample in its data format
    descriptor."""
    dfd = struct.unpack_from("<I", ktx2, KTX2_DFD_OFFSET)[0]
    if ktx2[dfd + DFD_COLOUR_MODEL] != KHR_DF_MODEL_UASTC:
        raise RuntimeError("basisu wrote no UASTC data format descriptor")
    at = dfd + DFD_FIRST_CHANNEL
    ktx2[at] = (ktx2[at] & 0xF0) | channels


def encode_ktx2(pixels, kind: str) -> bytes:
    """pixels with rows top first; kind albedo (linear colour), normal (unit
    vectors), data or height (0 to 1). Every level down to 1x1."""
    if kind == SunkenTemplePlants.CUTOUT:
        levels = SunkenTemplePlants.encode_cutout_levels(
            types.SimpleNamespace(**globals()), pixels)
    else:
        chain = [pixels]
        while chain[-1].shape[0] > 1:
            chain.append(halved(chain[-1], kind))
        levels = [rgba8(level, kind) for level in chain]

    with tempfile.TemporaryDirectory(prefix="temple-basisu-") as directory:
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

# Materials whose blocks are each tinted by a vertex colour.
TINTED = {"StoneBlocks", "StonePaving", "StoneCarved"}
TINT = "Tint"


def gltf_output_group() -> bpy.types.NodeTree:
    """The node group the glTF exporter reads its extra settings from, as its
    own "Add > Output" menu makes it."""
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


def add_textures(material, textures: TextureSet) -> None:
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes["Principled BSDF"]

    def image_node(image):
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        return node.outputs["Color"]

    colour = image_node(textures.albedo)
    if material.name in TINTED:
        tint = nodes.new("ShaderNodeVertexColor")
        tint.layer_name = TINT
        product = nodes.new("ShaderNodeMix")
        product.data_type = "RGBA"
        product.blend_type = "MULTIPLY"
        sockets = {socket.identifier: socket for socket in product.inputs}
        sockets["Factor_Float"].default_value = 1.0
        links.new(colour, sockets["A_Color"])
        links.new(tint.outputs["Color"], sockets["B_Color"])
        colour = next(s for s in product.outputs if s.identifier == "Result_Color")
    links.new(colour, shader.inputs["Base Color"])

    group = nodes.new("ShaderNodeGroup")
    group.node_tree = gltf_output_group()
    channels = nodes.new("ShaderNodeSeparateColor")
    links.new(image_node(textures.orm), channels.inputs["Color"])
    links.new(channels.outputs["Red"], group.inputs["Occlusion"])
    links.new(channels.outputs["Green"], shader.inputs["Roughness"])
    links.new(channels.outputs["Blue"], shader.inputs["Metallic"])

    normal_map = nodes.new("ShaderNodeNormalMap")
    links.new(image_node(textures.normal), normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    if textures.glow is not None:
        links.new(image_node(textures.glow), shader.inputs["Emission Color"])
    if textures.deep:
        HEIGHT_MAPS[material.name] = textures


class Materials:
    """Every material by its attribute; one with a texture set of its name
    wears it, and the others their flat colour."""

    def __init__(self, sets: dict):
        self.sets = sets
        self.blocks = self.make("StoneBlocks", (0.33, 0.31, 0.26), 0.88)
        self.paving = self.make("StonePaving", (0.27, 0.26, 0.23), 0.8)
        self.carved = self.make("StoneCarved", (0.42, 0.39, 0.32), 0.82)
        self.relief = self.make("ReliefPanel", (0.46, 0.41, 0.32), 0.8)
        self.mosaic = self.make("PoolMosaic", (0.10, 0.30, 0.31), 0.45)
        self.bronze = self.make("Bronze", (0.38, 0.24, 0.12), 0.42, 1.0)
        self.gold = self.make("GoldInlay", (0.95, 0.66, 0.24), 0.28, 1.0)
        self.glyph = self.make("GlyphGlow", (0.12, 0.17, 0.16), 0.7,
                               emission=(0.12, 0.85, 0.72), strength=GLYPH_STRENGTH)
        self.soil = self.make("JungleSoil", (0.11, 0.095, 0.06), 0.95)

    def make(self, name: str, colour, roughness: float, metallic: float = 0.0,
             emission=None, strength: float = 0.0) -> bpy.types.Material:
        material = bpy.data.materials.new(name)
        material.use_backface_culling = True
        if material.node_tree is None:
            material.use_nodes = True
        shader = material.node_tree.nodes["Principled BSDF"]
        shader.inputs["Base Color"].default_value = (*colour, 1.0)
        shader.inputs["Roughness"].default_value = roughness
        shader.inputs["Metallic"].default_value = metallic
        if emission is not None:
            shader.inputs["Emission Color"].default_value = (*emission, 1.0)
            shader.inputs["Emission Strength"].default_value = strength
        if name in self.sets:
            add_textures(material, self.sets[name])
        return material


# --- Meshes -----------------------------------------------------------------


def key_of(point) -> tuple:
    return (round(point[0], 5), round(point[1], 5), round(point[2], 5))


def newell(points) -> Vector:
    """The normal of a polygon, as long as twice its area."""
    normal = Vector((0.0, 0.0, 0.0))
    origin = points[0]
    for a, b in zip(points[1:], points[2:]):
        normal += (a - origin).cross(b - origin)
    return normal


def box_uv(point, normal) -> tuple:
    x, y, z = point
    ax, ay, az = abs(normal[0]), abs(normal[1]), abs(normal[2])
    if az >= ax and az >= ay:
        uv = (x if normal[2] >= 0.0 else -x, y)
    elif ax >= ay:
        uv = (y if normal[0] >= 0.0 else -y, z)
    else:
        uv = (-x if normal[1] >= 0.0 else x, z)
    return uv[0] / TILE, uv[1] / TILE


# Materials whose tile is smaller than TILE, by how many times.
UV_REPEATS = {"Bronze": 2, "GoldInlay": 2}

# Materials whose domes take their texture from above, not pinched at the top.
UV_FROM_ABOVE = {"GoldInlay", "GlyphGlow"}


def material_uvs(material, uvs: list) -> list:
    """One face's or one turned solid's uvs, in units of TILE, as its material
    wants them: repeated oftener, or in the glyphs' band of bare turquoise."""
    if material.name == "GlyphGlow":
        low, high = TURQUOISE_BAND
        bottom = min(v for _, v in uvs)
        scale = min(TILE / GLYPH_SPAN,
                    (high - low) / max(max(v for _, v in uvs) - bottom, 1e-6))
        return [(u * scale, low + (v - bottom) * scale) for u, v in uvs]
    repeats = UV_REPEATS.get(material.name, 1)
    return [(u * repeats, v * repeats) for u, v in uvs]


WHITE = (1.0, 1.0, 1.0)


@dataclass
class Cut:
    """Where in its texture a block is cut: every block shows another part,
    some mirrored and some slabs turned, in a tint of its own. All of it is
    drawn from two numbers, 0 to 1."""

    u: float = 0.0
    v: float = 0.0

    def digit(self, value: float, place: int, count: int) -> int:
        return int(value * place * count) % count

    def uv(self, uv, material) -> tuple:
        u, v = uv
        if material.name in TINTED and self.digit(self.u, 512, 2):
            u = -u
        if material.name == "StonePaving":
            for _ in range(self.digit(self.v, 512, 4)):
                u, v = -v, u
        return u + self.u, v + self.v

    def tint(self, material) -> tuple:
        if material.name not in TINTED or self == Cut():
            return WHITE
        value = 0.62 + 0.38 *(self.u * 4096.0 % 1.0) ** 0.7
        warmth = self.v * 4096.0 % 1.0
        return (value, value * (0.985 - 0.02 * warmth), value * (0.98 - 0.13 * warmth))


class Builder:
    """Triangles with a UV and a normal per corner, in a fixed order, and a
    material slot and a tint each."""

    def __init__(self, *materials):
        self.materials = list(materials)
        self.tints = []
        self.points = []
        self.triangles = []
        self.slots = []
        self.uvs = []
        self.normals = []

    def slot(self, material) -> int:
        return self.materials.index(material)

    def triangle(self, slot: int, indices, uvs, normals, tint=WHITE) -> None:
        self.triangles.append(tuple(indices))
        self.slots.append(slot)
        self.tints.append(tint)
        self.uvs.extend(uvs)
        self.normals.extend(normals)

    def solid(self, material, faces, cut: Cut = Cut()) -> None:
        """Convex polygons sharing corners. The large ones shade flat; a
        sliver between them takes at each corner the normal of the largest
        polygon there, so that a worn edge shades round."""
        slot = self.slot(material)
        polygons = []
        gathered = {}

        for _tag, points in faces:
            normal = newell(points)
            if normal.length < 1e-7:
                continue
            keys = []
            for point in points:
                key = key_of(point)
                if key not in keys:
                    keys.append(key)
                    if key not in gathered:
                        gathered[key] = [len(self.points), normal]
                        self.points.append(tuple(point))
                    elif normal.length > gathered[key][1].length:
                        gathered[key][1] = normal
            polygons.append((keys, normal))

        for keys, normal in polygons:
            smooth = {}
            for key in keys:
                largest = gathered[key][1]
                small = (normal.length < 0.2 * largest.length
                         and normal.dot(largest) > 0.5 * normal.length * largest.length)
                smooth[key] = tuple((largest if small else normal).normalized())
            uvs = material_uvs(material, [cut.uv(box_uv(key, normal), material)
                                          for key in keys])
            for k in range(1, len(keys) - 1):
                corners = (0, k, k + 1)
                self.triangle(slot, [gathered[keys[c]][0] for c in corners],
                              [uvs[c] for c in corners],
                              [smooth[keys[c]] for c in corners], cut.tint(material))

    def quad(self, material, corners, uvs) -> None:
        base = len(self.points)
        points = [Vector(corner) for corner in corners]
        normal = tuple(newell(points).normalized())
        self.points.extend(tuple(point) for point in points)
        for c in ((0, 1, 2), (0, 2, 3)):
            self.triangle(self.slot(material), [base + k for k in c],
                          [uvs[k] for k in c], [normal] * 3)

    def grid(self, material, rows, uvs, wrap: bool = False) -> None:
        """rows[r][c] points; a wrapped grid's uvs have a column more."""
        slot = self.slot(material)
        base = len(self.points)
        count = len(rows[0])
        normals = [[Vector() for _ in row] for row in rows]
        cells = []

        for r in range(len(rows) - 1):
            for c in range(count if wrap else count - 1):
                d = (c + 1) % count
                cell = ((r, c, c), (r, d, c + 1), (r + 1, d, c + 1), (r + 1, c, c))
                normal = newell([rows[i][j] for i, j, _ in cell])
                for i, j, _ in cell:
                    normals[i][j] += normal
                cells.append(cell)

        if wrap:
            for r in (0, len(rows) - 1):
                if (rows[r][0] - rows[r][count // 2]).length < 1e-6:
                    pole = sum(normals[r], Vector())
                    normals[r] = [pole] * count

        for row in rows:
            self.points.extend(tuple(point) for point in row)

        for cell in cells:
            for triangle in ((0, 1, 2), (0, 2, 3)):
                corners = [cell[k] for k in triangle]
                if newell([rows[i][j] for i, j, _ in corners]).length < 1e-9:
                    continue
                self.triangle(slot, [base + i * count + j for i, j, _ in corners],
                              [uvs[i][u] for i, _, u in corners],
                              [tuple(normals[i][j].normalized())
                               for i, j, _ in corners])

    def drop_triangles(self, inside) -> None:
        """Forget the triangles whose centre is inside(point)."""
        kept = [k for k, corners in enumerate(self.triangles)
                if not inside(sum((Vector(self.points[i]) for i in corners),
                                  Vector()) / 3.0)]
        self.uvs = [self.uvs[3 * k + c] for k in kept for c in range(3)]
        self.normals = [self.normals[3 * k + c] for k in kept for c in range(3)]
        self.slots = [self.slots[k] for k in kept]
        self.tints = [self.tints[k] for k in kept]
        self.triangles = [self.triangles[k] for k in kept]

    def turned(self, material, profile, segments: int, shape=None, jag=None,
               matrix=Matrix()) -> None:
        """profile: (radius, z) from bottom to top about z. shape(angle, z)
        scales the radius; jag(angle) moves the ring before the last, the rim of
        a broken top."""
        rows, uvs = [], []
        mean = sum(radius for radius, _ in profile) / len(profile)
        repeats = max(1, round(TAU * mean / TILE))
        along = 0.0

        for index, (radius, z) in enumerate(profile):
            if index > 0:
                along += math.dist(profile[index - 1], profile[index])
            last = jag is not None and index == len(profile) - 2
            row = []
            for s in range(segments):
                angle = TAU * s / segments
                r = radius * (shape(angle, z) if shape else 1.0)
                lift = jag(angle) if last else 0.0
                row.append(matrix @ Vector((r * math.cos(angle),
                                            r * math.sin(angle), z + lift)))
            rows.append(row)
            uvs.append([(repeats * s / segments, along / TILE)
                        for s in range(segments + 1)])

        if material.name in UV_FROM_ABOVE and profile[-1][0] == 0.0:
            uvs = [[(radius * math.cos(TAU * s / segments) / TILE,
                     radius * math.sin(TAU * s / segments) / TILE)
                    for s in range(segments + 1)] for radius, _ in profile]
        flat = material_uvs(material, [uv for row in uvs for uv in row])
        uvs = [flat[k:k + segments + 1] for k in range(0, len(flat), segments + 1)]

        if jag is None:
            self.grid(material, rows, uvs, wrap=True)
            return

        self.grid(material, rows[:-1], uvs[:-1], wrap=True)
        rim, centre = rows[-2], rows[-1][0]
        break_rows = [rim]
        for share in (0.66, 0.33):
            break_rows.append([centre.lerp(p, share) + matrix.to_3x3() @ Vector(
                (0.0, 0.0, 0.035 * math.sin(5.0 * s + 9.0 * share)))
                               for s, p in enumerate(rim)])
        break_rows.append(rows[-1])
        flat = [[(p.x / TILE, p.y / TILE) for p in row + row[:1]] for row in break_rows]
        self.grid(material, break_rows, flat, wrap=True)

    def mesh(self, name: str) -> bpy.types.Mesh:
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(self.points, [], self.triangles)
        for material in self.materials:
            mesh.materials.append(material)
        mesh.polygons.foreach_set("material_index", self.slots)
        mesh.polygons.foreach_set("use_smooth", [True] * len(self.triangles))
        layer = mesh.uv_layers.new(name="UVMap")
        layer.data.foreach_set("uv", [round(value * UV_STEPS) / UV_STEPS
                                      for uv in self.uvs for value in uv])
        if any(material.name in TINTED for material in self.materials):
            tints = mesh.color_attributes.new(TINT, "FLOAT_COLOR", "CORNER")
            tints.data.foreach_set("color", [value for tint in self.tints
                                             for value in (*tint, 1.0) * 3])
        mesh.normals_split_custom_set(self.normals)
        mesh.update()
        return mesh


PLACED = {}


def place(mesh, location=(0.0, 0.0, 0.0), yaw: float = 0.0, tilt=(0.0, 0.0),
          scale=(1.0, 1.0, 1.0), name: str = None) -> bpy.types.Object:
    if name is None:
        PLACED[mesh.name] = PLACED.get(mesh.name, 0) + 1
        name = f"{mesh.name}_{PLACED[mesh.name]:02}"
    obj = bpy.data.objects.new(name, mesh)
    obj.location = location
    obj.rotation_euler = (tilt[0], tilt[1], yaw)
    obj.scale = scale
    bpy.context.scene.collection.objects.link(obj)
    return obj


def empty(name: str, location, **extras) -> None:
    obj = bpy.data.objects.new(name, None)
    obj.location = location
    for key, value in extras.items():
        obj[key] = value
    bpy.context.scene.collection.objects.link(obj)


# --- Stones -----------------------------------------------------------------


def box_faces(size):
    x, y, z = (0.5 * s for s in size)
    corners = [Vector((sx * x, sy * y, sz * z))
               for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]
    sides = (("-z", (0, 2, 3, 1)), ("+z", (4, 5, 7, 6)), ("-y", (0, 1, 5, 4)),
             ("+y", (2, 6, 7, 3)), ("-x", (0, 4, 6, 2)), ("+x", (1, 3, 7, 5)))
    return [(tag, [corners[i] for i in indices]) for tag, indices in sides]


def clipped(faces, normal, offset: float, tag: str = "cut"):
    """The part of a convex solid where normal . p <= offset."""
    normal = Vector(normal)
    scale = normal.length
    normal, offset = normal / scale, offset / scale
    kept, rim = [], {}
    touched = False

    for face_tag, points in faces:
        distances = [point.dot(normal) - offset for point in points]
        if max(distances) <= 1e-6:
            kept.append((face_tag, points))
            continue
        touched = True
        polygon = []
        for k, point in enumerate(points):
            following = (k + 1) % len(points)
            here, there = distances[k], distances[following]
            if here <= 0.0:
                polygon.append(point)
            if (here < 0.0 < there) or (there < 0.0 < here):
                crossing = point.lerp(points[following], here / (here - there))
                polygon.append(crossing)
                rim[key_of(crossing)] = crossing
            elif here == 0.0:
                rim[key_of(point)] = point
        if len(polygon) >= 3:
            kept.append((face_tag, polygon))

    if touched and len(rim) >= 3:
        points = list(rim.values())
        centre = sum(points, Vector()) / len(points)
        across = normal.orthogonal().normalized()
        up = normal.cross(across)
        points.sort(key=lambda p: math.atan2((p - centre).dot(up),
                                             (p - centre).dot(across)))
        kept.append((tag, points))

    return kept


AXES = {"x": 0, "y": 1, "z": 2}
SEALED = ("-x", "+x", "-z", "+z")
TOP_COURSE = ("-x", "+x", "-z")


def stone(size, rng: random.Random, wear: float = 1.0, hidden=()):
    """A worn block about the origin, without its hidden sides."""
    half = [0.5 * s for s in size]
    smallest = min(size)
    faces = box_faces(size)

    def out_of_true(axis, sign):
        normal = [rng.uniform(-0.022, 0.022) * wear for _ in range(3)]
        normal[axis] = sign
        reach = half[axis] - rng.uniform(0.0, 0.01) * wear
        return normal, reach

    for axis_name, axis in AXES.items():
        for sign, mark in ((-1.0, "-"), (1.0, "+")):
            if mark + axis_name not in hidden:
                faces = clipped(faces, *out_of_true(axis, sign), mark + axis_name)

    for a, b in ((0, 1), (0, 2), (1, 2)):
        for sa in (-1.0, 1.0):
            for sb in (-1.0, 1.0):
                marks = {("+" if sa > 0 else "-") + "xyz"[a],
                         ("+" if sb > 0 else "-") + "xyz"[b]}
                if marks & set(hidden):
                    continue
                width = min(rng.uniform(0.012, 0.042) * wear, 0.2 * smallest)
                normal = [rng.uniform(-0.05, 0.05) for _ in range(3)]
                normal[a] = sa * rng.uniform(0.7, 1.3)
                normal[b] = sb * rng.uniform(0.7, 1.3)
                reach = abs(normal[a]) * half[a] + abs(normal[b]) * half[b]
                faces = clipped(faces, normal, reach - width)

    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            for sz in (-1.0, 1.0):
                if rng.random() > 0.36 * min(wear, 1.6):
                    continue
                normal = Vector((sx * rng.uniform(0.35, 1.0),
                                 sy * rng.uniform(0.35, 1.0),
                                 sz * rng.uniform(0.35, 1.0)))
                reach = sum(abs(normal[k]) * half[k] for k in range(3))
                bite = min(rng.uniform(0.04, 0.11) * wear, 0.45 * smallest)
                faces = clipped(faces, normal, reach - bite)

    return [face for face in faces if face[0] not in hidden]


def moved(faces, matrix):
    return [(tag, [matrix @ point for point in points]) for tag, points in faces]


def lay(builder: Builder, material, centre, size, rng, wear: float = 1.0,
        hidden=(), wobble: float = 0.006, turn=None, planes=(), joints=()) -> None:
    """Add a worn block at `centre`, a little out of line; planes cut it in
    the builder's space. Its sides in joints, too narrow to see into, are
    left out once they have worn."""
    rotation = Euler([rng.uniform(-wobble, wobble) for _ in range(3)]).to_matrix()
    if turn is not None:
        rotation = Euler(turn).to_matrix() @ rotation
    matrix = Matrix.Translation(centre) @ rotation.to_4x4()
    faces = moved(stone(size, rng, wear, hidden), matrix)
    for normal, offset in planes:
        faces = clipped(faces, normal, offset)
    faces = [face for face in faces if face[0] not in joints]
    if faces:
        builder.solid(material, faces, Cut(rng.random(), rng.random()))


def plain_box(builder: Builder, material, low, high) -> None:
    low, high = Vector(low), Vector(high)
    centre = Matrix.Translation(0.5 * (low + high))
    builder.solid(material, moved(box_faces(high - low), centre))


def course_heights(name: str, bottom: float, top: float, typical: float):
    rng = seeded("courses", name)
    count = max(1, round((top - bottom) / typical))
    weights = [rng.uniform(0.75, 1.25) for _ in range(count)]
    scale = (top - bottom) / sum(weights)
    edges = [bottom]
    for weight in weights:
        edges.append(edges[-1] + weight * scale)
    edges[-1] = top
    return list(zip(edges, edges[1:]))


def course(builder: Builder, material, rng, left: float, right: float,
           z0: float, z1: float, y0: float, y1: float, typical: float,
           keep=None, wear: float = 1.0, hidden=(), planes=None,
           backed: bool = True, roughness: float = 0.018, joints=()) -> None:
    """One course of blocks from left to right, y0 (its face) to y1. joints
    are the sides shut in by the courses round it, but for its two ends."""
    count = max(1, round((right - left) / typical))
    weights = [rng.uniform(0.65, 1.35) for _ in range(count)]
    scale = (right - left) / sum(weights)
    x = left
    laid = []
    joint = 0.012

    for weight in weights:
        x0, x = x, x + weight * scale
        if keep is not None and not keep(0.5 * (x0 + x), 0.5 * (z0 + z1), x0, x):
            continue
        push = rng.uniform(-roughness, roughness)
        if rng.random() < 0.05:
            push += 0.05
        ends = {"-x"} if x0 < left + 1e-6 else set()
        if x > right - 1e-6:
            ends.add("+x")
        lay(builder, material, (0.5 * (x0 + x), 0.5 * (y0 + y1) + push,
                                0.5 * (z0 + z1)),
            (x - x0 - joint, y1 - y0, z1 - z0 - joint), rng, wear, hidden,
            planes=planes(0.5 * (x0 + x), 0.5 * (z0 + z1)) if planes else (),
            joints=set(joints) - ends)
        laid.append((x0, x))

    if backed and y1 - y0 > 0.3:
        for x0, x in laid:
            plain_box(builder, material, (x0 - 0.02, y0 + 0.1, z0 - 0.03),
                      (x + 0.02, y1 - 0.1, z1 - 0.06))


# --- Modules ----------------------------------------------------------------


def wall_bay(m: Materials, variant: str, panel: bool, ruin=None):
    """BAY metres of wall facing -y at y = 0. Its courses run past its ends
    by the same amounts in every variant, so neighbours interlock."""
    b = Builder(m.blocks)
    rng = seeded("wall", variant)
    offsets = seeded("wall offsets")

    for z0, z1 in course_heights("wall", 0.2, WALL_TOP, 0.46):
        shift = offsets.uniform(-0.32, 0.32)

        def keep(x, z, x0, x1):
            behind = (panel and abs(x0) < 0.98 and abs(x1) < 0.98
                      and 1.3 < z0 and z1 < 3.2)
            standing = ruin is None or z < ruin(x) + rng.uniform(-0.2, 0.2)
            return standing and not behind

        joints = () if ruin else TOP_COURSE if z1 == WALL_TOP else SEALED
        course(b, m.blocks, rng, shift - BAY / 2, shift + BAY / 2, z0, z1, 0.0,
               WALL_THICKNESS, 0.85, keep, wear=1.0 if ruin is None else 1.4,
               joints=joints)

    if panel:
        plain_box(b, m.blocks, (-1.1, 0.12, 1.2), (1.1, 0.4, 3.3))

    return b.mesh(f"WallBay{variant}")


RELIEF_LOW = 1.25
RELIEF_GRID = 200
RELIEF_DETAIL = 0.1


def relief_frame(m: Materials):
    b = Builder(m.carved)
    rng = seeded("relief frame")
    middle, w = RELIEF_LOW + 1.0, 0.2
    for z in (RELIEF_LOW - w / 2, RELIEF_LOW + 2.0 + w / 2):
        lay(b, m.carved, (0.0, 0.0, z), (2.0 + 2.4 * w, 0.2, w), rng, 0.8,
            ("+y",))
    for x in (-1.0 - w / 2, 1.0 + w / 2):
        lay(b, m.carved, (x, 0.0, middle), (w, 0.18, 2.0), rng, 0.8, ("+y",))
    return b.mesh("ReliefFrame")


def relief_panel(m: Materials, variant: int):
    """A relief whose depth is modelled, so that it has a silhouette and casts
    shadows. Its normals are the flat panel's: the normal map holds the whole
    shape, finer than the mesh can."""
    fine = 4
    steps = (np.arange(RELIEF_GRID * fine) + 0.5) / (RELIEF_GRID * fine) * 2.0 - 1.0
    height = carved_relief(variant, *np.meshgrid(steps, steps)).height
    height = height.reshape(RELIEF_GRID, fine, RELIEF_GRID, fine).mean(axis=(1, 3))
    height = np.pad(height, 1)
    lines = np.concatenate([[-1.0], steps.reshape(-1, fine).mean(1), [1.0]])
    x, z = np.meshgrid(lines, lines)

    count = len(lines)
    points = np.stack([x, -height, z], axis=-1).reshape(-1, 3)
    first = (np.arange(count - 1)[:, None] * count + np.arange(count - 1)).ravel()
    quads = np.stack([first, first + 1, first + count + 1, first + count], axis=1)
    points, triangles = decimated(points, quads, RELIEF_DETAIL)

    b = Builder(m.relief)
    b.points = [(x, y, z + RELIEF_LOW + 1.0) for x, y, z in points.tolist()]
    for triangle in triangles.tolist():
        b.triangle(0, triangle, [relief_uv(variant, points[i][0], points[i][2])
                                 for i in triangle], [(0.0, -1.0, 0.0)] * 3)
    return b.mesh(f"ReliefPanel{'ABCD'[variant]}")


def glyph_strip(b: Builder, m: Materials, x0: float, x1: float, y: float,
                z0: float, height: float) -> None:
    """A row of glyphs, drawn in runs from the rows of the glyphs' tile."""
    rng = seeded("glyph strip", round(x0, 2), round(y, 2), round(z0, 2))
    count = max(1, round((x1 - x0) * GLYPHS_PER_ROW / GLYPH_SPAN))
    width = (x1 - x0) / count
    done, row = 0, rng.randrange(GLYPH_ROWS)
    while done < count:
        run = min(count - done, GLYPHS_PER_ROW)
        row = (row + rng.randrange(1, GLYPH_ROWS)) % GLYPH_ROWS
        first = rng.randrange(GLYPHS_PER_ROW)
        u0, u1 = first / GLYPHS_PER_ROW, (first + run) / GLYPHS_PER_ROW
        v0, v1 = row * GLYPH_ROW / GLYPH_SPAN, (row + 1) * GLYPH_ROW / GLYPH_SPAN
        left, right = x0 + width * done, x0 + width * (done + run)
        b.quad(m.glyph, ((left, y, z0), (right, y, z0), (right, y, z0 + height),
                         (left, y, z0 + height)),
               ((u0, v0), (u1, v0), (u1, v1), (u0, v1)))
        done += run


def voussoirs(b: Builder, material, rng, centre_z: float, radius: float,
              depth: float, y0: float, y1: float, count: int, keep=None,
              planes=()) -> None:
    middle = radius + 0.5 * depth
    step = math.pi / count
    for k in range(count):
        if keep is not None and not keep(k):
            continue
        angle = step * (k + 0.5)
        outward = Vector((math.cos(angle), 0.0, math.sin(angle)))
        centre = Vector((0.0, 0.5 * (y0 + y1), centre_z)) + outward * middle
        cuts = list(planes)
        for edge, sign in ((angle - 0.5 * step, -1.0), (angle + 0.5 * step, 1.0)):
            normal = Vector((-math.sin(edge), 0.0, math.cos(edge))) * sign
            cuts.append((normal, normal.z * centre_z - 0.006))
        grown = rng.uniform(-0.03, 0.03)
        width = 2.0 * (radius + depth) * math.tan(0.5 * step) + 0.02
        lay(b, material, centre, (width, y1 - y0 + grown, depth), rng, 0.8,
            turn=(0.0, 0.5 * math.pi - angle, 0.0), planes=cuts)


def arch_bay(m: Materials, variant: str, ruined: bool = False):
    """An arch between columns at x = -BAY/2 and BAY/2, facing -y, with the
    glyph frieze and cornice above it. A ruined one keeps its left half."""
    b = Builder(m.blocks, m.carved, m.glyph, m.gold)
    rng = seeded("arch", variant)
    half = 0.5 * ARCH_THICKNESS
    depth = 0.42
    outer = ARCH_RADIUS + depth - 0.05
    sides = (((1.0, 0.0, 0.0), BAY / 2), ((-1.0, 0.0, 0.0), BAY / 2))

    voussoirs(b, m.carved, rng, SPRING, ARCH_RADIUS, depth, -half - 0.03,
              half + 0.03, 11, (lambda k: k >= 6) if ruined else None, sides)

    def broken(z):
        return -0.2 - 0.55 * (z - SPRING) + 0.25 * math.sin(9.0 * z)

    def keep(x, z, x0, x1):
        corners = [math.hypot(cx, cz - SPRING) for cx in (x0, x1)
                   for cz in (z - 0.2, z + 0.2)]
        return max(corners) > outer + 0.08 and (not ruined or x < broken(z))

    def around(x, z):
        away = Vector((x, 0.0, z - SPRING)).normalized()
        return [(-away, -(outer + away.z * SPRING))]

    for z0, z1 in course_heights("spandrel", SPRING, FRIEZE, 0.36):
        for left, right in ((-BAY / 2, 0.0), (0.0, BAY / 2)):
            course(b, m.blocks, rng, left, right, z0, z1, -half, half, 0.75, keep,
                   planes=around, backed=False)

    end = -0.95 if ruined else BAY / 2
    course(b, m.carved, rng, -BAY / 2, end, FRIEZE, FRIEZE + 0.09, -half - 0.09,
           half + 0.05, 1.5, wear=0.7, backed=False)
    course(b, m.blocks, rng, -BAY / 2, end, FRIEZE + 0.09, FRIEZE + 0.36, -half,
           half, 1.0, roughness=0.004, wear=0.6)
    course(b, m.carved, rng, -BAY / 2, end, FRIEZE + 0.36, FRIEZE + 0.6,
           -half - 0.18, half + 0.05, 1.0, wear=1.2, backed=False)
    glyph_strip(b, m, -BAY / 2, end - 0.04, -half - 0.035, FRIEZE + 0.095, 0.25)
    return b.mesh(f"ArchBay{variant}")


def shaft_shape(rng):
    phase = rng.uniform(0.0, TAU)

    def shape(angle, z):
        worn = 0.012 * math.sin(3.0 * angle + 2.3 * z + phase) \
            + 0.008 * math.sin(7.0 * angle - 5.1 * z + 2.0 * phase)
        fluted = 0.05 - 0.13 * abs(math.sin(4.0 * angle)) if 0.42 < z < 2.12 else 0.0
        petals = 0.07 * abs(math.cos(4.0 * angle)) * max(0.0, (z - 2.3) / 0.4) \
            if z > 2.3 else 0.0
        return 1.0 + worn + fluted + petals

    return shape


COLUMN_PROFILE = [
    (0.37, 0.2), (0.41, 0.24), (0.42, 0.29), (0.38, 0.34), (0.335, 0.36),
    (0.335, 0.41), (0.318, 0.44), (0.316, 0.86), (0.302, 0.88), (0.314, 0.9),
    (0.306, 1.38), (0.293, 1.4), (0.304, 1.42), (0.294, 2.1), (0.286, 2.13),
    (0.33, 2.15), (0.34, 2.19), (0.33, 2.23), (0.285, 2.25), (0.29, 2.32),
    (0.315, 2.42), (0.36, 2.54), (0.405, 2.63), (0.41, 2.68), (0.36, 2.74),
]


def column(m: Materials, variant: str, height: float = None,
           plinth: bool = True):
    """A column 2.95 m tall, or broken off at `height`."""
    b = Builder(m.carved)
    rng = seeded("column", variant)
    shape = shaft_shape(rng)

    if plinth:
        lay(b, m.carved, (0.0, 0.0, 0.05), (0.86, 0.86, 0.34), rng, 1.1)

    if height is None:
        b.turned(m.carved, COLUMN_PROFILE, 32, shape)
        lay(b, m.carved, (0.0, 0.0, 2.84), (0.86, 0.84, 0.23), rng, 0.8)
    else:
        lean, phase = rng.uniform(0.1, 0.22), rng.uniform(0.0, TAU)

        def jag(angle):
            return (lean * math.cos(angle + phase)
                    + 0.06 * math.sin(3.0 * angle + phase)
                    + 0.03 * math.sin(7.0 * angle))

        standing = [p for p in COLUMN_PROFILE if p[1] < height - 0.35]
        foot = [] if plinth else [(0.0, standing[0][1])]
        profile = foot + standing + [(0.306, height - 0.3), (0.295, height),
                                     (0.0, height - 0.03)]
        b.turned(m.carved, profile, 32, shape, jag)

    return b.mesh(f"Column{variant}")


def roof_bay(m: Materials, variant: str, slabs):
    """Slabs from the arcade (y = 0) back to the gallery wall."""
    b = Builder(m.blocks)
    rng = seeded("roof", variant)
    length = GALLERY_DEPTH + 0.35
    for k in slabs:
        x = (k - 1) * BAY / 3
        lay(b, m.blocks, (x, 0.25 + 0.5 * length, WALL_TOP + 0.1),
            (BAY / 3 - 0.02, length, 0.24), rng, 1.3)
    if len(slabs) == 3:
        lay(b, m.blocks, (0.0, 0.25 + 0.5 * length, WALL_TOP - 0.16),
            (0.34, length, 0.3), rng, 1.1)
    return b.mesh(f"RoofBay{variant}")


def merlon(m: Materials):
    b = Builder(m.carved)
    rng = seeded("merlon")
    for width, z0, z1 in ((0.82, 0.0, 0.24), (0.56, 0.24, 0.46), (0.28, 0.46, 0.7)):
        lay(b, m.carved, (0.0, 0.0, 0.5 * (z0 + z1)), (width, 0.4, z1 - z0), rng,
            1.2, ("-z",))
    return b.mesh("Merlon")


def paving(m: Materials, name: str, width: float, length: float,
           typical: float = 0.85):
    b = Builder(m.paving)
    rng = seeded("paving", name)
    for y0, y1 in course_heights(name, 0.0, length, typical):
        count = max(1, round(width / typical))
        weights = [rng.uniform(0.7, 1.3) for _ in range(count)]
        gone = [True] + [rng.random() < 0.025 for _ in weights] + [True]
        x = 0.0
        for k, weight in enumerate(weights):
            x0, x = x, x + weight * width / sum(weights)
            if gone[k + 1]:
                continue
            joints = {"-x": not gone[k], "+x": not gone[k + 2]}
            sunk = rng.uniform(-0.016, 0.012) - (0.03 if rng.random() < 0.08 else 0)
            lay(b, m.paving, (0.5 * (x0 + x), 0.5 * (y0 + y1), WALK - 0.08 + sunk),
                (x - x0 - 0.018, y1 - y0 - 0.018, 0.16), rng, 1.0, ("-z",),
                wobble=0.009, joints=[side for side, shut in joints.items() if shut])
    return b.mesh(f"Paving{name}")


def pool_wall(m: Materials, variant: str):
    b = Builder(m.blocks)
    rng = seeded("pool wall", variant)
    for z0, z1 in course_heights("pool", -POOL_DEPTH - 0.1, WALK - 0.08, 0.42):
        course(b, m.blocks, rng, -1.4, 1.4, z0, z1, 0.0, 0.3, 0.95,
               hidden=("+y",), joints=SEALED)
    plain_box(b, m.blocks, (-1.4, 0.08, -POOL_DEPTH - 0.1),
              (1.4, 0.2, WALK - 0.1))
    return b.mesh(f"PoolWall{variant}")


def coping(m: Materials, variant: str):
    b = Builder(m.paving)
    rng = seeded("coping", variant)
    course(b, m.paving, rng, -1.4, 1.4, WALK - 0.1, WALK + 0.09, -0.07, 0.5, 1.0,
           wear=1.3, backed=False, hidden=("-z",))
    return b.mesh(f"Coping{variant}")


def pool_step(m: Materials, variant: str):
    b = Builder(m.paving)
    rng = seeded("pool step", variant)
    course(b, m.paving, rng, -POOL_HALF_WIDTH, POOL_HALF_WIDTH, -0.42, 0.0, 0.0,
           0.66, 1.25, wear=1.4, backed=False, hidden=("-z",))
    return b.mesh(f"PoolStep{variant}")


RUBBLE = [(0.95, 0.55, 0.45), (0.7, 0.5, 0.4), (0.5, 0.42, 0.34), (1.25, 0.6, 0.42),
          (0.38, 0.3, 0.26), (0.24, 0.2, 0.16)]


def rubble(m: Materials):
    meshes = []
    for k, size in enumerate(RUBBLE):
        b = Builder(m.blocks)
        rng = seeded("rubble", k)
        b.solid(m.blocks, stone(size, rng, 1.8), Cut(rng.random(), rng.random()))
        meshes.append(b.mesh(f"Rubble{'ABCDEF'[k]}"))
    return meshes


# --- Courtyard --------------------------------------------------------------


def ground_height(x: float, y: float) -> float:
    beyond = max(abs(x) - 13.5, abs(y) - 15.0, 0.0)
    causeway = abs(x) < 3.0 and y < 0.0
    rise = 0.0 if causeway else min(beyond / 14.0, 1.0) ** 2 * 3.2
    bumps = (0.16 * math.sin(0.9 * x + 0.4 * y) + 0.12 * math.sin(0.5 * x - 1.3 * y))
    return WALK - 0.09 + rise + (0.0 if causeway else bumps * min(beyond / 3.0, 1.0))


def build_ground(m: Materials) -> None:
    def lines(low, high, *through):
        count = round((high - low) / 1.6)
        spread = [low + (high - low) * k / count for k in range(count + 1)]
        return sorted([v for v in spread
                       if min(abs(v - t) for t in through) > 0.6] + list(through))

    xs = lines(-30.0, 30.0, -POOL_HALF_WIDTH - 0.1, POOL_HALF_WIDTH + 0.1, -3.0, 3.0)
    ys = lines(-34.0, 30.0, POOL_NEAR - 0.1, POOL_FAR + 0.1)
    b = Builder(m.soil)
    rows = [[Vector((x, y, ground_height(x, y))) for x in xs] for y in ys]
    uvs = [[(x / TILE, y / TILE) for x in xs] for y in ys]
    b.grid(m.soil, rows, uvs)
    b.drop_triangles(lambda c: (abs(c[0]) < POOL_HALF_WIDTH + 0.1
                                and POOL_NEAR - 0.1 < c[1] < POOL_FAR + 0.1))
    place(b.mesh("JungleGround"), name="JungleGround")


def build_pool(m: Materials) -> None:
    b = Builder(m.mosaic)
    rng = seeded("mosaic")
    phase = rng.uniform(0.0, TAU)
    columns, lengths = 18, 28

    def settled(x, y):
        return -POOL_DEPTH + 0.02 * math.sin(1.1 * x + phase) * math.sin(0.8 * y)

    xs = [POOL_HALF_WIDTH * (2.0 * c / columns - 1.0) for c in range(columns + 1)]
    for turn, first in ((-1.0, 0), (1.0, lengths // 2)):
        points, uvs = [], []
        for r in range(first, first + lengths // 2 + 1):
            y = POOL_NEAR + POOL_LENGTH * r / lengths
            points.append([Vector((x, y, settled(x, y))) for x in xs])
            uvs.append([mosaic_uv(turn * x, turn * (y - POOL_CENTRE)) for x in xs])
        b.grid(m.mosaic, points, uvs)
    place(b.mesh("PoolFloor"), name="PoolFloor")

    walls = [pool_wall(m, v) for v in "AB"]
    copings = [coping(m, v) for v in "AB"]
    for k in range(5):
        y = POOL_NEAR + 1.4 + 2.8 * k
        for side in (-1.0, 1.0):
            at = (side * POOL_HALF_WIDTH, y, 0.0)
            pick = k if side > 0.0 else k + 1
            place(walls[pick % 2], at, -side * math.pi / 2)
            place(copings[pick % 2], at, -side * math.pi / 2)
    for k in range(4):
        place(walls[k % 2], (2.8 * (k - 1.5), POOL_FAR, 0.0))
    for k in range(3):
        place(copings[k % 2], (3.35 * (k - 1), POOL_FAR, 0.0),
              scale=(3.35 / 2.8, 1.0, 1.0))

    steps = [pool_step(m, v) for v in "AB"]
    rise = (WALK + POOL_DEPTH) / 7.0
    for k in range(7):
        place(steps[k % 2], (0.0, POOL_NEAR + 0.5 * (k + 1), WALK + 0.02 - rise * k),
              yaw=math.pi)


def build_paving(m: Materials) -> None:
    patches = [paving(m, v, 4.1, 3.0) for v in "ABC"]
    for side in (-1, 1):
        for column_index in range(2):
            for k in range(BAYS):
                pick = patches[(k * 2 + column_index + (side > 0)) % 3]
                x = POOL_HALF_WIDTH + 0.42 + 3.9 * column_index
                y = -COURT_HALF_LENGTH + BAY * k
                if side > 0:
                    place(pick, (x, y, 0.0))
                else:
                    place(pick, (-x, y + BAY, 0.0), yaw=math.pi)
    place(paving(m, "Forecourt", 9.8, 7.3, 1.12), (-4.9, -12.3, 0.0))
    place(paving(m, "ShrineStep", 9.8, 0.75, 0.8), (-4.9, POOL_FAR + 0.45, 0.0))
    causeway = paving(m, "Causeway", 3.9, 4.5, 1.0)
    for k in range(3):
        place(causeway, (-1.95 + 0.06 * k, -16.8 - 4.5 * k, 0.0))


def build_reliefs(m: Materials):
    """A function that hangs a framed relief on a wall face at (x, y)."""
    frame = relief_frame(m)
    panels = [relief_panel(m, k) for k in range(4)]
    count = 0

    def hang(x, y, yaw, lift=0.0):
        nonlocal count
        out = Matrix.Rotation(yaw, 3, "Z") @ Vector((0.0, -1.0, 0.0))
        place(panels[count % 4], Vector((x, y, lift)) + 0.045 * out, yaw,
              name=f"ReliefPanel_{count + 1:02}")
        place(frame, Vector((x, y, lift)) + 0.03 * out, yaw)
        count += 1

    return hang


def build_colonnades(m: Materials, hang) -> None:
    arches = {v: arch_bay(m, v) for v in "AB"}
    arches["R"] = arch_bay(m, "Ruin", ruined=True)
    walls = {v: wall_bay(m, v, True) for v in "AB"}
    walls["R"] = wall_bay(m, "RuinLow", False,
                          lambda x: 2.3 + 0.7 * math.sin(1.7 * x + 0.6))
    walls["S"] = wall_bay(m, "RuinSlope", False, lambda x: 3.5 - 0.95 * x)
    roofs = {"A": roof_bay(m, "A", (0, 1, 2)), "B": roof_bay(m, "B", (0, 1, 2)),
             "H": roof_bay(m, "Holed", (0, 2)), "E": roof_bay(m, "Edge", (2,))}
    columns = {v: column(m, v) for v in "AB"}
    columns["R"] = column(m, "BrokenTall", 2.15)
    top = merlon(m)
    rng = seeded("colonnade")

    # One letter a bay, from the gateway to the shrine; "-" is gone. The
    # lower case letter turns the module round.
    west = {"arch": "ABABBABA", "wall": "ABBABAAB", "roof": "ABAHBABA",
            "column": "ABABAABAB"}
    east = {"arch": "BAR-rABA", "wall": "BASRRsBA", "roof": "AE----HB",
            "column": "BABARBABA"}

    for side, plan in ((-1.0, west), (1.0, east)):
        yaw = -side * math.pi / 2
        x = side * COURT_HALF_WIDTH
        back = side * (COURT_HALF_WIDTH + GALLERY_DEPTH)
        # Along a module's own x, the way it runs down the court.
        along = -side

        for k in range(BAYS):
            y = -COURT_HALF_LENGTH + BAY * (k + 0.5)
            kind = plan["arch"][k]
            if kind != "-":
                leftmost = kind.isupper() == (along > 0.0)
                turned = kind.upper() == "R" and not leftmost
                place(arches[kind.upper()], (x, y, 0.0),
                      yaw + (math.pi if turned else 0.0))
            kind = plan["wall"][k]
            swap = kind.upper() == "S" and kind.isupper() != (along > 0.0)
            offset = side * WALL_THICKNESS if swap else 0.0
            place(walls[kind.upper()], (back + offset, y, 0.0),
                  yaw + (math.pi if swap else 0.0))
            if kind in "AB":
                hang(back, y, yaw)
            kind = plan["roof"][k]
            if kind != "-":
                place(roofs[kind.upper()], (x, y, 0.0), yaw)
            for half in (-0.75, 0.75):
                if plan["arch"][k] in "AB" and rng.random() < 0.8:
                    place(top, (x - side * 0.2, y + half, FRIEZE + 0.58),
                          yaw + rng.uniform(-0.06, 0.06),
                          (rng.uniform(-0.03, 0.03), rng.uniform(-0.03, 0.03)))

        for k in range(BAYS + 1):
            place(columns[plan["column"][k]],
                  (x, -COURT_HALF_LENGTH + BAY * k, WALK),
                  yaw + rng.choice((0.0, 0.5, 1.0, 1.5)) * math.pi)

    b = Builder(m.blocks)
    b.solid(m.blocks, stone((1.0, 3.2, 0.24), seeded("fallen slab"), 1.8))
    fallen = b.mesh("FallenSlab")
    place(fallen, (10.9, -0.6, 1.5), -math.pi / 2, (0.72, 0.0))
    place(fallen, (8.7, 0.6, 0.95), 0.9, (0.24, 0.1))
    place(fallen, (11.0, 3.6, 1.35), -1.9, (0.62, 0.0))


def build_end_walls(m: Materials, hang) -> None:
    solid = wall_bay(m, "C", False)
    for side in (-1.0, 1.0):
        place(solid, (side * 7.9, 12.3, 0.0))
        place(solid, (side * 10.9, 12.3, 0.0))
        for x in (6.2, 9.2, 12.2):
            place(solid, (side * x, -12.35, 0.0), yaw=math.pi)
        for x in (6.4, 10.7):
            hang(side * x, -12.29, math.pi)


# --- Gateway ----------------------------------------------------------------


def gate_block(m: Materials, name: str, bottom: float, top: float, limit=None):
    """A pier PIER_WIDTH by PIER_DEPTH about the origin."""
    b = Builder(m.blocks)
    rng = seeded("gate", name)
    w, d = 0.5 * PIER_WIDTH, 0.5 * PIER_DEPTH
    for index, (z0, z1) in enumerate(course_heights(name, bottom, top, 0.6)):
        flare = 0.1 * max(0.0, 1.0 - (z0 - 0.2) / 1.6)

        def keep(x, z, x0, x1):
            return limit is None or z < limit(x) + rng.uniform(-0.25, 0.25)

        split = 0.12 if index % 2 else -0.12
        joints = SEALED if limit is None else ()
        inner = ("+y", "-y") if limit is None else ("", "")
        course(b, m.blocks, rng, -w - flare, w + flare, z0, z1, -d - flare, split,
               0.95, keep, 1.35, backed=False, roughness=0.025,
               joints=(*joints, inner[0]))
        course(b, m.blocks, rng, -w - flare, w + flare, z0, z1, split, d + flare,
               0.95, keep, 1.35, backed=False, roughness=0.025,
               joints=(*joints, inner[1]))
    if limit is None:
        plain_box(b, m.blocks, (0.12 - w, 0.12 - d, bottom),
                  (w - 0.12, d - 0.12, top - 0.1))
    return b.mesh(name)


def build_gateway(m: Materials, hang) -> None:
    x = GATE_HALF_OPENING + 0.5 * PIER_WIDTH
    pier = gate_block(m, "GatePier", 0.1, GATE_SPRING)
    place(pier, (-x, GATE_Y, 0.0))
    place(pier, (x, GATE_Y, 0.0), yaw=math.pi)
    place(gate_block(m, "GateTopWest", GATE_SPRING + 0.26, 8.7,
                     lambda u: 8.5 - 0.9 * max(0.0, -u)), (-x, GATE_Y, 0.0))
    place(gate_block(m, "GateTopEast", GATE_SPRING + 0.26, 7.3,
                     lambda u: 6.0 + 0.75 * u), (x, GATE_Y, 0.0))

    b = Builder(m.blocks, m.carved, m.glyph, m.gold)
    rng = seeded("gate arch")
    depth = 0.62
    centre = GATE_SPRING + 0.2
    outer = GATE_HALF_OPENING + depth - 0.06
    voussoirs(b, m.carved, rng, centre, GATE_HALF_OPENING, depth, -0.85, 0.85, 13,
              lambda k: k >= 5 or k < 2)

    def around(u, z):
        away = Vector((u, 0.0, z - centre)).normalized()
        return [(-away, -(outer + away.z * centre))]

    def keep(u, z, u0, u1):
        return (math.hypot(u0, z + 0.2 - centre) > outer + 0.1
                and u < 0.5 - 0.75 * (z - 7.0))

    for z0, z1 in course_heights("gate spandrel", centre, 8.7, 0.5):
        course(b, m.blocks, rng, -GATE_HALF_OPENING, 1.0, z0, z1, -0.75, 0.75, 0.8,
               keep, 1.3, planes=around, backed=False)

    for side in (-1.0, 1.0):
        for y0, y1 in ((-0.5 * PIER_DEPTH - 0.14, 0.0), (0.0, 0.5 * PIER_DEPTH + 0.14)):
            low = min(side * (GATE_HALF_OPENING - 0.12),
                      side * (GATE_HALF_OPENING + PIER_WIDTH + 0.14))
            course(b, m.carved, rng, low, low + PIER_WIDTH + 0.26, GATE_SPRING,
                   GATE_SPRING + 0.27, y0, y1, 1.1, wear=1.3, backed=False)
        glyph_strip(b, m, side * x - 1.2, side * x + 1.2,
                    -0.5 * PIER_DEPTH - 0.05, GATE_SPRING - 0.36, 0.25)
    place(b.mesh("GateArch"), (0.0, GATE_Y, 0.0), name="GateArch")

    for side in (-1.0, 1.0):
        hang(side * x, GATE_Y - 0.5 * PIER_DEPTH - 0.05, 0.0, 0.9)
        hang(side * x, GATE_Y + 0.5 * PIER_DEPTH + 0.05, math.pi, 0.9)


# --- Shrine -----------------------------------------------------------------

# (half width, y of the face, bottom, top)
TIERS = [(6.7, 10.0, 0.2, 1.8), (5.7, 10.7, 1.8, 3.5), (4.6, 11.4, 3.5, 5.2),
         (3.3, 12.0, 5.2, 6.9)]
SHRINE_BACK = 13.4
STAIR_X = 3.35


def build_shrine(m: Materials) -> None:
    b = Builder(m.blocks, m.carved, m.glyph, m.gold)
    rng = seeded("shrine")

    for index, (half, face, z0, z1) in enumerate(TIERS):
        behind_mask = 1.3 if index == 0 else 1.75

        def keep(x, z, x0, x1):
            return max(abs(x0), abs(x1)) > behind_mask or index == 3

        body = z1 - 0.2
        band = body - 0.29
        for low, high in course_heights(f"tier{index}", z0, body, 0.5):
            course(b, m.blocks, rng, -half, half, low, high, face, face + 0.4, 1.0,
                   keep, 1.1, backed=False, hidden=("+y",), joints=SEALED)
            for side in (-1.0, 1.0):
                for y0, y1 in ((face + 0.4, face + 1.25), (face + 1.25, SHRINE_BACK)):
                    middle = 0.5 * (y0 + y1)
                    if y1 - y0 < 0.3:
                        continue
                    lay(b, m.blocks, (side * (half - 0.2), middle, 0.5 * (low + high)),
                        (0.4, y1 - y0 - 0.012, high - low - 0.012), rng, 1.1,
                        ("-x" if side > 0.0 else "+x",),
                        joints=("-y", "+y", "-z", "+z"))
        plain_box(b, m.blocks, (0.1 - half, face + 0.12, z0),
                  (half - 0.1, SHRINE_BACK - 0.1, body - 0.05))

        tread = TIERS[index + 1][1] + 0.15 if index < 3 else SHRINE_BACK
        course(b, m.carved, rng, -half - 0.14, half + 0.14, body, z1, face - 0.16,
               tread, 1.15, wear=1.2, backed=False, hidden=("+y",))
        for side in (-1.0, 1.0):
            inner = 1.95 if index < 3 else 0.0
            ends = sorted((side * inner, side * (half - 0.06)))
            glyph_strip(b, m, *ends, face - 0.045, band, 0.25)
            for z in (band - 0.03, band + 0.25):
                plain_box(b, m.gold, (ends[0], face - 0.06, z),
                          (ends[1], face + 0.05, z + 0.03))

    for low, high in course_heights("mask pier", 1.8, 6.5, 0.5):
        for side in (-1.0, 1.0):
            lay(b, m.blocks, (side * 1.0, 11.2, 0.5 * (low + high)),
                (1.95, 1.15, high - low - 0.012), rng, 1.1)

    for low, high in course_heights("mask foot", 0.2, 2.05, 0.46):
        course(b, m.carved, rng, -1.35, 1.35, low, high, 9.62, 10.6, 0.9,
               wear=1.0, backed=False)
    course(b, m.carved, rng, -1.55, 1.55, 2.05, 2.27, 9.45, 10.7, 1.0, wear=0.9,
           backed=False)
    glyph_strip(b, m, -1.25, 1.25, 9.575, 1.68, 0.25)
    place(b.mesh("Shrine"), name="Shrine")

    stair = Builder(m.carved)
    rng = seeded("shrine stair")
    count, run = 9, 0.2
    rise = (TIERS[1][3] - WALK) / count
    for k in range(count):
        y = 9.0 + run * k
        course(stair, m.carved, rng, -0.68, 0.68, WALK - 0.1 + rise * k,
               WALK + rise * (k + 1), y, y + 0.55, 0.8, wear=1.3, backed=False,
               hidden=("+y",))
    slope = math.atan2(rise, run)
    length = math.hypot(rise * count, run * count)
    for side in (-1.0, 1.0):
        centre = (side * 0.82, 9.0 + 0.5 * run * count + 0.1,
                  WALK + 0.5 * rise * count + 0.05)
        lay(stair, m.carved, centre, (0.27, length, 0.5), rng, 1.3,
            turn=(slope, 0.0, 0.0))
        lay(stair, m.carved, (side * 0.82, 9.02, WALK + 0.24), (0.36, 0.42, 0.55),
            rng, 1.2)
    flight = stair.mesh("ShrineStair")
    place(flight, (-STAIR_X, 0.0, 0.0))
    place(flight, (STAIR_X, 0.0, 0.0))

    crest = bpy.data.meshes["Merlon"]
    for x in (-2.7, -1.6, 1.6, 2.7):
        place(crest, (x, 12.25, 6.88), scale=(1.15, 1.0, 1.3))


def build_braziers(m: Materials) -> None:
    b = Builder(m.bronze, m.gold, m.carved)
    rng = seeded("brazier")
    for size, z0, z1 in ((1.0, 0.0, 0.26), (0.74, 0.26, 0.82), (0.9, 0.82, 1.0)):
        lay(b, m.carved, (0.0, 0.0, 0.5 * (z0 + z1)), (size, size, z1 - z0), rng, 1.0)

    def lobed(angle, z):
        return 1.0 + (0.045 * abs(math.cos(6.0 * angle)) if 1.52 < z < 1.92 else 0.0)

    bowl = [(0.0, 1.0), (0.3, 1.0), (0.3, 1.05), (0.2, 1.09), (0.1, 1.17), (0.085, 1.25),
            (0.14, 1.29), (0.15, 1.33), (0.09, 1.38), (0.1, 1.44), (0.22, 1.5),
            (0.38, 1.6), (0.48, 1.74), (0.52, 1.88), (0.56, 1.94), (0.6, 1.95),
            (0.6, 2.0), (0.55, 2.01), (0.5, 1.96), (0.42, 1.84), (0.0, 1.78)]
    b.turned(m.bronze, bowl, 48, lobed)
    for radius, z, thick in ((0.6, 1.975, 0.028), (0.155, 1.31, 0.02)):
        ring = [(radius + thick * math.sin(TAU * k / 8), z - thick * math.cos(TAU * k / 8))
                for k in range(9)]
        b.turned(m.gold, ring, 48)
    for k in range(3):
        turn = Matrix.Rotation(TAU * k / 3 + math.pi / 2, 4, "Z")
        horn = turn @ Matrix.Translation((0.57, 0.0, 1.78)) @ Matrix.Rotation(0.5, 4, "Y")
        b.turned(m.bronze, [(0.0, -0.2), (0.05, -0.16), (0.07, 0.0), (0.06, 0.16),
                            (0.03, 0.34), (0.0, 0.42)], 12, matrix=horn)
    brazier = b.mesh("Brazier")

    for side, name in ((-1.0, "Left"), (1.0, "Right")):
        place(brazier, (side * BRAZIER.x, BRAZIER.y, WALK), name=f"Brazier{name}Bowl")
        empty(f"Brazier{name}", (side * BRAZIER.x, BRAZIER.y, WALK + 1.9))


# --- Guardian ---------------------------------------------------------------


def smooth_min(a, b, k: float):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0.0, 1.0)
    return b * (1.0 - h) + a * h - k * h * (1.0 - h)


def smooth_max(a, b, k: float):
    return -smooth_min(-a, -b, k)


def ellipsoid(p, centre, radii):
    q = [(p[k] - centre[k]) / radii[k] for k in range(3)]
    near = np.sqrt(q[0] ** 2 + q[1] ** 2 + q[2] ** 2) + 1e-9
    slope = np.sqrt(sum((q[k] / radii[k]) ** 2 for k in range(3))) + 1e-9
    return near * (near - 1.0) / slope


def capsule(p, a, b, ra: float, rb: float):
    ab = [b[k] - a[k] for k in range(3)]
    t = sum((p[k] - a[k]) * ab[k] for k in range(3)) / sum(v * v for v in ab)
    t = np.clip(t, 0.0, 1.0)
    return (np.sqrt(sum((p[k] - a[k] - ab[k] * t) ** 2 for k in range(3)))
            - (ra + (rb - ra) * t))


def round_box(p, centre, half, radius: float):
    q = [np.abs(p[k] - centre[k]) - half[k] + radius for k in range(len(half))]
    outside = np.sqrt(sum(np.maximum(v, 0.0) ** 2 for v in q))
    inside = q[0]
    for v in q[1:]:
        inside = np.maximum(inside, v)
    return outside + np.minimum(inside, 0.0) - radius


def value_noise(p, scale: float, seed: int):
    lattice = np.random.default_rng(seed).uniform(-1.0, 1.0, (32, 32, 32))
    q = [v / scale + 64.0 for v in p]
    cell = [np.floor(v).astype(int) for v in q]
    t = [v - c for v, c in zip(q, cell)]
    t = [v * v * (3.0 - 2.0 * v) for v in t]
    total = 0.0
    for i in (0, 1):
        for j in (0, 1):
            for k in (0, 1):
                weight = ((t[0] if i else 1.0 - t[0]) * (t[1] if j else 1.0 - t[1])
                          * (t[2] if k else 1.0 - t[2]))
                total = total + weight * lattice[(cell[0] + i) % 32,
                                                 (cell[1] + j) % 32,
                                                 (cell[2] + k) % 32]
    return total


def guardian_field(x, u, d):
    """x across, u up and d out of the wall, in the mask's own units."""
    side = np.abs(x)
    p = (side, u, d)
    jaw = 1.0 + 0.2 * np.clip((-u - 0.4) / 1.5, 0.0, 1.0)

    field = round_box((side * jaw, u, d), (0.0, -0.1, 0.0), (1.42, 1.8, 0.82), 0.5)
    field = smooth_min(field, ellipsoid(p, (0.0, -0.1, 0.3), (1.2, 1.55, 0.78)), 0.25)

    # Brow, cheeks and nose.
    slanted = u - 0.4 - 0.24 * (side - 0.7)
    eye = (side, slanted, d)
    cheek = capsule(p, (0.62, -0.3, 0.86), (1.24, 0.02, 0.62), 0.24, 0.2)
    field = smooth_min(field, cheek, 0.16)
    field = smooth_max(field, -ellipsoid(eye, (0.7, 0.0, 1.2), (0.5, 0.31, 0.5)), 0.05)
    brow = capsule(p, (0.13, 0.56, 1.17), (0.78, 0.8, 1.12), 0.16, 0.19)
    brow = smooth_min(brow, capsule(p, (0.78, 0.8, 1.12), (1.36, 1.06, 0.72),
                                    0.19, 0.1), 0.05)
    field = smooth_min(field, brow, 0.04)
    furrow = capsule(p, (0.085, 0.62, 1.36), (0.13, 1.02, 1.16), 0.045, 0.03)
    field = smooth_max(field, -furrow, 0.04)
    nose = capsule(p, (0.0, 0.66, 1.08), (0.0, -0.14, 1.32), 0.15, 0.25)
    nose = smooth_min(nose, ellipsoid(p, (0.27, -0.2, 1.14), (0.21, 0.18, 0.24)), 0.07)
    field = smooth_min(field, nose, 0.07)
    field = smooth_max(field, -ellipsoid(p, (0.17, -0.35, 1.3), (0.1, 0.09, 0.14)), 0.03)

    # Eyes: a ball in a socket between carved lids.
    field = smooth_min(field, ellipsoid(eye, (0.7, 0.0, 0.76), (0.46, 0.3, 0.2)), 0.05)
    lid = np.sqrt(((side - 0.7) / 0.47) ** 2 + (slanted / 0.265) ** 2)
    lid = np.sqrt(((lid - 1.0) * 0.31) ** 2 + (d - 0.97 + 0.3 * (side - 0.7) ** 2) ** 2)
    heavy = 0.055 + 0.05 * np.clip(slanted / 0.2, 0.0, 1.0)
    field = smooth_min(field, lid - heavy, 0.025)

    # A square snarl, its corners drawn down.
    drawn = u + 0.16 * (side / 0.8) ** 2
    mouth = round_box((side, drawn), (0.0, -0.98), (0.82, 0.37), 0.18)
    lips = np.sqrt(mouth ** 2 + ((d - 0.98) * 0.8) ** 2) - 0.13
    field = smooth_min(field, lips, 0.07)
    field = smooth_max(field, -np.maximum(mouth + 0.03, -0.35 - d), 0.04)

    # A fold cut round the jaw, as a carver would mark a snarl.
    jowl = np.clip((side - 0.4) / 0.4, 0.0, 1.0) * np.clip(-u / 0.35, 0.0, 1.0)
    field = field + 0.08 * jowl * np.exp(-((mouth - 0.33) / 0.075) ** 2)

    for centre in (0.14, 0.42):
        tooth = round_box(p, (centre, -0.73, 0.93), (0.125, 0.17, 0.1), 0.05)
        field = np.minimum(field, tooth)
    field = np.minimum(field, capsule(p, (0.68, -0.72, 1.0), (0.6, -1.34, 1.14),
                                      0.125, 0.025))
    field = np.minimum(field, capsule(p, (0.52, -1.4, 0.98), (0.57, -1.02, 1.04),
                                      0.09, 0.02))

    # The tongue is the spout.
    droop = u + 0.1 * np.maximum(d - 1.1, 0.0) ** 2
    tongue = round_box((side, droop, d), (0.0, -1.32, 0.7), (0.36, 0.1, 1.16), 0.08)
    channel = np.sqrt((side * 0.62) ** 2 + (droop + 1.13) ** 2) - 0.155
    field = np.minimum(field, smooth_max(tongue, -channel, 0.03))

    # Chin and the ribs of its beard.
    chin = round_box(p, (0.0, -1.86, 0.55), (0.62, 0.3, 0.5), 0.18)
    chin = chin + 0.022 * np.cos(side * 24.0) * np.clip((-u - 1.6) / 0.15, 0.0, 1.0)
    field = smooth_min(field, chin, 0.08)

    # Ears, their spools and pendants.
    field = smooth_min(field, round_box(p, (1.55, 0.05, 0.25), (0.3, 0.85, 0.34), 0.14),
                       0.08)
    q = np.sqrt((side - 1.95) ** 2 + (u + 0.08) ** 2)
    spool = round_box((q, d), (0.0, 0.42), (0.54, 0.26), 0.06)
    spool = smooth_max(spool, -(np.sqrt((q - 0.33) ** 2 + (d - 0.7) ** 2) - 0.095), 0.03)
    field = np.minimum(field, spool)
    tassel = round_box(p, (1.95, -1.16, 0.34), (0.21, 0.56, 0.17), 0.06)
    tassel = tassel + 0.022 * np.cos(u * 26.0)
    field = np.minimum(field, tassel)

    # Headband between two ropes.
    band = round_box(p, (0.0, 1.5, 0.15), (1.72, 0.28, 0.92), 0.08)
    field = smooth_min(field, band, 0.04)
    for height in (1.22, 1.8):
        twist = 0.016 * np.sin(30.0 * side + 14.0 * (u - height) + 10.0 * d)
        rope = np.sqrt((u - height) ** 2 + (d - 1.03) ** 2) - 0.09 - twist
        field = np.minimum(field, np.maximum(rope, side - 1.74))

    # Age: worn by rain, bitten here and there, and cracked.
    q = (x, u, d)
    field = field + 0.016 * value_noise(q, 0.32, 11) + 0.008 * value_noise(q, 0.12, 12)
    bitten = value_noise(q, 0.4, 13)
    field = field + 0.12 * np.clip(bitten - 0.62, 0.0, 1.0)
    crack = np.abs(value_noise(q, 0.85, 14))
    where = np.clip(value_noise(q, 1.7, 15) * 2.0, 0.0, 1.0)
    return field + 0.035 * where * np.exp(-(crack / 0.028) ** 2)


def surface_nets(field, origin, voxel: float):
    """Points, quads and normals of the zero level of a sampled field."""
    solid = field < 0.0
    shape = np.array(field.shape)
    cells = tuple(shape - 1)
    total = np.zeros(cells + (3,))
    count = np.zeros(cells)
    corners = [(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)]

    def corner(values, c):
        return values[c[0]:cells[0] + c[0], c[1]:cells[1] + c[1], c[2]:cells[2] + c[2]]

    for a in corners:
        for axis in range(3):
            if a[axis] == 1:
                continue
            b = tuple(1 if n == axis else a[n] for n in range(3))
            fa, fb = corner(field, a), corner(field, b)
            crossing = corner(solid, a) != corner(solid, b)
            t = np.where(crossing, fa / np.where(crossing, fa - fb, 1.0), 0.0)
            for n in range(3):
                total[..., n] += crossing * (a[n] + (t if n == axis else 0.0))
            count += crossing

    active = count > 0
    number = np.full(cells, -1)
    number[active] = np.arange(int(active.sum()))
    where = np.argwhere(active)
    grid_points = where + total[active] / count[active][:, None]

    quads = []
    for axis in range(3):
        o1, o2 = (axis + 1) % 3, (axis + 2) % 3
        low = [slice(None)] * 3
        high = [slice(None)] * 3
        low[axis], high[axis] = slice(0, -1), slice(1, None)
        crossing = solid[tuple(low)] != solid[tuple(high)]
        edges = np.argwhere(crossing)
        inner = ((edges[:, o1] > 0) & (edges[:, o2] > 0)
                 & (edges[:, o1] < shape[o1] - 1) & (edges[:, o2] < shape[o2] - 1))
        edges = edges[inner]
        inward = solid[tuple(low)][tuple(edges.T)]
        ring = []
        for s1, s2 in ((-1, -1), (0, -1), (0, 0), (-1, 0)):
            cell = edges.copy()
            cell[:, o1] += s1
            cell[:, o2] += s2
            ring.append(number[tuple(cell.T)])
        ring = np.stack(ring, axis=1)
        quads.append(np.where(inward[:, None], ring, ring[:, ::-1]))

    return origin + grid_points * voxel, np.concatenate(quads)


def field_normals(field, origin, voxel: float, points):
    gradient = np.stack(np.gradient(field), axis=-1)
    t = np.clip((points - origin) / voxel, 0.0, np.array(field.shape) - 1.001)
    base = np.floor(t).astype(int)
    t = t - base
    normals = np.zeros_like(points)
    for c in ((i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)):
        weight = np.prod([t[:, n] if c[n] else 1.0 - t[:, n] for n in range(3)], axis=0)
        normals += weight[:, None] * gradient[base[:, 0] + c[0], base[:, 1] + c[1],
                                              base[:, 2] + c[2]]
    return normals / (np.linalg.norm(normals, axis=1)[:, None] + 1e-12)


def decimated(points, quads, ratio: float):
    """Fewer triangles where the surface is smooth."""
    mesh = bpy.data.meshes.new("Dense")
    mesh.from_pydata(points.tolist(), [], quads.tolist())
    obj = bpy.data.objects.new("Dense", mesh)
    bpy.context.scene.collection.objects.link(obj)
    modifier = obj.modifiers.new("Decimate", "DECIMATE")
    modifier.ratio = ratio
    modifier.use_collapse_triangulate = True
    result = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    fewer = np.array([tuple(vertex.co) for vertex in result.vertices])
    triangles = np.array([tuple(face.vertices) for face in result.polygons])
    bpy.data.objects.remove(obj)
    bpy.data.meshes.remove(mesh)
    return fewer, triangles


def guardian_mask(m: Materials):
    low, high = np.array((-2.8, -2.3, -0.4)), np.array((2.8, 2.1, 2.05))
    steps = np.ceil((high - low) / GUARDIAN_VOXEL).astype(int) + 1
    axes = [low[k] + GUARDIAN_VOXEL * np.arange(steps[k]) for k in range(3)]
    field = guardian_field(*np.meshgrid(*axes, indexing="ij"))
    points, quads = surface_nets(field, low, GUARDIAN_VOXEL)

    quads = quads[(points[quads][:, :, 2] > -0.12).all(axis=1)]
    used = np.unique(quads)
    renumbered = np.full(len(points), -1)
    renumbered[used] = np.arange(len(used))
    points, triangles = decimated(points[used], renumbered[quads], GUARDIAN_DETAIL)
    normals = field_normals(field, low, GUARDIAN_VOXEL, points)

    def to_scene(values):
        return np.stack((values[:, 0], -values[:, 2], values[:, 1]), axis=1)

    points = to_scene(points) * GUARDIAN_SCALE
    normals = to_scene(normals)
    b =Builder(m.carved, m.gold, m.glyph)
    b.points = [tuple(p) for p in points.tolist()]
    shades = [tuple(n) for n in normals.tolist()]

    for triangle in triangles.tolist():
        facing = [sum(shades[i][n] for i in triangle) for n in range(3)]
        # Seen from the front wherever that stretches less than about twice.
        facing[1] *= 1.8
        b.triangle(0, triangle, [box_uv(b.points[i], facing) for i in triangle],
                   [shades[i] for i in triangle])

    return b


def plume(m: Materials, name: str, length: float):
    """A carved feather standing on the origin, its face towards -y."""
    b = Builder(m.carved, m.gold)
    length *= GUARDIAN_SCALE
    rows, uvs = [], []
    across = [-1.0, -0.8, -0.5, -0.2, -0.09, 0.0, 0.09, 0.2, 0.5, 0.8, 1.0]
    count = round(length / 0.075)

    for r in range(count + 1):
        t = r / count
        z = length * t
        tip = math.sqrt(max(0.0, 1.0 - max(0.0, (t - 0.86) / 0.14) ** 2))
        half = (0.1 + 0.2 * t * length / 2.3) * max(tip, 0.02)
        row = []
        for a in across:
            rib = 0.045 if abs(a) < 0.05 else (0.03 if abs(a) < 0.1 else 0.0)
            barb = 0.02 * (r % 2) if 0.15 < abs(a) < 0.9 else 0.0
            front = 0.12 * (1.0 - 0.45 * a * a) + rib - barb
            sweep = z - 0.35 * half * abs(a) * (1.0 - t)
            row.append(Vector((half * a, -front * (0.5 + 0.5 * tip), sweep)))
        for a in (1.0, -1.0):
            row.append(Vector((half * a, 0.05, z)))
        rows.append(row)
        columns = [p.x for p in row[:11]] + [half + 0.1, 3.0 * half + 0.1,
                                            3.0 * half + 0.2]
        uvs.append([(x / TILE, z / TILE) for x in columns])

    b.grid(m.carved, rows, uvs, wrap=True)
    eye = (Matrix.Translation((0.0, -0.13, length * 0.86))
           @ Matrix.Rotation(math.pi / 2, 4, "X"))
    radius = 0.3 * (0.1 + 0.2 * length / 2.3)
    b.turned(m.gold, [(radius, -0.02), (radius, 0.02), (0.75 * radius, 0.045),
                      (0.0, 0.06)], 14, matrix=eye)
    return b.mesh(f"Plume{name}")


def build_guardian(m: Materials) -> None:
    b = guardian_mask(m)
    s = GUARDIAN_SCALE

    def facing(x, u, d, lean=0.0):
        """A frame at the mask's (x, u, d) whose z points out of the wall."""
        return (Matrix.Translation((x * s, -d * s, u * s))
                @ Matrix.Rotation(lean, 4, "Z") @ Matrix.Rotation(math.pi / 2, 4, "X"))

    def dome(radius, height):
        return [(radius * math.cos(k * math.pi / 12), height * math.sin(k * math.pi / 12))
                for k in range(7)]

    def ring(radius, thick):
        return [(radius + thick * math.sin(TAU * k / 8), -thick * math.cos(TAU * k / 8))
                for k in range(9)]

    for side in (-1.0, 1.0):
        eye = facing(side * 0.66, 0.42, 0.945, side * 0.05)
        b.turned(m.gold, ring(0.185, 0.035), 28, matrix=eye)
        b.turned(m.glyph, dome(0.165, 0.08), 28, matrix=eye)
        b.turned(m.gold, dome(0.22, 0.13), 28, matrix=facing(side * 1.95, -0.08, 0.68))
        for k in range(4):
            at = facing(side * (0.5 + 0.34 * k), 1.51, 1.06)
            rng = seeded("headband", k, side)
            b.solid(m.glyph, moved(stone((0.25, 0.32, 0.1), rng, 0.8, ("-z",)), at))

    jewel = facing(0.0, 1.51, 1.08)
    b.turned(m.gold, ring(0.34, 0.06), 36, matrix=jewel)
    b.turned(m.gold, ring(0.2, 0.035), 28, matrix=jewel @ Matrix.Translation((0, 0, 0.08)))
    b.turned(m.gold, [(0.32, -0.04), (0.3, 0.05), (0.2, 0.06)], 36, matrix=jewel)
    b.turned(m.glyph, dome(0.18, 0.17), 28,
             matrix=jewel @ Matrix.Translation((0, 0, 0.05)))
    place(b.mesh("Guardian"), GUARDIAN, name="Guardian")

    step = 14.5
    tall, short = plume(m, "Tall", 2.0), plume(m, "Short", 1.2)
    for mesh, root, depth, angles in (
            (tall, 0.7, 0.12, [step * k for k in range(-7, 8)]),
            (short, 0.6, 0.42, [step * (k + 0.5) for k in range(-7, 7)])):
        for index, degrees in enumerate(angles):
            rng = seeded(mesh.name, index)
            angle = math.radians(degrees + rng.uniform(-0.8, 0.8))
            fan = Vector((math.sin(angle), 0.0, math.cos(angle)))
            at = Vector((0.0, -depth - 0.02 * (index % 2), 1.1)) + root * fan
            length = 1.0 - 0.0016 * abs(degrees) + rng.uniform(-0.02, 0.02)
            place(mesh, GUARDIAN + s * at, tilt=(0.07 + rng.uniform(-0.02, 0.02), angle),
                  scale=(1.0, 1.0, length))

    lip = GUARDIAN + s * Vector((0.0, -SPOUT_REACH, SPOUT_HEIGHT))
    empty("WaterfallSource", lip,
          eacpWaterfall={"width": SPOUT_WIDTH, "drop": lip.z})


# --- Ruins ------------------------------------------------------------------


def build_ruins(m: Materials) -> None:
    stones = rubble(m)
    rng = seeded("ruins")

    def heap(x, y, base, spread, count, largest=0):
        """Big stones low and wide apart, small ones between and on top."""
        settled = []
        for k in range(count):
            pick = min(largest + k * (len(stones) - largest) // count,
                       len(stones) - 1)
            angle = rng.uniform(0.0, TAU)
            reach = spread * math.sqrt(rng.random()) * (0.75 if k % 3 else 1.0)
            px, py = x + reach * math.cos(angle), y + reach * math.sin(angle) * 1.2
            size = RUBBLE[pick]
            under = [top for qx, qy, radius, top in settled
                     if math.hypot(px - qx, py - qy) < radius]
            floor = max(under, default=base)
            tilt = 0.3 if under else 0.1
            place(stones[pick], (px, py, floor + 0.42 * size[2]),
                  rng.uniform(0.0, TAU),
                  (rng.uniform(-tilt, tilt), rng.uniform(-tilt, tilt)))
            settled.append((px, py, 0.4 * size[0], floor + 0.85 * size[2]))

    heap(9.4, -1.5, WALK, 1.6, 26)
    heap(11.0, -3.6, WALK, 1.2, 14, 1)
    heap(10.6, 1.8, WALK, 1.3, 15, 1)
    heap(13.6, -1.6, WALK, 1.5, 14)
    heap(7.0, -1.2, WALK, 0.9, 7, 3)
    heap(3.0, -14.9, WALK, 0.8, 9, 1)
    heap(1.7, -11.6, WALK, 0.6, 6, 2)
    heap(-6.6, -11.2, WALK, 0.6, 6, 2)
    heap(-7.7, 10.6, WALK, 0.7, 8, 2)
    heap(7.9, 10.8, WALK, 0.6, 7, 2)
    heap(3.6, -0.9, -POOL_DEPTH, 0.8, 12)
    heap(-3.3, 1.9, -POOL_DEPTH, 0.9, 10)
    heap(2.7, 6.4, -POOL_DEPTH, 0.8, 8, 1)

    drowned = {"stump": column(m, "BrokenShort", 1.35),
               "tall": bpy.data.meshes["ColumnBrokenTall"],
               "whole": bpy.data.meshes["ColumnA"],
               "piece": column(m, "Fallen", 2.4, plinth=False)}
    # In the pool the columns stand on drums, so that they clear the water.
    drum = Builder(m.carved)
    rng = seeded("drum")
    lay(drum, m.carved, (0.0, 0.0, 0.45), (1.05, 1.05, 0.9), rng, 1.6, ("-z",))
    lay(drum, m.carved, (0.0, 0.0, 1.2), (0.92, 0.92, 0.62), rng, 1.6, ("-z",))
    drum = drum.mesh("PoolPedestal")

    for kind, x, y, yaw, tilt in (
            ("tall", -3.1, -0.4, 0.4, (0.03, -0.05)),
            ("stump", 3.15, 2.0, 1.3, (-0.05, 0.04)),
            ("stump", -3.2, 6.6, 2.2, (0.04, 0.03)),
            ("whole", 3.3, 5.0, 0.7, (0.05, 0.16))):
        place(drum, (x, y, -POOL_DEPTH), yaw, (0.4 * tilt[0], 0.4 * tilt[1]))
        place(drowned[kind], (x, y, -POOL_DEPTH + 1.48), yaw, tilt)

    place(drowned["piece"], (-1.9, 3.7, -0.22), 0.5, (1.36, 0.0))
    place(drowned["piece"], (6.4, 1.4, WALK + 0.3), 2.0, (math.pi / 2, 0.0))
    place(drowned["piece"], (-2.75, -16.4, WALK + 0.25), -0.7, (math.pi / 2, 0.0))

    # A length of the frieze, come down from the east side.
    rng = seeded("fallen frieze")
    b = Builder(m.blocks, m.carved, m.glyph)
    lay(b, m.blocks, (0.0, 0.0, 0.0), (2.1, 0.7, 0.34), rng, 1.5)
    lay(b, m.carved, (0.0, -0.06, 0.28), (2.2, 0.9, 0.22), rng, 1.6)
    lay(b, m.carved, (0.0, -0.04, -0.22), (2.15, 0.8, 0.12), rng, 1.2)
    glyph_strip(b, m, -0.95, 0.95, -0.385, -0.125, 0.25)
    place(b.mesh("FallenFrieze"), (1.2, 0.8, -0.02), 0.45, (0.3, -0.3))
    place(stones[0], (-3.75, 3.6, 0.02), 1.4, (0.3, 0.1))


# --- Light, camera and empties ------------------------------------------------


def build_sun() -> None:
    light = bpy.data.lights.new("DawnSun", "SUN")
    light.color = (1.0, 0.78, 0.54)
    light.energy = SUN_LUX / LUMENS_PER_WATT
    light.angle = math.radians(0.8)
    sun = bpy.data.objects.new("DawnSun", light)
    sun.location = -20.0 * SUN_DIRECTION
    sun.rotation_mode = "QUATERNION"
    sun.rotation_quaternion = SUN_DIRECTION.to_track_quat("-Z", "Y")
    bpy.context.scene.collection.objects.link(sun)


def closed_spline(points, u: float) -> Vector:
    count = len(points)
    index = math.floor(u)
    t = u - index
    p0, p1, p2, p3 = (Vector(points[(index + k) % count]) for k in (-1, 0, 1, 2))
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t
                  + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t * t
                  + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t * t * t)


def build_camera() -> None:
    """A placeholder flight; the demo's own comes later."""
    camera = bpy.data.cameras.new("TempleCamera")
    camera.sensor_fit = "VERTICAL"
    camera.angle_y = math.radians(CAMERA_HEIGHT_OF_VIEW)
    camera.clip_start = 0.05
    camera.clip_end = 200.0
    obj = bpy.data.objects.new("TempleCamera", camera)
    obj.rotation_mode = "QUATERNION"
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.scene.camera = obj

    action = bpy.data.actions.new("Loop")
    action.use_frame_range = True
    action.frame_start = 0
    action.frame_end = LOOP_FRAMES
    action.use_cyclic = True
    obj.animation_data_create().action = action
    bpy.context.preferences.edit.keyframe_new_interpolation_type = "LINEAR"
    eyes = [eye for eye, _ in CAMERA_KEYS]
    targets = [target for _, target in CAMERA_KEYS]
    previous = None

    for frame in range(0, LOOP_FRAMES + 1, CAMERA_KEY_STEP):
        u = (frame % LOOP_FRAMES) / LOOP_FRAMES * len(CAMERA_KEYS)
        eye = closed_spline(eyes, u)
        rotation = (closed_spline(targets, u) - eye).to_track_quat("-Z", "Y")
        if previous is not None and rotation.dot(previous) < 0.0:
            rotation.negate()
        previous = rotation
        obj.location = eye
        obj.rotation_quaternion = rotation
        obj.keyframe_insert("location", frame=frame)
        obj.keyframe_insert("rotation_quaternion", frame=frame)


def configure_scene() -> None:
    scene = bpy.context.scene
    scene.render.fps = FPS
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    scene.frame_start = 0
    scene.frame_end = LOOP_FRAMES
    scene.frame_set(0)


# --- Export hooks -------------------------------------------------------------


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


def add_height_maps(document: dict) -> None:
    """A height texture for each textured material, its image without data
    until it is encoded."""
    materials = {material["name"]: material for material in document["materials"]}

    for name, textures in HEIGHT_MAPS.items():
        material = materials[name]
        base = material["pbrMetallicRoughness"]["baseColorTexture"]
        texture = dict(document["textures"][base["index"]],
                       source=len(document["images"]))
        document["images"].append({"name": f"{textures.name}_Height"})
        document["textures"].append(texture)
        material.setdefault("extensions", {})[HEIGHT_EXTENSION] = {
            "heightTexture": dict(base, index=len(document["textures"]) - 1),
            "heightScale": textures.depth,
        }
        use_extension(document, HEIGHT_EXTENSION)


def replace_images_with_ktx2(document: dict, binary: bytearray) -> set:
    """Each texture set's PNG becomes a Basis Universal KTX2 image encoded
    from the baked values, which its textures reach through
    KHR_texture_basisu. Returns the PNGs' buffer views, to be dropped."""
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
    holders = document["accessors"] + document["images"]
    for accessor in document["accessors"]:
        if "sparse" in accessor:
            holders += [accessor["sparse"]["indices"], accessor["sparse"]["values"]]
    for holder in holders:
        if "bufferView" in holder:
            holder["bufferView"] = renumbered[holder["bufferView"]]

    return bytes(compacted)


def add_textures_to_export(path: Path) -> None:
    """What Blender's exporter cannot write: the height maps and the KTX2
    images."""
    document, binary = read_glb(path)
    binary = bytearray(binary)
    add_height_maps(document)
    SunkenTemplePlants.finish_export(document, use_extension)
    dropped = replace_images_with_ktx2(document, binary)
    binary = compact_buffer(document, bytes(binary), dropped)
    document["buffers"][0]["byteLength"] = len(binary)
    write_glb(path, document, binary)


class TempleExportHooks:
    ran = False

    def post_export_hook(self, export_settings):
        try:
            add_textures_to_export(Path(export_settings["gltf_filepath"]))
            TempleExportHooks.ran = True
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
    if exporting_in_this_run() and not TempleExportHooks.ran:
        print("SunkenTemple.py: the glTF exporter never ran its hook, so the .glb "
              "has no height maps or KTX2 images", file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module: this
    script's hooks join them as a module of their own."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = TempleExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


def main() -> None:
    if exporting_in_this_run():
        basisu_executable()
    register_export_hooks()
    m = Materials(bake_texture_sets())
    hang = build_reliefs(m)
    build_ground(m)
    build_pool(m)
    build_paving(m)
    build_colonnades(m, hang)
    build_end_walls(m, hang)
    build_gateway(m, hang)
    build_shrine(m)
    build_guardian(m)
    build_braziers(m)
    build_ruins(m)
    SunkenTemplePlants.add_plants(types.SimpleNamespace(**globals()), m)
    empty("WaterSurface", (0.0, POOL_CENTRE, 0.0),
          eacpPool={"width": 2.0 * POOL_HALF_WIDTH, "length": POOL_LENGTH,
                    "depth": POOL_DEPTH})
    build_sun()
    build_camera()
    configure_scene()


main()
