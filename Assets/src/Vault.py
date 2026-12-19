"""Generate Assets/Vault.glb: the Vault demo's scene (CC0).

A collector's vault at night: a polished black marble floor, dark plaster
walls, a round vault door, a neon sign over the far wall, and five exhibits
that each show one material: a car-paint sculpture (metallic flakes under
clearcoat), a large many-faceted diamond (dispersion) on a black pedestal in a
glass vitrine (transmission and volume), a brushed-steel watch (anisotropy),
a beetle beside a soap film (iridescence) and a jade lantern (diffuse
transmission). A rectangular ceiling panel lights the vitrine, spotlights
the exhibits, and a light inside the lantern shines through its jade.

Everything that moves is keyed in one action, "Loop", LOOP_SECONDS long and
seamless: the sculpture and the diamond turn whole turns, and the camera,
"VaultCamera", flies one closed spline through CAMERA_KEYS.

Textures. Each textured surface uses a texture set baked here from a
procedural Cycles node graph onto a unit square: albedo (sRGB), a
tangent-space normal map (OpenGL convention, as glTF has it), ORM
(occlusion, roughness and metallic in red, green and blue) and height, each
of the set's TEXTURE size, tiling every `tile` metres. The normal map and
the occlusion are worked out from the baked height, so the three agree.
Blender's exporter writes them as JPEGs; the export hook replaces each with
a Basis Universal KTX2 image (KHR_texture_basisu, required, no fallback)
encoded from the baked values rather than the JPEG by Basis Universal's
basisu tool, which the export finds through EACP_MODELS_BASISU
(blender_export_assets sets it; Tools/basisu/BuildBasisu.cmake builds it):
ETC1S for albedo (sRGB); UASTC for the normal map, x in RGB and y in alpha
(RRRG, which a loader transcodes to two-channel BC5); UASTC with
rate-distortion optimisation and Zstandard for ORM and height (RRR, one
channel). Each carries the mip chain worked out here down to 1x1, colour
averaged as linear light and normals renormalised.

Extensions. Blender 5.3's exporter writes KHR_materials_clearcoat, sheen,
anisotropy, iridescence, transmission, volume, ior, dispersion,
emissive_strength and KHR_lights_punctual itself. VaultExportHooks, an
exporter hook this script registers, adds after it writes the file:
- KHR_texture_basisu: the KTX2 images above, in place of the JPEGs;
- KHR_materials_diffuse_transmission on the jade, which Blender has no
  input for;
- the soap film's iridescenceThicknessTexture: a film draining thin at the
  top and thick at the bottom, swirled, computed here (thickness in green,
  as the extension reads it, UASTC like ORM);
- EACP_materials_height, this project's own, on every textured material:
  {"heightTexture": textureInfo, "heightScale": metres}, the height map,
  white at the surface and black heightScale metres below it.
The exporter skips area lights (KHR_lights_punctual has none), so the nodes
"CeilingPanel" and "SoapLamp" carry their rectangular lights in extras:
eacpRectLight = {"width", "height" (metres, along the node's local X and
Y), "color" (linear RGB), "intensity" (luminance, nits)}, emitting down the
node's local -Z as a glTF spot light does. Every light's node records
castsShadows and shadowRadius (its source's radius for soft shadows, in
metres) in its extras.

blender_export_assets (CMake/BlenderExport.cmake) runs it in Blender's empty
scene and exports the result. To look at the scene in Blender:

    blender --factory-startup --python Assets/src/Vault.py

The scene is authored in Blender's Z-up axes; the exporter turns it Y-up, so
a Blender point (x, y, z) lands at glTF (x, z, -y).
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
import traceback
import types
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

FPS = 24
LOOP_SECONDS = 36
LOOP_FRAMES = LOOP_SECONDS * FPS
TAU = 2.0 * math.pi
RANDOM = random.Random(1873)

ROOM_HALF_X = 4.0
ROOM_HALF_Y = 3.2
ROOM_HEIGHT = 3.6
WALL = 0.2
FLOOR_TILE = 0.8

VITRINE = Vector((0.0, 0.0))
VITRINE_PLINTH = (0.9, 0.9, 0.95)
VITRINE_GLASS = (0.8, 0.8, 0.55)
GLASS_THICKNESS = 0.01

SCULPTURE = Vector((-2.5, 1.6))
SCULPTURE_PLINTH = (0.7, 0.7, 0.45)
WATCH = Vector((-2.5, -1.5))
BEETLE = Vector((2.5, -1.5))
LANTERN = Vector((2.5, 1.6))
EXHIBIT_PLINTH = (0.5, 0.5, 1.0)
DOOR_CENTRE = Vector((-ROOM_HALF_X, 0.0, 1.3))
DOOR_RADIUS = 1.0
NEON_CENTRE = Vector((0.0, ROOM_HALF_Y, 2.55))

# Light outputs in the exported file: candela for spot and point lights,
# nits for the ceiling panel.
SPOT_CANDELA = 120.0
DIAMOND_SPOT_CANDELA = 220.0
LANTERN_CANDELA = 4.0
NEON_GLOW_CANDELA = 3.0
PANEL_NITS = 80.0
PANEL_SIZE = (1.6, 0.5)
NEON_STRENGTH = 30.0
PANEL_STRENGTH = 20.0

# The soap film's light box, hung where the film, tilted back in its ring,
# mirrors it towards the exhibit's close-up: a thin film shows its colours
# only in what it reflects, and the vault around it is dark.
SOAP_LAMP = Vector((2.6, -0.85, 2.4))
SOAP_LAMP_SIZE = (0.6, 0.45)
SOAP_LAMP_NITS = 12.0
SOAP_FILM_TILT = 128.0
SOAP_FILM_TURN = 32.0

# The exporter's "Standard" lighting mode writes a point or spot lamp's power
# P (W) as P / (4 pi) * 683 candela; an area lamp of power P and area A
# glows at P * 683 / (pi A) nits.
LUMENS_PER_WATT = 683.0

# (seconds to the next key, eye, target) on a closed spline: the last key
# flows back into the first.
CAMERA_KEYS = [
    (3.0, (0.0, -2.55, 1.9), (0.0, 0.6, 1.15)),
    (3.0, (-1.05, -1.0, 1.4), (0.0, 0.0, 1.05)),
    (3.0, (0.2, -0.82, 1.22), (0.0, 0.0, 1.02)),
    (3.0, (1.1, 0.75, 1.35), (0.0, 0.0, 1.05)),
    (3.0, (-0.9, 1.6, 1.85), (0.0, ROOM_HALF_Y, 2.4)),
    (3.0, (-1.45, 0.65, 1.4), (-2.5, 1.6, 1.0)),
    (3.0, (-2.0, -0.1, 1.55), (-ROOM_HALF_X, 0.0, 1.3)),
    (3.0, (-1.85, -0.95, 1.38), (-2.5, -1.5, 1.08)),
    (3.0, (0.0, -1.95, 1.55), (-0.6, -0.6, 1.1)),
    (3.0, (1.75, -0.85, 1.42), (2.5, -1.5, 1.16)),
    (3.0, (1.7, 0.85, 1.4), (2.5, 1.6, 1.2)),
    (3.0, (1.6, -2.25, 2.0), (0.0, 0.4, 1.1)),
]
CAMERA_EASE = 0.5
CAMERA_HEIGHT_OF_VIEW = 40.0

# Where the camera must not go: (centre, radius) in plan, for the exhibits.
KEEP_OUT = [
    (VITRINE, 0.7),
    (SCULPTURE, 0.62),
    (WATCH, 0.5),
    (BEETLE, 0.5),
    (LANTERN, 0.5),
]

BAKE_SAMPLES = 4
JPEG_QUALITY = 90

HOOK_MODULE = "eacp_vault_gltf_hooks"
HEIGHT_EXTENSION = "EACP_materials_height"
DIFFUSE_TRANSMISSION_EXTENSION = "KHR_materials_diffuse_transmission"
IRIDESCENCE_EXTENSION = "KHR_materials_iridescence"

TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="vault-textures-"))
atexit.register(shutil.rmtree, TEXTURE_DIRECTORY, ignore_errors=True)


# --- Node graphs ------------------------------------------------------------


class Graph:
    """Adds nodes to a node tree, linking each input given a socket and
    setting it when given a value."""

    def __init__(self, tree):
        self.tree = tree
        self.nodes = tree.nodes
        self.links = tree.links

    def set(self, socket, value):
        if isinstance(value, bpy.types.NodeSocket):
            self.links.new(value, socket)
        else:
            socket.default_value = value

    def node(self, kind: str, inputs=None, **settings):
        node = self.nodes.new(kind)

        for name, value in settings.items():
            setattr(node, name, value)

        for key, value in (inputs or {}).items():
            self.set(node.inputs[key], value)

        return node

    def math(self, operation: str, a, b=None, clamp: bool = False):
        node = self.node("ShaderNodeMath", operation=operation, use_clamp=clamp)
        self.set(node.inputs[0], a)
        if b is not None:
            self.set(node.inputs[1], b)
        return node.outputs[0]

    def add(self, a, b):
        return self.math("ADD", a, b)

    def sub(self, a, b):
        return self.math("SUBTRACT", a, b)

    def mul(self, a, b):
        return self.math("MULTIPLY", a, b)

    def uv(self):
        return self.node("ShaderNodeTexCoord").outputs["UV"]

    def torus(self, radius_u: float, radius_v: float):
        """UV wrapped onto a flat torus in 4D, so noise over it tiles in both
        directions: a vector and a W, radius_u and radius_v round."""
        parts = self.node("ShaderNodeSeparateXYZ", {"Vector": self.uv()})
        u = self.mul(parts.outputs["X"], TAU)
        v = self.mul(parts.outputs["Y"], TAU)
        vector = self.node("ShaderNodeCombineXYZ", {
            "X": self.mul(self.math("COSINE", u), radius_u),
            "Y": self.mul(self.math("SINE", u), radius_u),
            "Z": self.mul(self.math("COSINE", v), radius_v),
        }).outputs[0]
        return vector, self.mul(self.math("SINE", v), radius_v)

    def noise(self, coordinates, scale: float, detail: float = 4.0,
              roughness: float = 0.5, distortion: float = 0.0):
        vector, w = coordinates
        node = self.node("ShaderNodeTexNoise", {
            "Vector": vector, "Scale": scale, "Detail": detail,
            "Roughness": roughness, "Distortion": distortion,
        }, noise_dimensions="4D" if w is not None else "3D")
        if w is not None:
            self.set(node.inputs["W"], w)
        return node

    def voronoi(self, coordinates, scale: float, feature: str = "F1",
                randomness: float = 1.0):
        vector, w = coordinates
        node = self.node("ShaderNodeTexVoronoi", {
            "Vector": vector, "Scale": scale, "Randomness": randomness,
        }, voronoi_dimensions="4D" if w is not None else "3D", feature=feature)
        if w is not None:
            self.set(node.inputs["W"], w)
        return node

    def ramp(self, fac, stops):
        """stops: (position, (r, g, b)) in scene-linear colour."""
        node = self.node("ShaderNodeValToRGB")
        self.set(node.inputs["Fac"], fac)
        elements = node.color_ramp.elements

        while len(elements) < len(stops):
            elements.new(0.5)

        for element, (position, colour) in zip(elements, stops):
            element.position = position
            element.color = (*colour, 1.0)

        return node.outputs["Color"]

    def mix(self, fac, a, b):
        node = self.node("ShaderNodeMix", data_type="RGBA")
        sockets = {socket.identifier: socket for socket in node.inputs}
        self.set(sockets["Factor_Float"], fac)
        self.set(sockets["A_Color"], a if not isinstance(a, tuple) else (*a, 1.0))
        self.set(sockets["B_Color"], b if not isinstance(b, tuple) else (*b, 1.0))
        return next(s for s in node.outputs if s.identifier == "Result_Color")

    def step(self, value, low: float, high: float):
        """0 below low, 1 above high, smooth between."""
        return self.node("ShaderNodeMapRange", {
            "Value": value, "From Min": low, "From Max": high,
        }, interpolation_type="SMOOTHSTEP").outputs["Result"]

    def pack(self, red, green, blue):
        return self.node("ShaderNodeCombineColor", {
            "Red": red, "Green": green, "Blue": blue,
        }).outputs[0]


# --- Texture sets -----------------------------------------------------------


@dataclass
class Recipe:
    """A procedural surface: build returns the sockets of its colour,
    roughness, metallic and height (0 to 1), and optionally "flakes", a
    random colour per flake that tilts the normal map. depth is the height
    map's range in metres, as parallax reads it; relief, when given, is the
    shallower range the normal map is derived with, so a surface deep enough
    for parallax keeps the fine slopes of its texture from turning harsh."""

    name: str
    size: int
    tile: float
    depth: float
    build: object
    flake_tilt: float = 0.0
    relief: float = None

    @property
    def normal_depth(self) -> float:
        return self.depth if self.relief is None else self.relief


@dataclass
class TextureSet:
    name: str
    tile: float
    depth: float
    albedo: object
    normal: object
    orm: object
    height: object
    height_path: Path = field(default=None)


def marble(g: Graph):
    """Nero marble floor slabs: white veins in black stone, a grout groove
    round the edge of the square."""
    uv = g.uv()
    coordinates = (uv, None)
    stretched = (g.node("ShaderNodeVectorMath", {0: uv, 1: (0.7, 1.4, 1.0)},
                        operation="MULTIPLY").outputs[0], None)

    def vein(scale: float, width: float, offset: float):
        field = g.noise((g.node("ShaderNodeVectorMath",
                                {0: stretched[0], 1: (offset, offset, offset)},
                                operation="ADD").outputs[0], None),
                        scale, 7.0, 0.58, distortion=0.6).outputs["Fac"]
        return g.sub(1.0, g.step(g.math("ABSOLUTE", g.sub(field, 0.5)), 0.0, width))

    veins = g.math("MAXIMUM", vein(1.3, 0.014, 0.0),
                   g.mul(vein(3.0, 0.008, 7.3), 0.45))
    cloud = g.noise(coordinates, 5.0, 8.0, 0.6).outputs["Fac"]

    parts = g.node("ShaderNodeSeparateXYZ", {"Vector": uv})
    u, v = parts.outputs["X"], parts.outputs["Y"]
    edge = g.math("MINIMUM",
                  g.math("MINIMUM", u, g.sub(1.0, u)),
                  g.math("MINIMUM", v, g.sub(1.0, v)))
    grout = g.sub(1.0, g.step(edge, 0.003, 0.007))

    stone = g.ramp(cloud, [(0.3, (0.008, 0.008, 0.009)),
                           (0.7, (0.022, 0.021, 0.024))])
    veined = g.mix(veins, stone, (0.62, 0.6, 0.56))
    colour = g.mix(grout, veined, (0.012, 0.012, 0.012))
    roughness = g.add(0.05, g.add(g.mul(veins, 0.05), g.mul(grout, 0.6)))
    height = g.sub(g.sub(1.0, g.mul(grout, 0.9)), g.mul(veins, 0.02))
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


def plaster(g: Graph):
    """Deep teal-grey painted plaster."""
    coordinates = g.torus(1.0, 1.0)
    broad = g.noise(coordinates, 1.4, 4.0, 0.55).outputs["Fac"]
    fine = g.noise(coordinates, 14.0, 10.0, 0.7).outputs["Fac"]
    colour = g.ramp(broad, [(0.35, (0.03, 0.043, 0.048)),
                            (0.65, (0.048, 0.062, 0.068))])
    roughness = g.add(0.72, g.mul(fine, 0.18))
    height = g.add(g.mul(fine, 0.65), g.mul(broad, 0.35))
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


def stone(g: Graph):
    """Honed dark basalt with pale specks, for the plinths."""
    coordinates = g.torus(1.0, 1.0)
    body = g.noise(coordinates, 3.5, 6.0, 0.6).outputs["Fac"]
    cells = g.voronoi(coordinates, 38.0).outputs["Distance"]
    speck = g.sub(1.0, g.step(cells, 0.04, 0.12))
    base = g.ramp(body, [(0.3, (0.045, 0.045, 0.048)),
                         (0.7, (0.085, 0.083, 0.082))])
    colour = g.mix(g.mul(speck, 0.6), base, (0.32, 0.31, 0.29))
    roughness = g.add(0.38, g.mul(body, 0.2))
    height = g.add(g.mul(body, 0.8), g.mul(speck, 0.2))
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


def brushed_steel(g: Graph):
    """Fine brushing marks running along the texture's u."""
    coordinates = g.torus(0.12, 6.0)
    streaks = g.noise(coordinates, 4.0, 12.0, 0.72).outputs["Fac"]
    scratches = g.noise(g.torus(0.4, 18.0), 3.0, 4.0, 0.5).outputs["Fac"]
    marks = g.add(g.mul(streaks, 0.7), g.mul(scratches, 0.3))
    colour = g.ramp(marks, [(0.3, (0.5, 0.505, 0.515)),
                            (0.7, (0.64, 0.645, 0.655))])
    roughness = g.add(0.2, g.mul(marks, 0.16))
    return dict(colour=colour, roughness=roughness, metallic=1.0, height=marks)


def car_paint(g: Graph):
    """Candy-red metallic base: random flakes and a faint orange peel."""
    coordinates = g.torus(1.0, 1.0)
    flakes = g.voronoi(coordinates, 26.0).outputs["Color"]
    flake_parts = g.node("ShaderNodeSeparateColor", {"Color": flakes})
    sparkle = flake_parts.outputs["Red"]
    peel = g.noise(coordinates, 5.0, 2.0, 0.5).outputs["Fac"]
    colour = g.ramp(sparkle, [(0.0, (0.3, 0.008, 0.014)),
                              (1.0, (0.62, 0.03, 0.04))])
    roughness = g.add(0.3, g.mul(flake_parts.outputs["Green"], 0.15))
    return dict(colour=colour, roughness=roughness, metallic=0.9, height=peel,
                flakes=flakes)


def beetle_shell(g: Graph):
    """A jewel beetle's elytra: punctures in rows of fine striations."""
    pits = g.voronoi(g.torus(1.0, 1.0), 16.0).outputs["Distance"]
    pit = g.sub(1.0, g.step(pits, 0.05, 0.2))
    striations = g.noise(g.torus(0.2, 4.0), 3.0, 6.0, 0.6).outputs["Fac"]
    colour = g.ramp(striations, [(0.3, (0.008, 0.035, 0.016)),
                                 (0.7, (0.018, 0.065, 0.03))])
    roughness = g.add(0.16, g.mul(pit, 0.22))
    height = g.add(g.mul(g.sub(1.0, pit), 0.6), g.mul(striations, 0.4))
    return dict(colour=colour, roughness=roughness, metallic=0.85, height=height)


def jade(g: Graph):
    """Mottled nephrite with pale veins."""
    coordinates = g.torus(1.0, 1.0)
    clouds = g.noise(coordinates, 1.2, 3.0, 0.45, distortion=0.8).outputs["Fac"]
    ridge = g.noise(coordinates, 1.0, 4.0, 0.5, distortion=1.0).outputs["Fac"]
    veins = g.sub(1.0, g.step(g.math("ABSOLUTE", g.sub(ridge, 0.5)), 0.0, 0.02))
    body = g.ramp(clouds, [(0.3, (0.03, 0.2, 0.07)),
                           (0.5, (0.05, 0.27, 0.1)),
                           (0.75, (0.09, 0.36, 0.15))])
    colour = g.mix(g.mul(veins, 0.45), body, (0.3, 0.48, 0.32))
    roughness = g.add(0.14, g.mul(clouds, 0.1))
    height = g.add(g.mul(clouds, 0.7), g.mul(veins, 0.3))
    return dict(colour=colour, roughness=roughness, metallic=0.0, height=height)


RECIPES = [
    Recipe("Marble", 1024, FLOOR_TILE, 0.006, marble, relief=0.002),
    Recipe("Plaster", 512, 1.5, 0.012, plaster, relief=0.003),
    Recipe("Stone", 512, 0.6, 0.01, stone, relief=0.0015),
    Recipe("BrushedSteel", 512, 0.2, 0.00015, brushed_steel),
    Recipe("CarPaint", 512, 0.12, 0.00005, car_paint, flake_tilt=0.35),
    Recipe("BeetleShell", 512, 0.05, 0.00012, beetle_shell),
    Recipe("Jade", 512, 0.3, 0.0004, jade),
]


class Baker:
    """Bakes a recipe's channels from Cycles onto a unit square, as emission,
    into float images read back as arrays."""

    def __init__(self):
        scene = bpy.context.scene
        scene.render.engine = "CYCLES"
        scene.cycles.device = "CPU"
        scene.cycles.samples = BAKE_SAMPLES
        scene.render.bake.margin = 0

        mesh = bpy.data.meshes.new("BakeSquare")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [],
                         [(0, 1, 2, 3)])
        layer = mesh.uv_layers.new(name="UVMap")
        for loop, uv in zip(layer.data, [(0, 0), (1, 0), (1, 1), (0, 1)]):
            loop.uv = uv

        self.square = bpy.data.objects.new("BakeSquare", mesh)
        scene.collection.objects.link(self.square)
        bpy.context.view_layer.objects.active = self.square
        self.square.select_set(True)

    def bake_recipe(self, recipe: Recipe) -> dict:
        material = bpy.data.materials.new(f"Bake{recipe.name}")
        if material.node_tree is None:
            material.use_nodes = True
        material.node_tree.nodes.clear()
        self.square.data.materials.clear()
        self.square.data.materials.append(material)

        g = Graph(material.node_tree)
        channels = recipe.build(g)
        data = g.pack(channels["roughness"], channels["metallic"],
                      channels["height"])
        result = {
            "colour": self.bake(g, recipe, channels["colour"]),
            "data": self.bake(g, recipe, data),
        }

        if "flakes" in channels:
            result["flakes"] = self.bake(g, recipe, channels["flakes"])

        bpy.data.materials.remove(material)
        return result

    def bake(self, g: Graph, recipe: Recipe, socket) -> np.ndarray:
        for node in [n for n in g.nodes if n.bl_idname in (
                "ShaderNodeEmission", "ShaderNodeOutputMaterial",
                "ShaderNodeTexImage")]:
            g.nodes.remove(node)

        emission = g.node("ShaderNodeEmission", {"Strength": 1.0})
        g.set(emission.inputs["Color"], socket)
        output = g.node("ShaderNodeOutputMaterial")
        g.links.new(emission.outputs[0], output.inputs["Surface"])

        size = recipe.size
        image = bpy.data.images.new(f"Bake{recipe.name}", size, size, alpha=False,
                                    float_buffer=True)
        target = g.node("ShaderNodeTexImage", image=image)
        g.nodes.active = target
        bpy.ops.object.bake(type="EMIT", margin=0, use_clear=True)

        pixels = np.empty(size * size * 4, dtype=np.float32)
        image.pixels.foreach_get(pixels)
        bpy.data.images.remove(image)
        return pixels.reshape(size, size, 4)[:, :, :3].astype(np.float64)

    def finish(self):
        mesh = self.square.data
        bpy.data.objects.remove(self.square)
        bpy.data.meshes.remove(mesh)


def srgb_from_linear(colour: np.ndarray) -> np.ndarray:
    colour = np.clip(colour, 0.0, 1.0)
    return np.where(colour <= 0.0031308, colour * 12.92,
                    1.055 * np.power(colour, 1.0 / 2.4) - 0.055)


def box_blur(values: np.ndarray, radius: int) -> np.ndarray:
    """A wrapping blur, so a tiling texture stays seamless."""
    for axis in (0, 1):
        total = np.zeros_like(values)
        for offset in range(-radius, radius + 1):
            total += np.roll(values, offset, axis=axis)
        values = total / (2 * radius + 1)
    return values


def normal_from_height(height: np.ndarray, recipe: Recipe) -> np.ndarray:
    """Rows run up the texture (v), as Blender stores them; the slopes wrap
    round the edges."""
    texel = recipe.tile / height.shape[0]
    scale = recipe.normal_depth / (2.0 * texel)
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * scale
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * scale
    return np.stack([-du, -dv, np.ones_like(height)], axis=-1)


def tilted_by_flakes(normal: np.ndarray, flakes: np.ndarray,
                     tilt: float) -> np.ndarray:
    normal = normal / normal[..., 2:3]
    normal[..., 0] += (flakes[..., 1] - 0.5) * 2.0 * tilt
    normal[..., 1] += (flakes[..., 2] - 0.5) * 2.0 * tilt
    return normal


def cavity_occlusion(height: np.ndarray, size: int) -> np.ndarray:
    around = box_blur(height, max(2, size // 128))
    return np.clip(1.0 - 1.6 * np.maximum(around - height, 0.0), 0.35, 1.0)


def save_texture(name: str, rgb: np.ndarray, colour: bool):
    """Writes the texture as a JPEG and loads it back, so the exporter
    copies the file as it is."""
    size = rgb.shape[0]
    image = bpy.data.images.new(name, size, size, alpha=False)
    rgba = np.concatenate([rgb, np.ones((size, size, 1))], axis=2)
    image.pixels.foreach_set(rgba.astype(np.float32).ravel())
    path = TEXTURE_DIRECTORY / f"{name}.jpg"
    image.file_format = "JPEG"
    image.save(filepath=str(path), quality=JPEG_QUALITY)
    bpy.data.images.remove(image)

    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    return loaded, path


def bake_texture_sets() -> dict:
    baker = Baker()
    sets = {}

    for recipe in RECIPES:
        baked = baker.bake_recipe(recipe)
        data = baked["data"]
        roughness, metallic = data[..., 0], data[..., 1]
        height = np.clip(data[..., 2], 0.0, 1.0)

        normal = normal_from_height(height, recipe)
        if "flakes" in baked:
            normal = tilted_by_flakes(normal, baked["flakes"], recipe.flake_tilt)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)

        occlusion = cavity_occlusion(height, recipe.size)
        orm = np.stack([occlusion, roughness, metallic], axis=-1)
        grey = np.repeat(height[..., None], 3, axis=2)

        name = recipe.name
        record_ktx2_source(f"{name}_Albedo", np.clip(baked["colour"], 0.0, 1.0),
                           "albedo")
        record_ktx2_source(f"{name}_Normal", normal, "normal")
        record_ktx2_source(f"{name}_ORM", np.clip(orm, 0.0, 1.0), "data")
        record_ktx2_source(f"{name}_Height", grey, "height")

        albedo, _ = save_texture(f"{name}_Albedo",
                                 srgb_from_linear(baked["colour"]), True)
        normal_image, _ = save_texture(f"{name}_Normal", normal * 0.5 + 0.5, False)
        orm_image, _ = save_texture(f"{name}_ORM", np.clip(orm, 0.0, 1.0), False)
        height_image, height_path = save_texture(f"{name}_Height", grey, False)
        sets[name] = TextureSet(name, recipe.tile, recipe.depth, albedo,
                                normal_image, orm_image, height_image,
                                height_path)

    baker.finish()
    return sets


SOAP_FILM_TEXTURE = 128


def soap_film_thickness() -> Path:
    """The film's thickness across its disc, 0 thinnest to 1 thickest, rows
    up the film: drained to its thinnest at the top, thickest at the bottom,
    stirred into swirls and horizontal bands."""
    steps = (np.arange(SOAP_FILM_TEXTURE) + 0.5) / SOAP_FILM_TEXTURE * 2.0 - 1.0
    x, y = np.meshgrid(steps, steps)
    radius = np.hypot(x, y)
    angle = np.arctan2(y, x)

    drained = 0.5 - 0.45 * y
    swirl = 0.1 * radius * np.sin(3.0 * angle + 7.0 * radius)
    bands = 0.05 * np.sin(11.0 * y + 2.5 * np.sin(4.0 * x))
    thickness = np.clip(drained + swirl + bands, 0.0, 1.0)

    grey = np.repeat(thickness[..., None], 3, axis=2)
    record_ktx2_source("SoapFilm_Thickness", grey, "data")
    _, path = save_texture("SoapFilm_Thickness", grey, False)
    return path


# --- KTX2 encoding ------------------------------------------------------------

BASISU_EXTENSION = "KHR_texture_basisu"
BASISU_ENVIRONMENT = "EACP_MODELS_BASISU"
BASISU_VERSION_ENVIRONMENT = "EACP_MODELS_BASISU_VERSION"

# basisu's arguments per kind. Albedo: ETC1S, the smallest, at its best
# quality. Normals: UASTC tuned for normal maps, x in RGB and y in alpha.
# ORM and height: UASTC with rate-distortion optimisation, which leaves
# Zstandard (basisu's default for UASTC in KTX2) more to take out.
UASTC_RDO = ["-uastc", "-uastc_level", "2", "-linear", "-uastc_rdo_l", "1.0"]
BASISU_ARGUMENTS = {
    "albedo": ["-etc1s", "-srgb", "-quality", "100", "-effort", "5"],
    "normal": ["-uastc", "-uastc_level", "3", "-linear", "-normal_map",
               "-separate_rg_to_color_alpha"],
    "data": UASTC_RDO,
    "height": UASTC_RDO,
}

# The channel layout a UASTC image's data format descriptor names
# (KHR_DF_CHANNEL_UASTC_*), which a loader reads to pick what to transcode
# to: RRRG two channels (BC5), RRR one (BC4). basisu itself writes RGB or
# RGBA.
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
    """Blender's pixel rows run up the image; KTX2's, as glTF's, down."""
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
    return levels


def rgba8(level: np.ndarray, kind: str) -> np.ndarray:
    """A level as basisu takes it, RGBA8: albedo in sRGB, a normal as
    0.5 + 0.5 v, anything else as it is; alpha opaque."""
    if kind == "albedo":
        level = srgb_from_linear(level)
    elif kind == "normal":
        level = level * 0.5 + 0.5
    rgb = np.rint(np.clip(level, 0.0, 1.0) * 255.0).astype(np.uint8)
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
            f"Vault.py encodes its textures with Basis Universal's basisu: set "
            f"{BASISU_ENVIRONMENT} to it (blender_export_assets does where it "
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


def encode_ktx2(pixels: np.ndarray, kind: str) -> bytes:
    """pixels with rows top first; kind albedo (linear colour), normal (unit
    vectors), data or height (0 to 1). Every level down to 1x1."""
    levels = [rgba8(level, kind) for level in mip_chain(pixels, kind)]

    with tempfile.TemporaryDirectory(prefix="vault-basisu-") as directory:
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

# Material name -> (factor, linear colour) for KHR_materials_diffuse_transmission.
DIFFUSE_TRANSMISSION = {}

# Material name -> (image name, JPEG path) of its iridescence thickness texture.
IRIDESCENCE_THICKNESS = {}


def gltf_output_group() -> bpy.types.NodeTree:
    """The node group the glTF exporter reads its extra settings from
    (occlusion, volume thickness, dispersion, iridescence), as its own
    "Add > Output" menu makes it."""
    name = "glTF Material Output"

    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]

    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    group.interface.new_socket("Occlusion", socket_type="NodeSocketFloat")
    group.interface.new_socket("Thickness", socket_type="NodeSocketFloat")
    group.interface.new_socket("Dispersion", socket_type="NodeSocketFloat")
    group.interface.new_socket("Iridescence Factor", socket_type="NodeSocketFloat")
    minimum = group.interface.new_socket("Iridescence Thickness Minimum",
                                         socket_type="NodeSocketFloat")
    minimum.default_value = 100.0
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


def make_material(name: str, colour=(0.8, 0.8, 0.8), roughness: float = 0.5,
                  metallic: float = 0.0, textures: TextureSet = None,
                  inputs=None, settings=None, volume=None,
                  double_sided: bool = False) -> bpy.types.Material:
    """inputs: Principled BSDF inputs by name; settings: the glTF output
    group's; volume: (thickness, attenuation colour, attenuation distance)."""
    material = bpy.data.materials.new(name)
    material.use_backface_culling = not double_sided

    # Only Eevee reads it, to refract rather than show a flat grey.
    if (inputs or {}).get("Transmission Weight", 0.0) > 0.0:
        material.use_raytrace_refraction = True

    if material.node_tree is None:
        material.use_nodes = True

    g = Graph(material.node_tree)
    shader = g.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic

    for key, value in (inputs or {}).items():
        socket = shader.inputs[key]
        if isinstance(value, tuple) and len(socket.default_value) == 4:
            value = (*value, 1.0)
        socket.default_value = value

    group = None
    if textures is not None or settings or volume is not None:
        group = g.node("ShaderNodeGroup", node_tree=gltf_output_group())
        for key, value in (settings or {}).items():
            group.inputs[key].default_value = value

    if textures is not None:
        albedo = g.node("ShaderNodeTexImage", image=textures.albedo)
        g.links.new(albedo.outputs["Color"], shader.inputs["Base Color"])

        orm = g.node("ShaderNodeTexImage", image=textures.orm)
        channels = g.node("ShaderNodeSeparateColor", {"Color": orm.outputs["Color"]})
        g.links.new(channels.outputs["Red"], group.inputs["Occlusion"])
        g.links.new(channels.outputs["Green"], shader.inputs["Roughness"])
        g.links.new(channels.outputs["Blue"], shader.inputs["Metallic"])

        normal = g.node("ShaderNodeTexImage", image=textures.normal)
        normal_map = g.node("ShaderNodeNormalMap", {"Color": normal.outputs["Color"]})
        g.links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
        HEIGHT_MAPS[name] = textures

    if volume is not None:
        thickness, attenuation_colour, attenuation_distance = volume
        absorption = g.node("ShaderNodeVolumeAbsorption", {
            "Color": (*attenuation_colour, 1.0),
            "Density": 1.0 / attenuation_distance,
        })
        output = g.nodes.get("Material Output")
        g.links.new(absorption.outputs[0], output.inputs["Volume"])
        group.inputs["Thickness"].default_value = thickness

    return material


class Materials:
    def __init__(self, sets: dict):
        self.marble = make_material("Marble", textures=sets["Marble"])
        self.plaster = make_material("Plaster", textures=sets["Plaster"])
        self.stone = make_material("Stone", textures=sets["Stone"])
        self.steel = make_material(
            "BrushedSteel", textures=sets["BrushedSteel"],
            inputs={"Anisotropic": 0.8, "Anisotropic Rotation": 0.0})
        self.car_paint = make_material(
            "CarPaint", textures=sets["CarPaint"],
            inputs={"Coat Weight": 1.0, "Coat Roughness": 0.03, "Coat IOR": 1.5})
        self.beetle = make_material(
            "BeetleShell", textures=sets["BeetleShell"],
            inputs={"Thin Film Thickness": 480.0, "Thin Film IOR": 1.56},
            settings={"Iridescence Factor": 1.0,
                      "Iridescence Thickness Minimum": 280.0})
        self.jade = make_material(
            "Jade", textures=sets["Jade"],
            inputs={"Subsurface Weight": 0.35,
                    "Subsurface Radius": (0.3, 0.9, 0.4)})
        DIFFUSE_TRANSMISSION["Jade"] = (0.55, (0.5, 1.0, 0.6))

        self.glass = make_material(
            "VitrineGlass", (1.0, 1.0, 1.0), 0.0,
            inputs={"Transmission Weight": 1.0, "IOR": 1.52},
            volume=(GLASS_THICKNESS, (0.9, 0.97, 0.95), 1.5))
        self.crystal = make_material(
            "WatchCrystal", (1.0, 1.0, 1.0), 0.0,
            inputs={"Transmission Weight": 1.0, "IOR": 1.77},
            volume=(0.002, (1.0, 1.0, 1.0), 10.0))
        self.diamond = make_material(
            "Diamond", (1.0, 1.0, 1.0), 0.0,
            inputs={"Transmission Weight": 1.0, "IOR": 2.42,
                    "Transmission Dispersion Scale": 1.0,
                    "Transmission Dispersion Abbe Number": 55.0},
            settings={"Dispersion": 20.0 / 55.0},
            volume=(0.15, (0.99, 0.99, 1.0), 5.0))
        self.soap = make_material(
            "SoapFilm", (1.0, 1.0, 1.0), 0.05,
            inputs={"Transmission Weight": 1.0, "IOR": 1.33, "Thin Wall": True,
                    "Thin Film Thickness": 800.0, "Thin Film IOR": 1.5},
            settings={"Iridescence Factor": 1.0,
                      "Iridescence Thickness Minimum": 100.0},
            double_sided=True)
        IRIDESCENCE_THICKNESS["SoapFilm"] = ("SoapFilm_Thickness",
                                             soap_film_thickness())

        self.brass = make_material("Brass", (0.86, 0.64, 0.32), 0.28, 1.0)
        self.polished_steel = make_material("PolishedSteel", (0.75, 0.76, 0.78),
                                            0.08, 1.0)
        self.blued_steel = make_material("BluedSteel", (0.08, 0.12, 0.3), 0.2, 1.0,
                                         inputs={"Coat Weight": 0.6})
        self.black_metal = make_material("BlackMetal", (0.02, 0.02, 0.022), 0.45,
                                         1.0)
        self.black_lacquer = make_material("BlackLacquer", (0.006, 0.006, 0.007),
                                           0.1)
        self.chitin = make_material("Chitin", (0.015, 0.012, 0.01), 0.35)
        self.sign_board = make_material("SignBoard", (0.01, 0.01, 0.012), 0.6)
        self.neon_cyan = make_material(
            "NeonCyan", (0.0, 0.0, 0.0), 0.2,
            inputs={"Emission Color": (0.1, 0.85, 1.0),
                    "Emission Strength": NEON_STRENGTH})
        self.neon_magenta = make_material(
            "NeonMagenta", (0.0, 0.0, 0.0), 0.2,
            inputs={"Emission Color": (1.0, 0.08, 0.55),
                    "Emission Strength": NEON_STRENGTH})
        self.panel = make_material(
            "LightPanel", (0.0, 0.0, 0.0), 0.5,
            inputs={"Emission Color": (1.0, 0.95, 0.88),
                    "Emission Strength": PANEL_STRENGTH})


# --- Geometry ---------------------------------------------------------------


class Builder:
    """A bmesh built vertex by vertex (so the export is the same every run).
    Each face takes the material slot set when it is made, and either the
    UVs it is given or a box projection of its corners, tiling every `tile`
    metres."""

    def __init__(self, tile: float = 1.0):
        self.bm = bmesh.new()
        self.uv_layer = self.bm.loops.layers.uv.new("UVMap")
        self.material = 0
        self.smooth = False
        self.tile = tile

    def vert(self, co, matrix=None):
        position = Vector(co) if matrix is None else matrix @ Vector(co)
        return self.bm.verts.new(position)

    def face(self, verts, uvs=None, smooth=None):
        face = self.bm.faces.new(verts)
        face.material_index = self.material
        face.smooth = self.smooth if smooth is None else smooth
        face.normal_update()

        if uvs is None:
            uvs = self.box_uvs(face)

        for loop, uv in zip(face.loops, uvs):
            loop[self.uv_layer].uv = uv

        return face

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

    def box(self, size, matrix=Matrix()):
        x, y, z = (s * 0.5 for s in size)
        corners = [self.vert((sx * x, sy * y, sz * z), matrix)
                   for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]

        for indices in ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
                        (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
            self.face([corners[i] for i in indices], smooth=False)

    def box_at(self, centre, size, rotation=None):
        matrix = Matrix.Translation(centre)
        if rotation is not None:
            matrix = matrix @ Euler(rotation).to_matrix().to_4x4()
        self.box(size, matrix)

    def lathe(self, profile, segments: int, matrix=Matrix(), cap_bottom=True,
              cap_top=True, closed=False, smooth=True):
        """profile: (radius, z) from bottom to top, turned about z; closed
        joins its last point back to its first. u runs round the turn a
        whole number of times (one per `tile` of mean circumference), v along
        the profile in tiles."""
        points = list(profile) + ([profile[0]] if closed else [])
        mean_radius = sum(p[0] for p in profile) / len(profile)
        repeats = max(1, round(TAU * mean_radius / self.tile))
        rings = []
        along = [0.0]

        for a, b in zip(points, points[1:]):
            along.append(along[-1] + math.dist(a, b))

        for index, (radius, z) in enumerate(points):
            if closed and index == len(points) - 1:
                rings.append(rings[0])
            elif radius < 1e-6:
                rings.append([self.vert((0.0, 0.0, z), matrix)])
            else:
                rings.append([self.vert((radius * math.cos(TAU * s / segments),
                                         radius * math.sin(TAU * s / segments),
                                         z), matrix)
                              for s in range(segments)])

        for k, (lower, upper) in enumerate(zip(rings, rings[1:])):
            v0, v1 = along[k] / self.tile, along[k + 1] / self.tile
            for s in range(segments):
                t = (s + 1) % segments
                u0 = repeats * s / segments
                u1 = repeats * (s + 1) / segments
                if len(lower) == 1 and len(upper) == 1:
                    continue
                if len(lower) == 1:
                    self.face((lower[0], upper[t], upper[s]),
                              [(u0, v0), (u1, v1), (u0, v1)], smooth)
                elif len(upper) == 1:
                    self.face((lower[s], lower[t], upper[0]),
                              [(u0, v0), (u1, v0), (u0, v1)], smooth)
                else:
                    self.face((lower[s], lower[t], upper[t], upper[s]),
                              [(u0, v0), (u1, v0), (u1, v1), (u0, v1)], smooth)

        if not closed and cap_bottom and len(rings[0]) > 1:
            self.disc_cap(list(reversed(rings[0])))
        if not closed and cap_top and len(rings[-1]) > 1:
            self.disc_cap(rings[-1])

    def disc_cap(self, ring):
        """A flat cap whose u runs round it, for circular brushing."""
        centre = sum((v.co for v in ring), Vector()) / len(ring)
        middle = self.bm.verts.new(centre)
        count = len(ring)
        radius = (ring[0].co - centre).length
        repeats = max(1, round(TAU * radius / self.tile))
        for s in range(count):
            t = (s + 1) % count
            u0, u1 = repeats * s / count, repeats * (s + 1) / count
            r = radius / self.tile
            self.face((ring[s], ring[t], middle), [(u0, r), (u1, r), (u0, 0.0)],
                      smooth=False)

    def cylinder(self, radius: float, depth: float, segments: int = 24,
                 matrix=Matrix(), smooth=True):
        h = depth * 0.5
        self.lathe([(radius, -h), (radius, h)], segments, matrix, smooth=smooth)

    def sphere(self, radius: float, segments: int = 32, rings: int = 16,
               matrix=Matrix()):
        profile = [(radius * math.sin(math.pi * k / rings),
                    -radius * math.cos(math.pi * k / rings))
                   for k in range(rings + 1)]
        self.lathe(profile, segments, matrix, cap_bottom=False, cap_top=False)

    def torus(self, major: float, minor: float, segments: int = 48,
              sides: int = 12, matrix=Matrix()):
        def point(s, k):
            angle, phi = TAU * s / segments, TAU * k / sides
            radial = major + minor * math.cos(phi)
            return (radial * math.cos(angle), radial * math.sin(angle),
                    minor * math.sin(phi))

        self.tube(point, segments, sides, matrix, TAU * major, TAU * minor)

    def tube(self, point, segments: int, sides: int, matrix, length: float,
             girth: float):
        """A closed tube: point(s, k) for s round its length and k round its
        section; u runs along it and v round it, a whole number of tiles."""
        verts = [[self.vert(point(s, k), matrix) for k in range(sides)]
                 for s in range(segments)]
        u_repeats = max(1, round(length / self.tile))
        v_repeats = max(1, round(girth / self.tile))

        for s in range(segments):
            a, b = verts[s], verts[(s + 1) % segments]
            u0 = u_repeats * s / segments
            u1 = u_repeats * (s + 1) / segments
            for k in range(sides):
                m = (k + 1) % sides
                v0 = v_repeats * k / sides
                v1 = v_repeats * (k + 1) / sides
                self.face((a[k], b[k], b[m], a[m]),
                          [(u0, v0), (u1, v0), (u1, v1), (u0, v1)], smooth=True)

    def rod(self, start, end, radius: float, segments: int = 12):
        start, end = Vector(start), Vector(end)
        direction = end - start
        rotation = direction.to_track_quat("Z", "Y").to_matrix().to_4x4()
        matrix = Matrix.Translation((start + end) * 0.5) @ rotation
        self.cylinder(radius, direction.length, segments, matrix)

    def finish(self, name: str, outward: bool = False) -> bpy.types.Mesh:
        if outward:
            bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.update()
        return mesh


def link(name: str, data, location=(0.0, 0.0, 0.0), rotation=(0.0, 0.0, 0.0),
         parent=None) -> bpy.types.Object:
    obj = bpy.data.objects.new(name, data)
    obj.location = location
    obj.rotation_euler = rotation
    if parent is not None:
        obj.parent = parent
    bpy.context.scene.collection.objects.link(obj)
    return obj


def mesh_object(name: str, builder: Builder, materials, location=(0.0, 0.0, 0.0),
                rotation=(0.0, 0.0, 0.0), parent=None, bevel: float = 0.0,
                outward: bool = False):
    mesh = builder.finish(name, outward)
    for material in materials:
        mesh.materials.append(material)
    obj = link(name, mesh, location, rotation, parent)

    if bevel > 0.0:
        modifier = obj.modifiers.new("Bevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = 2
        modifier.limit_method = "ANGLE"
        modifier.harden_normals = True

    return obj


def simple(name: str, material, build, location=(0.0, 0.0, 0.0),
           rotation=(0.0, 0.0, 0.0), parent=None, bevel: float = 0.0,
           tile: float = 1.0, outward: bool = False):
    builder = Builder(tile)
    build(builder)
    return mesh_object(name, builder, [material], location, rotation, parent,
                       bevel, outward)


def tile_of(material) -> float:
    textures = HEIGHT_MAPS.get(material.name)
    return textures.tile if textures is not None else 1.0


# --- Animation --------------------------------------------------------------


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


LOOP = None


# --- Room -------------------------------------------------------------------


def build_floor(m: Materials) -> None:
    """Marble slabs, each a whole texture turned or mirrored at random so no
    two neighbours match."""
    builder = Builder()
    columns = round(2 * ROOM_HALF_X / FLOOR_TILE)
    rows = round(2 * ROOM_HALF_Y / FLOOR_TILE)
    corners = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]

    for row in range(rows):
        for column in range(columns):
            x0 = -ROOM_HALF_X + column * FLOOR_TILE
            y0 = -ROOM_HALF_Y + row * FLOOR_TILE
            turn = RANDOM.randrange(4)
            uvs = corners[turn:] + corners[:turn]
            if RANDOM.random() < 0.5:
                uvs = [(1.0 - u, v) for u, v in uvs]
            builder.quad((x0, y0, 0.0), (x0 + FLOOR_TILE, y0, 0.0),
                         (x0 + FLOOR_TILE, y0 + FLOOR_TILE, 0.0),
                         (x0, y0 + FLOOR_TILE, 0.0), uvs=uvs)

    mesh_object("Floor", builder, [m.marble])


def build_room(m: Materials) -> None:
    x0, y0, h = ROOM_HALF_X, ROOM_HALF_Y, ROOM_HEIGHT
    builder = Builder(tile_of(m.plaster))
    builder.box_at((0.0, y0 + WALL / 2, h / 2), (2 * x0 + 2 * WALL, WALL, h))
    builder.box_at((0.0, -y0 - WALL / 2, h / 2), (2 * x0 + 2 * WALL, WALL, h))
    builder.box_at((x0 + WALL / 2, 0.0, h / 2), (WALL, 2 * y0, h))
    builder.box_at((-x0 - WALL / 2, 0.0, h / 2), (WALL, 2 * y0, h))
    builder.box_at((0.0, 0.0, h + WALL / 2), (2 * x0 + 2 * WALL, 2 * y0 + 2 * WALL,
                                              WALL))
    mesh_object("Walls", builder, [m.plaster])

    skirting = Builder(tile_of(m.stone))
    height, depth = 0.16, 0.025
    skirting.box_at((0.0, y0 - depth / 2, height / 2), (2 * x0, depth, height))
    skirting.box_at((0.0, -y0 + depth / 2, height / 2), (2 * x0, depth, height))
    skirting.box_at((x0 - depth / 2, 0.0, height / 2), (depth, 2 * y0, height))
    skirting.box_at((-x0 + depth / 2, 0.0, height / 2), (depth, 2 * y0, height))
    mesh_object("Skirting", skirting, [m.stone], bevel=0.004)


def build_plinth(name: str, m: Materials, centre: Vector, size) -> None:
    simple(name, m.stone, lambda b: b.box_at((0, 0, size[2] / 2), size),
           location=(centre.x, centre.y, 0.0), bevel=0.006, tile=tile_of(m.stone))


# --- The vitrine, the pedestal and the diamond -------------------------------


def build_vitrine(m: Materials) -> None:
    px, py, pz = VITRINE_PLINTH
    build_plinth("VitrinePlinth", m, VITRINE, VITRINE_PLINTH)

    gx, gy, gz = VITRINE_GLASS
    t = GLASS_THICKNESS
    base = pz
    glass = Builder()
    glass.box_at((0.0, gy / 2 - t / 2, base + gz / 2), (gx, t, gz))
    glass.box_at((0.0, -gy / 2 + t / 2, base + gz / 2), (gx, t, gz))
    glass.box_at((gx / 2 - t / 2, 0.0, base + gz / 2), (t, gy - 2 * t, gz))
    glass.box_at((-gx / 2 + t / 2, 0.0, base + gz / 2), (t, gy - 2 * t, gz))
    glass.box_at((0.0, 0.0, base + gz + t / 2), (gx, gy, t))
    mesh_object("VitrineGlass", glass, [m.glass], location=(VITRINE.x, VITRINE.y, 0))

    frame = Builder()
    rail = 0.014
    top = base + gz + t
    for sx in (-1, 1):
        for sy in (-1, 1):
            frame.box_at((sx * gx / 2, sy * gy / 2, base + (top - base) / 2),
                         (rail, rail, top - base))
    for z in (base + rail / 2, top):
        for sy in (-1, 1):
            frame.box_at((0.0, sy * gy / 2, z), (gx + rail, rail, rail))
        for sx in (-1, 1):
            frame.box_at((sx * gx / 2, 0.0, z), (rail, gy + rail, rail))
    mesh_object("VitrineFrame", frame, [m.brass], location=(VITRINE.x, VITRINE.y, 0))

    seat = build_pedestal(m, Vector((VITRINE.x, VITRINE.y, base)))
    build_diamond(m, seat)


def build_pedestal(m: Materials, top: Vector) -> Vector:
    """A low lacquered-black plinth, dark under the diamond so its fire
    shows, with a conical well at its centre; returns where the culet rests
    in the well."""
    height, well = 0.028, 0.018
    profile = [(0.15, 0.0), (0.15, height - 0.006), (0.144, height),
               (0.05, height), (0.0, height - well)]
    builder = Builder()
    builder.lathe(profile, 96, cap_top=False)
    mesh_object("DiamondPedestal", builder, [m.black_lacquer], location=top)
    return top + Vector((0.0, 0.0, height - well))


def build_diamond(m: Materials, base: Vector) -> None:
    """An 8-fold triple brilliant, 36 cm across, of 153 facets: an
    octagonal table, three tiers of star facets and a tier of kites and
    upper-girdle facets on a high crown, a faceted girdle, and lower-girdle
    facets and three tiers of mains down to the culet. Neighbouring tiers
    alternate steep and shallow, so each catches its own highlight."""
    radius = 0.18
    crown, pavilion, girdle = 0.5 * radius, 0.86 * radius, 0.02 * radius
    folds = 8
    builder = Builder()

    def ring(count, r, z, offset=0.0):
        return [builder.vert((r * math.cos(TAU * (i + offset) / count),
                              r * math.sin(TAU * (i + offset) / count), z))
                for i in range(count)]

    def between(outer, inner):
        """Facets joining two rings of one count, inner[k] lying between
        outer[k] and outer[k + 1]."""
        count = len(outer)
        for k in range(count):
            n = (k + 1) % count
            builder.face((outer[k], outer[n], inner[k]))
            builder.face((inner[k], outer[n], inner[n]))

    def onto_girdle(edge, tier):
        """Kites and girdle facets from a tier, offset half a step, to the
        girdle edge of twice its count."""
        count = len(tier)
        for k in range(count):
            n = (k + 1) % count
            builder.face((edge[2 * k], edge[2 * k + 1], tier[k]))
            builder.face((edge[2 * k + 1], edge[(2 * k + 2) % (2 * count)],
                          tier[k]))
            builder.face((tier[k], edge[(2 * k + 2) % (2 * count)], tier[n]))

    def rotated(tier):
        return tier[1:] + tier[:1]

    table = ring(folds, 0.44 * radius, girdle + crown)
    star = ring(folds, 0.58 * radius, girdle + 0.97 * crown, 0.5)
    upper_star = ring(folds, 0.72 * radius, girdle + 0.7 * crown)
    bezel = ring(folds, 0.86 * radius, girdle + 0.5 * crown, 0.5)
    upper = ring(2 * folds, radius, girdle)
    lower = ring(2 * folds, radius, 0.0)
    main = ring(folds, 0.78 * radius, -0.26 * pavilion, 0.5)
    middle = ring(folds, 0.5 * radius, -0.7 * pavilion)
    inner = ring(folds, 0.22 * radius, -0.86 * pavilion, 0.5)
    culet = builder.vert((0.0, 0.0, -pavilion))

    builder.face(table)
    between(table, star)
    between(star, rotated(upper_star))
    between(upper_star, bezel)
    onto_girdle(upper, bezel)
    for i in range(2 * folds):
        j = (i + 1) % (2 * folds)
        builder.face((lower[i], lower[j], upper[j], upper[i]))
    onto_girdle(lower, main)
    between(main, rotated(middle))
    between(middle, inner)
    for k in range(folds):
        builder.face((inner[k], inner[(k + 1) % folds], culet))

    diamond = mesh_object("Diamond", builder, [m.diamond],
                          location=base + Vector((0.0, 0.0, pavilion)),
                          outward=True)
    LOOP.spin(diamond, 3)


# --- The car-paint sculpture --------------------------------------------------


def build_sculpture(m: Materials) -> None:
    build_plinth("SculpturePlinth", m, SCULPTURE, SCULPTURE_PLINTH)
    p, q = 2, 3
    major, minor, thickness = 0.26, 0.11, 0.05
    segments, sides = 360, 24

    def centre(t):
        angle = TAU * t
        radial = major + minor * math.cos(q * angle)
        return Vector((radial * math.cos(p * angle), radial * math.sin(p * angle),
                       minor * math.sin(q * angle)))

    frames = []
    for s in range(segments):
        t = s / segments
        tangent = (centre(t + 1e-4) - centre(t - 1e-4)).normalized()
        normal = tangent.cross(Vector((0.0, 0.0, 1.0))).normalized()
        frames.append((centre(t), normal, tangent.cross(normal)))

    def point(s, k):
        position, normal, binormal = frames[s]
        phi = TAU * k / sides
        return position + thickness * (math.cos(phi) * normal
                                       + math.sin(phi) * binormal)

    length = sum((frames[(s + 1) % segments][0] - frames[s][0]).length
                 for s in range(segments))
    builder = Builder(tile_of(m.car_paint))
    builder.tube(point, segments, sides, Matrix(), length, TAU * thickness)

    height = SCULPTURE_PLINTH[2] + major + minor + thickness + 0.02
    pivot = link("SculpturePivot", None,
                 (SCULPTURE.x, SCULPTURE.y, height))
    pivot.empty_display_size = 0.1
    mesh_object("CarPaintSculpture", builder, [m.car_paint],
                rotation=(math.radians(90.0), 0.0, 0.0), parent=pivot,
                outward=True)
    LOOP.spin(pivot, 1)

    stem = Builder(tile_of(m.steel))
    stem.cylinder(0.012, major + minor - 0.02, 16,
                  Matrix.Translation((0, 0, (major + minor - 0.02) / 2)))
    mesh_object("SculptureStem", stem, [m.steel],
                location=(SCULPTURE.x, SCULPTURE.y, SCULPTURE_PLINTH[2]))


# --- The watch ----------------------------------------------------------------


def build_watch(m: Materials) -> None:
    build_plinth("WatchPlinth", m, WATCH, EXHIBIT_PLINTH)
    top = EXHIBIT_PLINTH[2]

    # The watch lies on a wedge whose slope faces the room's centre (the
    # holder's -y).
    towards_centre = -WATCH
    holder = link("Watch", None, (WATCH.x, WATCH.y, top),
                  (0.0, 0.0, math.atan2(towards_centre.x, -towards_centre.y)))
    holder.empty_display_size = 0.05

    front, back, rise, half_width = -0.07, 0.05, 0.11, 0.09
    stand = Builder(tile_of(m.stone))
    corners = [stand.vert(p) for p in (
        (-half_width, front, 0.0), (half_width, front, 0.0),
        (half_width, back, 0.0), (-half_width, back, 0.0),
        (-half_width, back, rise), (half_width, back, rise))]
    for face in ((0, 1, 5, 4), (3, 2, 1, 0), (2, 3, 4, 5), (0, 4, 3), (1, 2, 5)):
        stand.face([corners[i] for i in face])
    mesh_object("WatchStand", stand, [m.stone], parent=holder, bevel=0.002,
                outward=True)

    slope = math.atan2(rise, back - front)
    lift = Vector((0.0, -math.sin(slope), math.cos(slope))) * 0.0115
    on_slope = Vector((0.0, (front + back) / 2, rise / 2)) + lift
    tilt = (Matrix.Translation(on_slope)
            @ Euler((slope, 0.0, 0.0)).to_matrix().to_4x4())

    case = Builder(tile_of(m.steel))
    case.lathe([(0.0, -0.011), (0.05, -0.011), (0.058, -0.006), (0.061, 0.0),
                (0.06, 0.007), (0.055, 0.0095), (0.051, 0.0085)], 96, tilt,
               cap_bottom=False, cap_top=False)
    case.cylinder(0.006, 0.01, 16, tilt @ Matrix.Translation((0.0, 0.064, 0.0))
                  @ Euler((math.radians(90.0), 0, 0)).to_matrix().to_4x4())
    case.torus(0.012, 0.0025, 32, 8, tilt @ Matrix.Translation((0.0, 0.08, 0.0))
               @ Euler((math.radians(90.0), 0, 0)).to_matrix().to_4x4())
    mesh_object("WatchCase", case, [m.steel], parent=holder)

    dial = Builder(tile_of(m.steel))
    dial.lathe([(0.051, 0.0045), (0.0, 0.0045)], 96, tilt, cap_bottom=False,
               cap_top=False)
    mesh_object("WatchDial", dial, [m.steel], parent=holder)

    markers = Builder()
    for hour in range(12):
        angle = TAU * hour / 12
        length = 0.009 if hour % 3 == 0 else 0.006
        markers.box_at((0.0, 0.0, 0.0), (0.002, length, 0.001))
        markers.bm.verts.ensure_lookup_table()
        place = (tilt @ Euler((0.0, 0.0, -angle)).to_matrix().to_4x4()
                 @ Matrix.Translation((0.0, 0.042, 0.005)))
        for vertex in markers.bm.verts[-8:]:
            vertex.co = place @ vertex.co
    mesh_object("WatchMarkers", markers, [m.polished_steel], parent=holder)

    hands = Builder()
    for angle, length, width, z in ((-1.1, 0.026, 0.0024, 0.0056),
                                    (2.2, 0.038, 0.0016, 0.0064)):
        place = (tilt @ Euler((0.0, 0.0, angle)).to_matrix().to_4x4()
                 @ Matrix.Translation((0.0, length / 2 - 0.004, z)))
        hands.box((width, length, 0.0006), place)
    hands.cylinder(0.0022, 0.002, 12, tilt @ Matrix.Translation((0, 0, 0.0066)))
    mesh_object("WatchHands", hands, [m.blued_steel], parent=holder)

    crystal = Builder()
    profile = [(0.0, 0.0108)]
    profile += [(0.051 * math.sin(math.pi / 2 * k / 6),
                 0.0085 + 0.0023 * math.cos(math.pi / 2 * k / 6)) for k in range(1, 7)]
    profile += [(0.051, 0.0075), (0.0, 0.0075)]
    crystal.lathe(profile, 96, tilt, cap_bottom=False, cap_top=False)
    mesh_object("WatchCrystal", crystal, [m.crystal], parent=holder, outward=True)


# --- The beetle and the soap film ------------------------------------------------


def build_beetle(m: Materials) -> None:
    build_plinth("SpecimenPlinth", m, BEETLE, EXHIBIT_PLINTH)
    top = EXHIBIT_PLINTH[2]

    block = Builder(tile_of(m.stone))
    block.box_at((0.0, 0.0, 0.02), (0.16, 0.12, 0.04))
    mesh_object("SpecimenBlock", block, [m.stone],
                location=(BEETLE.x - 0.1, BEETLE.y + 0.05, top), bevel=0.003)

    origin = Vector((BEETLE.x - 0.1, BEETLE.y + 0.05, top + 0.04))
    facing = Euler((0.0, 0.0, math.radians(-120.0))).to_matrix().to_4x4()

    def ellipsoid(builder, centre, radii, segments=48, rings=24):
        matrix = (facing @ Matrix.Translation(centre)
                  @ Matrix.Diagonal((*radii, 1.0)))
        builder.sphere(1.0, segments, rings, matrix)

    shell = Builder(tile_of(m.beetle))
    ellipsoid(shell, (0.0, -0.012, 0.016), (0.026, 0.042, 0.016))
    ellipsoid(shell, (0.0, 0.036, 0.013), (0.019, 0.014, 0.01))
    mesh_object("BeetleShell", shell, [m.beetle], location=origin, outward=True)

    body = Builder()
    ellipsoid(body, (0.0, 0.054, 0.01), (0.011, 0.008, 0.007), 24, 12)
    for side in (-1, 1):
        for index, y in enumerate((0.03, 0.006, -0.02)):
            hip = facing @ Vector((side * 0.014, y, 0.008))
            knee = facing @ Vector((side * 0.034, y + (index - 1) * 0.012, 0.014))
            foot = facing @ Vector((side * 0.046, y + (index - 1) * 0.024, 0.0))
            body.rod(hip, knee, 0.0018, 8)
            body.rod(knee, foot, 0.0014, 8)
        antenna = facing @ Vector((side * 0.004, 0.06, 0.012))
        body.rod(antenna, facing @ Vector((side * 0.018, 0.084, 0.02)), 0.0008, 6)
    mesh_object("BeetleBody", body, [m.chitin], location=origin)

    # The soap film: a disc in a steel ring on a stem, facing the room and
    # tilted back on the stem's top to mirror its light box.
    radius = 0.11
    stand = Vector((BEETLE.x + 0.1, BEETLE.y - 0.05, top))
    stem = 0.09
    tilted = Euler((math.radians(SOAP_FILM_TILT), 0.0,
                    math.radians(SOAP_FILM_TURN))).to_matrix().to_4x4()
    ring_matrix = (Matrix.Translation((0, 0, stem)) @ tilted
                   @ Matrix.Translation((0, radius, 0)))

    frame = Builder(tile_of(m.steel))
    frame.torus(radius, 0.003, 96, 10, ring_matrix)
    frame.cylinder(0.004, stem, 16, Matrix.Translation((0, 0, stem / 2)))
    frame.cylinder(0.045, 0.012, 48, Matrix.Translation((0, 0, 0.006)))
    mesh_object("SoapFilmFrame", frame, [m.steel], location=stand)

    mesh_object("SoapFilm", soap_film_disc(radius, ring_matrix), [m.soap],
                location=stand)
    build_soap_lamp(m, stand + ring_matrix.to_translation())


def build_soap_lamp(m: Materials, film_centre: Vector) -> None:
    """A light box hung from the ceiling on a rod, facing the soap film."""
    width, depth = SOAP_LAMP_SIZE
    facing = (film_centre - SOAP_LAMP).to_track_quat("-Z", "Y")
    rotation = facing.to_matrix().to_4x4()
    place = Matrix.Translation(SOAP_LAMP) @ rotation

    box = Builder()
    box.box((width + 0.04, depth + 0.04, 0.04),
            place @ Matrix.Translation((0.0, 0.0, 0.023)))
    box.rod(SOAP_LAMP, (SOAP_LAMP.x, SOAP_LAMP.y, ROOM_HEIGHT), 0.008, 8)
    mesh_object("SoapLampHousing", box, [m.black_metal])

    diffuser = Builder()
    diffuser.quad((-width / 2, depth / 2, 0.002), (width / 2, depth / 2, 0.002),
                  (width / 2, -depth / 2, 0.002), (-width / 2, -depth / 2, 0.002),
                  place)
    mesh_object("SoapLampDiffuser", diffuser, [m.panel])

    light = bpy.data.lights.new("SoapLamp", "AREA")
    light.shape = "RECTANGLE"
    light.size, light.size_y = width, depth
    light.color = (1.0, 0.97, 0.94)
    light.energy = watts_for_nits(SOAP_LAMP_NITS, width * depth)
    lamp = bpy.data.objects.new("SoapLamp", light)
    lamp.location = SOAP_LAMP
    lamp.rotation_mode = "QUATERNION"
    lamp.rotation_quaternion = facing
    bpy.context.scene.collection.objects.link(lamp)
    lamp["eacpRectLight"] = {
        "width": width, "height": depth, "color": list(light.color),
        "intensity": SOAP_LAMP_NITS,
    }
    mark_shadows(lamp, True, 0.0)


def soap_film_disc(radius: float, matrix: Matrix, rings: int = 8,
                   segments: int = 96) -> Builder:
    """A disc in its local XY plane, Y up the film, mapped flat across the
    unit square so its thickness texture hangs the right way up."""
    film = Builder()

    def point(ring: int, s: int):
        r = radius * ring / rings
        a = TAU * s / segments
        return (r * math.cos(a), r * math.sin(a), 0.0)

    def uv(co):
        return (0.5 + 0.5 * co[0] / radius, 0.5 + 0.5 * co[1] / radius)

    centre = film.vert(point(0, 0), matrix)
    circles = [[film.vert(point(ring, s), matrix) for s in range(segments)]
               for ring in range(1, rings + 1)]

    for s in range(segments):
        t = (s + 1) % segments
        inner = circles[0]
        film.face((inner[s], inner[t], centre),
                  [uv(point(1, s)), uv(point(1, t)), uv(point(0, 0))], True)
        for ring in range(1, rings):
            outer, inner = circles[ring], circles[ring - 1]
            film.face((outer[s], outer[t], inner[t], inner[s]),
                      [uv(point(ring + 1, s)), uv(point(ring + 1, t)),
                       uv(point(ring, t)), uv(point(ring, s))], True)

    return film


# --- The jade lantern -------------------------------------------------------------


def smooth_profile(points, steps: int):
    """A Catmull-Rom curve through points, `steps` points per span."""
    ends = [points[0]] + list(points) + [points[-1]]
    curve = []

    for i in range(1, len(ends) - 2):
        p0, p1, p2, p3 = (Vector(ends[i + k]) for k in (-1, 0, 1, 2))
        for step in range(steps):
            t = step / steps
            point = 0.5 * ((2.0 * p1) + (-p0 + p2) * t
                           + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t * t
                           + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t * t * t)
            curve.append((point.x, point.y))

    curve.append(tuple(points[-1]))
    return curve


def build_lantern(m: Materials) -> None:
    build_plinth("LanternPlinth", m, LANTERN, EXHIBIT_PLINTH)
    top = EXHIBIT_PLINTH[2]
    location = (LANTERN.x, LANTERN.y, top)

    outer = smooth_profile([(0.05, 0.035), (0.085, 0.06), (0.108, 0.12),
                            (0.112, 0.17), (0.098, 0.25), (0.07, 0.3),
                            (0.045, 0.318)], 4)
    wall = 0.006
    inner = [(r - wall, z + (wall if i == 0 else -wall if i == len(outer) - 1
                             else 0.0))
             for i, (r, z) in enumerate(outer)]
    jade = Builder(tile_of(m.jade))
    jade.smooth = True
    jade.lathe(outer + list(reversed(inner)), 96, closed=True)
    mesh_object("JadeLantern", jade, [m.jade], location=location)

    brass = Builder()
    brass.lathe([(0.0, 0.0), (0.075, 0.0), (0.078, 0.012), (0.06, 0.022),
                 (0.052, 0.036), (0.0, 0.036)], 64, cap_bottom=False,
                cap_top=False)
    brass.lathe([(0.0, 0.312), (0.05, 0.312), (0.052, 0.322), (0.03, 0.34),
                 (0.008, 0.37), (0.0, 0.372)], 64, cap_bottom=False,
                cap_top=False)
    brass.torus(0.014, 0.0025, 32, 8, Matrix.Translation((0, 0, 0.385))
                @ Euler((math.radians(90.0), 0, 0)).to_matrix().to_4x4())
    mesh_object("LanternBrass", brass, [m.brass], location=location)

    glow = link_light("LanternLight", "POINT", (1.0, 0.78, 0.5),
                      watts_for_candela(LANTERN_CANDELA),
                      location=(LANTERN.x, LANTERN.y, top + 0.17))
    glow.data.shadow_soft_size = 0.02
    mark_shadows(glow, False, 0.02)


# --- The vault door -------------------------------------------------------------


def build_vault_door(m: Materials) -> None:
    facing = Euler((0.0, math.radians(90.0), 0.0)).to_matrix().to_4x4()
    centre = DOOR_CENTRE + Vector((0.0, 0.0, 0.0))

    door = Builder(tile_of(m.steel))
    door.lathe([(0.0, 0.0), (DOOR_RADIUS + 0.12, 0.0), (DOOR_RADIUS + 0.12, 0.03),
                (DOOR_RADIUS + 0.02, 0.05), (DOOR_RADIUS, 0.16),
                (DOOR_RADIUS - 0.04, 0.17), (0.4, 0.17), (0.38, 0.2),
                (0.0, 0.2)], 128, facing, cap_bottom=False, cap_top=False)
    mesh_object("VaultDoor", door, [m.steel], location=centre)

    hardware = Builder()
    for k in range(16):
        angle = TAU * (k + 0.5) / 16
        place = (facing @ Matrix.Translation(((DOOR_RADIUS - 0.09) * math.cos(angle),
                                              (DOOR_RADIUS - 0.09) * math.sin(angle),
                                              0.18)))
        hardware.cylinder(0.022, 0.03, 16, place)
    hardware.torus(0.3, 0.018, 64, 12, facing @ Matrix.Translation((0, 0, 0.36)))
    for k in range(4):
        angle = TAU * k / 4 + math.radians(20.0)
        end = Vector((0.3 * math.cos(angle), 0.3 * math.sin(angle), 0.36))
        hardware.rod(facing @ Vector((0, 0, 0.36)), facing @ end, 0.014)
    hardware.cylinder(0.06, 0.16, 32, facing @ Matrix.Translation((0, 0, 0.28)))
    mesh_object("VaultDoorHardware", hardware, [m.polished_steel], location=centre)


# --- The neon sign ----------------------------------------------------------------


def neon_text(name: str, text: str, size: float, material, location) -> None:
    curve = bpy.data.curves.new(name, "FONT")
    curve.body = text
    curve.size = size
    curve.align_x = "CENTER"
    curve.align_y = "CENTER"
    curve.fill_mode = "NONE"
    curve.bevel_depth = 0.006
    curve.bevel_resolution = 2
    curve.resolution_u = 6
    source = link(f"{name}Text", curve, location, (math.radians(90.0), 0.0, 0.0))

    bpy.context.view_layer.update()
    evaluated = source.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = bpy.data.meshes.new_from_object(evaluated)
    mesh.name = name
    mesh.materials.clear()
    mesh.materials.append(material)
    for polygon in mesh.polygons:
        polygon.use_smooth = True
    link(name, mesh, location, source.rotation_euler)
    bpy.data.objects.remove(source)
    bpy.data.curves.remove(curve)


def build_neon(m: Materials) -> None:
    board = Builder()
    board.box_at((0.0, 0.0, 0.0), (2.3, 0.03, 0.95))
    mesh_object("SignBoard", board, [m.sign_board],
                location=NEON_CENTRE + Vector((0.0, -0.016, 0.0)), bevel=0.004)

    front = NEON_CENTRE.y - 0.06
    neon_text("NeonThe", "THE", 0.22, m.neon_cyan,
              (NEON_CENTRE.x, front, NEON_CENTRE.z + 0.3))
    neon_text("NeonVault", "VAULT", 0.48, m.neon_magenta,
              (NEON_CENTRE.x, front, NEON_CENTRE.z - 0.1))

    glow = link_light("NeonGlow", "POINT", (1.0, 0.25, 0.65),
                      watts_for_candela(NEON_GLOW_CANDELA),
                      location=(NEON_CENTRE.x, front - 0.25, NEON_CENTRE.z))
    glow.data.shadow_soft_size = 0.4
    mark_shadows(glow, False, 0.4)


# --- Lights and camera ----------------------------------------------------------


def aim(obj, target) -> None:
    obj.rotation_mode = "QUATERNION"
    direction = Vector(target) - obj.location
    obj.rotation_quaternion = direction.to_track_quat("-Z", "Y")


def link_light(name: str, kind: str, colour, energy: float, location=None):
    light = bpy.data.lights.new(name, kind)
    light.color = colour
    light.energy = energy
    obj = bpy.data.objects.new(name, light)

    if location is not None:
        obj.location = location

    bpy.context.scene.collection.objects.link(obj)
    return obj


def mark_shadows(obj, casts: bool, radius: float) -> None:
    obj["castsShadows"] = casts
    obj["shadowRadius"] = radius


def watts_for_candela(candela: float) -> float:
    return candela * 4.0 * math.pi / LUMENS_PER_WATT


def watts_for_nits(nits: float, area: float) -> float:
    return nits * math.pi * area / LUMENS_PER_WATT


SPOTS = [
    ("SculptureSpot", (-1.9, 1.0), (SCULPTURE.x, SCULPTURE.y, 0.95), 26.0, SPOT_CANDELA),
    ("WatchSpot", (-1.9, -0.9), (WATCH.x, WATCH.y, 1.06), 16.0, SPOT_CANDELA),
    ("SpecimenSpot", (1.9, -0.9), (BEETLE.x, BEETLE.y, 1.08), 20.0, SPOT_CANDELA),
    ("LanternSpot", (1.9, 1.0), (LANTERN.x, LANTERN.y, 1.15), 18.0,
     SPOT_CANDELA * 0.5),
    ("DiamondSpot", (0.5, -0.6), (VITRINE.x, VITRINE.y, 1.12), 16.0,
     DIAMOND_SPOT_CANDELA),
    ("DoorSpot", (-2.6, 0.0), (DOOR_CENTRE.x, DOOR_CENTRE.y, DOOR_CENTRE.z), 50.0,
     SPOT_CANDELA * 0.6),
]


def build_lights(m: Materials) -> None:
    fixtures = Builder()
    height = ROOM_HEIGHT - 0.12

    for name, (x, y), target, cone, candela in SPOTS:
        spot = link_light(name, "SPOT", (1.0, 0.9, 0.78), watts_for_candela(candela),
                          location=(x, y, height))
        spot.data.spot_size = math.radians(cone)
        spot.data.spot_blend = 0.35
        spot.data.shadow_soft_size = 0.03
        aim(spot, target)
        mark_shadows(spot, True, 0.03)

        place = (Matrix.Translation((x, y, height))
                 @ spot.rotation_quaternion.to_matrix().to_4x4()
                 @ Matrix.Translation((0.0, 0.0, 0.07)))
        fixtures.cylinder(0.045, 0.16, 24, place)
        fixtures.rod((x, y, height), (x, y, ROOM_HEIGHT), 0.01, 8)

    mesh_object("SpotFixtures", fixtures, [m.black_metal])

    width, depth = PANEL_SIZE
    panel_z = ROOM_HEIGHT - 0.02
    housing = Builder()
    housing.box_at((0.0, 0.0, 0.0), (width + 0.08, depth + 0.08, 0.04))
    mesh_object("PanelHousing", housing, [m.black_metal],
                location=(VITRINE.x, VITRINE.y, panel_z + 0.002))
    diffuser = Builder()
    diffuser.quad((-width / 2, depth / 2, 0.0), (width / 2, depth / 2, 0.0),
                  (width / 2, -depth / 2, 0.0), (-width / 2, -depth / 2, 0.0))
    mesh_object("PanelDiffuser", diffuser, [m.panel],
                location=(VITRINE.x, VITRINE.y, panel_z - 0.019))

    light = bpy.data.lights.new("CeilingPanel", "AREA")
    light.shape = "RECTANGLE"
    light.size, light.size_y = width, depth
    light.color = (1.0, 0.95, 0.88)
    light.energy = watts_for_nits(PANEL_NITS, width * depth)
    panel = bpy.data.objects.new("CeilingPanel", light)
    panel.location = (VITRINE.x, VITRINE.y, panel_z - 0.021)
    bpy.context.scene.collection.objects.link(panel)
    panel["eacpRectLight"] = {
        "width": width, "height": depth, "color": list(light.color),
        "intensity": PANEL_NITS,
    }
    mark_shadows(panel, True, 0.0)


def closed_spline(points, u: float) -> Vector:
    count = len(points)
    index = math.floor(u)
    t = u - index
    p0, p1, p2, p3 = (Vector(points[(index + k) % count]) for k in (-1, 0, 1, 2))
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t
                  + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t * t
                  + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t * t * t)


def camera_key_seconds(index: int) -> float:
    return sum(seconds for seconds, _eye, _target in CAMERA_KEYS[:index])


def camera_pace_at_key(index: int) -> float:
    """Keys per second as the camera passes a key, the same on both legs so
    that it never jolts: CAMERA_EASE slower than the legs' mean pace."""
    count = len(CAMERA_KEYS)
    legs = CAMERA_KEYS[(index - 1) % count][0] + CAMERA_KEYS[index % count][0]
    return (1.0 - CAMERA_EASE) * 2.0 / legs


def camera_spline_position(seconds: float) -> float:
    index = 0
    while index + 1 < len(CAMERA_KEYS) and camera_key_seconds(index + 1) <= seconds:
        index += 1

    leg = CAMERA_KEYS[index][0]
    t = (seconds - camera_key_seconds(index)) / leg
    start = camera_pace_at_key(index) * leg
    end = camera_pace_at_key(index + 1) * leg
    return (index + (t ** 3 - 2.0 * t * t + t) * start + (3.0 * t * t - 2.0 * t ** 3)
            + (t ** 3 - t * t) * end)


def check_camera_clear(eye: Vector, seconds: float) -> None:
    inside = (abs(eye.x) < ROOM_HALF_X - 0.3 and abs(eye.y) < ROOM_HALF_Y - 0.25
              and 0.5 < eye.z < ROOM_HEIGHT - 0.4)
    assert inside, f"the camera leaves the room at {seconds:.2f} s: {eye}"

    for centre, radius in KEEP_OUT:
        distance = (eye.xy - centre).length
        assert distance > radius, (f"the camera enters an exhibit at "
                                   f"{seconds:.2f} s: {eye}")


def build_camera() -> None:
    camera = bpy.data.cameras.new("VaultCamera")
    camera.sensor_fit = "VERTICAL"
    camera.angle_y = math.radians(CAMERA_HEIGHT_OF_VIEW)
    camera.clip_start = 0.03
    camera.clip_end = 40.0

    obj = bpy.data.objects.new("VaultCamera", camera)
    obj.rotation_mode = "QUATERNION"
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.scene.camera = obj

    LOOP.bind(obj)
    LOOP.interpolation("LINEAR")
    assert math.isclose(camera_key_seconds(len(CAMERA_KEYS)), LOOP_SECONDS)
    eyes = [eye for _, eye, _ in CAMERA_KEYS]
    targets = [target for _, _, target in CAMERA_KEYS]
    previous = None

    for frame in range(LOOP_FRAMES + 1):
        seconds = (frame / FPS) % LOOP_SECONDS
        u = camera_spline_position(seconds)
        eye = closed_spline(eyes, u)
        target = closed_spline(targets, u)
        check_camera_clear(eye, seconds)
        rotation = (target - eye).to_track_quat("-Z", "Y")
        if previous is not None and rotation.dot(previous) < 0.0:
            rotation.negate()
        previous = rotation
        obj.location = eye
        obj.rotation_quaternion = rotation
        obj.keyframe_insert("location", frame=frame)
        obj.keyframe_insert("rotation_quaternion", frame=frame)


def configure_scene() -> None:
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.fps = FPS
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    scene.frame_start = 0
    scene.frame_end = LOOP_FRAMES
    scene.frame_set(0)

    world = bpy.data.worlds.new("Night")
    world.color = (0.002, 0.003, 0.006)
    scene.world = world


# --- Export hooks -------------------------------------------------------------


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
        sparse = accessor.get("sparse")
        if sparse:
            for part in (sparse["indices"], sparse["values"]):
                part["bufferView"] = renumbered[part["bufferView"]]

    for image in document.get("images", []):
        if "bufferView" in image:
            image["bufferView"] = renumbered[image["bufferView"]]

    return bytes(compacted)


def replace_images_with_ktx2(document: dict, binary: bytearray) -> bytes:
    """Each texture set's JPEG becomes a Basis Universal KTX2 image encoded
    from the baked values, which its textures reach through
    KHR_texture_basisu; the JPEGs are dropped, so the extension is
    required."""
    images = document.get("images", [])
    views = document["bufferViews"]
    dropped = set()
    replaced = set()

    for index, image in enumerate(images):
        source = KTX2_SOURCES.get(image.get("name"))
        if source is None:
            continue
        data = encode_ktx2(*source)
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


def add_vault_extensions(path: Path) -> None:
    """What Blender's exporter cannot write: the height maps, the jade's
    diffuse transmission and the KTX2 images."""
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

    for name, (factor, colour) in DIFFUSE_TRANSMISSION.items():
        material = materials[name]
        extension = {"diffuseTransmissionFactor": factor,
                     "diffuseTransmissionColorFactor": list(colour)}
        base = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if base is not None:
            extension["diffuseTransmissionColorTexture"] = dict(base)
        material.setdefault("extensions", {})[DIFFUSE_TRANSMISSION_EXTENSION] = \
            extension
        use_extension(document, DIFFUSE_TRANSMISSION_EXTENSION)

    for name, (image, jpeg) in IRIDESCENCE_THICKNESS.items():
        iridescence = materials[name]["extensions"][IRIDESCENCE_EXTENSION]
        index = add_image(document, binary, image, jpeg.read_bytes(), None)
        iridescence["iridescenceThicknessTexture"] = {"index": index}

    binary = replace_images_with_ktx2(document, binary)
    document["buffers"][0]["byteLength"] = len(binary)
    write_glb(path, document, binary)


class VaultExportHooks:
    def post_export_hook(self, export_settings):
        try:
            add_vault_extensions(Path(export_settings["gltf_filepath"]))
            VaultExportHooks.ran = True
        except Exception:
            # The exporter would only log it, leaving a .glb without them.
            traceback.print_exc()
            sys.stdout.flush()
            sys.stderr.flush()
            os._exit(1)


VaultExportHooks.ran = False


def exporting_in_this_run() -> bool:
    return "--" in sys.argv and any(
        argument.endswith(".glb") for argument in sys.argv[sys.argv.index("--"):])


def check_hooks_ran() -> None:
    if exporting_in_this_run() and not VaultExportHooks.ran:
        print("Vault.py: the glTF exporter never ran its hook, so the .glb has "
              "no height maps, diffuse transmission or KTX2 images",
              file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module: this
    script's hooks join them as a module of their own."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = VaultExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


def main() -> None:
    global LOOP
    if exporting_in_this_run():
        basisu_executable()
    sets = bake_texture_sets()
    LOOP = Loop()
    m = Materials(sets)
    build_floor(m)
    build_room(m)
    build_vitrine(m)
    build_sculpture(m)
    build_watch(m)
    build_beetle(m)
    build_lantern(m)
    build_vault_door(m)
    build_neon(m)
    build_lights(m)
    build_camera()
    configure_scene()
    register_export_hooks()


main()
