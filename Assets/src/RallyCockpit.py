"""Generate Assets/RallyCockpit.glb: the RallyCockpit scene (CC0).

The inside of a rally car stopped on a wet, narrow forest road on an
overcast, misty day: a dashboard with a digital display, a switch panel of
toggles and small lit indicators, a suede steering wheel, a hydraulic
handbrake and a sequential shifter, bucket seats, a roll cage, door cards,
A-pillars and a glass windshield (KHR_materials_transmission with an ior)
with a dark frit border and a wiper that sweeps it. A driver in a helmet with
a visor, a race suit, a harness and gloves holds the wheel.

Outside, a winding wet road (dark asphalt with puddles in the wheel tracks
under a clear coat) runs between muddy shoulders, ditches and grassy verges
into a dense forest of spruces, broadleaf trees and bushes built from
alpha-masked cards, with grass tufts along the verges. Every tree, bush and
tuft of one kind shares one mesh (linked duplicates), so the file holds each
once, and the export hook makes them GPU instances (EXT_mesh_gpu_instancing),
one node per kind and INSTANCE_CELL of ground.

Textures are generated here with numpy (tiling noise, painted leaf cards) and
written as JPEG and PNG files the exporter copies.

The one clip, "Wipers", sweeps the wiper every LOOP_SECONDS. The camera,
"RallyCamera", sits behind the driver's right shoulder, as an onboard camera
on the roll cage would, and looks down the road.

blender_export_assets (CMake/BlenderExport.cmake) runs it in Blender's empty
scene and exports the result. To look at the scene in Blender:

    blender --factory-startup --python Assets/src/RallyCockpit.py

The scene is authored in Blender's Z-up axes, the car facing +Y; the
exporter turns it Y-up, so a Blender point (x, y, z) lands at glTF
(x, z, -y).
"""

import atexit
import json
import math
import os
import random
import shutil
import struct
import sys
import tempfile
import traceback
import types
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

FPS = 24
LOOP_SECONDS = 4
LOOP_FRAMES = LOOP_SECONDS * FPS

TAU = 2.0 * math.pi
RANDOM = random.Random(2135)

ROAD_HALF = 2.6
ROAD_START = -40.0
ROAD_END = 420.0
ROAD_STEP = 2.0
ROAD_TILE = 8.0
TERRAIN_TILE = 3.0

# The ground's lateral profile: distance from the road's centre line, height
# above it. Inside ROAD_HALF the road's crown.
VERGE_PROFILE = [
    (ROAD_HALF, -0.05),
    (2.95, -0.1),
    (3.4, -0.38),
    (4.2, -0.12),
    (6.0, 0.15),
    (9.0, 0.5),
    (14.0, 1.1),
    (25.0, 2.6),
    (45.0, 5.5),
    (80.0, 10.0),
]
TERRAIN_COLUMNS = [2.6, 2.95, 3.4, 4.2, 6.0, 9.0, 14.0, 25.0, 45.0, 80.0]
SHOULDER_EDGE = 3.4
VERGE_EDGE = 9.0
ROAD_CROWN = 0.04

FOREST_NEAR = 4.0
CLEARING = 7.0
CLEARING_END = 24.0
FOREST_FAR = 60.0
FOREST_START = -12.0
FOREST_END = 380.0
TREE_SPACING = 1.9

WINDSHIELD_BOTTOM = (0.80, 0.95)
WINDSHIELD_TOP = (0.22, 1.33)
WINDSHIELD_HALF = (0.68, 0.61)
ROOF_Z = 1.36
CABIN_HALF = 0.72
DOOR_X = 0.74
MAIN_HOOP_Y = -0.75

DRIVER_X = -0.38
WHEEL_CENTRE = Vector((DRIVER_X, 0.30, 0.86))
WHEEL_AXIS = Vector((0.0, -0.85, 0.5)).normalized()
WHEEL_RADIUS = 0.175
SHOULDER = Vector((DRIVER_X, -0.40, 0.98))
HEAD = Vector((DRIVER_X, -0.35, 1.19))

CAMERA_EYE = HEAD + Vector((0.0, 0.07, 0.0))
CAMERA_TARGET = Vector((DRIVER_X - 0.1, 12.0, 0.55))

# Light outputs in the exported file (lux), on the same scale as the app's
# overcast sky: a dim, diffuse sun behind the clouds.
SUN_LUX = 2.5
LUMENS_PER_WATT = 683.0

JPEG_QUALITY = 88
HOOK_MODULE = "eacp_rally_gltf_hooks"
INSTANCING_EXTENSION = "EXT_mesh_gpu_instancing"
# Linked duplicates from this many on become instanced nodes, one for each
# square of the ground this wide (metres) that holds any.
INSTANCED_FROM = 3
INSTANCE_CELL = 100.0

TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="rally-textures-"))
atexit.register(shutil.rmtree, TEXTURE_DIRECTORY, ignore_errors=True)


# --- Texture synthesis ------------------------------------------------------


def upsample(grid: np.ndarray, height: int, width: int) -> np.ndarray:
    """Smooth, wrapping interpolation of a coarse grid to height x width."""

    def axis(cells: int, size: int):
        coords = np.arange(size) * cells / size
        lower = np.floor(coords).astype(int)
        t = coords - lower
        return lower % cells, (lower + 1) % cells, t * t * (3.0 - 2.0 * t)

    r0, r1, rt = axis(grid.shape[0], height)
    c0, c1, ct = axis(grid.shape[1], width)
    rows = grid[r0] * (1.0 - rt)[:, None] + grid[r1] * rt[:, None]
    return rows[:, c0] * (1.0 - ct)[None, :] + rows[:, c1] * ct[None, :]


def fbm(height: int, width: int, cells=(4, 4), octaves: int = 5,
        seed: int = 0, gain: float = 0.5) -> np.ndarray:
    """Tiling fractal noise in [0, 1]."""
    rng = np.random.default_rng(seed)
    total = np.zeros((height, width))
    amplitude, norm = 1.0, 0.0

    for octave in range(octaves):
        scale = 2 ** octave
        shape = (cells[0] * scale, cells[1] * scale)
        total += amplitude * upsample(rng.random(shape), height, width)
        norm += amplitude
        amplitude *= gain

    total /= norm
    return (total - total.min()) / max(total.max() - total.min(), 1e-6)


def speckle(height: int, width: int, density: float, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    return (rng.random((height, width)) < density).astype(float)


def box_blur(values: np.ndarray, radius: int) -> np.ndarray:
    for axis in (0, 1):
        total = np.zeros_like(values)
        for offset in range(-radius, radius + 1):
            total += np.roll(values, offset, axis=axis)
        values = total / (2 * radius + 1)
    return values


def mix(a, b, t):
    t = np.asarray(t)[..., None] if np.ndim(t) == 2 else t
    return np.asarray(a) * (1.0 - t) + np.asarray(b) * t


def smoothstep(edge0: float, edge1: float, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def normal_from_height(height: np.ndarray, texel: float, depth: float):
    """Rows run up the texture (v), as Blender stores them."""
    scale = depth / (2.0 * texel)
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * scale
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * scale
    normal = np.stack([-du, -dv, np.ones_like(height)], axis=-1)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def srgb_from_linear(colour: np.ndarray) -> np.ndarray:
    colour = np.clip(colour, 0.0, 1.0)
    return np.where(colour <= 0.0031308, colour * 12.92,
                    1.055 * np.power(colour, 1.0 / 2.4) - 0.055)


def save_image(name: str, pixels: np.ndarray, colour: bool) -> bpy.types.Image:
    """pixels: rows x columns x 3 (written as JPEG) or 4 (PNG, with alpha),
    linear for colour textures. Written and loaded back, so the exporter
    copies the file as it is."""
    height, width, channels = pixels.shape
    if colour:
        pixels = np.concatenate([srgb_from_linear(pixels[..., :3]),
                                 pixels[..., 3:]], axis=2)
    if channels == 3:
        pixels = np.concatenate([pixels, np.ones((height, width, 1))], axis=2)

    image = bpy.data.images.new(name, width, height, alpha=channels == 4)
    image.pixels.foreach_set(np.clip(pixels, 0.0, 1.0).astype(np.float32).ravel())
    suffix = "png" if channels == 4 else "jpg"
    path = TEXTURE_DIRECTORY / f"{name}.{suffix}"
    image.file_format = "PNG" if channels == 4 else "JPEG"
    image.save(filepath=str(path), quality=JPEG_QUALITY)
    bpy.data.images.remove(image)

    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    if channels == 4:
        loaded.alpha_mode = "STRAIGHT"
    return loaded


class TextureSet:
    def __init__(self, name: str, albedo, roughness, height, tile: float,
                 depth: float, occlusion=None, metallic=None):
        size = height.shape
        occlusion = np.ones(size) if occlusion is None else occlusion
        metallic = np.zeros(size) if metallic is None else metallic
        orm = np.stack([occlusion, roughness, metallic], axis=-1)
        normal = normal_from_height(height, tile / size[1], depth)
        self.albedo = save_image(f"{name}_Albedo", albedo, True)
        self.orm = save_image(f"{name}_ORM", orm, False)
        self.normal = save_image(f"{name}_Normal", normal * 0.5 + 0.5, False)


def cavity(height: np.ndarray, radius: int) -> np.ndarray:
    around = box_blur(height, radius)
    return np.clip(1.0 - 2.0 * np.maximum(around - height, 0.0), 0.4, 1.0)


def asphalt_textures() -> TextureSet:
    """Across the road's width (u) and ROAD_TILE along it (v): coarse
    aggregate, darker and wetter wheel tracks, puddles in them and rougher,
    gravelly edges."""
    rows, columns = 1024, 768
    u = np.linspace(0.0, 1.0, columns, endpoint=False)[None, :]
    grain = fbm(rows, columns, (24, 18), 4, seed=1)
    stones = box_blur(speckle(rows, columns, 0.06, 2), 1)
    stones = np.clip(stones * 3.0, 0.0, 1.0)
    large = fbm(rows, columns, (4, 3), 5, seed=3)
    puddle_noise = fbm(rows, columns, (6, 4), 4, seed=4)

    tracks = np.zeros((1, columns))
    for centre in (0.3, 0.7):
        tracks = np.maximum(tracks, 1.0 - smoothstep(0.03, 0.09, np.abs(u - centre)))
    tracks = tracks * (0.75 + 0.25 * large)
    edges = smoothstep(0.08, 0.0, np.minimum(u, 1.0 - u))
    edges = edges * (0.6 + 0.4 * grain)
    puddles = smoothstep(0.62, 0.72, puddle_noise * (0.4 + 0.8 * tracks))

    gravel = box_blur(speckle(rows, columns, 0.12, 5), 1)
    gravel = np.clip(gravel * 2.5, 0.0, 1.0) * edges
    patches = smoothstep(0.4, 0.75, large)

    height = 0.55 * grain + 0.6 * stones + 0.8 * gravel - 0.5 * puddles
    height = height * (1.0 - 0.7 * puddles)
    dark = np.array([0.014, 0.014, 0.016])
    light = np.array([0.05, 0.049, 0.047])
    tone = 0.25 * grain + 0.45 * stones + 0.3 * large
    albedo = mix(dark, light, tone)
    mud = mix(np.array([0.05, 0.038, 0.026]), np.array([0.11, 0.095, 0.075]), gravel)
    albedo = mix(albedo, mud, np.clip(edges * 0.85 + gravel * 0.3, 0.0, 1.0))
    albedo *= (1.0 - 0.3 * tracks - 0.4 * puddles - 0.2 * patches)[..., None]

    roughness = 0.66 + 0.22 * grain + 0.12 * edges
    roughness = roughness * (1.0 - 0.25 * tracks - 0.2 * patches)
    roughness = mix(roughness[..., None], np.array([0.1]), puddles)[..., 0]
    return TextureSet("Asphalt", albedo, roughness, height, 5.2, 0.006,
                      occlusion=cavity(height, 3))


def ground_textures(name: str, palette, seed: int, roughness_range,
                    blades: bool) -> TextureSet:
    size = 512
    broad = fbm(size, size, (4, 4), 5, seed=seed)
    fine = fbm(size, size, (32, 32), 3, seed=seed + 1)
    streaks = fbm(size, size, (64, 6), 3, seed=seed + 2) if blades else fine
    patches = smoothstep(0.45, 0.7, broad)

    albedo = mix(np.array(palette[0]), np.array(palette[1]), 0.6 * fine + 0.4 * streaks)
    albedo = mix(albedo, np.array(palette[2]), patches * 0.8)
    height = 0.5 * fine + 0.5 * streaks + 0.3 * patches
    low, high = roughness_range
    roughness = low + (high - low) * (0.5 * broad + 0.5 * fine)
    return TextureSet(name, albedo, roughness, height, TERRAIN_TILE, 0.02,
                      occlusion=cavity(height, 2))


def bark_textures() -> TextureSet:
    rows, columns = 512, 256
    ridges = fbm(rows, columns, (6, 24), 4, seed=21)
    cracks = smoothstep(0.35, 0.15, fbm(rows, columns, (10, 40), 3, seed=22))
    moss = smoothstep(0.55, 0.75, fbm(rows, columns, (4, 4), 4, seed=23))
    height = ridges - 0.6 * cracks
    albedo = mix(np.array([0.05, 0.04, 0.032]), np.array([0.14, 0.12, 0.1]), ridges)
    albedo *= (1.0 - 0.6 * cracks)[..., None]
    albedo = mix(albedo, np.array([0.06, 0.09, 0.025]), moss * 0.7)
    roughness = 0.75 + 0.2 * ridges
    return TextureSet("Bark", albedo, roughness, height, 1.0, 0.03,
                      occlusion=cavity(height, 2))


def plastic_textures() -> TextureSet:
    """A dark, fine-grained interior plastic with scuffs."""
    size = 512
    grain = fbm(size, size, (64, 64), 2, seed=31)
    wear = fbm(size, size, (5, 5), 5, seed=32)
    scratches = box_blur(speckle(size, size, 0.0015, 33), 0)
    scratches = np.clip(sum(np.roll(scratches, k, axis=1) for k in range(14)), 0, 1)
    scuffs = smoothstep(0.62, 0.8, wear)
    albedo = np.full((size, size, 3), 0.018)
    albedo += (0.006 * grain + 0.005 * scuffs + 0.015 * scratches)[..., None]
    roughness = 0.84 + 0.08 * grain - 0.05 * scuffs - 0.08 * scratches
    height = 0.6 * grain - 0.4 * scratches
    return TextureSet("Plastic", albedo, roughness, height, 0.5, 0.0015)


def fabric_textures() -> TextureSet:
    """A woven technical fabric for the suit, seats and headliner: a tight
    weave and a little wear, in grey so the material tints it."""
    size = 256
    y, x = np.mgrid[0:size, 0:size]
    weave = 0.5 + 0.25 * np.sin(x * TAU / 4.0) * np.sign(np.sin(y * TAU / 8.0))
    weave += 0.25 * np.sin(y * TAU / 4.0) * np.sign(np.cos(x * TAU / 8.0))
    wear = fbm(size, size, (4, 4), 4, seed=41)
    albedo = np.full((size, size, 3), 0.8) * (0.85 + 0.15 * wear)[..., None]
    roughness = 0.82 + 0.1 * wear
    return TextureSet("Fabric", albedo, roughness, weave, 0.08, 0.0008)


def stamp(rgba: np.ndarray, points: np.ndarray, radius: float, colour) -> None:
    height, width, _ = rgba.shape
    r = int(math.ceil(radius))
    offsets = [(dy, dx) for dy in range(-r, r + 1) for dx in range(-r, r + 1)
               if dx * dx + dy * dy <= radius * radius + 0.5]
    colour = np.asarray(colour)

    for dy, dx in offsets:
        rows = np.clip(points[:, 1].astype(int) + dy, 0, height - 1)
        columns = np.clip(points[:, 0].astype(int) + dx, 0, width - 1)
        rgba[rows, columns, :3] = colour
        rgba[rows, columns, 3] = 1.0


def line_points(start, end, spacing: float = 0.7) -> np.ndarray:
    start, end = np.asarray(start, float), np.asarray(end, float)
    count = max(2, int(np.linalg.norm(end - start) / spacing))
    t = np.linspace(0.0, 1.0, count)[:, None]
    return start * (1.0 - t) + end * t


def bleed(rgba: np.ndarray, fill) -> np.ndarray:
    """Colours the transparent texels so filtering at the mask's edge blends
    towards foliage, not black."""
    empty = rgba[..., 3] < 0.5
    rgba[empty, :3] = fill
    return rgba


def spruce_card(tint: float, seed: int) -> bpy.types.Image:
    """A spruce bough, trunk end at v = 0, tip at v = 1, its needles' colour
    scaled by tint."""
    rows, columns = 512, 256
    rgba = np.zeros((rows, columns, 4))
    rng = np.random.default_rng(seed)
    stem_top = 490

    for y in range(0, stem_top, 3):
        reach = 1.0 - y / 560.0
        for side in (-1.0, 1.0):
            length = 105.0 * reach * (0.75 + 0.5 * rng.random())
            angle = math.radians(rng.uniform(45.0, 70.0))
            start = (128.0, y)
            end = (128.0 + side * length * math.sin(angle),
                   y + length * math.cos(angle))
            shade = rng.uniform(0.0, 1.0)
            tip = 0.3 + 0.7 * (y / stem_top)
            colour = (tint * (0.008 + 0.014 * shade + 0.014 * tip),
                      tint * (0.02 + 0.022 * shade + 0.03 * tip),
                      tint * (0.008 + 0.01 * shade))
            stamp(rgba, line_points(start, end), 1.3, colour)

    stamp(rgba, line_points((128.0, 0.0), (128.0, stem_top)), 2.2,
          (0.04, 0.028, 0.016))
    fill = (0.014 * tint, 0.03 * tint, 0.009 * tint)
    return save_image(f"SpruceCard{seed}", bleed(rgba, fill), True)


def leaf_card() -> bpy.types.Image:
    size = 512
    rgba = np.zeros((size, size, 4))
    rng = np.random.default_rng(61)
    y, x = np.mgrid[0:size, 0:size]

    for _ in range(140):
        radius = 225.0 * math.sqrt(rng.random())
        angle = rng.uniform(0.0, TAU)
        cx, cy = 256 + radius * math.cos(angle), 256 + radius * math.sin(angle)
        stamp(rgba, line_points((256, 256), (cx, cy)), 1.0, (0.06, 0.04, 0.02))
        heading = rng.uniform(0.0, TAU)
        a, b = rng.uniform(20.0, 32.0), rng.uniform(9.0, 14.0)
        lx, ly = x - cx, y - cy
        along = lx * math.cos(heading) + ly * math.sin(heading)
        across = -lx * math.sin(heading) + ly * math.cos(heading)
        inside = (along / a) ** 2 + (across / b) ** 2 <= 1.0
        shade = rng.uniform(0.0, 1.0)
        base = np.array([0.016 + 0.02 * shade, 0.045 + 0.04 * shade,
                         0.008 + 0.01 * shade])
        vein = np.abs(across) < 1.2
        rgba[inside, :3] = base * np.where(vein[inside], 1.5, 1.0)[:, None]
        rgba[inside, 3] = 1.0

    return save_image("LeafCard", bleed(rgba, (0.04, 0.09, 0.02)), True)


def grass_card() -> bpy.types.Image:
    rows, columns = 256, 256
    rgba = np.zeros((rows, columns, 4))
    rng = np.random.default_rng(71)

    for _ in range(90):
        base = rng.uniform(20.0, 236.0)
        tall = rng.uniform(110.0, 245.0)
        lean = rng.uniform(-45.0, 45.0)
        dry = rng.random() < 0.15
        colour = ((0.09, 0.08, 0.035) if dry
                  else (0.03 + 0.03 * rng.random(), 0.07 + 0.05 * rng.random(), 0.015))
        steps = 24
        for k in range(steps):
            t0, t1 = k / steps, (k + 1) / steps
            p0 = (base + lean * t0 * t0, tall * t0)
            p1 = (base + lean * t1 * t1, tall * t1)
            stamp(rgba, line_points(p0, p1), 1.8 * (1.0 - t0) + 0.4, colour)

    return save_image("GrassCard", bleed(rgba, (0.04, 0.08, 0.02)), True)


# --- Materials -------------------------------------------------------------


def gltf_output_group() -> bpy.types.NodeTree:
    # The glTF exporter reads occlusion from a node group named "glTF
    # Material Output" (what its "Add > Output" menu adds).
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
                  normal_only: bool = False, card: bpy.types.Image = None,
                  inputs=None) -> bpy.types.Material:
    """textures: albedo, ORM and normal maps (only the normal map with
    normal_only, so the colour and roughness stay the factors); card: an
    albedo with an alpha mask, double-sided; inputs: Principled BSDF inputs
    by name."""
    material = bpy.data.materials.new(name)
    material.use_backface_culling = card is None

    if (inputs or {}).get("Transmission Weight", 0.0) > 0.0:
        material.use_raytrace_refraction = True
        material.use_backface_culling = False

    if material.node_tree is None:
        material.use_nodes = True

    tree = material.node_tree
    nodes, links = tree.nodes, tree.links
    shader = nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic

    for key, value in (inputs or {}).items():
        socket = shader.inputs[key]
        if isinstance(value, tuple) and len(socket.default_value) == 4:
            value = (*value, 1.0)
        socket.default_value = value

    if textures is not None:
        if not normal_only:
            albedo = nodes.new("ShaderNodeTexImage")
            albedo.image = textures.albedo
            links.new(albedo.outputs["Color"], shader.inputs["Base Color"])

            orm = nodes.new("ShaderNodeTexImage")
            orm.image = textures.orm
            channels = nodes.new("ShaderNodeSeparateColor")
            links.new(orm.outputs["Color"], channels.inputs["Color"])
            group = nodes.new("ShaderNodeGroup")
            group.node_tree = gltf_output_group()
            links.new(channels.outputs["Red"], group.inputs["Occlusion"])
            links.new(channels.outputs["Green"], shader.inputs["Roughness"])
            links.new(channels.outputs["Blue"], shader.inputs["Metallic"])

        normal = nodes.new("ShaderNodeTexImage")
        normal.image = textures.normal
        normal_map = nodes.new("ShaderNodeNormalMap")
        links.new(normal.outputs["Color"], normal_map.inputs["Color"])
        links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    if card is not None:
        albedo = nodes.new("ShaderNodeTexImage")
        albedo.image = card
        links.new(albedo.outputs["Color"], shader.inputs["Base Color"])
        # Rounding the alpha is how the exporter is told to write
        # alphaMode MASK with a cutoff of 0.5.
        cutoff = nodes.new("ShaderNodeMath")
        cutoff.operation = "ROUND"
        links.new(albedo.outputs["Alpha"], cutoff.inputs[0])
        links.new(cutoff.outputs[0], shader.inputs["Alpha"])

    return material


def fabric(name: str, colour, textures: TextureSet, roughness: float = 0.85):
    sheen = tuple(min(1.0, 0.05 + 1.5 * c) for c in colour)
    return make_material(name, colour, roughness, textures=textures,
                         normal_only=True,
                         inputs={"Sheen Weight": 0.15, "Sheen Roughness": 0.5,
                                 "Sheen Tint": sheen,
                                 "Specular IOR Level": 0.3})


def coated(name: str, colour, roughness: float, coat_roughness: float = 0.04,
           metallic: float = 0.0):
    return make_material(name, colour, roughness, metallic,
                         inputs={"Coat Weight": 1.0,
                                 "Coat Roughness": coat_roughness})


def glowing(name: str, colour, strength: float):
    return make_material(name, (0.02, 0.02, 0.02), 0.3,
                         inputs={"Emission Color": colour,
                                 "Emission Strength": strength})


class Materials:
    def __init__(self):
        asphalt = asphalt_textures()
        grass = ground_textures(
            "Grass", [(0.015, 0.032, 0.008), (0.03, 0.055, 0.014), (0.045, 0.036, 0.02)],
            11, (0.7, 0.95), True)
        floor = ground_textures(
            "ForestFloor", [(0.022, 0.017, 0.012), (0.04, 0.03, 0.018), (0.016, 0.028, 0.009)],
            14, (0.75, 0.97), False)
        bark = bark_textures()
        plastic = plastic_textures()
        cloth = fabric_textures()

        self.road = make_material("WetAsphalt", textures=asphalt)
        self.mud = make_material("WetMud", (0.03, 0.024, 0.018), 0.45,
                                 textures=floor, normal_only=True,
                                 inputs={"Coat Weight": 0.4, "Coat Roughness": 0.2})
        self.grass = make_material("Verge", textures=grass,
                                   inputs={"Specular IOR Level": 0.3})
        self.forest_floor = make_material("ForestFloor", textures=floor,
                                          inputs={"Specular IOR Level": 0.3})
        self.bark = make_material("Bark", textures=bark)
        foliage = {"Specular IOR Level": 0.2}
        self.spruce = make_material("SpruceNeedles", roughness=0.8,
                                    card=spruce_card(1.0, 51), inputs=foliage)
        self.spruce_dark = make_material("SpruceNeedlesDark", roughness=0.8,
                                         card=spruce_card(0.7, 52), inputs=foliage)
        self.leaves = make_material("Leaves", roughness=0.7, card=leaf_card(),
                                    inputs=foliage)
        self.grass_tuft = make_material("GrassTuft", roughness=0.8,
                                        card=grass_card(), inputs=foliage)

        self.paint = coated("CarPaintWhite", (0.6, 0.61, 0.62), 0.25)
        self.livery = coated("LiveryBlue", (0.01, 0.06, 0.32), 0.3)
        self.cowl = make_material("CowlPlastic", (0.015, 0.015, 0.016), 0.5,
                                  textures=plastic, normal_only=True)
        self.windshield = make_material(
            "Windshield", (0.93, 0.98, 0.96), 0.02,
            inputs={"Transmission Weight": 1.0, "IOR": 1.52})
        self.side_glass = make_material(
            "SideGlass", (0.9, 0.95, 0.94), 0.03,
            inputs={"Transmission Weight": 1.0, "IOR": 1.52})
        self.frit = make_material("GlassFrit", (0.01, 0.01, 0.01), 0.35)

        self.dash = make_material("DashPlastic", textures=plastic)
        self.carbon = make_material("Carbon", (0.02, 0.02, 0.022), 0.3,
                                    textures=plastic, normal_only=True,
                                    inputs={"Coat Weight": 1.0,
                                            "Coat Roughness": 0.05})
        self.rubber = make_material("RubberMat", (0.02, 0.02, 0.02), 0.85,
                                    textures=plastic, normal_only=True)
        self.headliner = fabric("Headliner", (0.018, 0.018, 0.02), cloth, 0.95)
        self.seat = fabric("SeatFabric", (0.03, 0.03, 0.035), cloth)
        self.alcantara = fabric("Alcantara", (0.025, 0.025, 0.025), cloth, 0.95)
        self.harness = fabric("Harness", (0.5, 0.06, 0.03), cloth, 0.7)
        self.strap = fabric("DoorStrap", (0.45, 0.03, 0.02), cloth, 0.7)
        self.cage = make_material("CagePaint", (0.03, 0.03, 0.034), 0.5,
                                  textures=plastic, normal_only=True,
                                  inputs={"Coat Weight": 0.25,
                                          "Coat Roughness": 0.35})
        self.padding = fabric("CagePadding", (0.008, 0.014, 0.04), cloth, 0.9)
        self.aluminium = make_material("BrushedAluminium", (0.82, 0.82, 0.83),
                                       0.32, 1.0)
        self.chrome = make_material("Chrome", (0.9, 0.9, 0.92), 0.12, 1.0)
        self.anodised = make_material("AnodisedRed", (0.6, 0.04, 0.03), 0.3, 1.0)
        self.label = make_material("Label", (0.7, 0.7, 0.68), 0.5)
        self.button = coated("ButtonRed", (0.5, 0.02, 0.02), 0.3)
        self.display = glowing("Display", (0.1, 0.22, 0.3), 0.04)
        self.leds = [
            glowing("LedRed", (1.0, 0.05, 0.02), 8.0),
            glowing("LedGreen", (0.1, 1.0, 0.15), 6.0),
            glowing("LedAmber", (1.0, 0.5, 0.02), 7.0),
        ]
        self.wiper = make_material("WiperBlack", (0.015, 0.015, 0.015), 0.45)

        self.suit = fabric("RaceSuit", (0.012, 0.03, 0.14), cloth, 0.8)
        self.suit_panel = fabric("SuitPanel", (0.38, 0.025, 0.02), cloth, 0.8)
        self.glove = make_material("Gloves", (0.01, 0.01, 0.011), 0.6,
                                   textures=cloth, normal_only=True)
        self.helmet = coated("HelmetShell", (0.75, 0.75, 0.76), 0.2, 0.03)
        self.visor = make_material("Visor", (0.01, 0.01, 0.012), 0.04,
                                   inputs={"Coat Weight": 1.0,
                                           "Coat Roughness": 0.02})
        self.hans = make_material("HansCarbon", (0.02, 0.02, 0.022), 0.28,
                                  textures=plastic, normal_only=True,
                                  inputs={"Coat Weight": 1.0,
                                          "Coat Roughness": 0.05})


# --- Geometry ---------------------------------------------------------------


class Builder:
    """A bmesh built vertex by vertex (so the export is the same every run),
    with the material slot new faces take. Faces given no UVs are
    box-projected, uv_tile metres to a texture repeat."""

    def __init__(self, uv_tile: float = 1.0):
        self.bm = bmesh.new()
        self.uv = self.bm.loops.layers.uv.verify()
        self.explicit = self.bm.faces.layers.int.new("explicit")
        self.uv_tile = uv_tile
        self.material = 0
        self.smooth = False

    def vert(self, co, matrix=None):
        position = Vector(co) if matrix is None else matrix @ Vector(co)
        return self.bm.verts.new(position)

    def face(self, verts, smooth=None, uvs=None):
        face = self.bm.faces.new(verts)
        face.material_index = self.material
        face.smooth = self.smooth if smooth is None else smooth

        if uvs is not None:
            face[self.explicit] = 1
            for loop, uv in zip(face.loops, uvs):
                loop[self.uv].uv = uv

        return face

    def quad_card(self, corners, uvs=((0, 0), (1, 0), (1, 1), (0, 1))):
        self.face([self.vert(c) for c in corners], smooth=False, uvs=uvs)

    def grid(self, rows, uvs=None, smooth=True, material_of=None):
        """rows: lists of points; quads join neighbours."""
        verts = [[self.vert(p) for p in row] for row in rows]
        for r in range(len(rows) - 1):
            for c in range(len(rows[0]) - 1):
                quad = (verts[r][c], verts[r][c + 1], verts[r + 1][c + 1],
                        verts[r + 1][c])
                face_uvs = None
                if uvs is not None:
                    face_uvs = (uvs[r][c], uvs[r][c + 1], uvs[r + 1][c + 1],
                                uvs[r + 1][c])
                if material_of is not None:
                    self.material = material_of(r, c)
                self.face(quad, smooth, face_uvs)

    def prism(self, outline, depth: float, matrix=Matrix()):
        """outline: counter-clockwise (x, y) points; extruded from z = -depth/2
        to depth/2."""
        h = depth * 0.5
        bottom = [self.vert((x, y, -h), matrix) for x, y in outline]
        top = [self.vert((x, y, h), matrix) for x, y in outline]
        self.face(top, smooth=False)
        self.face(list(reversed(bottom)), smooth=False)

        count = len(outline)
        for i in range(count):
            j = (i + 1) % count
            self.face((bottom[i], bottom[j], top[j], top[i]), smooth=False)

    def box(self, size, matrix=Matrix()):
        x, y, z = (s * 0.5 for s in size)
        self.prism([(-x, -y), (x, -y), (x, y), (-x, y)], size[2], matrix)

    def box_at(self, centre, size, rotation=None):
        matrix = Matrix.Translation(centre)
        if rotation is not None:
            matrix = matrix @ Euler(rotation).to_matrix().to_4x4()
        self.box(size, matrix)

    def beam(self, start, end, width: float, depth: float, up=(0.0, 0.0, 1.0)):
        """A box from start to end, width along up x direction."""
        start, end = Vector(start), Vector(end)
        z = (end - start).normalized()
        x = Vector(up).cross(z)
        if x.length < 1e-6:
            x = Vector((1.0, 0.0, 0.0)).cross(z)
        x.normalize()
        y = z.cross(x)
        matrix = Matrix((x, y, z)).transposed().to_4x4()
        matrix.translation = (start + end) * 0.5
        self.box((width, depth, (end - start).length), matrix)

    def lathe(self, profile, segments: int, matrix=Matrix(), cap_bottom=True,
              cap_top=True, smooth=True):
        """profile: (radius, z) from bottom to top. Turned about z."""
        rings = []

        for radius, z in profile:
            if radius < 1e-6:
                rings.append([self.vert((0.0, 0.0, z), matrix)])
            else:
                rings.append([self.vert((radius * math.cos(TAU * s / segments),
                                         radius * math.sin(TAU * s / segments), z),
                                        matrix)
                              for s in range(segments)])

        for lower, upper in zip(rings, rings[1:]):
            for s in range(segments):
                t = (s + 1) % segments
                if len(lower) == 1 and len(upper) == 1:
                    continue
                if len(lower) == 1:
                    self.face((lower[0], upper[t], upper[s]), smooth)
                elif len(upper) == 1:
                    self.face((lower[s], lower[t], upper[0]), smooth)
                else:
                    self.face((lower[s], lower[t], upper[t], upper[s]), smooth)

        if cap_bottom and len(rings[0]) > 1:
            self.face(list(reversed(rings[0])), smooth=False)

        if cap_top and len(rings[-1]) > 1:
            self.face(rings[-1], smooth=False)

    def cylinder(self, radius: float, depth: float, segments: int = 16,
                 matrix=Matrix(), smooth=True):
        h = depth * 0.5
        self.lathe([(radius, -h), (radius, h)], segments, matrix, smooth=smooth)

    def sphere(self, radius: float, segments: int = 24, rings: int = 12,
               matrix=Matrix()):
        profile = [(radius * math.sin(math.pi * k / rings),
                    -radius * math.cos(math.pi * k / rings))
                   for k in range(rings + 1)]
        self.lathe(profile, segments, matrix, cap_bottom=False, cap_top=False)

    def torus(self, major: float, minor: float, segments: int = 48,
              sides: int = 10, matrix=Matrix()):
        rings = []
        for s in range(segments):
            angle = TAU * s / segments
            centre = Vector((math.cos(angle), math.sin(angle), 0.0))
            ring = []
            for k in range(sides):
                phi = TAU * k / sides
                point = centre * (major + minor * math.cos(phi))
                point.z = minor * math.sin(phi)
                ring.append(self.vert(point, matrix))
            rings.append(ring)

        for s in range(segments):
            a, b = rings[s], rings[(s + 1) % segments]
            for k in range(sides):
                m = (k + 1) % sides
                self.face((a[k], b[k], b[m], a[m]), smooth=True)

    def rod(self, start, end, radius: float, segments: int = 12):
        start, end = Vector(start), Vector(end)
        direction = end - start
        rotation = direction.to_track_quat("Z", "Y").to_matrix().to_4x4()
        matrix = Matrix.Translation((start + end) * 0.5) @ rotation
        self.cylinder(radius, direction.length, segments, matrix)

    def capsule(self, start, end, radius: float, segments: int = 14):
        self.rod(start, end, radius, segments)
        for point in (start, end):
            self.sphere(radius, segments, 8, Matrix.Translation(point))

    def box_project(self):
        self.bm.normal_update()
        for face in self.bm.faces:
            if face[self.explicit]:
                continue
            axis = max(range(3), key=lambda k: abs(face.normal[k]))
            for loop in face.loops:
                co = loop.vert.co
                uv = ((co.y, co.z), (co.x, co.z), (co.x, co.y))[axis]
                loop[self.uv].uv = (uv[0] / self.uv_tile, uv[1] / self.uv_tile)

    def finish(self, name: str) -> bpy.types.Mesh:
        self.box_project()
        self.bm.faces.layers.int.remove(self.explicit)
        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.update()
        return mesh


def frame_matrix(origin, z_axis, x_hint=(1.0, 0.0, 0.0)) -> Matrix:
    z = Vector(z_axis).normalized()
    x = Vector(x_hint)
    x = (x - z * x.dot(z)).normalized()
    y = z.cross(x)
    matrix = Matrix((x, y, z)).transposed().to_4x4()
    matrix.translation = Vector(origin)
    return matrix


def x_extrusion(centre_x: float) -> Matrix:
    """Maps a prism's (x, y, z) to world (z, x, y): an outline drawn in
    (y, z) and extruded along x."""
    matrix = Matrix(((0, 0, 1, centre_x), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
    return matrix


def link(name: str, data, location=(0.0, 0.0, 0.0), rotation=(0.0, 0.0, 0.0),
         parent=None, scale=None) -> bpy.types.Object:
    obj = bpy.data.objects.new(name, data)
    obj.location = location
    obj.rotation_euler = rotation
    if scale is not None:
        obj.scale = scale
    if parent is not None:
        obj.parent = parent
    bpy.context.scene.collection.objects.link(obj)
    return obj


def mesh_object(name: str, builder: Builder, materials, location=(0.0, 0.0, 0.0),
                rotation=(0.0, 0.0, 0.0), parent=None):
    mesh = builder.finish(name)
    for material in materials:
        mesh.materials.append(material)
    return link(name, mesh, location, rotation, parent)


def simple(name: str, material, build, uv_tile: float = 1.0, parent=None,
           location=(0.0, 0.0, 0.0)):
    builder = Builder(uv_tile)
    build(builder)
    return mesh_object(name, builder, [material], location, parent=parent)


# --- The road and its ground ------------------------------------------------


def centre_x(y: float) -> float:
    return 9.0 * (1.0 - math.cos(y / 42.0)) - 16.0 * (1.0 - math.cos(y / 95.0))


def centre_slope(y: float) -> float:
    return 9.0 / 42.0 * math.sin(y / 42.0) - 16.0 / 95.0 * math.sin(y / 95.0)


def elevation(y: float) -> float:
    return 1.2 * (1.0 - math.cos(y / 65.0)) + 0.5 * math.sin(y / 31.0)


def road_frame(y: float):
    """The centre line's point and its rightward lateral direction."""
    tangent = Vector((centre_slope(y), 1.0)).normalized()
    return Vector((centre_x(y), y)), Vector((tangent.y, -tangent.x))


def bumps(s: float, y: float) -> float:
    return (0.5 * math.sin(0.37 * s + 0.21 * y)
            + 0.3 * math.sin(0.13 * s - 0.29 * y + 1.3)
            + 0.2 * math.sin(0.71 * s + 0.53 * y + 2.1))


def ground_height(s: float, y: float) -> float:
    a = abs(s)
    if a <= ROAD_HALF:
        return elevation(y) - ROAD_CROWN * (a / ROAD_HALF) ** 2

    offset = VERGE_PROFILE[-1][1]
    for (a0, h0), (a1, h1) in zip(VERGE_PROFILE, VERGE_PROFILE[1:]):
        if a <= a1:
            offset = h0 + (h1 - h0) * (a - a0) / (a1 - a0)
            break

    rough = 0.6 * bumps(s, y) * min(1.0, max(0.0, (a - 4.2) / 6.0))
    return elevation(y) + offset + rough


def ground_point(s: float, y: float) -> Vector:
    point, lateral = road_frame(y)
    flat = point + lateral * s
    return Vector((flat.x, flat.y, ground_height(s, y)))


def road_rows():
    count = int((ROAD_END - ROAD_START) / ROAD_STEP) + 1
    ys = [ROAD_START + k * ROAD_STEP for k in range(count)]
    distances = [0.0]
    for previous, current in zip(ys, ys[1:]):
        step = (road_frame(current)[0] - road_frame(previous)[0]).length
        distances.append(distances[-1] + step)
    return ys, distances


def build_road(m: Materials) -> None:
    ys, distances = road_rows()
    lanes = [-ROAD_HALF + ROAD_HALF * k / 4.0 for k in range(9)]
    builder = Builder()
    builder.smooth = True
    rows = [[ground_point(s, y) for s in lanes] for y in ys]
    uvs = [[((s + ROAD_HALF) / (2.0 * ROAD_HALF), d / ROAD_TILE) for s in lanes]
           for d in distances]
    builder.grid(rows, uvs)
    mesh_object("Road", builder, [m.road])

    columns = [-s for s in reversed(TERRAIN_COLUMNS)] + TERRAIN_COLUMNS
    gap = len(TERRAIN_COLUMNS) - 1

    def material_of(_row: int, column: int) -> int:
        inner = min(abs(columns[column]), abs(columns[column + 1]))
        if column == gap:
            return 3
        if inner < SHOULDER_EDGE - 1e-6:
            return 0
        return 1 if inner < VERGE_EDGE - 1e-6 else 2

    builder = Builder()
    rows = [[ground_point(s, y) for s in columns] for y in ys]
    uvs = [[(s / TERRAIN_TILE, d / TERRAIN_TILE) for s in columns] for d in distances]
    builder.grid(rows, uvs, material_of=material_of)
    under_road = [f for f in builder.bm.faces if f.material_index == 3]
    bmesh.ops.delete(builder.bm, geom=under_road, context="FACES")
    mesh_object("Verges", builder, [m.mud, m.grass, m.forest_floor])


# --- Vegetation ---------------------------------------------------------------


def branch_cards(builder: Builder, base: Vector, heading: float, length: float,
                 droop: float, width: float) -> None:
    """Three cards crossed along a bough: flat, upright and slanted, so it
    has volume from any side."""
    direction = Vector((math.cos(heading), math.sin(heading), -droop)).normalized()
    side = Vector((-math.sin(heading), math.cos(heading), 0.0))
    up = direction.cross(side).normalized()
    tip = base + direction * length
    slant = (side * 0.5 + up * 0.87).normalized()
    twist = (side * 0.5 - up * 0.87).normalized()

    for across in (side, slant, twist):
        half = across * (width * 0.5)
        builder.quad_card([base + half, base - half, tip - half, tip + half],
                          uvs=((0, 0), (1, 0), (1, 1), (0, 1)))


def spruce_mesh(m: Materials, name: str, height: float, seed: int,
                dark: bool = False, lowest: float = 1.2):
    rng = random.Random(seed)
    builder = Builder(0.6)
    builder.lathe([(0.24, -0.3), (0.2, 0.5), (0.03, height)], 8)
    builder.material = 1
    z, golden = lowest + rng.random(), 2.39996
    index = 0

    while z < height - 0.2:
        reach = 0.19 * (height - z) + 0.35
        for _ in range(8):
            heading = index * golden + rng.uniform(-0.2, 0.2)
            index += 1
            length = reach * rng.uniform(0.8, 1.1)
            branch_cards(builder, Vector((0.0, 0.0, z)), heading, length,
                         rng.uniform(0.15, 0.45), 0.35 + 0.35 * length)
        z += rng.uniform(0.4, 0.6)

    branch_cards(builder, Vector((0.0, 0.0, height - 0.9)), 0.0, 1.2, -6.0, 0.6)
    return builder.finish(name), [m.bark, m.spruce_dark if dark else m.spruce]


def cluster_cards(builder: Builder, centre: Vector, size: float, rng) -> None:
    """Three crossed leaf cards round centre."""
    spin = rng.uniform(0.0, TAU)
    h = size * 0.5
    axes = [Vector((math.cos(spin), math.sin(spin), 0.0)),
            Vector((-math.sin(spin), math.cos(spin), 0.0)),
            Vector((0.0, 0.0, 1.0))]

    for k in range(3):
        a, b = axes[k] * h, axes[(k + 1) % 3] * h
        builder.quad_card([centre - a - b, centre + a - b, centre + a + b,
                           centre - a + b])


def broadleaf_mesh(m: Materials, name: str, height: float, seed: int):
    rng = random.Random(seed)
    builder = Builder(0.6)
    crown_base = height * 0.45
    builder.lathe([(0.2, -0.3), (0.16, crown_base), (0.05, height * 0.85)], 8)
    limbs = []

    for k in range(5):
        heading = TAU * k / 5 + rng.uniform(-0.3, 0.3)
        start = Vector((0.0, 0.0, crown_base + rng.uniform(0.0, 2.0)))
        end = start + Vector((math.cos(heading) * 2.2, math.sin(heading) * 2.2,
                              rng.uniform(1.5, 3.0)))
        builder.rod(start, end, 0.06, 6)
        limbs.append(end)

    builder.material = 1
    crown = Vector((0.0, 0.0, height * 0.7))
    radii = Vector((height * 0.28, height * 0.28, height * 0.3))

    for _ in range(46):
        direction = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1)))
        direction.normalize()
        depth = rng.uniform(0.55, 1.0)
        centre = crown + Vector(d * r * depth for d, r in zip(direction, radii))
        cluster_cards(builder, centre, rng.uniform(1.6, 2.4), rng)

    return builder.finish(name), [m.bark, m.leaves]


def bush_mesh(m: Materials, name: str, seed: int):
    rng = random.Random(seed)
    builder = Builder()
    for _ in range(12):
        centre = Vector((rng.uniform(-0.7, 0.7), rng.uniform(-0.7, 0.7),
                         rng.uniform(0.3, 0.9)))
        cluster_cards(builder, centre, rng.uniform(0.7, 1.1), rng)
    return builder.finish(name), [m.leaves]


def grass_mesh(m: Materials, name: str):
    builder = Builder()
    for k in range(3):
        angle = TAU * k / 6.0
        half = Vector((math.cos(angle), math.sin(angle), 0.0)) * 0.3
        builder.quad_card([-half, half, half + Vector((0, 0, 0.5)),
                           -half + Vector((0, 0, 0.5))])
    return builder.finish(name), [m.grass_tuft]


def mesh_with(name: str, made) -> bpy.types.Mesh:
    mesh, materials = made
    for material in materials:
        mesh.materials.append(material)
    return mesh


class Spacing:
    """A grid of what has been placed, so plants keep apart."""

    def __init__(self, cell: float):
        self.cell = cell
        self.taken = {}

    def free(self, point: Vector, distance: float) -> bool:
        cx, cy = int(point.x // self.cell), int(point.y // self.cell)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for other in self.taken.get((cx + dx, cy + dy), ()):
                    if (other - point.xy).length < distance:
                        return False
        return True

    def take(self, point: Vector) -> None:
        key = (int(point.x // self.cell), int(point.y // self.cell))
        self.taken.setdefault(key, []).append(point.xy.copy())


def scatter(name: str, meshes, count: int, near: float, far: float,
            spacing: Spacing, distance: float, scale_range, bias: float = 1.0,
            clearing: float = 0.0):
    """clearing: how far from the road's centre plants stand beside the car,
    so no bough fills the windshield."""
    placed = 0
    attempts = 0

    while placed < count and attempts < count * 20:
        attempts += 1
        y = RANDOM.uniform(FOREST_START, FOREST_END)
        reach = near + (far - near) * RANDOM.random() ** bias
        s = reach if RANDOM.random() < 0.5 else -reach
        point = ground_point(s, y)

        if y < CLEARING_END and reach < clearing:
            continue

        if not spacing.free(point, distance):
            continue

        spacing.take(point)
        mesh = meshes[placed % len(meshes)]
        scale = RANDOM.uniform(*scale_range)
        lean = (RANDOM.uniform(-0.03, 0.03), RANDOM.uniform(-0.03, 0.03),
                RANDOM.uniform(0.0, TAU))
        link(f"{name}{placed:04d}", mesh, point - Vector((0, 0, 0.1)), lean,
             scale=(scale, scale, scale))
        placed += 1


def build_forest(m: Materials) -> None:
    spruces = [mesh_with(n, spruce_mesh(m, n, h, s, dark, lowest))
               for n, h, s, dark, lowest in (("SpruceA", 15.0, 1, False, 1.2),
                                             ("SpruceB", 19.0, 2, True, 2.5),
                                             ("SpruceC", 23.0, 3, False, 3.5),
                                             ("SpruceD", 12.0, 8, True, 0.4))]
    broadleaves = [mesh_with(n, broadleaf_mesh(m, n, h, s))
                   for n, h, s in (("AlderA", 12.0, 4), ("AlderB", 15.0, 5))]
    bushes = [mesh_with(n, bush_mesh(m, n, s)) for n, s in (("BushA", 6),
                                                            ("BushB", 7))]
    tuft = mesh_with("GrassTuft", grass_mesh(m, "GrassTuft"))

    trees = Spacing(4.0)
    scatter("Spruce", spruces, 1000, FOREST_NEAR, FOREST_FAR, trees, TREE_SPACING,
            (0.75, 1.25), bias=1.9, clearing=CLEARING)
    scatter("Alder", broadleaves, 110, FOREST_NEAR + 0.6, FOREST_FAR * 0.6, trees,
            TREE_SPACING * 1.6, (0.85, 1.15), bias=1.4, clearing=CLEARING)
    scatter("Bush", bushes, 520, 3.7, 20.0, Spacing(2.0), 1.2, (0.8, 1.7), bias=1.5)
    scatter("Tuft", [tuft], 1400, 2.9, 11.0, Spacing(1.0), 0.4, (0.7, 1.5))


# --- The car ----------------------------------------------------------------


def windshield_point(u: float, v: float, lift: float = 0.0) -> Vector:
    """u from -1 (left) to 1 across, v from 0 (bottom) to 1 up; bowed
    forward at the middle; lift moves it along the outward normal."""
    (y0, z0), (y1, z1) = WINDSHIELD_BOTTOM, WINDSHIELD_TOP
    half = WINDSHIELD_HALF[0] + (WINDSHIELD_HALF[1] - WINDSHIELD_HALF[0]) * v
    bow = 0.035 * (1.0 - u * u)
    point = Vector((u * half, y0 + (y1 - y0) * v + bow, z0 + (z1 - z0) * v))
    return point + windshield_normal() * lift


def windshield_normal() -> Vector:
    (y0, z0), (y1, z1) = WINDSHIELD_BOTTOM, WINDSHIELD_TOP
    return Vector((0.0, z1 - z0, y0 - y1)).normalized()


def build_body(m: Materials) -> None:
    cols, rows_count = 14, 10
    hood = []
    for r in range(rows_count + 1):
        t = r / rows_count
        y = WINDSHIELD_BOTTOM[0] + 0.02 + 1.5 * t
        row = []
        for c in range(cols + 1):
            x = -0.86 + 1.72 * c / cols
            crown = 0.03 * (1.0 - (x / 0.86) ** 2)
            row.append((x, y, 0.9 - 0.13 * t * t + crown))
        hood.append(row)

    def livery(_r: int, c: int) -> int:
        return 1 if 5 <= c < 9 else 0

    builder = Builder()
    builder.smooth = True
    builder.grid(hood, material_of=livery)
    mesh_object("Hood", builder, [m.paint, m.livery])

    simple("Cowl", m.cowl,
           lambda b: b.beam((-0.8, 0.84, 0.925), (0.8, 0.84, 0.925), 0.14, 0.03,
                            up=(0.0, 0.0, 1.0)), 0.3)

    glass_rows = [[windshield_point(u / 8.0 - 1.0, v / 6.0) for u in range(16, -1, -1)]
                  for v in range(7)]
    builder = Builder()
    builder.grid(glass_rows, uvs=[[(1.0 - u / 16.0, v / 6.0) for u in range(17)]
                                  for v in range(7)])
    mesh_object("Windshield", builder, [m.windshield])

    def frit(b: Builder) -> None:
        lift = -0.004
        for edge in ((0.0, 0.06), (0.92, 1.0)):
            for k in range(16):
                u0, u1 = k / 8.0 - 1.0, (k + 1) / 8.0 - 1.0
                b.face([b.vert(windshield_point(u0, edge[0], lift)),
                        b.vert(windshield_point(u1, edge[0], lift)),
                        b.vert(windshield_point(u1, edge[1], lift)),
                        b.vert(windshield_point(u0, edge[1], lift))])
        for side in (-1.0, 1.0):
            inner = side * 0.94
            corners = [windshield_point(side, 0.0, lift),
                       windshield_point(inner, 0.0, lift),
                       windshield_point(inner, 1.0, lift),
                       windshield_point(side, 1.0, lift)]
            if side > 0.0:
                corners.reverse()
            b.face([b.vert(c) for c in corners])

    simple("WindshieldFrit", m.frit, frit)

    def pillars(b: Builder) -> None:
        for side in (-1.0, 1.0):
            bottom = windshield_point(side, 0.0) + Vector((side * 0.03, 0, 0))
            top = windshield_point(side, 1.0) + Vector((side * 0.03, 0, 0))
            b.beam(bottom, top, 0.1, 0.05, up=(side, 0.0, 0.0))
        b.box_at((0.0, 0.2, ROOF_Z - 0.02), (1.4, 0.08, 0.05))

    simple("APillars", m.dash, pillars, 0.5)
    simple("Roof", m.headliner,
           lambda b: b.box_at((0.0, -0.55, ROOF_Z + 0.02), (1.5, 1.55, 0.05)), 0.4)
    simple("Floor", m.rubber,
           lambda b: b.box_at((0.0, -0.2, 0.24), (1.5, 2.1, 0.04)), 0.5)
    simple("Firewall", m.rubber,
           lambda b: b.box_at((0.0, 0.86, 0.55), (1.5, 0.04, 0.62)), 0.5)
    simple("RearBulkhead", m.carbon,
           lambda b: b.box_at((0.0, -1.3, 0.8), (1.5, 0.04, 1.15)), 0.5)
    simple("Tunnel", m.rubber,
           lambda b: b.box_at((0.0, -0.15, 0.34), (0.3, 1.3, 0.18)), 0.5)

    for side in (-1.0, 1.0):
        name = "Left" if side < 0.0 else "Right"

        def door(b: Builder, side=side) -> None:
            b.box_at((side * DOOR_X, -0.15, 0.64), (0.04, 1.5, 0.68))
            b.box_at((side * (DOOR_X - 0.04), -0.25, 0.86), (0.06, 0.9, 0.06))

        simple(f"DoorCard{name}", m.carbon, door, 0.5)
        simple(f"DoorStrap{name}", m.strap,
               lambda b, side=side: b.beam((side * (DOOR_X - 0.035), 0.1, 0.72),
                                           (side * (DOOR_X - 0.035), -0.35, 0.72),
                                           0.03, 0.006, up=(side, 0, 0)), 0.1)

        def side_window(b: Builder, side=side) -> None:
            x = side * (DOOR_X + 0.01)
            corners = [(x, -0.9, 0.98), (x, 0.62, 0.98), (x, 0.24, ROOF_Z),
                       (x, -0.9, ROOF_Z)]
            if side > 0.0:
                corners.reverse()
            b.face([b.vert(c) for c in corners], uvs=((0, 0), (1, 0), (1, 1),
                                                      (0, 1)))

        simple(f"SideWindow{name}", m.side_glass, side_window)


def build_cage(m: Materials) -> None:
    radius = 0.022
    nodes = []
    tubes = []

    for side in (-1.0, 1.0):
        x = side * 0.66
        floor_front = Vector((x, 0.62, 0.3))
        dash = Vector((x, 0.66, 0.9))
        roof_front = Vector((side * 0.58, 0.26, 1.3))
        roof_back = Vector((side * 0.62, MAIN_HOOP_Y, 1.31))
        hoop_floor = Vector((side * 0.66, MAIN_HOOP_Y, 0.28))
        door_low = Vector((x, 0.58, 0.48))
        door_high_back = Vector((x, MAIN_HOOP_Y, 0.88))
        door_low_back = Vector((x, MAIN_HOOP_Y, 0.48))
        door_high = Vector((x, 0.62, 0.86))
        tubes += [(floor_front, dash), (dash, roof_front), (roof_front, roof_back),
                  (roof_back, hoop_floor), (door_low, door_high_back),
                  (door_high, door_low_back)]
        nodes += [dash, roof_front, roof_back]

    tubes += [(Vector((-0.58, 0.26, 1.3)), Vector((0.58, 0.26, 1.3))),
              (Vector((-0.62, MAIN_HOOP_Y, 1.31)), Vector((0.62, MAIN_HOOP_Y, 1.31))),
              (Vector((-0.66, MAIN_HOOP_Y, 0.3)), Vector((0.62, MAIN_HOOP_Y, 1.31))),
              (Vector((-0.58, 0.26, 1.3)), Vector((0.62, MAIN_HOOP_Y, 1.31))),
              (Vector((0.58, 0.26, 1.3)), Vector((-0.62, MAIN_HOOP_Y, 1.31))),
              (Vector((-0.66, 0.64, 0.84)), Vector((0.66, 0.64, 0.84)))]

    def cage(b: Builder) -> None:
        b.smooth = True
        for start, end in tubes:
            b.rod(start, end, radius, 12)
        for node in nodes:
            b.sphere(radius * 1.25, 12, 6, Matrix.Translation(node))

    simple("RollCage", m.cage, cage, 0.3)

    padded = [(tubes[k][0], tubes[k][1]) for k in (1, 2, 7, 8)]
    padded.append(tubes[12])

    def padding(b: Builder) -> None:
        b.smooth = True
        for start, end in padded:
            along = (end - start).normalized()
            b.rod(start + along * 0.06, end - along * 0.06, radius * 1.9, 16)

    simple("CagePadding", m.padding, padding, 0.1)


def build_dashboard(m: Materials) -> None:
    outline = [(0.86, 0.55), (0.86, 0.93), (0.62, 0.93), (0.46, 0.9),
               (0.40, 0.82), (0.44, 0.62)]
    simple("Dashboard", m.dash,
           lambda b: b.prism(outline, 1.44, x_extrusion(0.0)), 0.5)

    hood_outline = [(0.58, 0.9), (0.58, 0.97), (0.44, 0.96), (0.40, 0.9)]
    simple("Binnacle", m.dash,
           lambda b: b.prism(hood_outline, 0.36, x_extrusion(DRIVER_X)), 0.5)

    tilt = Euler((math.radians(53.0), 0.0, 0.0))
    screen_centre = Vector((DRIVER_X, 0.425, 0.86))
    towards_driver = Vector((0.0, -0.8, 0.6))
    simple("DisplayBezel", m.carbon,
           lambda b: b.box_at(screen_centre, (0.24, 0.12, 0.012), tilt), 0.3)
    simple("Display", m.display,
           lambda b: b.box_at(screen_centre + towards_driver * 0.005,
                              (0.2, 0.085, 0.006), tilt), 0.3)

    panel_normal = Euler((math.radians(-11.0), 0.0, 0.0)).to_matrix() @ Vector(
        (0.0, -1.0, 0.0))
    panel = frame_matrix(Vector((0.12, 0.40, 0.72)), panel_normal)

    simple("SwitchPanel", m.aluminium,
           lambda b: b.box((0.34, 0.2, 0.008), panel), 0.2)
    toggles, rings, labels = Builder(0.1), Builder(0.1), Builder(0.05)
    leds = [Builder(0.1) for _ in m.leds]

    for row in range(3):
        for column in range(5):
            u = -0.13 + column * 0.065
            v = 0.06 - row * 0.055
            base = panel @ Vector((u, v, 0.006))
            lever = panel @ Vector((u, v + 0.012 * (1 if (row + column) % 3 else -1),
                                    0.03))
            rings.cylinder(0.008, 0.008, 12, panel @ Matrix.Translation((u, v, 0.006)))
            toggles.rod(base, lever, 0.0025, 8)
            toggles.sphere(0.0035, 8, 4, Matrix.Translation(lever))
            labels.box((0.03, 0.006, 0.001), panel @ Matrix.Translation(
                (u, v - 0.02, 0.0045)))
            led = leds[(row * 5 + column) % len(leds)]
            if (row + 2 * column) % 4 != 0:
                led.sphere(0.0035, 8, 4,
                           panel @ Matrix.Translation((u + 0.022, v + 0.012, 0.005)))

    mesh_object("Toggles", toggles, [m.chrome])
    mesh_object("ToggleRings", rings, [m.anodised])
    mesh_object("Labels", labels, [m.label])
    for led, material in zip(leds, m.leds):
        mesh_object(material.name, led, [material])

    simple("StartButton", m.button,
           lambda b: b.cylinder(0.018, 0.016, 20,
                                panel @ Matrix.Translation((0.13, -0.07, 0.01))), 0.1)


def build_controls(m: Materials) -> None:
    hub = frame_matrix(WHEEL_CENTRE, WHEEL_AXIS)

    def wheel(b: Builder) -> None:
        b.torus(WHEEL_RADIUS, 0.017, 48, 12, hub)

    simple("SteeringWheel", m.alcantara, wheel, 0.1)

    def spokes(b: Builder) -> None:
        b.smooth = True
        for angle in (0.0, math.pi, -math.pi / 2.0):
            end = hub @ Vector((math.cos(angle) * WHEEL_RADIUS,
                                math.sin(angle) * WHEEL_RADIUS, 0.0))
            b.beam(hub @ Vector((0, 0, 0.03)), end, 0.035, 0.008, up=WHEEL_AXIS)
        b.cylinder(0.045, 0.05, 20, hub @ Matrix.Translation((0, 0, 0.02)))
        b.rod(WHEEL_CENTRE - WHEEL_AXIS * 0.02, Vector((DRIVER_X, 0.62, 0.72)),
              0.022, 12)

    simple("WheelSpokes", m.anodised, spokes, 0.1)
    simple("WheelBoss", m.carbon,
           lambda b: b.cylinder(0.03, 0.012, 20, hub @ Matrix.Translation(
               (0, 0, 0.05))), 0.1)
    marker_top = hub @ Vector((0.0, WHEEL_RADIUS, 0.0))
    simple("WheelMarker", m.harness,
           lambda b: b.box((0.02, 0.012, 0.038), frame_matrix(
               marker_top, WHEEL_AXIS)), 0.1)

    def levers(b: Builder) -> None:
        b.smooth = True
        b.rod((-0.06, -0.05, 0.42), (-0.08, 0.12, 0.88), 0.012, 12)
        b.rod((-0.11, 0.25, 0.44), (-0.15, 0.36, 0.72), 0.01, 12)
        b.box_at((-0.06, -0.04, 0.44), (0.07, 0.1, 0.06))

    simple("Levers", m.aluminium, levers, 0.2)
    simple("HandbrakeGrip", m.carbon,
           lambda b: b.capsule((-0.08, 0.1, 0.84), (-0.085, 0.135, 0.93), 0.02),
           0.1)
    simple("ShifterKnob", m.anodised,
           lambda b: b.sphere(0.025, 16, 8, Matrix.Translation((-0.152, 0.365, 0.74))),
           0.1)


def build_seats(m: Materials) -> None:
    for x, name in ((DRIVER_X, "Driver"), (-DRIVER_X, "CoDriver")):
        def seat(b: Builder, x=x) -> None:
            b.box_at((x, -0.25, 0.36), (0.46, 0.5, 0.1))
            b.box_at((x, -0.58, 0.82), (0.46, 0.1, 0.85),
                     (math.radians(12.0), 0.0, 0.0))
            for side in (-1.0, 1.0):
                b.box_at((x + side * 0.24, -0.35, 0.55), (0.06, 0.55, 0.4))
                b.box_at((x + side * 0.22, -0.6, 1.14), (0.05, 0.14, 0.2),
                         (math.radians(12.0), 0.0, 0.0))

        simple(f"{name}Seat", m.seat, seat, 0.15)


def build_driver(m: Materials) -> None:
    hips = Vector((DRIVER_X, -0.3, 0.5))
    simple("Torso", m.suit,
           lambda b: b.lathe([(0.0, 0.0), (0.15, 0.04), (0.17, 0.25), (0.18, 0.42),
                              (0.12, 0.52), (0.0, 0.54)], 20,
                             Matrix.Translation(hips)
                             @ Euler((math.radians(14.0), 0.0, 0.0)).to_matrix().to_4x4()
                             @ Matrix.Diagonal((1.2, 0.75, 1.0, 1.0)), False, False),
           0.15)

    hans = Matrix.Translation(SHOULDER + Vector((0, -0.04, 0.05)))
    simple("Hans", m.hans,
           lambda b: b.torus(0.11, 0.025, 24, 8, hans @ Matrix.Diagonal(
               (1.1, 0.9, 1.0, 1.0))), 0.1)

    shell = (Matrix.Translation(HEAD)
             @ Euler((math.radians(-8.0), 0.0, 0.0)).to_matrix().to_4x4()
             @ Matrix.Diagonal((0.98, 1.1, 1.05, 1.0)))
    # The onboard camera sits inside the helmet, so the shell stops at the
    # camera's eye plane, the visor closing the front for the orbit view.
    forward = (CAMERA_TARGET - CAMERA_EYE).normalized()

    def helmet(b: Builder) -> None:
        b.sphere(0.145, 28, 14, shell)
        ahead = [v for v in b.bm.verts if (v.co - CAMERA_EYE).dot(forward) > -0.01]
        bmesh.ops.delete(b.bm, geom=ahead, context="VERTS")

    simple("Helmet", m.helmet, helmet, 0.2)

    def visor(b: Builder) -> None:
        rows = []
        for e in range(6):
            elevation_angle = math.radians(-25.0 + 40.0 * e / 5)
            row = []
            for a in range(11):
                azimuth = math.radians(70.0 - 140.0 * a / 10)
                direction = Vector((math.sin(azimuth) * math.cos(elevation_angle),
                                    math.cos(azimuth) * math.cos(elevation_angle),
                                    math.sin(elevation_angle)))
                row.append(shell @ (direction * 0.152))
            rows.append(row)
        b.grid(rows)

    simple("Visor", m.visor, visor, 0.2)

    grips = []
    for side in (-1.0, 1.0):
        hand = frame_matrix(WHEEL_CENTRE, WHEEL_AXIS) @ Vector(
            (side * WHEEL_RADIUS, 0.03, 0.0))
        shoulder = SHOULDER + Vector((side * 0.2, 0.0, 0.0))
        elbow = (shoulder + hand) * 0.5 + Vector((side * 0.1, -0.02, -0.12))
        grips.append((side, shoulder, elbow, hand))

    def arms(b: Builder) -> None:
        for _side, shoulder, elbow, hand in grips:
            b.capsule(shoulder, elbow, 0.058)
            b.capsule(elbow, hand + (elbow - hand).normalized() * 0.07, 0.048)
        for side in (-1.0, 1.0):
            hip = hips + Vector((side * 0.1, 0.0, 0.0))
            knee = Vector((DRIVER_X + side * 0.13, 0.18, 0.62))
            ankle = Vector((DRIVER_X + side * 0.1, 0.62, 0.35))
            b.capsule(hip, knee, 0.075)
            b.capsule(knee, ankle, 0.055)

    simple("Arms", m.suit, arms, 0.15)

    def stripes(b: Builder) -> None:
        for _side, shoulder, elbow, _hand in grips:
            b.rod(shoulder + Vector((0, 0, 0.055)), elbow + Vector((0, 0, 0.047)),
                  0.012, 8)

    simple("SuitStripes", m.suit_panel, stripes, 0.1)

    def gloves(b: Builder) -> None:
        for side, _shoulder, elbow, hand in grips:
            fist = (Matrix.Translation(hand)
                    @ (hand - elbow).to_track_quat("Z", "Y").to_matrix().to_4x4()
                    @ Matrix.Diagonal((1.0, 0.8, 1.35, 1.0)))
            b.sphere(0.042, 16, 8, fist)
            b.capsule(hand + (elbow - hand).normalized() * 0.07,
                      hand + (elbow - hand).normalized() * 0.12, 0.05)
            thumb = hand + Vector((-side * 0.03, -0.01, 0.035))
            b.capsule(hand, thumb, 0.014)

    simple("Gloves", m.glove, gloves, 0.1)

    def harness(b: Builder) -> None:
        for side in (-1.0, 1.0):
            top = SHOULDER + Vector((side * 0.08, -0.1, 0.03))
            front = SHOULDER + Vector((side * 0.07, 0.13, -0.02))
            lap = hips + Vector((side * 0.06, 0.17, 0.08))
            b.beam(top, front, 0.05, 0.008, up=(0.0, 1.0, 0.0))
            b.beam(front, lap, 0.05, 0.008, up=(0.0, 1.0, 0.0))
            b.beam(hips + Vector((side * 0.2, 0.1, 0.0)), lap, 0.05, 0.008,
                   up=(0.0, 0.0, 1.0))
        b.box_at(hips + Vector((0.0, 0.18, 0.08)), (0.09, 0.02, 0.09))

    simple("Harness", m.harness, harness, 0.1)


def build_wiper(m: Materials) -> None:
    pivot = windshield_point(0.45, 0.0, 0.018)
    mount = bpy.data.objects.new("WiperMount", None)
    mount.matrix_world = frame_matrix(pivot, windshield_normal(), (-1.0, 0.0, 0.0))
    bpy.context.scene.collection.objects.link(mount)

    def wiper(b: Builder) -> None:
        b.cylinder(0.018, 0.03, 16, Matrix.Translation((0.0, 0.0, -0.005)))
        b.beam((0.0, 0.0, 0.006), (0.62, 0.03, 0.006), 0.014, 0.008)
        b.beam((0.12, 0.05, 0.012), (0.66, 0.07, 0.012), 0.012, 0.012)
        b.beam((0.36, 0.035, -0.004), (0.92, 0.07, -0.004), 0.02, 0.008,
               up=(0.0, 1.0, 0.0))

    arm = simple("Wiper", m.wiper, wiper, 0.1, parent=mount)
    sweep(arm)


def sweep(arm) -> None:
    action = bpy.data.actions.new("Wipers")
    action.use_frame_range = True
    action.frame_start = 0
    action.frame_end = LOOP_FRAMES
    action.use_cyclic = True
    arm.animation_data_create()
    arm.animation_data.action = action
    bpy.context.preferences.edit.keyframe_new_interpolation_type = "BEZIER"
    arm.rotation_mode = "XYZ"

    for seconds, angle in ((0.0, 0.0), (0.75, 1.72), (1.5, 0.0),
                           (LOOP_SECONDS, 0.0)):
        arm.rotation_euler = (0.0, 0.0, angle)
        arm.keyframe_insert("rotation_euler", index=2, frame=seconds * FPS)

    arm.rotation_euler = (0.0, 0.0, 0.0)


# --- Light, camera, scene -----------------------------------------------------


def build_sun() -> None:
    light = bpy.data.lights.new("OvercastSun", "SUN")
    light.color = (0.92, 0.95, 1.0)
    light.energy = SUN_LUX / LUMENS_PER_WATT
    light.angle = math.radians(8.0)
    sun = bpy.data.objects.new("OvercastSun", light)
    sun.rotation_mode = "QUATERNION"
    sun.rotation_quaternion = Vector((0.45, 0.35, -0.82)).to_track_quat("-Z", "Y")
    bpy.context.scene.collection.objects.link(sun)


def build_camera() -> None:
    camera = bpy.data.cameras.new("RallyCamera")
    camera.sensor_fit = "VERTICAL"
    camera.angle_y = math.radians(52.0)
    camera.clip_start = 0.02
    camera.clip_end = 600.0

    obj = bpy.data.objects.new("RallyCamera", camera)
    obj.location = CAMERA_EYE
    obj.rotation_mode = "QUATERNION"
    obj.rotation_quaternion = (CAMERA_TARGET - CAMERA_EYE).to_track_quat("-Z", "Y")
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.scene.camera = obj


def configure_scene() -> None:
    scene = bpy.context.scene
    scene.render.fps = FPS
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    scene.frame_start = 0
    scene.frame_end = LOOP_FRAMES
    scene.frame_set(0)

    world = bpy.data.worlds.new("Overcast")
    world.color = (0.55, 0.58, 0.6)
    scene.world = world


# --- Export hooks -------------------------------------------------------------


def read_glb(path: Path) -> tuple[dict, bytearray]:
    data = path.read_bytes()
    json_length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + json_length])
    start = 20 + json_length
    binary_length = struct.unpack_from("<I", data, start)[0]
    return document, bytearray(data[start + 8:start + 8 + binary_length])


def write_glb(path: Path, document: dict, binary: bytearray) -> None:
    binary.extend(b"\0" * (-len(binary) % 4))
    document["buffers"][0]["byteLength"] = len(binary)
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    length = 12 + 8 + len(text) + 8 + len(binary)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, length)
                     + struct.pack("<II", len(text), 0x4E4F534A) + text
                     + struct.pack("<II", len(binary), 0x004E4942) + binary)


def add_float_accessor(document: dict, binary: bytearray, rows) -> int:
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


def instanced_node(document: dict, binary: bytearray, mesh: int,
                   members: list) -> dict:
    """One node drawing mesh at every member's transform. It stands amid them,
    so the renderer sorts its draws by where they are."""
    places = np.array([node.get("translation", [0, 0, 0]) for node in members])
    centre = np.rint(places.mean(axis=0))
    turns = [node.get("rotation", [0, 0, 0, 1]) for node in members]
    scales = [node.get("scale", [1, 1, 1]) for node in members]
    attributes = {
        name: add_float_accessor(document, binary, rows)
        for name, rows in (("TRANSLATION", places - centre),
                           ("ROTATION", turns), ("SCALE", scales))}
    return {"name": document["meshes"][mesh]["name"] + "_Instances",
            "mesh": mesh, "translation": centre.tolist(),
            "extensions": {INSTANCING_EXTENSION: {"attributes": attributes}}}


def instance_repeated_meshes(document: dict, binary: bytearray) -> None:
    """Root nodes showing one mesh, that neither move nor carry anything else,
    become an EXT_mesh_gpu_instancing node per INSTANCE_CELL."""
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

    removed, added = set(), []
    for mesh, members in sharing.items():
        if len(members) < INSTANCED_FROM:
            continue
        cells = {}
        for index in members:
            x, _, z = nodes[index].get("translation", [0, 0, 0])
            cell = (math.floor(x / INSTANCE_CELL), math.floor(z / INSTANCE_CELL))
            cells.setdefault(cell, []).append(nodes[index])
        added.extend(instanced_node(document, binary, mesh, cells[cell])
                     for cell in sorted(cells))
        removed.update(members)

    kept = [index for index in range(len(nodes)) if index not in removed]
    renumbered = {old: new for new, old in enumerate(kept)}
    document["nodes"] = [nodes[index] for index in kept] + added
    scene["nodes"] = [renumbered[i] for i in scene["nodes"] if i not in removed]
    scene["nodes"].extend(range(len(kept), len(kept) + len(added)))
    for node in document["nodes"]:
        if "children" in node:
            node["children"] = [renumbered[i] for i in node["children"]]
    for animation in document.get("animations", []):
        for channel in animation["channels"]:
            if "node" in channel["target"]:
                channel["target"]["node"] = renumbered[channel["target"]["node"]]
    for key in ("extensionsUsed", "extensionsRequired"):
        document.setdefault(key, []).append(INSTANCING_EXTENSION)


class RallyExportHooks:
    ran = False

    def post_export_hook(self, export_settings):
        try:
            path = Path(export_settings["gltf_filepath"])
            document, binary = read_glb(path)
            instance_repeated_meshes(document, binary)
            write_glb(path, document, binary)
            RallyExportHooks.ran = True
        except Exception:
            # The exporter would only log it, leaving a .glb without instances.
            traceback.print_exc()
            sys.stdout.flush()
            sys.stderr.flush()
            os._exit(1)


def exporting_in_this_run() -> bool:
    return "--" in sys.argv and any(
        argument.endswith(".glb") for argument in sys.argv[sys.argv.index("--"):])


def check_hooks_ran() -> None:
    if exporting_in_this_run() and not RallyExportHooks.ran:
        print("RallyCockpit.py: the glTF exporter never ran its hook, so the .glb "
              "has no instances", file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module: this
    script's hooks join them as a module of their own."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = RallyExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


def main() -> None:
    m = Materials()
    build_road(m)
    build_forest(m)
    build_body(m)
    build_cage(m)
    build_dashboard(m)
    build_controls(m)
    build_seats(m)
    build_driver(m)
    build_wiper(m)
    build_sun()
    build_camera()
    configure_scene()
    register_export_hooks()


main()
