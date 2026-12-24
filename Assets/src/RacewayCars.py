"""Generate Assets/RacewayCars.glb: the race cars of the Raceway demo (CC0).

GT3-style cars, original and fictional like every team, sponsor and maker
named on them. A car is a design (its shape: a Design parameter set and the
function that builds its body) wearing a livery (its paint: a Livery and the
function that paints it).

Shape. A design's body is an implicit field, negative inside: smooth curves
for the plan, the deck and the roof line, combined by smooth unions and
intersections. The skin is cast onto the field along rays from a spine inside
the car, decimated, projected back and cut with solid booleans (cabin, window
openings, wheel arches, vents, panel gaps). Every vertex of the outer skin
then takes its normal from the field's gradient, so highlights flow over the
panels whatever the triangles beneath them. Glass, seals, lamps, wipers and
trim are laid on the same surface (surface_patch, surface_sweep), so they fit
any design.

Paint. The livery texture is an atlas of flat projections of the car (both
sides, top, nose, tail; see ATLAS), painted here in numpy in metres on the
car: each texel knows the point of the body it lands on, so a stripe given as
a function of space runs on over the atlas's seams. Letters and numbers are
strokes drawn from distance fields.

Nodes. Car_NN at the origin, with Body_NN, WheelFL_NN.. (spins, axle along
local X) and HubFL_NN.. (steers only). Its extras' racewayCar describes the
car for the app. Every car of a design shares its vertex data; Paint_NN,
Rim_NN, BrakeLamp_NN, HeadLamp_NN and BrakeDisc_NN are its own materials.

A further design lives in a module of its own beside this file (see
DESIGN_MODULES). Its register(cars) is given everything defined here, and
returns {name: (Design, body function)} and a list of (name, Livery); the
body function fills an Assembly, as build_design_a does.

The car is authored in Blender's axes, in metres: nose to -Y, left to +X, up
+Z, the origin on the ground midway between the axles. Textures are encoded
as KTX2 by basisu, found through EACP_MODELS_BASISU as in Vault.py.
"""

import atexit
import importlib.util
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import traceback
import types
from collections.abc import Callable
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.geometry import delaunay_2d_cdt

TAU = 2.0 * math.pi
HOOK_MODULE = "raceway_cars_export_hooks"
TEXTURE_DIRECTORY = Path(tempfile.mkdtemp(prefix="raceway-cars-"))
LIVERY_SIZE = 4096

# --- Maths --------------------------------------------------------------------


def smoothstep(low, high, x):
    t = np.clip((np.asarray(x, dtype=float) - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def smax(a, b, k):
    """The larger of a and b, their crease rounded over a distance k."""
    h = np.maximum(k - np.abs(a - b), 0.0) / k
    return np.maximum(a, b) + h * h * h * k / 6.0


def smin(a, b, k):
    return -smax(-a, -b, k)


def unit(v):
    v = np.asarray(v, dtype=float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


class Curve:
    """A smooth function of one variable through (roughly) the given points:
    a monotone cubic blurred by a Gaussian of `blur` metres."""

    STEP = 0.001

    def __init__(self, points, blur: float = 0.05):
        xs, ys = (np.array(c, dtype=float) for c in zip(*points))
        self.start = xs[0] - 0.5
        grid = np.arange(self.start, xs[-1] + 0.5, self.STEP)
        table = self.monotone(xs, ys, np.clip(grid, xs[0], xs[-1]))
        reach = int(4.0 * blur / self.STEP)
        kernel = np.exp(-0.5 * (np.arange(-reach, reach + 1) * self.STEP / blur) ** 2)
        self.table = np.convolve(np.pad(table, reach, mode="edge"),
                                 kernel / kernel.sum(), mode="valid")
        self.grid = grid

    @staticmethod
    def monotone(xs, ys, at):
        h = np.diff(xs)
        d = np.diff(ys) / h
        m = np.concatenate([[d[0]], np.zeros(len(xs) - 2), [d[-1]]])
        for i in range(1, len(xs) - 1):
            if d[i - 1] * d[i] > 0.0:
                a, b = 2.0 * h[i] + h[i - 1], h[i] + 2.0 * h[i - 1]
                m[i] = (a + b) / (a / d[i - 1] + b / d[i])
        i = np.clip(np.searchsorted(xs, at) - 1, 0, len(h) - 1)
        t = (at - xs[i]) / h[i]
        return ((1 + 2 * t) * (1 - t) ** 2 * ys[i] + t * (1 - t) ** 2 * h[i] * m[i]
                + t * t * (3 - 2 * t) * ys[i + 1] + t * t * (t - 1) * h[i] * m[i + 1])

    def __call__(self, x):
        return np.interp(x, self.grid, self.table)


def bump(centre: float, width: float, x):
    return np.exp(-(((x - centre) / width) ** 2))


def value_noise(x, y, seed: int):
    """Smooth noise in 0..1 at any points, a fixed hash of the lattice."""
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)

    def corner(dx, dy):
        n = (ix + dx) * 127.1 + (iy + dy) * 311.7 + seed * 74.7
        return np.modf(np.abs(np.sin(n) * 43758.5453))[0]

    low = corner(0, 0) * (1 - fx) + corner(1, 0) * fx
    high = corner(0, 1) * (1 - fx) + corner(1, 1) * fx
    return low * (1 - fy) + high * fy


def fractal(x, y, seed: int, octaves: int = 4):
    total = sum(value_noise(x * 2**o, y * 2**o, seed + o) * 0.5**o
                for o in range(octaves))
    return total / (2.0 - 0.5 ** (octaves - 1))


def rounded(outline, radius: float, steps: int = 5):
    """A polygon with its corners rounded off."""
    points = np.array(outline, dtype=float)
    result = []
    for i, p in enumerate(points):
        a, b = points[i - 1] - p, points[(i + 1) % len(points)] - p
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        cut = min(radius, la * 0.45, lb * 0.45)
        start, end = p + a / la * cut, p + b / lb * cut
        for s in range(steps + 1):
            t = s / steps
            result.append((1 - t) ** 2 * start + 2 * t * (1 - t) * p + t * t * end)
    return np.array(result)


def resampled(points, spacing: float, closed: bool = False):
    points = np.array(points, dtype=float)
    if closed:
        points = np.vstack([points, points[:1]])
    along = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(points, axis=0),
                                                            axis=1))])
    count = max(int(math.ceil(along[-1] / spacing)), 3)
    at = np.linspace(0.0, along[-1], count + 1)
    if closed:
        at = at[:-1]
    return np.stack([np.interp(at, along, points[:, k])
                     for k in range(points.shape[1])], axis=1)


def inset(outline, distance: float):
    """A closed outline moved inwards (outwards when negative)."""
    p = np.array(outline, dtype=float)
    tangent = unit(np.roll(p, -1, axis=0) - np.roll(p, 1, axis=0))
    normal = np.stack([-tangent[:, 1], tangent[:, 0]], axis=1)
    x, y = p[:, 0], p[:, 1]
    area = np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)
    return p + normal * distance * np.sign(area)


# --- Geometry -----------------------------------------------------------------


@dataclass
class Geo:
    """Vertices and faces, with a normal per vertex where it is known."""

    verts: np.ndarray
    faces: list
    normals: np.ndarray = None

    def moved(self, offset):
        return Geo(self.verts + np.asarray(offset, dtype=float), self.faces,
                   self.normals)

    def turned(self, matrix):
        m = np.asarray(matrix, dtype=float)
        normals = None if self.normals is None else self.normals @ m.T
        return Geo(self.verts @ m.T, self.faces, normals)

    def mirrored(self):
        flip = np.array([-1.0, 1.0, 1.0])
        normals = None if self.normals is None else self.normals * flip
        return Geo(self.verts * flip, [tuple(reversed(f)) for f in self.faces],
                   normals)

    def __add__(self, other):
        base = len(self.verts)
        return Geo(np.vstack([self.verts, other.verts]),
                   self.faces + [tuple(i + base for i in f) for f in other.faces])


def rotation(axis: int, angle: float):
    c, s = math.cos(angle), math.sin(angle)
    i, j = [(1, 2), (2, 0), (0, 1)][axis]
    m = np.eye(3)
    m[i, i], m[i, j], m[j, i], m[j, j] = c, -s, s, c
    return m


def grid_faces(rows: int, columns: int, close_rows=False, close_columns=False):
    faces = []
    for r in range(rows if close_rows else rows - 1):
        q = (r + 1) % rows
        for c in range(columns if close_columns else columns - 1):
            d = (c + 1) % columns
            faces.append((r * columns + c, r * columns + d, q * columns + d,
                          q * columns + c))
    return faces


def loft(rings, closed=False, caps=True):
    """Rings of equally many points joined in order, ends capped."""
    rings = np.array(rings, dtype=float)
    count, sides = rings.shape[:2]
    faces = grid_faces(count, sides, close_rows=closed, close_columns=True)
    if caps and not closed:
        faces.append(tuple(reversed(range(sides))))
        faces.append(tuple((count - 1) * sides + i for i in range(sides)))
    return Geo(rings.reshape(-1, 3), faces)


def lathe(profile, segments: int, closed=False, caps=True):
    """profile: (radius, x) turned about the X axis."""
    angles = np.arange(segments) * TAU / segments
    rings = [[(x, r * math.sin(a), r * math.cos(a)) for a in angles]
             for r, x in profile]
    return loft(rings, closed=closed, caps=caps and not closed)


def along_axis(geo: Geo, origin, axis):
    """Geometry made about +X, moved to origin and turned to face `axis`."""
    x = unit(axis)
    side = np.array([0.0, 0.0, 1.0]) if abs(x[2]) < 0.9 else np.array([0.0, 1.0, 0.0])
    y = unit(np.cross(side, x))
    return geo.turned(np.stack([x, y, np.cross(x, y)], axis=1)).moved(origin)


def tube(path, radius, sides: int = 10, closed=False):
    path = np.array(path, dtype=float)
    radii = np.broadcast_to(radius, len(path))
    tangents = np.gradient(path, axis=0)
    if closed:
        tangents = np.roll(path, -1, axis=0) - np.roll(path, 1, axis=0)
    tangents = unit(tangents)
    side = unit(np.cross(tangents[0], [0.31, 0.17, 0.93]))
    rings = []
    for p, t, r in zip(path, tangents, radii):
        side = unit(side - t * np.dot(side, t))
        up = np.cross(t, side)
        rings.append([p + r * (math.cos(a) * side + math.sin(a) * up)
                      for a in np.arange(sides) * TAU / sides])
    return loft(rings, closed=closed)


def smooth_path(points, spacing: float = 0.04, radius: float = 0.12):
    """An open polyline with bent, not broken, corners."""
    p = [np.array(q, dtype=float) for q in points]
    result = [p[0]]
    for a, b, c in zip(p, p[1:], p[2:]):
        la, lc = np.linalg.norm(a - b), np.linalg.norm(c - b)
        cut = min(radius, la * 0.48, lc * 0.48)
        start, end = b + (a - b) / la * cut, b + (c - b) / lc * cut
        result += [(1 - t) ** 2 * start + 2 * t * (1 - t) * b + t * t * end
                   for t in np.linspace(0.0, 1.0, 6)]
    result.append(p[-1])
    return resampled(result, spacing)


def box(low, high, bevel: float = 0.0):
    low, high = np.array(low, dtype=float), np.array(high, dtype=float)
    if bevel <= 0.0:
        x, y, z = zip(low, high)
        verts = [(a, b, c) for c in z for b in y for a in x]
        return Geo(np.array(verts), [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
                                     (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)])
    outline = rounded([(low[0], low[1]), (high[0], low[1]), (high[0], high[1]),
                       (low[0], high[1])], bevel, 2)
    rings = [np.column_stack([o, np.full(len(o), z)]) for o, z in (
        (inset(outline, bevel * 0.7), low[2]), (outline, low[2] + bevel * 0.7),
        (outline, high[2] - bevel * 0.7), (inset(outline, bevel * 0.7), high[2]))]
    return loft(rings)


def plate(outline, thickness: float, frame, bevel: float = 0.0):
    """A flat outline (u, v) thickened about frame = (origin, u axis, v axis)."""
    origin, u, v = (np.array(a, dtype=float) for a in frame)
    w = np.cross(u, v)
    outline = np.array(outline, dtype=float)
    bevel = min(bevel, thickness * 0.49)
    levels = [(0.0, -0.5), (0.0, 0.5)]
    if bevel > 0.0:
        half = 0.5 - bevel / thickness
        levels = [(bevel, -0.5), (0.0, -half), (0.0, half), (bevel, 0.5)]
    rings = []
    for step, level in levels:
        ring = inset(outline, step) if step else outline
        rings.append(origin + ring[:, :1] * u + ring[:, 1:] * v
                     + w * level * thickness)
    return loft(rings)


def ellipsoid(centre, radii, segments: int = 24, rings: int = 14, power=1.0):
    def shaped(value):
        return math.copysign(abs(value) ** power, value)

    loops = []
    for k in range(1, rings):
        phi = math.pi * k / rings
        loops.append([(radii[0] * shaped(math.sin(phi)) * shaped(math.cos(a)),
                       radii[1] * shaped(math.sin(phi)) * shaped(math.sin(a)),
                       -radii[2] * shaped(math.cos(phi)))
                      for a in np.arange(segments) * TAU / segments])
    geo = loft(loops, caps=False)
    count = len(geo.verts)
    verts = np.vstack([geo.verts, [(0, 0, -radii[2]), (0, 0, radii[2])]])
    faces = list(geo.faces)
    last = count - segments
    for s in range(segments):
        t = (s + 1) % segments
        faces += [(t, s, count), (last + s, last + t, count + 1)]
    return Geo(verts + np.array(centre, dtype=float), faces)


# --- The body field -------------------------------------------------------------


@dataclass
class Design:
    """A car's shape. The curves are functions of y, nose to tail."""

    name: str
    surface: Callable = None
    front_axle: float = -1.36
    rear_axle: float = 1.36
    wheel_radius: float = 0.345
    track_front: float = 1.64
    track_rear: float = 1.64
    length: float = 4.84
    width: float = 2.0
    arch_radius: float = 0.392
    curves: dict = field(default_factory=dict)
    numbers: dict = field(default_factory=dict)

    def inside(self, points):
        return self.surface(self, points)

    def normal(self, points):
        points = np.asarray(points, dtype=float)
        h = 0.0025
        gradient = np.stack([self.inside(points + step) - self.inside(points - step)
                             for step in np.eye(3) * h], axis=1)
        return unit(gradient)


def cast(design: Design, origins, directions, reach: float, step: float = 0.015,
         outward: bool = False):
    """Distance along each ray to the body's outer surface, NaN on a miss.
    An outward ray starts inside, and takes its farthest crossing."""
    origins, directions = np.broadcast_arrays(np.asarray(origins, dtype=float),
                                              np.asarray(directions, dtype=float))
    count = int(reach / step) + 1
    marks = np.linspace(0.0, reach, count)
    if outward:
        marks = marks[::-1]
    found = np.full(len(origins), np.nan)
    before = np.full(len(origins), marks[0])
    after = np.full(len(origins), np.nan)
    waiting = np.arange(len(origins))

    for previous, mark in zip(marks, marks[1:]):
        hit = design.inside(origins[waiting] + directions[waiting] * mark) < 0.0
        struck = waiting[hit]
        before[struck], after[struck] = previous, mark
        waiting = waiting[~hit]
        if len(waiting) == 0:
            break

    active = ~np.isnan(after)
    a, b = before[active], after[active]
    o, d = origins[active], directions[active]
    for _ in range(22):
        middle = (a + b) * 0.5
        is_in = design.inside(o + d * middle[:, None]) < 0.0
        a, b = np.where(is_in, a, middle), np.where(is_in, middle, b)
    found[active] = (a + b) * 0.5
    return found


class Projection:
    """Flat coordinates (a, b) laid on the body by looking at it along
    `direction` from outside."""

    def __init__(self, design, origin, u, v, direction, reach=3.0):
        self.design = design
        self.origin, self.u, self.v = (np.array(x, dtype=float)
                                       for x in (origin, u, v))
        self.direction = unit(direction)
        self.reach = reach

    def __call__(self, points):
        points = np.asarray(points, dtype=float)
        origins = self.origin + points[:, :1] * self.u + points[:, 1:] * self.v
        t = cast(self.design, origins, self.direction[None], self.reach)
        if np.isnan(t).any():
            missed = points[np.isnan(t)][0]
            raise RuntimeError(f"nothing under {missed} looking {self.direction}")
        return origins + self.direction * t[:, None]


def side_view(design):
    """(y, z) seen from the car's left."""
    return Projection(design, (1.4, 0, 0), (0, 1, 0), (0, 0, 1), (-1, 0, 0), 1.4)


def top_view(design):
    return Projection(design, (0, 0, 1.6), (1, 0, 0), (0, 1, 0), (0, 0, -1), 1.5)


def front_view(design):
    return Projection(design, (0, -2.8, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0), 2.0)


def rear_view(design):
    return Projection(design, (0, 2.8, 0), (1, 0, 0), (0, 0, 1), (0, -1, 0), 2.0)


def oblique_view(design, centre, direction):
    d = unit(direction)
    u = unit(np.cross(d, [0.0, 0.0, 1.0]))
    u = u if u[0] > 0.0 else -u
    v = np.cross(u, d)
    v = v if v[2] > 0.0 else -v
    return Projection(design, np.array(centre) - d * 0.6, u, v, d, 1.6)


def triangulated(outline, spacing: float):
    """The outline filled with triangles over an inner grid of points."""
    outline = split_edges(np.array(outline, dtype=float), spacing)
    low, high = outline.min(axis=0), outline.max(axis=0)
    core = inset(outline, spacing * 0.45)
    xs = np.arange(low[0] + spacing * 0.5, high[0], spacing)
    ys = np.arange(low[1] + spacing * 0.5, high[1], spacing)
    gx, gy = (g.ravel() for g in np.meshgrid(xs, ys))
    inside = np.zeros(len(gx), dtype=bool)
    for (x0, y0), (x1, y1) in zip(core, np.roll(core, -1, axis=0)):
        if y0 != y1:
            crosses = (y0 > gy) != (y1 > gy)
            inside ^= crosses & (gx < (x1 - x0) * (gy - y0) / (y1 - y0) + x0)
    points = np.vstack([outline, np.column_stack([gx, gy])[inside]])
    count = len(outline)
    edges = [(i, (i + 1) % count) for i in range(count)]
    verts, _, faces, *_ = delaunay_2d_cdt([Vector(p) for p in points], edges, [], 1,
                                          1e-7)
    return np.array([tuple(v) for v in verts]), [tuple(f) for f in faces]


def boundary_loops(faces):
    edges = {}
    for f in faces:
        for a, b in zip(f, f[1:] + f[:1]):
            edges[(a, b)] = True
    return [(a, b) for a, b in edges if (b, a) not in edges]


def facing(verts, faces, normals):
    """A consistently wound sheet, turned over if it faces against the
    normals of its vertices."""
    corners = verts[np.array([f[:3] for f in faces])]
    n = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    wanted = normals[np.array([f[0] for f in faces])]
    turn = (n * wanted).sum() < 0.0
    return [tuple(reversed(f)) if turn else tuple(f) for f in faces]


def surface_patch(projection, outline, offset=0.0, spacing=0.05):
    """A sheet over the body inside an outline, `offset` above its surface."""
    flat, faces = triangulated(outline, spacing)
    points = projection(flat)
    normals = projection.design.normal(points)
    return Geo(points + normals * offset, facing(points, faces, normals), normals)


def surface_solid(projection, outline, above: float, below: float, spacing=0.05,
                  direction=None):
    """The volume from `above` the surface to `below` it inside an outline;
    with a direction it goes straight along that rather than the normals."""
    sheet = surface_patch(projection, outline, 0.0, spacing)
    count = len(sheet.verts)
    along = sheet.normals if direction is None else np.broadcast_to(
        -unit(direction), sheet.verts.shape)
    verts = np.vstack([sheet.verts + along * above, sheet.verts - along * below])
    faces = list(sheet.faces)
    faces += [tuple(i + count for i in reversed(f)) for f in sheet.faces]
    faces += [(b, a, a + count, b + count) for a, b in boundary_loops(sheet.faces)]
    return Geo(verts, faces)


def surface_band(projection, outline, width: float, offset: float, spacing=0.05):
    """A strip `width` wide inside the edge of an outline."""
    outline = split_edges(outline, spacing)
    count = len(outline)
    points = projection(np.vstack([outline, inset(outline, width)]))
    normals = projection.design.normal(points)
    faces = grid_faces(2, count, close_columns=True)
    return Geo(points + normals * offset, facing(points, faces, normals), normals)


def surface_sweep(projection, path, section, spacing=0.03, closed=False, lift=None):
    """A section [(across, up)..] carried along a path over the body. lift
    gives extra height at each fraction of the way."""
    flat = resampled(path, spacing, closed)
    points = projection(flat)
    normals = projection.design.normal(points)
    if lift is not None:
        points = points + normals * np.array(
            [lift(t) for t in np.linspace(0.0, 1.0, len(points))])[:, None]
    tangents = (np.roll(points, -1, axis=0) - np.roll(points, 1, axis=0) if closed
                else np.gradient(points, axis=0))
    across = unit(np.cross(normals, unit(tangents)))
    up = unit(np.cross(unit(tangents), across))
    rings = [[p + a * s + n * h for s, h in section]
             for p, a, n in zip(points, across, up)]
    return loft(rings, closed=closed)


# --- Meshes: normals, solids, assembly --------------------------------------------


def mesh_from(verts, faces, name="Temporary"):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(v) for v in np.asarray(verts, dtype=float)], [], faces)
    mesh.update()
    return mesh


def read_faces(mesh):
    totals = np.empty(len(mesh.polygons), dtype=np.int32)
    loops = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.polygons.foreach_get("loop_total", totals)
    mesh.loops.foreach_get("vertex_index", loops)
    return [tuple(part) for part in np.split(loops, np.cumsum(totals)[:-1])]


def read_verts(mesh):
    verts = np.empty(len(mesh.vertices) * 3, dtype=np.float32)
    mesh.vertices.foreach_get("co", verts)
    return verts.reshape(-1, 3).astype(float)


def shaded(geo: Geo, angle: float, outward: bool):
    """Triangles of a piece with a normal per corner, creased past `angle`."""
    mesh = mesh_from(geo.verts, geo.faces)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    if outward:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces, quad_method="SHORT_EDGE")
    bmesh.ops.dissolve_degenerate(bm, dist=1e-6, edges=bm.edges)
    bm.to_mesh(mesh)
    bm.free()
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.set_sharp_from_angle(angle=math.radians(angle))
    normals = np.empty(len(mesh.loops) * 3, dtype=np.float32)
    mesh.corner_normals.foreach_get("vector", normals)
    result = read_verts(mesh), read_faces(mesh), normals.reshape(-1, 3).astype(float)
    bpy.data.meshes.remove(mesh)
    return result


def open_edges(mesh) -> int:
    """Edges that do not join exactly two faces."""
    bm = bmesh.new()
    bm.from_mesh(mesh)
    count = sum(not edge.is_manifold for edge in bm.edges)
    bm.free()
    return count


class Solid:
    """A closed volume that others are cut out of. Faces left by a cutter
    take its material."""

    def __init__(self, geo: Geo, material: str):
        self.obj = self.object_from(geo, material)

    @staticmethod
    def object_from(geo: Geo, material: str):
        mesh = mesh_from(geo.verts, geo.faces, "Solid")
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        if bm.calc_volume(signed=True) < 0.0:
            bmesh.ops.reverse_faces(bm, faces=bm.faces)
        bm.to_mesh(mesh)
        bm.free()
        mesh.materials.append(bpy.data.materials.get(material)
                              or bpy.data.materials.new(material))
        obj = bpy.data.objects.new("Solid", mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj

    def evaluated(self):
        bpy.context.view_layer.update()
        graph = bpy.context.evaluated_depsgraph_get()
        return bpy.data.meshes.new_from_object(self.obj.evaluated_get(graph))

    def adopt(self, mesh):
        old = self.obj.data
        self.obj.modifiers.clear()
        self.obj.data = mesh
        bpy.data.meshes.remove(old)

    def decimate(self, triangles: int):
        modifier = self.obj.modifiers.new("Decimate", "DECIMATE")
        count = sum(len(p.vertices) - 2 for p in self.obj.data.polygons)
        modifier.ratio = triangles / count
        modifier.use_symmetry = True
        modifier.symmetry_axis = "X"
        self.adopt(self.evaluated())

    def cut(self, geo: Geo, material: str, label: str = "", mirror=False):
        for part in (geo, geo.mirrored()) if mirror else (geo,):
            self.cut_one(part, material, label)

    def cut_one(self, geo, material, label):
        cutter = self.object_from(geo, material)
        modifier = self.obj.modifiers.new("Cut", "BOOLEAN")
        modifier.operation = "DIFFERENCE"
        modifier.object = cutter
        modifier.solver = "MANIFOLD"
        modifier.material_mode = "TRANSFER"
        mesh = self.evaluated()
        # The solver answers a volume that is not closed with an empty mesh.
        if len(mesh.polygons) < 100:
            raise RuntimeError(f"cutting the {label}: open edges {open_edges(self.obj.data)} "
                               f"in the body, {open_edges(cutter.data)} in the cutter")
        self.adopt(mesh)
        old = cutter.data
        bpy.data.objects.remove(cutter)
        bpy.data.meshes.remove(old)


class Assembly:
    """The pieces of one mesh, by material name, ready to be joined."""

    def __init__(self):
        self.verts, self.faces, self.normals, self.uvs = [], [], [], []
        self.materials = []
        self.count = 0

    def add(self, geo: Geo, material: str, angle: float = 40.0, outward=True,
            uv=None, tile: float = 0.1, mirror=False):
        """uv(corner points, corner normals, face normals) replaces the box
        projection, which repeats every `tile` metres."""
        if mirror:
            self.add(geo.mirrored(), material, angle, outward, uv, tile)
        if geo.normals is not None:
            faces = [(f[0], b, c) for f in geo.faces for b, c in zip(f[1:], f[2:])]
            verts = geo.verts
            normals = geo.normals[np.concatenate(faces)]
        else:
            verts, faces, normals = shaded(geo, angle, outward)
        self.add_shaded(verts, faces, normals, material, uv, tile)

    def add_shaded(self, verts, faces, normals, material, uv=None, tile=0.1):
        faces = np.array(faces, dtype=np.int64)
        if faces.shape[1] == 4:
            faces = np.vstack([faces[:, [0, 1, 2]], faces[:, [0, 2, 3]]])
            quads = normals.reshape(-1, 4, 3)
            normals = np.vstack([quads[:, [0, 1, 2]], quads[:, [0, 2, 3]]])
        normals = normals.reshape(-1, 3)
        corners = verts[faces]
        flat = unit(np.cross(corners[:, 1] - corners[:, 0],
                             corners[:, 2] - corners[:, 0]))
        flat = np.repeat(flat, 3, axis=0)
        corners = corners.reshape(-1, 3)
        uvs = (box_uvs(corners, flat, tile) if uv is None
               else uv(corners, normals, flat))
        self.verts.append(verts)
        self.faces.append(faces + self.count)
        self.normals.append(normals)
        self.uvs.append(uvs)
        self.materials += [material] * len(faces)
        self.count += len(verts)

    def triangles(self):
        return len(self.materials)

    def finish(self, name: str) -> tuple:
        """The mesh and the material names of its slots."""
        verts = np.vstack(self.verts)
        faces = np.vstack(self.faces)
        slots = list(dict.fromkeys(self.materials))
        index = {slot: i for i, slot in enumerate(slots)}
        mesh = mesh_from(verts, faces.tolist(), name)
        mesh.polygons.foreach_set("material_index",
                                  [index[m] for m in self.materials])
        mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
        layer = mesh.uv_layers.new(name="UVMap")
        layer.data.foreach_set("uv", np.vstack(self.uvs).astype(np.float32).ravel())
        mesh.normals_split_custom_set(unit(np.vstack(self.normals)).tolist())
        return mesh, slots


def box_uvs(points, normals, tile: float):
    axis = np.argmax(np.abs(normals), axis=1)
    u = np.choose(axis, [points[:, 1], points[:, 0], points[:, 0]])
    v = np.choose(axis, [points[:, 2], points[:, 2], points[:, 1]])
    sign = np.where(np.take_along_axis(normals, axis[:, None], 1)[:, 0] < 0, -1, 1)
    return np.column_stack([u * sign, v]) / tile


def body_solid(design: Design, triangles: int, spine=(-1.7, 1.65),
               heights=((-1.7, 0.0, 1.7), (0.40, 0.5, 0.55))) -> Solid:
    """The body cast onto its field: rays square to the spine along the car,
    fanning out round its two ends. The spine runs at `heights` (y, z), and
    must see every point of the skin."""
    around = 480
    theta = np.arange(around) * TAU / around
    radial = np.stack([np.sin(theta), np.zeros(around), np.cos(theta)], axis=1)
    fan = np.linspace(0.0, math.pi / 2.0, 80)[1:]
    stations = [(spine[0], -a) for a in fan[::-1]]
    stations += [(y, 0.0) for y in np.linspace(spine[0], spine[1], 260)]
    stations += [(spine[1], a) for a in fan]

    origins, directions = [], []
    for y, a in stations[1:-1]:
        height = np.interp(y, *heights)
        origins.append(np.broadcast_to((0.0, y, height), radial.shape))
        directions.append(radial * math.cos(a)
                          + np.array([0.0, math.sin(a), 0.0]))
    poles = [(0.0, y, np.interp(y, *heights)) for y in spine]
    origins = np.vstack(origins + [poles])
    directions = np.vstack(directions + [[(0, -1, 0), (0, 1, 0)]])
    distance = cast(design, origins, directions, 1.35, outward=True)
    if np.isnan(distance).any():
        raise RuntimeError("the spine leaves the body")
    points = origins + directions * distance[:, None]

    rows = len(stations) - 2
    faces = grid_faces(rows, around, close_columns=True)
    front, rear = rows * around, rows * around + 1
    for c in range(around):
        d = (c + 1) % around
        faces.append((d, c, front))
        faces.append(((rows - 1) * around + c, (rows - 1) * around + d, rear))

    solid = Solid(Geo(points, faces), "SKIN")
    solid.decimate(triangles)
    verts = read_verts(solid.obj.data)
    for _ in range(4):
        h = 0.0025
        gradient = np.stack([design.inside(verts + s) - design.inside(verts - s)
                             for s in np.eye(3) * h], axis=1) / (2.0 * h)
        size = np.maximum((gradient**2).sum(axis=1), 0.2)
        step = gradient * (design.inside(verts) / size)[:, None]
        verts -= np.clip(step, -0.004, 0.004)
    solid.obj.data.vertices.foreach_set("co", verts.astype(np.float32).ravel())
    solid.obj.data.update()
    return solid


def add_solid(assembly: Assembly, solid: Solid, design: Design, uv) -> None:
    """The cut body: its skin shaded by the field, the cuts by their creases."""
    mesh = solid.obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.set_sharp_from_angle(angle=math.radians(32.0))
    normals = np.empty(len(mesh.loops) * 3, dtype=np.float32)
    mesh.corner_normals.foreach_get("vector", normals)
    normals = normals.reshape(-1, 3, 3).astype(float)
    slot = np.empty(len(mesh.polygons), dtype=np.int32)
    mesh.polygons.foreach_get("material_index", slot)
    names = [m.name for m in mesh.materials]
    verts, faces = read_verts(mesh), np.array(read_faces(mesh))

    for index, name in enumerate(names):
        chosen = slot == index
        if not chosen.any():
            continue
        corner = normals[chosen]
        if name == "SKIN":
            smooth = design.normal(verts)[faces[chosen]]
            agrees = (smooth * corner).sum(axis=2, keepdims=True) > 0.2
            corner = np.where(agrees, smooth, corner)
        used, renumbered = np.unique(faces[chosen], return_inverse=True)
        assembly.add_shaded(verts[used], renumbered.reshape(-1, 3), corner,
                            "Paint" if name == "SKIN" else name,
                            uv if name == "SKIN" else None)
    bpy.data.objects.remove(solid.obj)


# --- The livery atlas -------------------------------------------------------------

# Atlas rectangles in metres of car, the texture being ATLAS_METRES square:
# (left, bottom, width, height).
ATLAS_METRES = 4.8
ATLAS = {
    "left": (0.0, 0.0, 4.8, 1.15),
    "right": (0.0, 1.15, 4.8, 1.15),
    "top": (0.0, 2.30, 4.8, 1.98),
    "front": (0.0, 4.28, 2.0, 0.52),
    "rear": (2.0, 4.28, 2.0, 0.52),
    "plate": (4.0, 4.28, 0.8, 0.32),
    "accent": (4.0, 4.60, 0.38, 0.09),
    "base": (4.42, 4.60, 0.38, 0.09),
    "banner": (4.0, 4.70, 0.8, 0.10),
}
SIDE_BOTTOM = 0.05
# The nose and tail are squeezed upwards to fit: atlas metres per car metre.
END_BOTTOM = 0.15
END_SCALE = 0.64


def atlas_uv(region: str, across, up):
    """Region-local metres as texture coordinates, kept off its borders."""
    left, bottom, width, height = ATLAS[region]
    margin = 0.004
    return np.column_stack([
        (left + np.clip(across, margin, width - margin)) / ATLAS_METRES,
        (bottom + np.clip(up, margin, height - margin)) / ATLAS_METRES])


def body_uvs(points, normals, flat):
    """The atlas place of each corner, one projection for a whole face."""
    middle = np.repeat(normals.reshape(-1, 3, 3).mean(axis=1), 3, axis=0)
    where = np.repeat(points.reshape(-1, 3, 3).mean(axis=1), 3, axis=0)
    x, y, z = points.T
    a = np.abs(middle)
    top = a[:, 2] > np.maximum(a[:, 0], a[:, 1]) * 0.95
    # A ledge on the tail lies under the lip, where the top view cannot see it.
    ledge = top & (middle[:, 2] > 0.0) & (where[:, 1] > 1.95) & (where[:, 2] < 0.72)
    top = top & ~ledge
    end = ledge | ((a[:, 1] > a[:, 0] * 1.15) & ~top & (np.abs(where[:, 1]) > 1.7))
    side = ~top & ~end
    # The underside takes the dark of the sills.
    under = top & (middle[:, 2] < 0.0)
    top = top & ~under
    uv = np.zeros((len(points), 2))
    for mask, region, across, up in (
            (under, "left", y + 2.4, 0.03 + 0.01 * np.abs(x)),
            (top, "top", y + 2.4, x + 0.99),
            (side & (where[:, 0] >= 0), "left", y + 2.4, z - SIDE_BOTTOM),
            (side & (where[:, 0] < 0), "right", y + 2.4, z - SIDE_BOTTOM),
            (end & (where[:, 1] < 0), "front", x + 1.0, (z - END_BOTTOM) * END_SCALE),
            (end & (where[:, 1] >= 0), "rear", x + 1.0, (z - END_BOTTOM) * END_SCALE)):
        uv[mask] = atlas_uv(region, across, up)[mask]
    return uv


def swatch_uvs(region: str):
    """Every corner spread over a plain patch, so its flakes keep their size."""
    def uv(points, normals, flat):
        local = box_uvs(points, flat, 1.0)
        _, _, width, height = ATLAS[region]
        return atlas_uv(region, width * 0.5 + (local[:, 0] % 0.3) * 0.3,
                        height * 0.5 + (local[:, 1] % 0.3) * 0.1)
    return uv


# --- Lettering ----------------------------------------------------------------------

# Strokes on a grid 4 wide and 6 high.
GLYPHS = {
    "A": [[(0, 0), (0, 4.4), (1.4, 6), (2.6, 6), (4, 4.4), (4, 0)], [(0, 2.3), (4, 2.3)]],
    "B": [[(0, 0), (0, 6), (3.1, 6), (3.9, 5.2), (3.9, 3.9), (3.1, 3.15), (0, 3.15)],
          [(3.1, 3.15), (4, 2.4), (4, 0.8), (3.2, 0), (0, 0)]],
    "C": [[(4, 4.8), (4, 4.6), (2.9, 6), (1.1, 6), (0, 4.8), (0, 1.2), (1.1, 0), (2.9, 0),
           (4, 1.4)]],
    "D": [[(0, 0), (0, 6), (2.7, 6), (4, 4.7), (4, 1.3), (2.7, 0), (0, 0)]],
    "E": [[(4, 6), (0, 6), (0, 0), (4, 0)], [(0, 3.1), (3.3, 3.1)]],
    "F": [[(4, 6), (0, 6), (0, 0)], [(0, 3.0), (3.3, 3.0)]],
    "G": [[(4, 4.7), (2.9, 6), (1.1, 6), (0, 4.8), (0, 1.2), (1.1, 0), (2.9, 0), (4, 1.2),
           (4, 2.8), (2.2, 2.8)]],
    "H": [[(0, 0), (0, 6)], [(4, 0), (4, 6)], [(0, 3.1), (4, 3.1)]],
    "I": [[(0, 0), (0, 6)]],
    "J": [[(4, 6), (4, 1.2), (2.9, 0), (1.1, 0), (0, 1.3)]],
    "K": [[(0, 0), (0, 6)], [(4, 6), (0.2, 2.7)], [(1.5, 3.8), (4, 0)]],
    "L": [[(0, 6), (0, 0), (3.8, 0)]],
    "M": [[(0, 0), (0, 6), (2.4, 2.4), (4.8, 6), (4.8, 0)]],
    "N": [[(0, 0), (0, 6), (4, 0), (4, 6)]],
    "O": [[(1.1, 0), (0, 1.2), (0, 4.8), (1.1, 6), (2.9, 6), (4, 4.8), (4, 1.2), (2.9, 0),
           (1.1, 0)]],
    "P": [[(0, 0), (0, 6), (3, 6), (4, 5.1), (4, 3.3), (3, 2.5), (0, 2.5)]],
    "Q": [[(1.1, 0), (0, 1.2), (0, 4.8), (1.1, 6), (2.9, 6), (4, 4.8), (4, 1.2), (2.9, 0),
           (1.1, 0)], [(2.4, 1.8), (4.3, -0.5)]],
    "R": [[(0, 0), (0, 6), (3, 6), (4, 5.1), (4, 3.5), (3, 2.7), (0, 2.7)],
          [(2.3, 2.7), (4, 0)]],
    "S": [[(3.9, 5.1), (2.9, 6), (1.1, 6), (0.1, 5.1), (0.1, 4.0), (1.0, 3.2), (3.0, 2.8),
           (3.9, 2.0), (3.9, 0.9), (2.9, 0), (1.1, 0), (0, 0.9)]],
    "T": [[(-0.1, 6), (4.1, 6)], [(2, 6), (2, 0)]],
    "U": [[(0, 6), (0, 1.2), (1.1, 0), (2.9, 0), (4, 1.2), (4, 6)]],
    "V": [[(-0.1, 6), (2, 0), (4.1, 6)]],
    "W": [[(-0.1, 6), (1.3, 0), (2.7, 5), (4.1, 0), (5.5, 6)]],
    "X": [[(0, 0), (4, 6)], [(0, 6), (4, 0)]],
    "Y": [[(-0.1, 6), (2, 2.8), (4.1, 6)], [(2, 2.8), (2, 0)]],
    "Z": [[(0, 6), (4, 6), (0, 0), (4, 0)]],
    "0": [[(1.1, 0), (0, 1.2), (0, 4.8), (1.1, 6), (2.9, 6), (4, 4.8), (4, 1.2), (2.9, 0),
           (1.1, 0)]],
    "1": [[(0.2, 4.7), (1.8, 6), (1.8, 0)]],
    "2": [[(0.1, 4.9), (1.1, 6), (2.9, 6), (4, 5.0), (4, 3.8), (0.1, 0), (4.1, 0)]],
    "3": [[(0.1, 5.1), (1.1, 6), (2.9, 6), (3.9, 5.2), (3.9, 3.9), (3.1, 3.15), (1.5, 3.15)],
          [(3.1, 3.15), (4, 2.4), (4, 0.9), (2.9, 0), (1.1, 0), (0, 0.9)]],
    "4": [[(2.9, 0), (2.9, 6), (0, 1.7), (4.2, 1.7)]],
    "5": [[(3.8, 6), (0.3, 6), (0.2, 3.4), (2.9, 3.6), (4, 2.6), (4, 1.1), (2.9, 0),
           (1.1, 0), (0, 0.9)]],
    "6": [[(3.7, 5.2), (2.9, 6), (1.1, 6), (0, 4.8), (0, 1.1), (1.1, 0), (2.9, 0), (4, 1.1),
           (4, 2.5), (2.9, 3.5), (0.9, 3.5), (0, 2.7)]],
    "7": [[(0, 6), (4, 6), (1.4, 0)]],
    "8": [[(1.1, 3.2), (0.2, 4.0), (0.2, 5.1), (1.1, 6), (2.9, 6), (3.8, 5.1), (3.8, 4.0),
           (2.9, 3.2), (1.1, 3.2), (0, 2.2), (0, 1.0), (1.1, 0), (2.9, 0), (4, 1.0),
           (4, 2.2), (2.9, 3.2)]],
    "9": [[(0.3, 0.8), (1.1, 0), (2.9, 0), (4, 1.2), (4, 4.9), (2.9, 6), (1.1, 6), (0, 4.9),
           (0, 3.5), (1.1, 2.5), (3.1, 2.5), (4, 3.3)]],
    "-": [[(0.6, 3), (3.0, 3)]],
    "&": [[(4, 0), (0.6, 4.4), (0.6, 5.3), (1.3, 6), (2.3, 6), (2.9, 5.3), (2.9, 4.5),
           (0, 2.0), (0, 0.9), (1, 0), (2.3, 0), (4, 2.4)]],
    ".": [[(0, 0), (0, 0.05)]],
    "/": [[(0, 0), (3, 6)]],
}


def text_strokes(text: str, weight: float, spacing: float = 1.0):
    """Segments of the text on the glyph grid, and its width."""
    segments, x = [], 0.0
    for character in text.upper():
        strokes = GLYPHS.get(character)
        if strokes is None:
            x += 3.0
            continue
        for stroke in strokes:
            segments += [((x + a, b), (x + c, d))
                         for (a, b), (c, d) in zip(stroke, stroke[1:])]
        x += max(p[0] for s in strokes for p in s) + weight + spacing
    return segments, x - weight - spacing


def segment_distance(a, b, segments):
    distance = np.full(a.shape, 1e9)
    for (ax, ay), (bx, by) in segments:
        dx, dy = bx - ax, by - ay
        t = np.clip(((a - ax) * dx + (b - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0)
        distance = np.minimum(distance, np.hypot(a - ax - t * dx, b - ay - t * dy))
    return distance


# --- Painting ---------------------------------------------------------------------


def srgb(code: str):
    """A hex colour as linear RGB."""
    value = np.array([int(code[i:i + 2], 16) for i in (0, 2, 4)]) / 255.0
    return np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4)


def srgb_from_linear(v):
    v = np.clip(v, 0.0, 1.0)
    return np.where(v <= 0.0031308, v * 12.92, 1.055 * v ** (1.0 / 2.4) - 0.055)


@dataclass
class View:
    """One atlas region being painted. a and b are the metres a reader in
    front of that side of the car sees to the right and up; x, y, z are the
    points of the body its texels land on."""

    name: str
    colour: np.ndarray
    a: np.ndarray
    b: np.ndarray
    x: np.ndarray
    y: np.ndarray
    z: np.ndarray
    pixel: float
    design: Design = None

    def cover(self, distance):
        """1 inside (negative distance), antialiased at its edge."""
        return np.clip(0.5 - distance / self.pixel, 0.0, 1.0)

    def paint(self, cover, colour):
        self.colour += (np.asarray(colour) - self.colour) * cover[..., None]

    def fill(self, distance, colour):
        self.paint(self.cover(distance), colour)

    def text(self, text, centre, height, colour, weight=1.05, slant=0.0,
             outline=None, stretch=1.0):
        """Capital letters `height` tall about a centre in (a, b); outline is
        (width in metres, colour)."""
        scale = height / (6.0 + weight)
        segments, width = text_strokes(text, weight)
        b = (self.b - centre[1]) / scale
        a = (self.a - centre[0]) / (scale * stretch) - slant * b + width * 0.5
        margin = weight + 1.0 + (outline[0] / scale if outline else 0.0)
        near = ((a > -margin) & (a < width + margin) & (np.abs(b) < 3.6 + margin))
        if not near.any():
            return
        distance = np.full(a.shape, 1e9)
        distance[near] = segment_distance(a[near], b[near] + 3.0, segments)
        distance = (distance - weight * 0.5) * scale
        if outline:
            self.fill(distance - outline[0], outline[1])
        self.fill(distance, colour)

    def panel(self, centre, size, radius, colour, slant=0.0):
        """A rounded rectangle."""
        b = np.abs(self.b - centre[1]) - size[1] * 0.5 + radius
        a = np.abs(self.a - centre[0] - slant * (self.b - centre[1]))
        a = a - size[0] * 0.5 + radius
        outside = np.hypot(np.maximum(a, 0.0), np.maximum(b, 0.0))
        self.fill(outside + np.minimum(np.maximum(a, b), 0.0) - radius, colour)


def envelope(height, cell: float):
    """A height field let fall no steeper than 45 degrees, which also fills
    its NaNs from their neighbours: past an edge of the body, a projection's
    texels stay at the edge instead of dropping to what lies below, since
    that is where the faces it paints end."""
    height = np.where(np.isnan(height), -9.0, height)
    for _ in range(80):
        padded = np.pad(height, 1, mode="edge") - cell
        height = np.maximum.reduce([height, padded[:-2, 1:-1], padded[2:, 1:-1],
                                    padded[1:-1, :-2], padded[1:-1, 2:]])
    return height


def split_edges(outline, spacing: float):
    """The outline with points added so that no edge is longer than spacing."""
    result = []
    for p, q in zip(outline, np.roll(outline, -1, axis=0)):
        pieces = max(int(math.ceil(np.linalg.norm(q - p) / spacing)), 1)
        result += [p + (q - p) * k / pieces for k in range(pieces)]
    return np.array(result)


def upsampled(coarse, height: int, width: int):
    ys = np.linspace(0.0, coarse.shape[0] - 1.0, height)
    xs = np.linspace(0.0, coarse.shape[1] - 1.0, width)
    iy = np.minimum(ys.astype(int), coarse.shape[0] - 2)
    ix = np.minimum(xs.astype(int), coarse.shape[1] - 2)
    fy, fx = (ys - iy)[:, None], (xs - ix)[None]
    c = coarse
    return ((c[iy][:, ix] * (1 - fx) + c[iy][:, ix + 1] * fx) * (1 - fy)
            + (c[iy + 1][:, ix] * (1 - fx) + c[iy + 1][:, ix + 1] * fx) * fy)


class Atlas:
    """The points of a design's body under every livery texel."""

    def __init__(self, design: Design, size: int = LIVERY_SIZE):
        self.size, self.design = size, design
        self.regions = {}
        looks = {
            "left": ((1.4, -2.4, SIDE_BOTTOM), (0, 1, 0), (0, 0, 1), (-1, 0, 0)),
            "right": ((-1.4, -2.4, SIDE_BOTTOM), (0, 1, 0), (0, 0, 1), (1, 0, 0)),
            "top": ((-0.99, -2.4, 1.6), (0, 1, 0), (1, 0, 0), (0, 0, -1)),
            "front": ((-1.0, -2.8, END_BOTTOM), (1, 0, 0), (0, 0, 1 / END_SCALE), (0, 1, 0)),
            "rear": ((-1.0, 2.8, END_BOTTOM), (1, 0, 0), (0, 0, 1 / END_SCALE), (0, -1, 0)),
        }
        for name, (left, bottom, width, height) in ATLAS.items():
            rows, columns = self.pixels(name)
            h, w = rows.stop - rows.start, columns.stop - columns.start
            a = (np.arange(w) + 0.5) / w * width
            b = (np.arange(h) + 0.5) / h * height
            across, up = np.meshgrid(a, b)
            if name not in looks:
                self.regions[name] = (across, up, across, across * 0, up)
                continue
            origin, u, v, d = (np.array(q, dtype=float) for q in looks[name])
            ch, cw = h // 4, w // 4
            ca, cb = np.meshgrid(np.linspace(a[0], a[-1], cw),
                                 np.linspace(b[0], b[-1], ch))
            start = origin + ca.reshape(-1, 1) * u + cb.reshape(-1, 1) * v
            t = cast(design, start, d[None], 2.4, 0.03)
            axis = int(np.argmax(np.abs(d)))
            near = envelope(-t.reshape(ch, cw), a[1] * 4.0 - a[0] * 4.0)
            deep = start[:, axis].reshape(ch, cw) - d[axis] * near
            points = [origin[k] + across * u[k] + up * v[k] for k in range(3)]
            points[axis] = upsampled(deep, h, w)
            x, y, z = points
            reading = {"left": (y, z), "right": (-y, z), "top": (x, y),
                       "front": (x, z), "rear": (-x, z)}[name]
            self.regions[name] = (*reading, x, y, z)

    def pixels(self, name):
        left, bottom, width, height = (round(v / ATLAS_METRES * self.size)
                                       for v in ATLAS[name])
        return slice(bottom, bottom + height), slice(left, left + width)

    def painted(self, painter) -> np.ndarray:
        image = np.zeros((self.size, self.size, 3))
        for name, (a, b, x, y, z) in self.regions.items():
            view = View(name, np.zeros(a.shape + (3,)), a, b, x, y, z,
                        ATLAS_METRES / self.size, self.design)
            painter(view)
            image[self.pixels(name)] = view.colour
        return image


@dataclass
class Livery:
    number: int
    team: str
    base: str
    accent: str
    paint: Callable
    flakes: tuple
    rim: tuple = (0.03, 0.03, 0.033)
    rim_metallic: float = 0.9


WHITE = srgb("F2F2EE")
BLACK = srgb("0B0C0E")
SIDES = {"left": 1.0, "right": -1.0}


def number_panel(view: View, livery: Livery, background, ink, edge=None, door=0.30,
                 height=0.38, roof=WHITE):
    """The race number on both doors and the bonnet, and bare on the roof."""
    number = str(livery.number)
    width = height * (1.12 if len(number) > 2 else 0.98)
    stretch = 0.66 if len(number) > 2 else 0.74
    if view.name == "top":
        view.text(number, (0.0, 0.79), 0.19, roof, 1.35, stretch=stretch)
    if view.name in SIDES:
        centre = (door * SIDES[view.name], 0.545)
    elif view.name == "top":
        centre = (0.0, -1.83)
        height, width = height * 0.8, width * 0.8
    else:
        return
    if edge is not None:
        view.panel(centre, (width + 0.03, height + 0.03), 0.055, edge)
    view.panel(centre, (width, height), 0.045, background)
    view.text(number, centre, height * 0.74, ink, 1.35, stretch=stretch)


def weathered(view: View) -> None:
    """Road dirt on the lower body, thrown back from the wheels as streaks,
    and black tyre dust behind each arch."""
    if view.name not in ("left", "right", "front", "rear"):
        return
    y, z = view.y, view.z
    along = view.a if view.name in ("front", "rear") else y
    streaks = fractal(along * 5.0, z * 26.0, 11)
    grain = fractal(along * 60.0, z * 60.0, 23)
    low = 1.0 - smoothstep(0.08, 0.42, z + (streaks - 0.5) * 0.16)
    dust = np.zeros_like(y)
    for axle in (view.design.front_axle, view.design.rear_axle):
        behind = smoothstep(0.30, 0.45, y - axle) * (1 - smoothstep(0.45, 1.05, y - axle))
        ring = bump(0.42, 0.07, np.hypot(y - axle, z - 0.35))
        dust = np.maximum(dust, behind * (1.0 - smoothstep(0.12, 0.60, z)))
        dust = np.maximum(dust, ring * 0.7)
    view.paint(np.clip(low * 0.32 * (0.4 + grain), 0.0, 0.4), srgb("57504A"))
    view.paint(np.clip(dust * 0.55 * (0.25 + 1.1 * streaks) * (0.5 + grain), 0.0, 0.6),
               srgb("1B1A19"))


def paint_car(livery: Livery, atlas: Atlas) -> np.ndarray:
    def painter(view: View):
        if view.name in ("base", "accent"):
            view.colour[:] = srgb(getattr(livery, view.name))
            return
        view.colour[:] = srgb(livery.base)
        livery.paint(view, livery)
        weathered(view)

    return atlas.painted(painter)


def side_text(view, text, y, z, height, colour, **options):
    """The same words on both sides, the right way round on each."""
    if view.name in SIDES:
        view.text(text, (y * SIDES[view.name], z), height, colour, **options)


def nose_text(view, text, height, colour, at=0.548, **options):
    """Words across the bumper between the intake and the bonnet's edge."""
    if view.name == "front":
        view.text(text, (0.0, at), height, colour, **options)


def lower_black(view: View, height=0.20, colour=BLACK):
    """The carbon-dark band the sills and bumpers end in."""
    if view.name in ("left", "right", "front", "rear"):
        view.fill(view.z - height, colour)


def sponsor_blocks(view: View, dark, light):
    """The small partner names every car carries behind the front wheel."""
    for row, name in enumerate(("TORVANE", "NORVANE OIL", "HALDRIX")):
        side_text(view, name, -0.36, 0.695 - row * 0.052, 0.033, dark, weight=1.25)


def paint_meridian(view: View, livery: Livery) -> None:
    """Deep blue, a white blade rising from nose to tail, orange pinlines."""
    white, orange, navy = WHITE, srgb(livery.accent), srgb("050B26")
    along = np.minimum(view.y, 2.0)
    rise = view.z - 0.40 - 0.17 * along
    if view.name in ("plate", "banner"):
        rise = np.full_like(view.a, 9.0)
    curl = rise + 0.10 * np.sin(1.35 * along + 0.4)
    view.fill(curl + 0.34, navy)
    view.fill(np.abs(curl + 0.12) - 0.115, white)
    view.fill(np.abs(curl + 0.262) - 0.014, orange)
    view.fill(np.abs(curl - 0.035) - 0.007, orange)
    if view.name == "top":
        wedge = np.abs(view.x) - 0.10 - 0.13 * (view.y + 2.3)
        wedge = np.maximum(wedge, nose_line_a(view.x) + 0.075 - view.y)
        view.fill(np.maximum(wedge, view.y + 0.45), navy)
        view.fill(np.abs(np.maximum(wedge, view.y + 0.45)) - 0.012, orange)
        outside = np.abs(view.y - 1.12) - 0.92
        view.fill(np.maximum(np.abs(np.abs(view.x) - 0.20) - 0.055, outside), white)
        view.fill(np.maximum(np.abs(np.abs(view.x) - 0.275) - 0.007, outside), orange)
        view.text("NORVANE", (0.0, -0.79), 0.085, WHITE, 1.15, slant=0.15)
    lower_black(view, 0.17)
    number_panel(view, livery, WHITE, navy, orange)
    side_text(view, "NORVANE", 1.37, 0.804, 0.068, WHITE, weight=1.25, slant=0.18)
    side_text(view, "BRENWICK", 0.25, 0.262, 0.066, navy, weight=1.2, slant=0.18)
    side_text(view, "TORVANE", 1.905, 0.545, 0.026, navy, weight=1.1)
    sponsor_blocks(view, WHITE, WHITE)
    nose_text(view, "MERIDIAN", 0.046, WHITE, weight=1.2, stretch=1.25)
    if view.name == "rear":
        view.text("MERIDIAN RACING", (0.0, 0.672), 0.045, navy, 1.2)
    if view.name == "banner":
        view.colour[:] = navy
        view.text("MERIDIAN RACING", (0.4, 0.05), 0.058, WHITE, 1.2, stretch=0.75)
    if view.name == "plate":
        for centre in (0.2, 0.6):
            view.text("NORVANE", (centre, 0.17), 0.052, WHITE, 1.3, slant=0.18)
            view.text("RACING OIL", (centre, 0.095), 0.024, orange, 1.0)


def paint_vantor(view: View, livery: Livery) -> None:
    """White above, red swept up over the tail, black below, gold keylines."""
    red, gold = srgb(livery.accent), srgb("C08A2B")
    if view.name not in ("plate", "banner"):
        sweep = -(view.y - 0.62 + 1.05 * (view.z - 0.5) - 0.35 * np.abs(view.x))
        view.fill(sweep, red)
        view.fill(np.abs(sweep - 0.05) - 0.020, red)
        view.fill(np.abs(sweep - 0.105) - 0.010, gold)
        nose = view.y + 1.98 + 0.55 * (view.z - 0.5) - 0.25 * np.abs(view.x)
        view.fill(nose, red)
        view.fill(np.abs(nose - 0.045) - 0.013, gold)
        belly = view.z - 0.33 + 0.05 * view.y
        view.fill(np.where(np.abs(view.y) < 2.3, belly, 9.0), BLACK)
        view.fill(np.abs(belly - 0.022) - 0.006, gold)
    lower_black(view, 0.20)
    if view.name == "top":
        view.text("VANTOR", (0.0, -0.79), 0.095, red, 1.3, slant=0.2)
    number_panel(view, livery, BLACK, WHITE, gold, door=0.36)
    side_text(view, "VANTOR", 1.37, 0.804, 0.070, WHITE, weight=1.35, slant=0.2)
    side_text(view, "OSTREL", 0.32, 0.254, 0.062, gold, weight=1.2, slant=0.2)
    sponsor_blocks(view, BLACK, WHITE)
    nose_text(view, "VANTOR", 0.046, WHITE, weight=1.25, slant=0.2, stretch=1.25)
    if view.name == "rear":
        view.text("VANTOR WORKS", (0.0, 0.676), 0.046, WHITE, 1.25, slant=0.2)
    if view.name == "banner":
        view.colour[:] = red
        view.text("VANTOR WORKS", (0.4, 0.05), 0.060, WHITE, 1.3, stretch=0.75)
    if view.name == "plate":
        view.colour[:] = red
        for centre in (0.2, 0.6):
            view.text("VANTOR", (centre, 0.16), 0.058, WHITE, 1.35, slant=0.2)
            view.fill(np.abs(view.b - 0.09) - 0.004, gold)


def paint_halcyon(view: View, livery: Livery) -> None:
    """Signal yellow broken by black chevrons that quicken to the tail."""
    if view.name not in ("plate", "banner"):
        # Straight across above the shoulder, where the two projections meet.
        travel = view.y + 0.9 * np.abs(np.minimum(view.z, 0.745) - 0.56)
        for start, width in ((-1.02, 0.05), (-0.88, 0.035), (0.80, 0.022), (0.88, 0.040),
                             (0.98, 0.065), (1.10, 0.110)):
            view.fill(np.maximum(start - travel, travel - start - width), BLACK)
        view.fill(1.25 - travel, BLACK)
    lower_black(view, 0.24)
    if view.name == "top":
        view.fill(np.maximum(np.abs(view.x) - 0.36, np.abs(view.y - 0.42) - 0.6),
                  BLACK)
        view.text("OSTREL", (0.0, -0.76), 0.085, srgb(livery.base), 1.35)
    number_panel(view, livery, BLACK, srgb(livery.base), roof=srgb(livery.base))
    side_text(view, "HALCYON", 1.38, 0.804, 0.068, srgb(livery.base), weight=1.3)
    side_text(view, "KARDINE", 0.28, 0.300, 0.062, BLACK, weight=1.3)
    side_text(view, "TORVANE", 1.905, 0.545, 0.026, srgb(livery.base), weight=1.1)
    sponsor_blocks(view, BLACK, WHITE)
    nose_text(view, "HALCYON", 0.046, BLACK, weight=1.3, stretch=1.25)
    if view.name == "rear":
        view.text("HALCYON MOTORSPORT", (0.0, 0.676), 0.044, srgb(livery.base), 1.2)
    if view.name == "banner":
        view.colour[:] = BLACK
        view.text("HALCYON MOTORSPORT", (0.4, 0.05), 0.050, srgb(livery.base), 1.25,
                  stretch=0.75)
    if view.name == "plate":
        for centre in (0.2, 0.6):
            view.text("OSTREL", (centre, 0.16), 0.060, BLACK, 1.35)


def paint_kestrel(view: View, livery: Livery) -> None:
    """Heritage green, cream centre stripes, round number."""
    cream, copper = srgb("EDE3C8"), srgb(livery.accent)
    if view.name in ("top", "front", "rear"):
        x = np.abs(view.x)
        view.fill(np.abs(x - 0.17) - 0.115, cream)
        view.fill(np.abs(x - 0.315) - 0.009, copper)
    if view.name in SIDES:
        behind = np.maximum(-0.95 - view.y, view.y - 1.90 - 0.5 * (view.z - 0.35))
        view.fill(np.maximum(np.abs(view.z - 0.355 - 0.02 * view.y) - 0.034, behind), cream)
        view.fill(np.maximum(np.abs(view.z - 0.302 - 0.02 * view.y) - 0.007, behind), copper)
    lower_black(view, 0.18)
    if view.name in SIDES:
        a, b = view.a - 0.32 * SIDES[view.name], view.b - 0.575
        ring = np.hypot(a, b)
        view.fill(ring - 0.186, copper)
        view.fill(ring - 0.177, cream)
        view.text(str(livery.number), (0.32 * SIDES[view.name], 0.575), 0.185, BLACK,
                  1.3, stretch=0.72)
    if view.name == "top":
        ring = np.hypot(view.x, view.y + 1.66)
        view.fill(ring - 0.205, copper)
        view.fill(ring - 0.195, cream)
        view.text(str(livery.number), (0.0, -1.66), 0.20, BLACK, 1.3, stretch=0.72)
    side_text(view, "KESTREL", 1.38, 0.804, 0.068, cream, weight=1.05)
    side_text(view, "TORVANE", 1.905, 0.545, 0.026, cream, weight=1.1)
    sponsor_blocks(view, cream, WHITE)
    if view.name == "rear":
        view.panel((0.0, 0.676), (0.86, 0.068), 0.012, srgb(livery.base))
        view.text("KESTREL ENDURANCE", (0.0, 0.676), 0.040, cream, 1.1)
    if view.name == "banner":
        view.colour[:] = cream
        view.text("KESTREL ENDURANCE", (0.4, 0.05), 0.052, srgb(livery.base), 1.15,
                  stretch=0.75)
    if view.name == "plate":
        for centre in (0.2, 0.6):
            view.text("KESTREL", (centre, 0.17), 0.053, cream, 1.1)
            view.fill(np.abs(view.b - 0.10) - 0.005, copper)


LIVERIES = [
    Livery(27, "Meridian Racing", "0B2E9E", "FF5A14", paint_meridian,
           (0.35, (0.35, 0.55, 1.0), 0.22), (0.55, 0.56, 0.58)),
    Livery(8, "Vantor Works", "EDEDE8", "B80F1A", paint_vantor,
           (0.12, (1.0, 0.98, 0.94), 0.25), (0.50, 0.30, 0.07)),
    Livery(63, "Halcyon Motorsport", "F5B800", "101114", paint_halcyon,
           (0.18, (1.0, 0.80, 0.35), 0.25), (0.02, 0.02, 0.022)),
    Livery(114, "Kestrel Endurance", "0A3B24", "B4602C", paint_kestrel,
           (0.32, (0.45, 0.95, 0.60), 0.22), (0.62, 0.60, 0.55)),
]


# --- Textures ----------------------------------------------------------------------

BASISU_EXTENSION = "KHR_texture_basisu"
BASISU_ENVIRONMENT = "EACP_MODELS_BASISU"
BASISU_VERSION_ENVIRONMENT = "EACP_MODELS_BASISU_VERSION"
BASISU_ARGUMENTS = {
    "albedo": ["-etc1s", "-srgb", "-quality", "100", "-effort", "5"],
    "normal": ["-uastc", "-uastc_level", "3", "-linear", "-normal_map",
               "-separate_rg_to_color_alpha"],
    "data": ["-uastc", "-uastc_level", "2", "-linear", "-uastc_rdo_l", "1.0"],
}
KHR_DF_MODEL_UASTC = 166
UASTC_RRRG = 5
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


def texture(name: str, pixels: np.ndarray, kind: str) -> bpy.types.Image:
    """pixels with rows bottom first: albedo as linear colour, a normal as
    unit vectors, data as it is."""
    KTX2_SOURCES[name] = (np.ascontiguousarray(pixels[::-1]), kind)
    shown = {"albedo": srgb_from_linear, "normal": lambda v: v * 0.5 + 0.5,
             "data": lambda v: v}[kind](pixels)
    height, width = shown.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=False)
    rgba = np.concatenate([shown, np.ones((height, width, 1))], axis=2)
    image.pixels.foreach_set(rgba.astype(np.float32).ravel())
    path = TEXTURE_DIRECTORY / f"{name}.jpg"
    image.file_format = "JPEG"
    image.save(filepath=str(path), quality=95)
    bpy.data.images.remove(image)
    loaded = bpy.data.images.load(str(path))
    loaded.name = name
    loaded.colorspace_settings.name = "sRGB" if kind == "albedo" else "Non-Color"
    return loaded


def normals_from_height(height, metres_x: float, metres_y: float):
    """height in metres over a repeating tile."""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * height.shape[1] / 2 / metres_x
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * height.shape[0] / 2 / metres_y
    return unit(np.stack([-dx, -dy, np.ones_like(height)], axis=2))


def orm(occlusion, roughness, metallic):
    return np.stack(np.broadcast_arrays(occlusion, roughness, metallic),
                    axis=2).astype(float)


def bake_livery_wear(atlas: Atlas) -> bpy.types.Image:
    """The roughness a design's liveries share: glossy above, dull where dirty."""
    def painter(view: View):
        view.colour[:] = (1.0, 0.24, 0.0)
        if view.name in ("left", "right", "front", "rear"):
            streaks = fractal((view.y + view.x) * 5.0, view.z * 26.0, 11)
            low = 1.0 - smoothstep(0.08, 0.42, view.z + (streaks - 0.5) * 0.16)
            view.paint(low * 0.8, (1.0, 0.62, 0.0))
    return texture(f"Livery_ORM_{atlas.design.name}", atlas.painted(painter)[::4, ::4],
                   "data")


CARBON_TILE = 0.024


def bake_carbon(size: int = 256, tows: int = 8) -> dict:
    """A 2x2 twill: each tow crosses over two and under two."""
    a = (np.arange(size) + 0.5) / size * tows
    u, v = np.meshgrid(a, a)
    column, row = np.floor(u), np.floor(v)
    over = ((column + row) % 4) < 2
    across = np.where(over, u - column, v - row) - 0.5
    phase = np.where(over, (v - column - 0.0) % 4, (u - row - 2.0) % 4) / 2.0 % 1.0
    height = 0.00018 * (np.sqrt(np.maximum(1.0 - (across * 1.9) ** 2, 0.0)) * 0.7
                        + np.sin(phase * math.pi) * 0.5)
    fibres = value_noise(np.where(over, u, v) * 14, np.where(over, v, u) * 0.7, 3)
    shade = np.where(over, 0.030, 0.012) * (0.8 + 0.4 * fibres)
    albedo = np.repeat(shade[..., None], 3, axis=2) * np.array([0.95, 1.0, 1.08])
    return {
        "albedo": texture("Carbon_Albedo", albedo, "albedo"),
        "normal": texture("Carbon_Normal", normals_from_height(
            height, CARBON_TILE, CARBON_TILE), "normal"),
    }


def bake_grille(size: int = 256) -> dict:
    """A honeycomb of dark wire over blackness, two cells to the tile."""
    v, u = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size,
                       indexing="ij")
    x, y = u * 2.0, v * 2.0 * math.sqrt(3.0) / 2.0 * 1.1547

    def edge(cx, cy):
        dx = np.abs((x - cx + 0.5) % 1.0 - 0.5)
        dy = np.abs((y - cy + 1.0) % 2.0 - 1.0) * 0.8660254
        return 0.5 - np.maximum(dx, dx * 0.5 + dy * 0.8660254)

    inner = np.maximum(edge(0.25, 0.0), edge(0.75, 1.0))
    wire = 1.0 - smoothstep(0.06, 0.09, inner)
    height = np.sqrt(np.clip(1.0 - (inner / 0.09) ** 2, 0.0, 1.0)) * 0.002
    shade = 0.002 + wire * 0.045
    return {
        "albedo": texture("Grille_Albedo", np.repeat(shade[..., None], 3, 2), "albedo"),
        "normal": texture("Grille_Normal", normals_from_height(height, 0.03, 0.03),
                          "normal"),
        "orm": texture("Grille_ORM", orm(0.25 + 0.75 * wire, 0.9 - 0.5 * wire, wire),
                       "data"),
    }


TYRE_PROFILE = [(0.231, 0.132), (0.243, 0.146), (0.262, 0.153), (0.285, 0.156),
                (0.308, 0.153), (0.325, 0.146), (0.336, 0.135), (0.3425, 0.119),
                (0.3448, 0.098), (0.345, 0.060), (0.345, 0.0)]
TYRE_PROFILE += [(r, -x) for r, x in TYRE_PROFILE[-2::-1]]


def tyre_lengths():
    points = np.array(TYRE_PROFILE)
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(points, axis=0),
                                                           axis=1))])


def bake_tyre(width: int = 2048, height: int = 512) -> dict:
    """Half a turn of a slick, bead to bead: its sidewalls lettered by a
    fictional maker, its tread scrubbed and picked up."""
    lengths = tyre_lengths()
    along = (np.arange(height) + 0.5) / height * lengths[-1]
    radius = np.interp(along, lengths, [p[0] for p in TYRE_PROFILE])[:, None]
    lateral = np.interp(along, lengths, [p[1] for p in TYRE_PROFILE])[:, None]
    turn = ((np.arange(width) + 0.5) / width * math.pi)[None]
    radius, lateral = (np.broadcast_to(v, (height, width)) for v in (radius, lateral))
    turn = np.broadcast_to(turn, (height, width))
    u, v = turn / math.pi, lateral

    grain = value_noise(u * 900 % 900, v * 700, 5)
    scrub = value_noise(u * 6, v * 90, 7) * 0.5 + value_noise(u * 40, v * 30, 8) * 0.5
    tread = smoothstep(0.139, 0.125, np.abs(lateral))
    shade = 0.015 + tread * (0.010 + 0.018 * scrub) + 0.005 * grain
    colour = np.repeat(shade[..., None], 3, 2) * np.array([1.04, 1.0, 0.97])
    ridges = np.zeros_like(shade)
    for r in (0.250, 0.256, 0.318, 0.324):
        ridges += bump(r, 0.0012, radius) * 0.0008 * (1 - tread)

    wall = np.abs(lateral) > 0.12
    view = View("tyre", colour, (turn - math.pi * 0.5) * 0.287, radius, u, u, v, 0.0011)
    ink = srgb("E9B10C")
    for text, centre, size, tint in (
            ("TORVANE", (-0.20, 0.287), 0.036, ink),
            ("SLICK GT", (0.16, 0.291), 0.018, WHITE * 0.8),
            ("30/68-18", (0.16, 0.271), 0.012, WHITE * 0.6)):
        before = view.colour.copy()
        view.text(text, centre, size, tint, 1.45)
        painted = np.abs(view.colour - before).max(axis=2) > 0.02
        ridges += painted * 0.0004
    view.colour[~wall & (np.abs(lateral) < 0.1)] = colour[~wall & (np.abs(lateral) < 0.1)]
    bumps = ridges + tread * (scrub * 0.0005 + grain * 0.00025)
    roughness = 0.62 + 0.18 * tread - 0.1 * tread * scrub
    return {
        "albedo": texture("Tyre_Albedo", np.clip(view.colour, 0, 1), "albedo"),
        "normal": texture("Tyre_Normal", normals_from_height(
            bumps, math.pi * 0.33, lengths[-1])[:, ::2], "normal"),
        "orm": texture("Tyre_ORM", orm(1.0, roughness, 0.0)[::2, ::4], "data"),
    }


# --- Materials ----------------------------------------------------------------------


def gltf_output_group() -> bpy.types.NodeTree:
    """The node group the glTF exporter reads its extra settings from."""
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    group = bpy.data.node_groups.new(name, "ShaderNodeTree")
    for socket in ("Occlusion", "Thickness"):
        group.interface.new_socket(socket, socket_type="NodeSocketFloat")
    group.nodes.new("NodeGroupOutput")
    group.nodes.new("NodeGroupInput")
    return group


def make_material(name: str, colour=(0.8, 0.8, 0.8), roughness: float = 0.5,
                  metallic: float = 0.0, textures=None, inputs=None, volume=None,
                  double_sided=False, extras=None) -> bpy.types.Material:
    """volume: (thickness, attenuation colour, attenuation distance)."""
    material = bpy.data.materials.new(name)
    material.name = name
    material.use_backface_culling = not double_sided
    if material.node_tree is None:
        material.use_nodes = True
    tree = material.node_tree
    shader = tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*colour, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic
    for key, value in (inputs or {}).items():
        socket = shader.inputs[key]
        if isinstance(value, tuple) and len(socket.default_value) == 4:
            value = (*value, 1.0)
        socket.default_value = value

    def image_node(image):
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        return node

    group = None
    textures = textures or {}
    if "orm" in textures or volume is not None:
        group = tree.nodes.new("ShaderNodeGroup")
        group.node_tree = gltf_output_group()
    if "albedo" in textures:
        tree.links.new(image_node(textures["albedo"]).outputs["Color"],
                       shader.inputs["Base Color"])
    if "orm" in textures:
        split = tree.nodes.new("ShaderNodeSeparateColor")
        tree.links.new(image_node(textures["orm"]).outputs["Color"],
                       split.inputs["Color"])
        tree.links.new(split.outputs["Red"], group.inputs["Occlusion"])
        tree.links.new(split.outputs["Green"], shader.inputs["Roughness"])
        tree.links.new(split.outputs["Blue"], shader.inputs["Metallic"])
    if "normal" in textures:
        bend = tree.nodes.new("ShaderNodeNormalMap")
        tree.links.new(image_node(textures["normal"]).outputs["Color"],
                       bend.inputs["Color"])
        tree.links.new(bend.outputs["Normal"], shader.inputs["Normal"])
    if volume is not None:
        thickness, attenuation_colour, distance = volume
        absorption = tree.nodes.new("ShaderNodeVolumeAbsorption")
        absorption.inputs["Color"].default_value = (*attenuation_colour, 1.0)
        absorption.inputs["Density"].default_value = 1.0 / distance
        tree.links.new(absorption.outputs[0],
                       tree.nodes.get("Material Output").inputs["Volume"])
        group.inputs["Thickness"].default_value = thickness
    for key, value in (extras or {}).items():
        material[key] = value
    return material


CLEARCOAT = {"Coat Weight": 1.0, "Coat Roughness": 0.035, "Coat IOR": 1.5}


def make_shared_materials() -> dict:
    """The materials every car uses, by the names assemblies give them."""
    carbon = bake_carbon()
    plain = {
        "CarbonFibre": dict(roughness=0.38, textures=carbon,
                            inputs={**CLEARCOAT, "Coat Roughness": 0.06}),
        "BlackPlastic": dict(colour=(0.012, 0.012, 0.013), roughness=0.48),
        "DarkCavity": dict(colour=(0.006, 0.006, 0.0065), roughness=0.85),
        "ArchLiner": dict(colour=(0.013, 0.0125, 0.012), roughness=0.9),
        "InteriorDark": dict(colour=(0.095, 0.097, 0.102), roughness=0.75),
        "CabinShell": dict(colour=(0.34, 0.35, 0.36), roughness=0.55),
        "Rubber": dict(colour=(0.012, 0.012, 0.012), roughness=0.7),
        "GlassFrit": dict(colour=(0.004, 0.004, 0.0045), roughness=0.12),
        "Glass": dict(colour=(0.95, 0.97, 0.965), roughness=0.0,
                      inputs={"Transmission Weight": 1.0, "IOR": 1.5},
                      volume=(0.004, (0.80, 0.87, 0.85), 0.016)),
        "LampLens": dict(colour=(1.0, 1.0, 1.0), roughness=0.02,
                         inputs={"Transmission Weight": 1.0, "IOR": 1.5},
                         volume=(0.003, (0.95, 0.97, 1.0), 0.1)),
        "TailLens": dict(colour=(0.55, 0.05, 0.04), roughness=0.04,
                         inputs={"Transmission Weight": 1.0, "IOR": 1.5},
                         volume=(0.003, (0.9, 0.2, 0.2), 0.02)),
        "Chrome": dict(colour=(0.90, 0.91, 0.92), roughness=0.06, metallic=1.0),
        "Steel": dict(colour=(0.52, 0.52, 0.53), roughness=0.32, metallic=1.0),
        "HotMetal": dict(colour=(0.38, 0.30, 0.25), roughness=0.36, metallic=1.0),
        "Aluminium": dict(colour=(0.72, 0.73, 0.74), roughness=0.28, metallic=1.0),
        "CageWhite": dict(colour=(0.80, 0.81, 0.82), roughness=0.35),
        "Mirror": dict(colour=(0.93, 0.93, 0.94), roughness=0.02, metallic=1.0),
        "TowRed": dict(colour=(0.70, 0.02, 0.015), roughness=0.5),
        "Caliper": dict(colour=(0.62, 0.018, 0.012), roughness=0.3,
                        inputs=CLEARCOAT),
        "WheelNut": dict(colour=(0.75, 0.05, 0.03), roughness=0.25, metallic=1.0),
        "Suit": dict(colour=(0.42, 0.43, 0.45), roughness=0.85),
        "Belt": dict(colour=(0.55, 0.02, 0.02), roughness=0.7),
        "Helmet": dict(colour=(0.85, 0.85, 0.83), roughness=0.2, inputs=CLEARCOAT),
        "Visor": dict(colour=(0.02, 0.022, 0.03), roughness=0.05, metallic=0.4,
                      inputs=CLEARCOAT),
        "DashScreen": dict(colour=(0.0, 0.0, 0.0), roughness=0.1,
                           inputs={"Emission Color": (0.35, 0.75, 1.0),
                                   "Emission Strength": 1.6}),
    }
    materials = {name: make_material(name, **settings)
                 for name, settings in plain.items()}
    materials["Grille"] = make_material("Grille", textures=bake_grille())
    materials["Tyre"] = make_material("Tyre", textures=bake_tyre())
    return materials


# Names an assembly uses for what each car has its own material of.
PER_CAR = ("Paint", "Rim", "BrakeLamp", "HeadLamp", "BrakeDisc")


# Flakes to the atlas's width, 0.3 mm each. Much larger ones stand out one by
# one as white specks from a metre away.
FLAKE_DENSITY = 16000.0


def make_car_materials(suffix: str, livery: Livery, albedo, wear) -> dict:
    coverage, flake_colour, flake_roughness = livery.flakes
    return {
        "Paint": make_material(
            f"Paint_{suffix}", textures={"albedo": albedo, "orm": wear},
            inputs=CLEARCOAT,
            extras={"flakeCoverage": coverage, "flakeColour": list(flake_colour),
                    "flakeRoughness": flake_roughness, "flakeDensity": FLAKE_DENSITY}),
        "Rim": make_material(f"Rim_{suffix}", livery.rim, 0.30, livery.rim_metallic),
        "BrakeLamp": make_material(
            f"BrakeLamp_{suffix}", (0.30, 0.008, 0.006), 0.3,
            inputs={"Emission Color": (1.0, 0.03, 0.015), "Emission Strength": 1.5}),
        "HeadLamp": make_material(
            f"HeadLamp_{suffix}", (0.9, 0.9, 0.9), 0.2,
            inputs={"Emission Color": (1.0, 0.96, 0.88), "Emission Strength": 12.0}),
        "BrakeDisc": make_material(
            f"BrakeDisc_{suffix}", (0.20, 0.185, 0.175), 0.42, 0.85,
            inputs={"Emission Color": (1.0, 0.20, 0.03), "Emission Strength": 0.001}),
    }


# --- Parts every design shares --------------------------------------------------------


def tyre_uvs(points, normals, flat):
    lengths = tyre_lengths()
    radii = np.array([p[0] for p in TYRE_PROFILE])
    lateral = np.array([p[1] for p in TYRE_PROFILE])
    turn = np.arctan2(points[:, 1], points[:, 2]) / math.pi
    base = np.repeat(turn.reshape(-1, 3)[:, 0], 3)
    turn = base + (turn - base + 1.0) % 2.0 - 1.0
    r = np.hypot(points[:, 1], points[:, 2])
    nearest = np.argmin((r[:, None] - radii) ** 2 + (points[:, :1] - lateral) ** 2,
                        axis=1)
    return np.column_stack([turn, lengths[nearest] / lengths[-1]])


def spoke_ring(centre, along, across, width, depth):
    """A chamfered rectangle: along (radial) x width by depth of the axle."""
    axle = np.array([1.0, 0.0, 0.0])
    w, d, c = width * 0.5, depth * 0.5, min(width, depth) * 0.22
    corners = [(w, -d), (w, d - c), (w - c, d), (c - w, d), (-w, d - c), (-w, -d)]
    return [centre + across * s + axle * t for s, t in corners]


def build_wheel(design: Design) -> Assembly:
    """What spins: a slick on a centre-lock rim with ten split spokes, and
    the ventilated disc behind them. Its outer face is +X."""
    wheel = Assembly()
    wheel.add(lathe(TYRE_PROFILE, 72, caps=False), "Tyre", 70, uv=tyre_uvs)
    barrel = [(0.2365, 0.136), (0.2385, 0.131), (0.234, 0.124), (0.222, 0.118),
              (0.214, 0.100), (0.210, 0.02), (0.216, -0.10), (0.234, -0.136),
              (0.228, -0.140), (0.209, -0.104), (0.203, 0.02), (0.205, 0.095),
              (0.216, 0.128), (0.231, 0.138)]
    wheel.add(lathe(barrel, 60, closed=True), "Rim", 40)

    for k in range(10):
        angle = k * TAU / 10
        def at(r, a, x):
            return np.array([x, r * math.sin(a), r * math.cos(a)])
        for sign in (-1.0, 1.0):
            rings = []
            for r, x, spread, width, depth in (
                    (0.046, 0.066, 0.05, 0.021, 0.034), (0.085, 0.070, 0.045, 0.017, 0.030),
                    (0.130, 0.082, 0.055, 0.0145, 0.026), (0.175, 0.097, 0.085, 0.013, 0.022),
                    (0.209, 0.107, 0.105, 0.015, 0.020), (0.224, 0.112, 0.108, 0.022, 0.016)):
                a = angle + sign * spread
                across = np.array([0.0, math.cos(a), -math.sin(a)])
                rings.append(spoke_ring(at(r, a, x), None, across, width, depth))
            wheel.add(loft(rings), "Rim", 35)

    wheel.add(lathe([(0.070, 0.030), (0.072, 0.074), (0.064, 0.084), (0.045, 0.088),
                     (0.045, 0.060)], 40), "Rim", 35)
    wheel.add(lathe([(0.041, 0.060), (0.041, 0.098), (0.037, 0.104), (0.026, 0.106),
                     (0.023, 0.090)], 12), "WheelNut", 25)
    wheel.add(lathe([(0.021, 0.080), (0.021, 0.112), (0.018, 0.116)], 20), "Steel", 30)

    for low, high in ((-0.016, -0.007), (0.007, 0.016)):
        wheel.add(lathe([(0.186, low), (0.186, high), (0.108, high), (0.108, low)], 64,
                        closed=True), "BrakeDisc", 30)
    for k in range(32):
        a = k * TAU / 32
        vane = box((-0.0075, -0.002, 0.112), (0.0075, 0.002, 0.182))
        wheel.add(vane.turned(rotation(0, a)), "BrakeDisc", 30)
    for k in range(10):
        a = k * TAU / 10
        path = [(0.0163, r * math.sin(a + (r - 0.11) * 4.5),
                 r * math.cos(a + (r - 0.11) * 4.5)) for r in np.linspace(0.116, 0.178, 5)]
        wheel.add(tube(path, 0.0011, 4), "DarkCavity", 60)
    wheel.add(lathe([(0.112, -0.006), (0.112, 0.006), (0.090, 0.012), (0.084, 0.034),
                     (0.060, 0.036), (0.060, -0.006)], 36, closed=True), "BlackPlastic", 35)
    return wheel


def build_hub(front: bool) -> Assembly:
    """What steers but does not spin: the caliper and the upright."""
    hub = Assembly()
    centre = math.radians(100.0 if front else -100.0)
    half = math.radians(37.0 if front else 30.0)
    rings = []
    for t, grow in ((-1.0, 0.80), (-0.93, 1.0), (-0.6, 1.0), (-0.3, 1.0), (0.0, 1.0),
                    (0.3, 1.0), (0.6, 1.0), (0.93, 1.0), (1.0, 0.80)):
        a = centre + half * t
        section = [(0.112, -0.040), (0.112, 0.036), (0.122, 0.050), (0.150, 0.057),
                   (0.180, 0.052), (0.1955, 0.036), (0.1965, -0.036), (0.180, -0.050),
                   (0.122, -0.050)]
        rings.append([(x * grow, (0.155 + (r - 0.155) * grow) * math.sin(a),
                       (0.155 + (r - 0.155) * grow) * math.cos(a)) for r, x in section])
    hub.add(loft(rings), "Caliper", 32)
    for t in (-0.62, 0.0, 0.62):
        a = centre + half * t
        piston = lathe([(0.021, 0.0), (0.021, 0.006), (0.017, 0.009), (0.010, 0.0085)], 20)
        hub.add(piston.moved((0.0555, 0.150 * math.sin(a), 0.150 * math.cos(a))),
                "Caliper", 30)
    for t in (-0.93, 0.93):
        a = centre + half * t * 0.9
        bolt = lathe([(0.008, 0.0), (0.008, 0.010), (0.005, 0.011)], 6)
        hub.add(bolt.moved((0.050, 0.180 * math.sin(a), 0.180 * math.cos(a))), "Steel", 20)
    hub.add(lathe([(0.085, -0.10), (0.085, -0.022), (0.055, -0.018)], 20), "ArchLiner", 40)
    hub.add(tube([(-0.05, 0, -0.06), (-0.24, 0.0, -0.09)], 0.016, 8), "Steel", 40)
    hub.add(tube([(-0.05, 0, 0.09), (-0.24, 0.0, 0.12)], 0.013, 8), "Steel", 40)
    return hub


def add_window(car: Assembly, solid: Solid, view, outline, mirror, frit=0.022):
    """Glass set in an opening: the cut, a rubber seal, the black band round
    the pane's edge and the pane."""
    solid.cut(surface_solid(view, outline, 0.02, 0.09), "BlackPlastic", "window", mirror)
    pane = inset(outline, 0.0025)
    car.add(surface_patch(view, pane, -0.0025, 0.05), "Glass", mirror=mirror)
    car.add(surface_band(view, pane, frit, -0.0045), "GlassFrit", mirror=mirror)


GAP = [(-0.0021, 0.006), (0.0021, 0.006), (0.0021, -0.013), (-0.0021, -0.013)]


def cut_gap(solid: Solid, view, path, closed=False, mirror=False, label="gap",
            spacing=0.032):
    solid.cut(surface_sweep(view, path, GAP, spacing, closed), "DarkCavity", label, mirror)


def add_vent(car: Assembly, solid: Solid, view, outline, slats: int, mirror,
             depth=0.055, tilt=0.030, along=0):
    """An opening crossed by carbon slats. along: the outline axis the slats
    follow."""
    solid.cut(surface_solid(view, outline, 0.02, depth), "DarkCavity", "vent", mirror)
    low, high = outline.min(axis=0), outline.max(axis=0)
    other = 1 - along
    for k in range(slats):
        at = low[other] + (high[other] - low[other]) * (k + 0.6) / (slats + 0.2)
        inside = crossings(outline, at, along)
        if inside is None:
            continue
        ends = [[0.0, 0.0], [0.0, 0.0]]
        for end, value in zip(ends, inside):
            end[along], end[other] = value, at
        section = [(-0.012, -tilt), (0.014, -0.003), (0.014, -0.0055),
                   (-0.010, -tilt - 0.002)]
        car.add(surface_sweep(view, ends, section, 0.05), "CarbonFibre",
                mirror=mirror, tile=CARBON_TILE)


def crossings(outline, at: float, along: int):
    """Where a line at a value of the other axis enters and leaves."""
    other = 1 - along
    hits = []
    for p, q in zip(outline, np.roll(outline, -1, axis=0)):
        if (p[other] - at) * (q[other] - at) < 0.0:
            t = (at - p[other]) / (q[other] - p[other])
            hits.append(p[along] + (q[along] - p[along]) * t)
    return (min(hits), max(hits)) if len(hits) >= 2 else None


def add_square_unit(car: Assembly, at, ahead, radius: float):
    """A square projector: a dark bezel round a bright, bevelled well."""
    def square(profile):
        turned = lathe(profile, 4).turned(rotation(0, math.radians(45.0)))
        return along_axis(turned, at, ahead)

    r = radius * math.sqrt(2.0)
    car.add(square([(r * 1.16, -0.045), (r * 1.16, 0.010), (r * 1.10, 0.013),
                    (r * 0.98, 0.012), (r * 0.98, 0.0)]), "Aluminium", 20, mirror=True)
    car.add(square([(r * 0.98, 0.006), (r * 0.62, -0.012), (r * 0.60, -0.030)]), "Chrome", 20,
            mirror=True)
    car.add(square([(r * 0.60, -0.030), (r * 0.60, -0.011), (r * 0.50, -0.006)]), "HeadLamp", 20,
            mirror=True)


def add_head_lamp(car: Assembly, solid: Solid, view, outline, units, blade, strokes=(),
                  square=False):
    """units: lamp centres in the view's coordinates; blade: the running
    light's path; strokes: further, unshelved paths of it; square: small
    square projectors instead of round ones."""
    solid.cut(surface_solid(view, outline, 0.03, 0.085, 0.03), "BlackPlastic", "lamp",
              True)
    car.add(surface_patch(view, inset(outline, 0.0004), -0.001, 0.03), "LampLens",
            mirror=True)
    car.add(surface_band(view, inset(outline, -0.001), 0.009, -0.003, 0.03), "GlassFrit",
            mirror=True)
    seal = [(-0.0022, 0.0004), (0.0, 0.0014), (0.0022, 0.0004), (0.0022, -0.008),
            (-0.0022, -0.008)]
    car.add(surface_sweep(view, outline, seal, 0.03, closed=True), "BlackPlastic", 60,
            mirror=True)
    ahead = unit((0.10, -1.0, 0.02))
    for centre, radius in units:
        surface = view(np.array([centre]))[0]
        at = surface - view.design.normal(surface[None])[0] * (0.036 if square else 0.050)
        if square:
            add_square_unit(car, at, ahead, radius)
            continue
        bowl = [(radius * 0.30, -0.030), (radius * 0.62, -0.020), (radius * 0.88, -0.002),
                (radius, 0.018), (radius * 1.10, 0.018), (radius * 1.10, -0.030)]
        car.add(along_axis(lathe(bowl, 28, closed=True), at, ahead), "Chrome", 40,
                mirror=True)
        emitter = [(radius * 0.66, -0.016), (radius * 0.60, -0.010), (0.002, -0.006)]
        car.add(along_axis(lathe(emitter, 20), at, ahead), "HeadLamp", 50, mirror=True)
        lens = [(radius * 0.70, -0.008), (radius * 0.68, 0.002), (radius * 0.52, 0.014),
                (radius * 0.28, 0.021), (0.002, 0.023)]
        car.add(along_axis(lathe(lens, 24), at, ahead), "LampLens", 60, mirror=True)
        trim = [(radius * 1.10, 0.012), (radius * 1.22, 0.016), (radius * 1.22, -0.03),
                (radius * 1.10, -0.03)]
        car.add(along_axis(lathe(trim, 28, closed=True), at, ahead), "Aluminium", 30,
                mirror=True)
    light = [(-0.0045, -0.007), (0.0045, -0.007), (0.0045, -0.016), (-0.0045, -0.016)]
    for path in (blade, *strokes):
        car.add(surface_sweep(view, path, light, 0.02), "HeadLamp", 30, mirror=True)
    shelf = [(-0.010, -0.0135), (0.010, -0.0135), (0.010, -0.040), (-0.010, -0.040)]
    car.add(surface_sweep(view, blade, shelf, 0.02), "Aluminium", 30, mirror=True)


def add_tail_lamp(car: Assembly, solid: Solid, view, outline):
    """A deep-set lamp: a glowing loop round rows of emitters, smoked lens."""
    solid.cut(surface_solid(view, outline, 0.03, 0.045, 0.03), "BlackPlastic", "tail lamp",
              True)
    car.add(surface_patch(view, inset(outline, 0.0004), -0.001, 0.03), "TailLens",
            mirror=True)
    bar = [(-0.0045, -0.012), (0.0045, -0.012), (0.0045, -0.022), (-0.0045, -0.022)]
    car.add(surface_sweep(view, inset(outline, 0.013), bar, 0.012, closed=True),
            "BrakeLamp", 30, mirror=True)
    core = inset(outline, 0.027)
    low, high = core.min(axis=0), core.max(axis=0)
    columns = int((high[0] - low[0]) / 0.020)
    for k in range(columns):
        x = low[0] + (high[0] - low[0]) * (k + 0.5) / columns
        ends = crossings(core, x, 1)
        if ends is None or ends[1] - ends[0] < 0.006:
            continue
        cell = [(-0.0065, -0.020), (0.0065, -0.020), (0.0065, -0.026), (-0.0065, -0.026)]
        car.add(surface_sweep(view, [(x, ends[0]), (x, ends[1])], cell, 0.02),
                "BrakeLamp", 30, mirror=True)


def helmet_patch(turn, height, power: float, columns: int, rows: int):
    """Unit directions and faces of a band round the front (-Y) of a sphere,
    between two heights, its ends rounded as a superellipse."""
    directions = []
    middle, half = (height[0] + height[1]) * 0.5, (height[1] - height[0]) * 0.5
    for u in np.sin(np.linspace(-1.0, 1.0, columns + 1) * math.pi * 0.5):
        angle = turn[0] + (turn[1] - turn[0]) * (u + 1.0) * 0.5
        reach = half * max(1.0 - abs(u) ** power, 1e-4) ** (1.0 / power)
        for v in np.linspace(-1.0, 1.0, rows + 1):
            z = middle + v * reach
            flat = math.sqrt(1.0 - z * z)
            directions.append((flat * math.sin(angle), -flat * math.cos(angle), z))
    directions = np.array(directions)
    faces = grid_faces(columns + 1, rows + 1)
    return directions, facing(directions, faces, directions)


def add_driver(car: Assembly, x: float, hip, eye: float):
    """A helmeted driver in a carbon seat, hands on the wheel."""
    y, z = hip
    shell = []
    for t, (dy, dz, width, deep) in enumerate((
            (-0.36, 0.07, 0.20, 0.05), (-0.15, 0.00, 0.23, 0.07), (0.05, 0.02, 0.24, 0.08),
            (0.16, 0.18, 0.24, 0.07), (0.23, 0.40, 0.25, 0.06), (0.28, 0.56, 0.22, 0.05),
            (0.31, 0.68, 0.17, 0.05), (0.33, 0.82, 0.13, 0.04))):
        lean = 0.0 if t < 2 else min((t - 1) * 0.35, 1.25)
        shell.append([(x + width * a, y + dy + math.sin(lean) * -b * deep,
                       z + dz + math.cos(lean) * b * deep)
                      for a, b in ((-1.0, 1.6), (-0.94, -0.6), (-0.6, -1.0), (0.6, -1.0),
                                   (0.94, -0.6), (1.0, 1.6), (0.86, 1.6), (0.75, 0.1),
                                   (-0.75, 0.1), (-0.86, 1.6))])
    car.add(loft(shell), "CarbonFibre", 40, tile=CARBON_TILE)
    for side in (-1.0, 1.0):
        car.add(ellipsoid((x + side * 0.20, y + 0.24, eye - 0.01), (0.022, 0.10, 0.11), 12, 8),
                "CarbonFibre", 60, tile=CARBON_TILE)

    torso = [((y + 0.02, z + 0.10), 0.17, 0.12), ((y + 0.05, z + 0.25), 0.165, 0.11),
             ((y + 0.10, z + 0.40), 0.185, 0.115), ((y + 0.14, z + 0.52), 0.19, 0.10),
             ((y + 0.16, z + 0.585), 0.11, 0.075), ((y + 0.16, z + 0.62), 0.06, 0.06)]
    car.add(loft([[(x + w * math.cos(a), cy + d * math.sin(a), cz)
                   for a in np.arange(18) * TAU / 18] for (cy, cz), w, d in torso]),
            "Suit", 60)
    wheel_y, wheel_z = y - 0.42, z + 0.42
    for side in (-1.0, 1.0):
        arm = smooth_path([(x + side * 0.18, y + 0.13, z + 0.51),
                           (x + side * 0.25, y - 0.10, z + 0.33),
                           (x + side * 0.145, wheel_y + 0.05, wheel_z + 0.01)], 0.05, 0.10)
        car.add(tube(arm, np.linspace(0.056, 0.036, len(arm)), 10), "Suit", 60)
        car.add(ellipsoid((x + side * 0.143, wheel_y + 0.012, wheel_z + 0.01),
                          (0.034, 0.045, 0.05), 12, 8), "BlackPlastic", 60)
        leg = smooth_path([(x + side * 0.09, y - 0.02, z + 0.09),
                           (x + side * 0.13, y - 0.42, z + 0.22),
                           (x + side * 0.10, y - 0.85, z + 0.02)], 0.08, 0.15)
        car.add(tube(leg, np.linspace(0.085, 0.05, len(leg)), 10), "Suit", 60)
        belt = [(x + side * 0.075, y + 0.19, z + 0.60), (x + side * 0.08, y + 0.085, z + 0.585),
                (x + side * 0.075, y + 0.005, z + 0.50), (x + side * 0.06, y - 0.025, z + 0.38),
                (x + side * 0.02, y - 0.075, z + 0.22)]
        flat = np.array(resampled(belt, 0.03))
        strap = [[p + np.array(o) for o in ((-0.022, 0, 0), (0.022, 0, 0), (0.022, 0.004, 0.004),
                                            (-0.022, 0.004, 0.004))] for p in flat]
        car.add(loft(strap), "Belt", 50)
        hans = smooth_path([(x + side * 0.06, y + 0.05, z + 0.60),
                            (x + side * 0.09, y + 0.20, z + 0.63), (x, y + 0.26, z + 0.68)],
                           0.03, 0.05)
        car.add(tube(hans, 0.017, 8), "BlackPlastic", 60)

    head = (x, y + 0.12, eye)
    radii = np.array([0.118, 0.143, 0.137])
    car.add(ellipsoid(head, radii, 32, 20), "Helmet", 70)
    for patch, material, lift in (
            (helmet_patch((-1.52, 1.52), (-0.30, 0.36), 5.0, 36, 6), "BlackPlastic", 0.0012),
            (helmet_patch((-1.46, 1.46), (-0.26, 0.32), 5.0, 36, 6), "Visor", 0.0034),
            (helmet_patch((-0.42, 0.42), (-0.66, -0.47), 4.0, 12, 2), "BlackPlastic", 0.002)):
        directions, faces = patch
        normals = unit(directions / radii)
        car.add(Geo(directions * radii + normals * lift + head, faces, normals), material)
    crown = np.array([[(x, -math.cos(a) * math.sqrt(1 - x * x), math.sin(a) * math.sqrt(1 - x * x))
                       for x in (-0.20, -0.07, 0.07, 0.20)]
                      for a in np.linspace(0.40, 2.75, 16)]).reshape(-1, 3)
    normals = unit(crown / radii)
    car.add(Geo(crown * radii + normals * 0.0012 + head,
                facing(crown, grid_faces(16, 4), normals), normals), "Paint",
            uv=swatch_uvs("accent"))

    turn = rotation(0, math.radians(22.0))
    rim = rounded([(-0.15, -0.085), (0.15, -0.085), (0.15, 0.09), (-0.15, 0.09)], 0.06, 4)
    path = np.column_stack([rim[:, 0], np.zeros(len(rim)), rim[:, 1]])
    at = (x, wheel_y, wheel_z)
    car.add(tube(resampled(path, 0.03, True), 0.0145, 8, True).turned(turn).moved(at),
            "BlackPlastic", 70)
    car.add(box((-0.10, -0.018, -0.055), (0.10, 0.012, 0.06), 0.012).turned(turn).moved(at),
            "CarbonFibre", 40, tile=CARBON_TILE)
    car.add(box((-0.055, 0.0125, 0.0), (0.055, 0.0135, 0.045)).turned(turn).moved(at),
            "DashScreen", 30)
    for k, spot in enumerate(((-0.08, 0.03), (0.08, 0.03), (-0.08, -0.02), (0.08, -0.02),
                              (-0.04, -0.03), (0.0, -0.03), (0.04, -0.03))):
        knob = lathe([(0.008, 0.0), (0.008, 0.008), (0.006, 0.010)], 10)
        knob = along_axis(knob, (spot[0], 0.012, spot[1]), (0, 1, 0))
        car.add(knob.turned(turn).moved(at), ("Belt", "Aluminium")[k % 2], 30)
    car.add(tube([(x, wheel_y - 0.02, wheel_z), (x, wheel_y - 0.35, wheel_z - 0.14)], 0.022,
                 10), "BlackPlastic")


def add_roll_cage(car: Assembly, design: Design, hoop: float, rows: dict):
    """Tubes just inside the roof and pillars. rows: named paths as points
    (y, z) seen from the side, projected and drawn inwards."""
    side = side_view(design)

    def inner(y, z, clearance=0.075):
        p = side(np.array([(y, z)]))
        return (p - design.normal(p) * clearance)[0]

    top = top_view(design)
    roof = top(np.array([(x, hoop) for x in np.linspace(-0.44, 0.44, 7)]))
    roof = roof - design.normal(roof) * 0.065
    leg = [inner(hoop, z) for z in (0.95, 1.08)]
    base = np.array([leg[0][0], hoop, 0.16])
    path = [base, *leg, *roof[::-1]]
    mirrored = [p * np.array([-1, 1, 1]) for p in (leg[1], leg[0], base)]
    car.add(tube(smooth_path(path + mirrored, 0.06, 0.07), 0.021, 10), "CageWhite", 60)
    for points in rows.values():
        nodes = [inner(y, z) if z > 0.86 else np.array([0.70, y, z]) for y, z in points]
        car.add(tube(smooth_path(nodes, 0.07, 0.08), 0.0195, 10), "CageWhite", 60,
                mirror=True)
    low = np.array([0.70, hoop, 0.22])
    for a, b in ((low, (0.70, -0.38, 0.60)), ((0.70, hoop, 0.62), (0.70, -0.38, 0.22)),
                 ((0.60, hoop, 0.95), (-0.70, hoop, 0.25)),
                 ((0.55, hoop, 1.02), (0.45, hoop + 0.75, 0.86))):
        car.add(tube([a, (np.array(a) + b) * 0.5, b], 0.019, 10), "CageWhite", 60,
                mirror=True)


def add_mirror(car: Assembly, at, foot):
    """A paddle mirror on a blade stalk; `at` is its centre, left side."""
    rings = []
    for y, w, h in ((-0.078, 0.036, 0.012), (-0.074, 0.056, 0.020), (-0.063, 0.074, 0.029),
                    (-0.045, 0.089, 0.037), (-0.018, 0.099, 0.044), (0.012, 0.104, 0.049),
                    (0.038, 0.104, 0.051)):
        ring = rounded([(-w, -h * 0.85), (w * 0.94, -h), (w, h * 0.8), (-w * 0.9, h)],
                       0.020, 4)
        rings.append([(at[0] + a, at[1] + y + 0.10 * a, at[2] + b) for a, b in ring])
    car.add(loft(rings), "Paint", 65, uv=swatch_uvs("accent"), mirror=True)
    glass = rounded([(-0.094, -0.036), (0.088, -0.043), (0.094, 0.034), (-0.084, 0.043)],
                    0.016, 4)
    sheet = [(at[0] + a, at[1] + 0.0395 + 0.10 * a, at[2] + b) for a, b in glass]
    car.add(fan(sheet, (-0.10, 1.0, 0.0)), "Mirror", mirror=True)
    # The stalk starts inside the shell and ends inside the housing, and is thick
    # enough to be seen across the track.
    path = smooth_path([(foot[0] - 0.020, foot[1], foot[2] - 0.012),
                        (foot[0] + 0.05, foot[1] - 0.005, foot[2] + 0.05),
                        (at[0] - 0.035, at[1], at[2] - 0.036)], 0.03, 0.05)
    along = unit(np.gradient(path, axis=0))
    rings = []
    for p, (x, _, z), s in zip(path, along, np.linspace(1.0, 0.0, len(path))):
        across, half = np.array([-z, 0.0, x]) * (0.0095 + 0.0035 * s), 0.032 + 0.014 * s
        rings.append([p + np.array([0, y * half, 0]) + across * t for y, t in (
            (-1.0, 0.0), (-0.55, 0.9), (0.2, 1.0), (1.0, 0.0), (0.2, -1.0), (-0.55, -0.9))])
    car.add(loft(rings), "CarbonFibre", 60, tile=CARBON_TILE, mirror=True)


def fan(points, normal):
    """A flat convex sheet facing along a normal."""
    points = np.array(points, dtype=float)
    verts = np.vstack([points, points.mean(axis=0)[None]])
    count = len(points)
    normals = np.broadcast_to(unit(normal), verts.shape).copy()
    faces = [(i, (i + 1) % count, count) for i in range(count)]
    return Geo(verts, facing(verts, faces, normals), normals)


def airfoil(chord: float, thickness: float, camber: float, count: int = 14):
    """A wing section, upper surface then lower, nose at 0; camber below
    zero presses down."""
    t = (1.0 - np.cos(np.linspace(0.0, math.pi, count))) * 0.5
    half = 5.0 * thickness * (0.2969 * np.sqrt(t) - 0.126 * t - 0.3516 * t**2
                              + 0.2843 * t**3 - 0.1015 * t**4)
    middle = camber * 4.0 * t * (1.0 - t)
    upper = np.column_stack([t, middle + half + 0.002])
    lower = np.column_stack([t, middle - half - 0.002])
    return np.vstack([upper[::-1], lower[1:]]) * chord


def add_wing(car: Assembly, at, span: float, foot: float, deck: float):
    """A swan-neck rear wing: `at` is its leading edge (y, z), foot and deck
    where its necks stand on the body."""
    y, z = at
    half = span * 0.5
    for section, (dy, dz), pitch in (
            (airfoil(0.27, 0.115, -0.075), (0.0, 0.0), 7.0),
            (airfoil(0.105, 0.11, -0.06), (0.262, 0.052), 24.0)):
        c, s = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
        stations = np.linspace(-half, half, 15)
        rings = [[(x, y + dy + a * c - b * s, z + dz + a * s + b * c
                   - 0.012 * (1.0 - (x / half) ** 2)) for a, b in section]
                 for x in stations]
        car.add(loft(rings), "CarbonFibre", 50, tile=CARBON_TILE)

    outline = rounded([(y - 0.045, z - 0.150), (y + 0.330, z - 0.150), (y + 0.385, z - 0.02),
                       (y + 0.400, z + 0.130), (y + 0.20, z + 0.135), (y - 0.025, z + 0.055)],
                      0.045, 5)

    def plate_uvs(points, normals, flat):
        turn = np.where(flat[:, 0] > 0, points[:, 1], 2.0 * y + 0.355 - points[:, 1])
        across = np.where(flat[:, 0] > 0, 0.0, 0.4) + (turn - y + 0.045) * 0.88
        return atlas_uv("plate", across, (points[:, 2] - z + 0.155) * 1.05)

    end = plate(outline, 0.010, ((half + 0.004, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003)
    car.add(end, "Paint", 30, uv=plate_uvs, mirror=True)

    neck = rounded([(foot - 0.10, deck - 0.03), (foot - 0.065, deck + 0.10),
                    (y - 0.115, z + 0.045), (y - 0.02, z + 0.118), (y + 0.135, z + 0.100),
                    (y + 0.150, z + 0.035), (y + 0.085, z + 0.028), (y + 0.02, z + 0.052),
                    (y - 0.045, z - 0.02), (foot + 0.06, deck + 0.08), (foot + 0.08, deck - 0.03)],
                   0.05, 5)
    stay = plate(neck, 0.011, ((0.36, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003)
    car.add(stay, "CarbonFibre", 30, tile=CARBON_TILE, mirror=True)
    for dy in (0.03, 0.115):
        bolt = lathe([(0.008, -0.010), (0.008, 0.010), (0.006, 0.012)], 8)
        car.add(bolt.moved((0.36, y + dy, z + 0.065)), "Steel", 30, mirror=True)


def add_tow_eye(car: Assembly, at, direction):
    loop = [(0.0, 0.030 * math.cos(a), 0.020 * math.sin(a)) for a in np.arange(14) * TAU / 14]
    ring = tube(loop, 0.0065, 6, True)
    car.add(ring.moved(np.array(at) + np.array(direction) * 0.028), "TowRed", 70)
    car.add(box((-0.010, -0.02, -0.007), (0.010, 0.02, 0.007), 0.002).moved(at), "TowRed", 30)


def add_tow_strap(car: Assembly, at):
    """A red webbing loop that hangs over the front of the beam at `at`."""
    loop = smooth_path([(0, 0.012, 0.012), (0, -0.016, 0.013), (0, -0.032, -0.004),
                        (0, -0.034, -0.056), (0, -0.023, -0.068), (0, -0.012, -0.056),
                        (0, -0.003, -0.012), (0, 0.012, -0.010)], 0.012, 0.012)
    rings = []
    for p, (_, y, z) in zip(loop, unit(np.gradient(loop, axis=0))):
        thick = np.array([0.0, -z, y]) * 0.002
        rings.append([at + p + (x, 0, 0) + thick * t
                      for x, t in ((-0.018, -1), (0.018, -1), (0.018, 1), (-0.018, 1))])
    car.add(loft(rings), "TowRed", 40)


# --- Design A: a front-engined, long-bonnet coupe ------------------------------------


NOSE_EDGE = 0.600


def nose_line_a(x):
    """The y of the nose's leading edge, seen from above."""
    x = np.abs(x)
    return -2.31 + 0.075 * np.sqrt(x * x + 0.0016) + 0.29 * (x / 0.97) ** 3.2


def field_a(d: Design, p):
    c = d.curves
    x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]

    # Flanks: plan width, tucked in above the shoulder and at the sill,
    # boxed out over the wheels, hollowed between them.
    side = c["plan"](y)
    side = side - 0.105 * np.maximum((z - 0.52) / 0.40, 0.0) ** 2
    side = side - 0.030 * np.maximum((0.45 - z) / 0.40, 0.0) ** 2
    side = side + c["front_flare"](y) * (1.0 - smoothstep(0.58, 0.82, z))
    side = side + c["rear_flare"](y) * (1.0 - smoothstep(0.58, 0.90, z))
    hollow = smoothstep(-0.95, -0.55, y) * (1.0 - smoothstep(0.45, 0.95, y))
    side = side - 0.050 * hollow * bump(0.33, 0.15, z)
    # The shoulder: a pressed line from the front vent up into the rear haunch.
    pressed = smoothstep(-1.10, -0.80, y) * (1.0 - smoothstep(1.0, 1.5, y))
    side = side + 0.021 * pressed * (1.0 - smoothstep(-0.010, 0.014,
                                                      z - c["shoulder"](y)))
    flank = x - side

    # Deck: bonnet, scuttle and tail, with a crest over each wheel and a
    # raised centre to the bonnet.
    deck = c["deck"](y) - 0.035 * (x / 0.9) ** 2
    deck = deck + c["front_crest"](y) * bump(0.73, 0.19, x)
    deck = deck + c["rear_crest"](y) * bump(0.74, 0.22, x)
    # Two creases run from the nose to the screen pillars, opening as they go.
    dome = smoothstep(-2.25, -1.75, y) * (1.0 - smoothstep(-0.95, -0.60, y))
    crease = 0.34 + 0.13 * (y + 2.1)
    deck = deck + 0.024 * dome * (1.0 - smoothstep(-0.030, 0.030, x - crease))
    top = z - deck

    # The nose is undercut below its leading edge and comes out to a chin.
    nose = nose_line_a(x) + 0.050 * smoothstep(0.0, 0.085, NOSE_EDGE - 0.012 - z)
    nose = nose - 0.035 * (1.0 - smoothstep(0.13, 0.25, z))
    # Under the tail's lip a panel is set back for the lamps, over a bumper
    # that is cut away below.
    tail = 2.115 - 0.13 * np.power(x / 0.97, 3.0)
    tail = tail + 0.026 * smoothstep(0.762, 0.838, z)
    tail = tail + 0.030 * (1.0 - smoothstep(0.598, 0.648, z))
    tail = tail - 0.45 * np.maximum(0.45 - z, 0.0)
    ends = smax(nose - y, y - tail, 0.05)
    floor = 0.075 + 0.17 * smoothstep(1.65, 2.05, y) - z

    middle = smoothstep(-1.6, -0.9, y)
    body = smax(flank, top, 0.080 - 0.030 * middle)
    corner = 0.030 + 0.030 * smoothstep(0.55, 0.90, x)
    body = smax(body, ends, corner)
    body = smax(body, floor, 0.035)

    # Cabin: the screen and tail light curve round in plan.
    bow = 0.24 * x * x * -np.tanh((y - 0.35) / 0.45)
    roof = z - c["roof"](y - 0.0 + -bow) + 0.050 * (x / 0.6) ** 2
    lean = np.maximum(z - 0.86, -0.05)
    wall = x - (c["cabin"](y) - 0.50 * lean - 0.32 * np.maximum(lean, 0.0) ** 2)
    cabin = smax(roof, wall, 0.09)
    cabin = smax(cabin, smax(0.60 - z, y - 1.95, 0.05), 0.05)
    blend = 0.045 + 0.15 * smoothstep(0.7, 1.5, y)
    return smin(body, cabin, blend)


DESIGN_A = Design(
    name="A", surface=field_a, length=4.72,
    curves={
        "plan": Curve([(-2.6, 0.90), (-2.0, 0.940), (-1.4, 0.950), (-0.6, 0.925), (0.2, 0.915),
                       (0.9, 0.930), (1.4, 0.955), (2.0, 0.945), (2.6, 0.90)], 0.10),
        "front_flare": Curve([(-2.3, 0.0), (-1.95, 0.018), (-1.72, 0.044), (-1.36, 0.052),
                              (-0.96, 0.048), (-0.90, 0.030), (-0.84, 0.0), (0.0, 0.0)], 0.022),
        "rear_flare": Curve([(0.3, 0.0), (0.70, 0.0), (0.92, 0.030), (1.05, 0.044),
                             (1.36, 0.050), (1.75, 0.045), (2.25, 0.020), (2.6, 0.0)], 0.035),
        "deck": Curve([(-2.6, 0.535), (-2.31, 0.608), (-2.1, 0.655), (-1.8, 0.708),
                       (-1.36, 0.765), (-0.9, 0.815), (-0.5, 0.845), (0.2, 0.865),
                       (0.9, 0.870), (1.4, 0.866), (1.8, 0.852), (2.0, 0.852),
                       (2.2, 0.870)], 0.045),
        "shoulder": Curve([(-1.4, 0.690), (-0.9, 0.722), (0.0, 0.748), (0.6, 0.778),
                           (1.0, 0.835), (1.5, 0.880)], 0.08),
        "front_crest": Curve([(-2.4, 0.0), (-2.05, 0.015), (-1.7, 0.060), (-1.36, 0.080),
                              (-1.0, 0.062), (-0.5, 0.020), (0.0, 0.0)], 0.08),
        "rear_crest": Curve([(0.2, 0.0), (0.7, 0.020), (1.1, 0.055), (1.4, 0.066),
                             (1.8, 0.045), (2.3, 0.0)], 0.08),
        "roof": Curve([(-1.6, 0.28), (-0.98, 0.665), (-0.62, 0.865), (-0.30, 1.020),
                       (0.0, 1.135), (0.25, 1.195), (0.50, 1.215), (0.80, 1.195),
                       (1.20, 1.110), (1.60, 0.985), (2.0, 0.840), (2.6, 0.62)], 0.055),
        "cabin": Curve([(-1.6, 0.66), (-0.6, 0.735), (0.0, 0.765), (0.5, 0.765), (1.0, 0.715),
                        (1.5, 0.62), (2.0, 0.52), (2.6, 0.42)], 0.08),
    })


def cavity_a(design: Design) -> Geo:
    """The cabin's inside: the body shrunk by its panels' thickness."""
    def inner(d, p):
        shell = design.inside(p) + 0.050
        back = 0.90 + 0.62 * smoothstep(0.80, 0.90, p[:, 2])
        room = smax(-0.60 - p[:, 1], p[:, 1] - back, 0.04)
        room = smax(room, 0.13 - p[:, 2], 0.03)
        return smax(shell, room, 0.03)

    room = Design(name="cavity", surface=inner)
    rays = 64
    theta = np.arange(rays) * TAU / rays
    radial = np.stack([np.sin(theta), 0 * theta, np.cos(theta)], axis=1)
    fan_angles = np.linspace(0.0, math.pi / 2.0, 12)[1:-1]
    stations = [(-0.15, -a) for a in fan_angles[::-1]]
    stations += [(y, 0.0) for y in np.linspace(-0.15, 0.75, 14)]
    stations += [(0.75, a) for a in fan_angles]
    centre = np.array([0.0, 0.0, 0.93])
    origins, directions = [], []
    for y, a in stations:
        height = 0.80 if y < 0 else 0.80 + 0.13 * min(y / 0.7, 1.0)
        origins.append(np.broadcast_to((0.0, y, height), radial.shape))
        directions.append(radial * math.cos(a) + np.array([0.0, math.sin(a), 0.0]))
    origins = np.vstack(origins + [[(0.0, -0.15, 0.80), (0.0, 0.75, centre[2])]])
    directions = np.vstack(directions + [[(0, -1, 0), (0, 1, 0)]])
    distance = cast(room, origins, directions, 1.3, outward=True)
    points = origins + directions * distance[:, None]
    rows = len(stations)
    faces = grid_faces(rows, rays, close_columns=True)
    for c in range(rays):
        d = (c + 1) % rays
        faces.append((d, c, rows * rays))
        faces.append(((rows - 1) * rays + c, (rows - 1) * rays + d, rows * rays + 1))
    return Geo(points, faces)


def build_design_a(d: Design) -> tuple:
    """The body assembly and what the app is told about its shape."""
    car = Assembly()
    solid = body_solid(d, 23500)
    side, top = side_view(d), top_view(d)
    front, rear = front_view(d), rear_view(d)

    solid.cut(cavity_a(d), "CabinShell", "cabin")
    cut_wheel_arches(solid, d)
    glaze_a(car, solid, d, side, top)
    open_nose_a(car, solid, d, front, top, side)
    open_tail_a(car, solid, d, rear, side)
    cut_panels_a(car, solid, d, side, top, rear)
    add_solid(car, solid, d, body_uvs)

    add_arch_lips(car, d, side)
    add_floor_a(car, d, front, rear)
    add_wing(car, (1.90, 1.105), 1.80, 1.74, 0.868)
    add_mirror(car, (0.945, -0.36, 0.955), (0.775, -0.33, 0.868))
    furnish_a(car, d, top, side)

    info = {
        "exhausts": [(s * EXHAUST[0], EXHAUST[1] + 0.105, EXHAUST[2]) for s in (1, -1)],
        "headlamps": [tuple(side_flip(p, s)) for s in (1, -1)
                      for p in lamp_points_a(d)],
        "skidPoints": [(s * 0.55, y, 0.055) for s in (1, -1) for y in (-2.25, 0.0, 1.45)],
    }
    return car, info


def side_flip(point, sign):
    return point[0] * sign, point[1], point[2]


def cut_wheel_arches(solid: Solid, d: Design):
    for axle in (d.front_axle, d.rear_axle):
        well = lathe([(d.arch_radius, 0.56), (d.arch_radius, 1.3)], 64)
        solid.cut(well.moved((0.0, axle, d.wheel_radius + 0.012)), "ArchLiner", "arch", True)


def add_arch_lips(car: Assembly, d: Design, side):
    """A thin black flare edge round each arch."""
    for axle in (d.front_axle, d.rear_axle):
        radius = d.arch_radius + 0.004
        angles = np.linspace(math.radians(-38.0), math.radians(218.0), 60)
        path = [(axle + radius * math.cos(a), d.wheel_radius + 0.012 + radius * math.sin(a))
                for a in angles]
        section = [(-0.006, -0.012), (-0.006, 0.003), (-0.002, 0.007), (0.007, 0.006),
                   (0.010, 0.0), (0.010, -0.012)]
        car.add(surface_sweep(side, [p for p in path if p[1] > 0.10], section, 0.035),
                "CarbonFibre", 50, mirror=True, tile=CARBON_TILE)


def glaze_a(car, solid, d, side, top):
    screen = np.array([(-0.655, -0.330), (-0.50, -0.455), (-0.28, -0.535), (0.0, -0.560),
                       (0.28, -0.535), (0.50, -0.455), (0.655, -0.330), (0.565, 0.055),
                       (0.40, 0.095), (0.0, 0.115), (-0.40, 0.095), (-0.565, 0.055)])
    add_window(car, solid, top, rounded(screen, 0.05), False, 0.028)
    door = rounded([(-0.235, 0.912), (0.62, 0.925), (0.60, 1.085), (0.36, 1.115),
                    (0.12, 1.085)], 0.035)
    add_window(car, solid, side, door, True)
    quarter = rounded([(0.70, 0.930), (1.20, 0.960), (1.02, 1.035), (0.69, 1.080)], 0.04)
    add_window(car, solid, side, quarter, True)
    back = rounded([(-0.40, 0.98), (0.40, 0.98), (0.33, 1.62), (-0.33, 1.62)], 0.07)
    add_window(car, solid, top, back, False, 0.026)

    banner = [(-0.52, 0.015), (0.0, 0.040), (0.52, 0.015), (0.545, 0.050), (0.39, 0.088),
              (0.0, 0.108), (-0.39, 0.088), (-0.545, 0.050)]

    def banner_uvs(points, normals, flat):
        bow = points[:, 1] - 0.03 + 0.10 * points[:, 0] ** 2
        return atlas_uv("banner", 0.4 + points[:, 0] * 0.72, 0.05 + bow * 1.05)

    strip = [(-0.575, -0.055), (-0.30, -0.025), (0.0, -0.015), (0.30, -0.025), (0.575, -0.055),
             (0.558, 0.048), (0.39, 0.089), (0.0, 0.109), (-0.39, 0.089), (-0.558, 0.048)]
    car.add(surface_patch(top, inset(rounded(strip, 0.02, 2), 0.003), -0.0008, 0.05), "Paint",
            uv=banner_uvs)

    arm = [(0.02, -0.575), (0.05, -0.40), (0.075, -0.25)]
    blade_path = [(0.035, -0.47), (0.105, -0.07)]
    arm_section = [(-0.006, 0.010), (0.006, 0.010), (0.005, 0.018), (-0.005, 0.018)]
    car.add(surface_sweep(top, arm, arm_section, 0.05), "BlackPlastic", 40)
    blade = [(-0.0022, 0.0005), (0.0022, 0.0005), (0.0050, 0.012), (-0.0050, 0.012)]
    car.add(surface_sweep(top, blade_path, blade, 0.05), "Rubber", 40)
    pivot = top(np.array([(0.02, -0.585)]))[0]
    car.add(along_axis(lathe([(0.016, -0.01), (0.016, 0.016), (0.011, 0.021)], 16), pivot,
                       d.normal(pivot[None])[0]), "BlackPlastic", 40)


LAMP_CENTRE = (0.735, -2.02, 0.632)
LAMP_LOOK = (-0.34, 0.80, -0.50)
LAMP_UNITS = [((-0.088, -0.018), 0.017), ((-0.030, -0.006), 0.019), ((0.032, 0.008), 0.021)]
LAMP_OUTLINE_A = rounded([(-0.195, -0.061), (0.034, -0.050), (0.138, 0.002), (0.208, 0.108),
                          (0.080, 0.062), (-0.130, 0.020)], 0.009, 4)
EXHAUST = (0.30, 2.060, 0.462)


def lamp_points_a(d: Design):
    view = oblique_view(d, LAMP_CENTRE, LAMP_LOOK)
    return [view(np.array([c]))[0] for c, _ in LAMP_UNITS]


def open_nose_a(car, solid, d, front, top, side):
    mouth = rounded([(-0.565, 0.145), (0.565, 0.145), (0.640, 0.250), (0.500, 0.485),
                     (0.0, 0.505), (-0.500, 0.485), (-0.640, 0.250)], 0.022, 4)
    solid.cut(surface_solid(front, mouth, 0.05, 0.13, 0.06, (0, 1, 0)), "DarkCavity", "mouth")
    mesh = surface_patch(front, inset(mouth, -0.004), 0.0, 0.07)
    car.add(mesh.moved((0, 0.085, 0)), "Grille", tile=0.045)
    frame = [(-0.004, 0.004), (0.006, 0.004), (0.008, -0.004), (0.004, -0.030), (-0.004, -0.030)]
    car.add(surface_sweep(front, mouth, [(-0.005, 0.005), (0.016, 0.003), (0.020, -0.006),
                                         (0.010, -0.075), (-0.004, -0.075)], 0.04, True),
            "CarbonFibre", 40, tile=CARBON_TILE)
    # A bumper beam and a blade cross the intake, on four upright struts.
    for z, deep, tall in ((0.225, 0.050, 0.007), (0.365, 0.060, 0.022)):
        reach = crossings(mouth, z, 0)
        ends = np.linspace(reach[0] - 0.01, reach[1] + 0.01, 11)
        path = front(np.array([(x, z) for x in ends])) + np.array([0, 0.022, 0])
        rings = [[p + np.array(o) for o in (
            (0, -0.004, -tall * 0.7), (0, -0.004, tall * 0.7), (0, 0.004, tall),
            (0, deep, tall), (0, deep, -tall), (0, 0.004, -tall))] for p in path]
        car.add(loft(rings), "CarbonFibre", 40, tile=CARBON_TILE)
    for x in (0.165, 0.445):
        low, high = crossings(mouth, x, 1)
        foot, head = front(np.array([(x, low - 0.008), (x, high + 0.008)]))
        strut = [(foot[1] + 0.030, foot[2]), (foot[1] + 0.095, foot[2]),
                 (head[1] + 0.095, head[2]), (head[1] + 0.022, head[2])]
        car.add(plate(strut, 0.011, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003), "BlackPlastic",
                35, mirror=True)

    duct = rounded([(0.705, 0.160), (0.865, 0.180), (0.895, 0.440), (0.835, 0.470),
                    (0.735, 0.330)], 0.018, 4)
    solid.cut(surface_solid(front, duct, 0.05, 0.08, 0.05, (0, 1, 0)), "DarkCavity", "duct", True)
    car.add(surface_patch(front, inset(duct, -0.003), 0.0, 0.06).moved((0, 0.05, 0)), "Grille",
            tile=0.045, mirror=True)
    car.add(surface_sweep(front, duct, frame, 0.03, True), "CarbonFibre", 40, mirror=True,
            tile=CARBON_TILE)

    view = oblique_view(d, LAMP_CENTRE, LAMP_LOOK)
    add_head_lamp(car, solid, view, LAMP_OUTLINE_A, LAMP_UNITS,
                  [(-0.176, -0.049), (0.026, -0.038), (0.122, 0.010), (0.184, 0.094)],
                  strokes=([(-0.170, -0.036), (-0.128, 0.002)], [(0.066, 0.036), (0.142, 0.077)]),
                  square=True)

    vent = rounded([(0.10, -1.40), (0.42, -1.33), (0.44, -1.10), (0.12, -1.16)], 0.03)
    add_vent(car, solid, top, vent, 4, True)
    louvre = rounded([(0.66, -1.50), (0.82, -1.50), (0.82, -1.22), (0.66, -1.22)], 0.025)
    add_vent(car, solid, top, louvre, 5, True, depth=0.045)
    add_vent(car, solid, side, rounded([(-0.885, 0.25), (-0.750, 0.25), (-0.735, 0.50),
                                        (-0.785, 0.62), (-0.885, 0.62)], 0.025), 3, True,
             depth=0.05, tilt=0.026, along=1)
    hook = front(np.array([(0.33, 0.225)]))[0]
    add_tow_strap(car, hook + (0, 0.018, 0))


def open_tail_a(car, solid, d, rear, side):
    lamp = rounded([(0.47, 0.722), (0.72, 0.712), (0.875, 0.690), (0.880, 0.765),
                    (0.80, 0.786), (0.47, 0.786)], 0.010)
    add_tail_lamp(car, solid, rear, lamp)
    grille = rounded([(-0.445, 0.722), (0.445, 0.722), (0.445, 0.786), (-0.445, 0.786)], 0.010)
    solid.cut(surface_solid(rear, grille, 0.05, 0.05, 0.043), "DarkCavity", "tail grille")
    car.add(surface_patch(rear, inset(grille, -0.003), -0.022, 0.06), "Grille", tile=0.045)
    outlet = rounded([(0.56, 0.410), (0.84, 0.390), (0.84, 0.565), (0.60, 0.575)], 0.015)
    add_vent(car, solid, rear, outlet, 4, True, depth=0.05, tilt=0.016)

    tunnel = [(1.40, -0.05), (2.7, -0.05), (2.7, 0.62)]
    tunnel += [(y, z + 0.012) for y, z in reversed(DIFFUSER_A)]
    prism = loft([[(x, y, z) for y, z in tunnel] for x in (-0.625, 0.625)])
    solid.cut(prism, "ArchLiner", "diffuser")
    for s in (1.0, -1.0):
        pipe = lathe([(0.046, -0.16), (0.046, 0.10), (0.049, 0.104), (0.049, 0.108),
                      (0.043, 0.108), (0.041, 0.09), (0.040, -0.12)], 28)
        at = np.array([s * EXHAUST[0], *EXHAUST[1:]])
        solid.cut(along_axis(lathe([(0.062, -0.10), (0.062, 0.3)], 28), at, (0, 1, 0)),
                  "DarkCavity", "exhaust")
        car.add(along_axis(pipe, at, (0, 1, 0.04)), "HotMetal", 40)
        car.add(along_axis(lathe([(0.039, -0.06), (0.002, -0.06)], 20), at, (0, 1, 0)),
                "DarkCavity", 40)
    add_tow_eye(car, rear(np.array([(-0.47, 0.545)]))[0], (0, 1, 0))


# The diffuser's roof from the flat floor to its exit, as (y, z).
DIFFUSER_A = [(1.40, 0.066), (1.62, 0.100), (1.85, 0.185), (2.05, 0.290), (2.19, 0.372)]


def cut_panels_a(car, solid, d, side, top, rear):
    door = rounded([(-0.62, 0.20), (0.70, 0.20), (0.735, 0.55), (0.70, 0.868), (-0.25, 0.856),
                    (-0.635, 0.735), (-0.655, 0.50)], 0.06)
    cut_gap(solid, side, door, True, True, "door", 0.022)
    # The bonnet shuts along the nose's leading edge and runs into the lamps,
    # and on from behind them to the scuttle.
    half = [(0.70, -0.62), (0.665, -0.80), (0.575, -1.15), (0.555, -1.60), (0.575, -1.98),
            (0.545, nose_line_a(0.545) + 0.055)]
    half += [(x, nose_line_a(x) + 0.040) for x in (0.45, 0.30, 0.15, 0.0)]
    bonnet = half + [(-x, y) for x, y in half[-2::-1]]
    cut_gap(solid, top, smooth_path(bonnet, 0.03, 0.07), label="bonnet")
    # The bumpers part from the wings between the arches and the lamps.
    for seam in ([(-1.725, 0.42), (-1.79, 0.52), (-1.870, 0.640), (-1.895, 0.668)],
                 [(1.715, 0.48), (1.79, 0.585), (1.90, 0.655), (2.055, 0.735)]):
        cut_gap(solid, side, smooth_path(np.array(seam), 0.025, 0.08), mirror=True,
                label="bumper seam")
    # The sills part from the wings below the door.
    cut_gap(solid, side, [(0.70, 0.268), (0.99, 0.268)], mirror=True, label="sill seam")
    boot = smooth_path([(0.66, 2.092), (0.61, 1.80), (0.44, 1.71), (0.0, 1.70), (-0.44, 1.71),
                        (-0.61, 1.80), (-0.66, 2.092)], 0.03, 0.08)
    cut_gap(solid, top, boot, label="boot")
    cut_gap(solid, rear, [(0.66, 0.830), (0.66, 0.775)], mirror=True, label="boot edge")
    hatch = rounded([(0.12, 0.26), (0.46, 0.26), (0.46, 0.62), (0.12, 0.62)], 0.05)
    cut_gap(solid, top, hatch, True, label="hatch")

    handle = rounded([(0.48, 0.800), (0.67, 0.803), (0.665, 0.840), (0.485, 0.837)], 0.015)
    solid.cut(surface_solid(side, handle, 0.02, 0.022, 0.05), "BlackPlastic", "handle", True)
    grip = [(-0.007, -0.006), (0.007, -0.006), (0.006, 0.003), (-0.006, 0.003)]
    car.add(surface_sweep(side, [(0.51, 0.819), (0.64, 0.821)], grip, 0.04), "Aluminium", 40,
            mirror=True)
    cut_gap(solid, top, [(0.70 + 0.055 * math.cos(a), 1.20 + 0.055 * math.sin(a))
                         for a in np.arange(28) * TAU / 28], True, label="filler",
            spacing=0.014)
    for x, y in ((0.70, 1.20),):
        p = top(np.array([(x, y)]))[0]
        cap = lathe([(0.040, -0.004), (0.040, 0.003), (0.034, 0.005), (0.016, 0.005),
                     (0.014, 0.010), (0.010, 0.011)], 24)
        car.add(along_axis(cap, p, d.normal(p[None])[0]), "Aluminium", 30)

    pins = [(0.46, -2.10), (0.57, -0.92), (0.50, 1.83)]
    for x, y in pins:
        p = top(np.array([(x, y)]))[0]
        pin = lathe([(0.016, -0.002), (0.016, 0.0015), (0.013, 0.0025), (0.006, 0.0025),
                     (0.005, 0.007), (0.003, 0.008)], 18)
        car.add(along_axis(pin, p, d.normal(p[None])[0]), "Steel", 30, mirror=True)
    for y, z in ((-1.80, 0.60), (-0.72, 0.66), (0.80, 0.72), (0.80, 0.30), (1.80, 0.535)):
        p = side(np.array([(y, z)]))[0]
        pin = lathe([(0.009, -0.002), (0.009, 0.001), (0.007, 0.002), (0.002, 0.0015)], 14)
        car.add(along_axis(pin, p, d.normal(p[None])[0]), "Steel", 30, mirror=True)


def add_canard(car, side, path, reach):
    """A dive plane growing out of the bumper: it leaves the skin at nothing,
    widens as it climbs, stands on a filleted root and ends in a lip."""
    points = side(smooth_path(np.array(path), 0.016, 0.08))
    normals = side.design.normal(points)
    rings = []
    for t, p, n in zip(np.linspace(0.0, 1.0, len(points)), points, normals):
        out = unit(n * (1, 1, 0) + (0.35, -0.10, 0.0))
        wide = reach * (0.05 + 0.95 * smoothstep(-0.1, 0.9, t))
        root, lip = min(0.016, wide * 0.5), 0.017 * smoothstep(0.2, 0.9, t)
        thick = 0.12 + 0.88 * smoothstep(0.0, 0.35, t)
        rings.append([p + out * a + np.array([0, 0, b * thick]) for a, b in (
            (-0.02, -0.012), (0.0, -0.010), (root * 0.5, -0.0035), (wide, 0.010),
            (wide + 0.002, 0.014 + lip), (wide - 0.004, 0.014 + lip),
            (wide - 0.006, 0.015), (root * 0.5, 0.0045), (0.0, 0.013), (-0.02, 0.015))])
    car.add(loft(rings), "CarbonFibre", 50, tile=CARBON_TILE, mirror=True)


def add_floor_a(car, d, front, rear):
    """Splitter, dive planes, sills and diffuser, all carbon."""
    xs = np.linspace(-0.93, 0.93, 25)
    edge = [(x, nose_line_a(x) - 0.095 + 0.02 * abs(x)) for x in xs]
    outline = [(-0.985, -1.80), (-0.985, -2.02)] + edge[1:-1] + [(0.985, -2.02), (0.985, -1.80)]
    blade = plate(rounded(outline, 0.03, 2), 0.016, ((0, 0, 0.068), (1, 0, 0), (0, 1, 0)), 0.005)
    car.add(blade, "CarbonFibre", 35, tile=CARBON_TILE)
    fence = rounded([(-2.10, 0.074), (-1.80, 0.074), (-1.80, 0.20), (-1.98, 0.17)], 0.03)
    car.add(plate(fence, 0.007, ((0.985, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre",
            30, tile=CARBON_TILE, mirror=True)
    strut = front(np.array([(0.605, 0.225)]))[0]
    car.add(tube([(0.615, strut[1] - 0.075, 0.070), strut + (0, 0.01, 0)], 0.0045, 8), "Steel",
            mirror=True)

    side = side_view(d)
    add_canard(car, side, [(-1.945, 0.240), (-1.88, 0.264), (-1.775, 0.340)], 0.088)
    add_canard(car, side, [(-1.945, 0.405), (-1.89, 0.428), (-1.790, 0.500)], 0.070)

    sill = rounded([(0.70, -0.98), (0.975, -0.93), (0.985, -0.60), (0.975, 0.60), (0.985, 0.93),
                    (0.70, 0.98)], 0.04)
    car.add(plate(sill, 0.020, ((0, 0, 0.082), (1, 0, 0), (0, 1, 0)), 0.006), "CarbonFibre", 35,
            tile=CARBON_TILE, mirror=True)
    winglet = rounded([(-0.93, 0.085), (-0.45, 0.085), (-0.62, 0.150), (-0.93, 0.225)], 0.03)
    car.add(plate(winglet, 0.007, ((0.980, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre",
            30, tile=CARBON_TILE, mirror=True)
    kick = rounded([(0.52, 0.085), (0.93, 0.085), (0.93, 0.200), (0.80, 0.180)], 0.03)
    car.add(plate(kick, 0.007, ((0.980, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre", 30,
            tile=CARBON_TILE, mirror=True)
    car.add(plate([(-0.72, -1.80), (0.72, -1.80), (0.72, 1.41), (-0.72, 1.41)], 0.012,
                  ((0, 0, 0.069), (1, 0, 0), (0, 1, 0))), "BlackPlastic", 30)

    # The diffuser: a roof climbing to a lipped exit, split by deep strakes.
    ramp = DIFFUSER_A + [(2.215, 0.394)]
    rings = [[(-0.63, y, z), (0.63, y, z), (0.63, y, z + 0.010), (-0.63, y, z + 0.010)]
             for y, z in ramp]
    car.add(loft(rings), "CarbonFibre", 40, tile=CARBON_TILE)
    strake = rounded([(1.50, 0.072), (2.17, 0.078), (2.235, 0.140), (2.20, 0.374),
                      (2.05, 0.288), (1.85, 0.183), (1.62, 0.098)], 0.012, 2)
    for x in (0.155, 0.31, 0.465):
        car.add(plate(strake, 0.007, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre",
                30, tile=CARBON_TILE, mirror=True)
    fin = rounded([(1.66, 0.068), (2.20, 0.068), (2.275, 0.135), (2.225, 0.400),
                   (2.02, 0.330), (1.76, 0.200)], 0.015, 3)
    car.add(plate(fin, 0.009, ((0.632, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003), "CarbonFibre",
            30, tile=CARBON_TILE, mirror=True)
    y = rear(np.array([(0.0, 0.475)]))[0][1]
    car.add(box((-0.045, y - 0.03, 0.440), (0.045, y + 0.022, 0.510), 0.008), "BlackPlastic", 35)
    for row in range(4):
        car.add(box((-0.034, y + 0.021, 0.449 + row * 0.014),
                    (0.034, y + 0.025, 0.459 + row * 0.014)), "BrakeLamp", 30)


def furnish_a(car, d, top, side):
    """Cabin, driver, cage and what stands on the roof."""
    dash = []
    for x in np.linspace(-0.70, 0.70, 15):
        brow = 0.045 * bump(0.33, 0.20, x)
        dash.append([(x, -0.60, 0.42), (x, -0.60, 0.80), (x, -0.40, 0.835),
                     (x, -0.27, 0.835 + brow), (x, -0.245, 0.815 + brow), (x, -0.27, 0.68),
                     (x, -0.34, 0.55), (x, -0.42, 0.42)])
    car.add(loft(dash), "InteriorDark", 45)
    car.add(box((0.24, -0.262, 0.745), (0.42, -0.248, 0.845), 0.006), "BlackPlastic", 30)
    car.add(box((0.252, -0.2485, 0.757), (0.408, -0.2475, 0.833)), "DashScreen", 30)
    console = box((-0.10, -0.42, 0.13), (0.09, 0.30, 0.42), 0.03)
    car.add(console, "CarbonFibre", 40, tile=CARBON_TILE)
    for row in range(4):
        for column in range(3):
            car.add(box((-0.06 + column * 0.045, -0.24 + row * 0.05, 0.42),
                        (-0.035 + column * 0.045, -0.215 + row * 0.05, 0.435), 0.003),
                    ("Belt", "Aluminium", "CageWhite")[(row + column) % 3], 30)
    add_driver(car, 0.35, (0.36, 0.23), 0.965)
    add_roll_cage(car, d, 0.72, {
        "pillar": [(-0.42, 0.30), (-0.36, 0.80), (-0.19, 0.935), (0.10, 1.10), (0.40, 1.13),
                   (0.70, 1.10)]})
    # The header behind the screen's top, and the roof's cross.
    header = top(np.array([(x, 0.155) for x in np.linspace(-0.50, 0.50, 7)]))
    header = header - d.normal(header) * 0.070
    car.add(tube(smooth_path(header, 0.08, 0.05), 0.0185, 10), "CageWhite", 60)
    for s in (1.0, -1.0):
        brace = top(np.array([(s * x, y) for x, y in ((0.46, 0.16), (0.0, 0.43), (-0.42, 0.70))]))
        brace = brace - d.normal(brace) * 0.072
        car.add(tube(brace, 0.0175, 10), "CageWhite", 60)

    blade = rounded([(0.52, 1.195), (0.66, 1.195), (0.655, 1.262), (0.615, 1.268)], 0.02)
    car.add(plate(blade, 0.012, ((0, 0, 0), (0, 1, 0), (0, 0, 1)), 0.004), "BlackPlastic", 40)
    whip = tube([(-0.22, 0.70, 1.19), (-0.22, 0.735, 1.30), (-0.22, 0.79, 1.42)],
                np.array([0.003, 0.002, 0.0012]), 6)
    car.add(whip, "Rubber", 60)
    scoop = []
    for y, w, h in ((0.20, 0.120, 0.052), (0.215, 0.128, 0.058), (0.30, 0.125, 0.056),
                    (0.42, 0.105, 0.036), (0.56, 0.075, 0.004)):
        base = top(np.array([(-0.0, y)]))[0][2] - 0.012
        scoop.append([(-0.0 + w * math.cos(a), y, base + (h + 0.012) * math.sin(a) ** 0.6)
                      for a in np.linspace(0.0, math.pi, 14)])
    car.add(loft(scoop), "Paint", 50, uv=swatch_uvs("base"))
    base = top(np.array([(0.0, 0.20)]))[0][2]
    car.add(fan([(0.106 * math.cos(a), 0.1985, base - 0.002 + 0.045 * math.sin(a) ** 0.6)
                 for a in np.linspace(0.0, math.pi, 14)], (0, -1, 0)), "DarkCavity")


# --- The cars -----------------------------------------------------------------------

DESIGNS = {"A": (DESIGN_A, build_design_a)}

# (design, livery) by car number.
CARS = {index: ("A", livery) for index, livery in enumerate(LIVERIES)}

# Modules beside this file that bring further designs, and their first car.
DESIGN_MODULES = (("RacewayCarB", 4), ("RacewayCarC", 8))
# Builds only these cars ("04" or "04,05") while working on one.
ONLY_ENVIRONMENT = "RACEWAY_CARS_ONLY"


def add_design_modules() -> None:
    """Each module's register(cars), given this one's names, answers with its
    designs (as in DESIGNS) and its list of (design, livery)."""
    toolkit = types.SimpleNamespace(**globals())
    for name, first in DESIGN_MODULES:
        path = Path(__file__).resolve().parent / f"{name}.py"
        if not path.is_file():
            continue
        spec = importlib.util.spec_from_file_location(name, path)
        module = importlib.util.module_from_spec(spec)
        sys.modules[name] = module
        spec.loader.exec_module(module)
        designs, entries = module.register(toolkit)
        DESIGNS.update(designs)
        CARS.update({first + k: entry for k, entry in enumerate(entries)})


def wanted_cars() -> dict:
    only = os.environ.get(ONLY_ENVIRONMENT, "")
    chosen = {int(n) for n in only.split(",") if n.strip()} or set(CARS)
    return {index: CARS[index] for index in sorted(chosen)}


def make_object(name: str, mesh, parent=None, location=(0.0, 0.0, 0.0), slots=(),
                materials=None):
    obj = bpy.data.objects.new(name, mesh)
    obj.location = location
    obj.parent = parent
    bpy.context.scene.collection.objects.link(obj)
    for slot, wanted in zip(obj.material_slots, slots):
        slot.link = "OBJECT"
        slot.material = materials[wanted]
    return obj


@dataclass
class DesignMeshes:
    body: tuple
    wheels: dict
    hubs: dict
    info: dict


def finished(assembly: Assembly, name: str) -> tuple:
    mesh, slots = assembly.finish(name)
    for _ in slots:
        mesh.materials.append(None)
    return mesh, slots


def turned_about(assembly: Assembly) -> Assembly:
    """The assembly turned half round the vertical: the other side's wheel."""
    half = np.array([-1.0, -1.0, 1.0])
    assembly.verts = [v * half for v in assembly.verts]
    assembly.normals = [n * half for n in assembly.normals]
    return assembly


def mirrored_across(assembly: Assembly) -> Assembly:
    flip = np.array([-1.0, 1.0, 1.0])
    assembly.verts = [v * flip for v in assembly.verts]
    assembly.faces = [f[:, ::-1] for f in assembly.faces]
    assembly.normals = [(n * flip).reshape(-1, 3, 3)[:, ::-1].reshape(-1, 3)
                        for n in assembly.normals]
    assembly.uvs = [u.reshape(-1, 3, 2)[:, ::-1].reshape(-1, 2) for u in assembly.uvs]
    return assembly


def build_design(name: str) -> DesignMeshes:
    design, body_of = DESIGNS[name]
    body, info = body_of(design)
    wheel_of = getattr(design, "wheel", None) or build_wheel
    wheel = wheel_of(design)
    counts = {"body": body.triangles(), "wheel": wheel.triangles(),
              "hub": build_hub(True).triangles()}
    counts["car"] = counts["body"] + 4 * (counts["wheel"] + counts["hub"])
    print(f"RacewayCars: design {name} triangles {counts}")
    by_material = {m: body.materials.count(m) for m in dict.fromkeys(body.materials)}
    print(f"RacewayCars: body {by_material}")
    return DesignMeshes(
        body=finished(body, f"Body{name}"),
        wheels={"L": finished(wheel, f"Wheel{name}L"),
                "R": finished(turned_about(wheel_of(design)), f"Wheel{name}R")},
        hubs={"FL": finished(build_hub(True), f"Hub{name}FL"),
              "FR": finished(mirrored_across(build_hub(True)), f"Hub{name}FR"),
              "RL": finished(build_hub(False), f"Hub{name}RL"),
              "RR": finished(mirrored_across(build_hub(False)), f"Hub{name}RR")},
        info=info)


def gltf_point(p):
    return [round(float(v), 4) + 0.0 for v in (p[0], p[2], -p[1])]


def place_car(index: int, livery: Livery, design: Design, meshes: DesignMeshes,
              materials: dict) -> None:
    suffix = f"{index:02d}"
    root = make_object(f"Car_{suffix}", None)
    root["racewayCar"] = {
        "design": design.name, "number": livery.number, "team": livery.team,
        "wheelRadius": design.wheel_radius,
        "wheelBase": design.rear_axle - design.front_axle,
        "trackFront": design.track_front, "trackRear": design.track_rear,
        "length": design.length, "width": design.width,
        **{key: [gltf_point(p) for p in points] for key, points in meshes.info.items()},
    }
    make_object(f"Body_{suffix}", meshes.body[0], root, slots=meshes.body[1],
                materials=materials)
    for corner in ("FL", "FR", "RL", "RR"):
        track = design.track_front if corner[0] == "F" else design.track_rear
        at = (track * (0.5 if corner[1] == "L" else -0.5),
              design.front_axle if corner[0] == "F" else design.rear_axle,
              design.wheel_radius)
        mesh, slots = meshes.wheels[corner[1]]
        make_object(f"Wheel{corner}_{suffix}", mesh, root, at, slots, materials)
        mesh, slots = meshes.hubs[corner]
        make_object(f"Hub{corner}_{suffix}", mesh, root, at, slots, materials)


# --- Export -------------------------------------------------------------------------


def mip_chain(level0: np.ndarray, kind: str) -> list:
    levels = [level0]
    while max(levels[-1].shape[:2]) > 1:
        above = levels[-1]
        h, w = max(above.shape[0] // 2, 1), max(above.shape[1] // 2, 1)
        fy, fx = above.shape[0] // h, above.shape[1] // w
        smaller = above[:h * fy, :w * fx].reshape(h, fy, w, fx, -1).mean(axis=(1, 3))
        if kind == "normal":
            smaller = unit(smaller)
        levels.append(smaller)
    return levels


def rgba8(level: np.ndarray, kind: str) -> np.ndarray:
    if kind == "albedo":
        level = srgb_from_linear(level)
    elif kind == "normal":
        level = level * 0.5 + 0.5
    rgb = np.rint(np.clip(level, 0.0, 1.0) * 255.0).astype(np.uint8)
    alpha = np.full(rgb.shape[:2] + (1,), 255, dtype=np.uint8)
    return np.ascontiguousarray(np.concatenate([rgb, alpha], axis=2))


def dds_file(levels: list) -> bytes:
    """The whole chain as an uncompressed .dds, which basisu takes as it is."""
    height, width = levels[0].shape[:2]
    header = struct.pack("<7I", 124, DDS_FLAGS, height, width, width * 4, 0,
                         len(levels)) + bytes(44)
    pixel_format = struct.pack("<2I4s5I", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    caps = struct.pack("<4I", DDS_CAPS, 0, 0, 0) + bytes(4)
    dx10 = struct.pack("<5I", DXGI_FORMAT_R8G8B8A8_UNORM, DDS_TEXTURE_2D, 0, 1, 0)
    return (b"DDS " + header + pixel_format + caps + dx10
            + b"".join(level.tobytes() for level in levels))


@cache
def basisu_executable() -> str:
    path = os.environ.get(BASISU_ENVIRONMENT, "")
    if not path or not Path(path).is_file():
        raise RuntimeError(
            f"RacewayCars.py encodes its textures with Basis Universal's basisu: set "
            f"{BASISU_ENVIRONMENT} to it (blender_export_assets does where it finds "
            f"one; cmake -P Tools/basisu/BuildBasisu.cmake builds it)")
    wanted = os.environ.get(BASISU_VERSION_ENVIRONMENT, "")
    if wanted:
        output = subprocess.run([path, "-version"], capture_output=True, text=True).stdout
        found = re.search(r"System v(\d+\.\d+\.\d+)", output)
        version = found.group(1) if found else "unknown"
        if version != wanted:
            raise RuntimeError(f"{path} is basisu {version}, not {wanted}")
    return path


def encode_ktx2(pixels: np.ndarray, kind: str) -> bytes:
    levels = [rgba8(level, kind) for level in mip_chain(pixels, kind)]
    with tempfile.TemporaryDirectory(prefix="raceway-basisu-") as directory:
        source, output = Path(directory) / "source.dds", Path(directory) / "texture.ktx2"
        source.write_bytes(dds_file(levels))
        result = subprocess.run(
            [basisu_executable(), "-ktx2", "-output_file", str(output),
             *BASISU_ARGUMENTS[kind], str(source)], capture_output=True, text=True)
        if result.returncode != 0 or not output.is_file():
            raise RuntimeError(f"basisu failed ({result.returncode}):\n{result.stdout}\n"
                               f"{result.stderr}")
        ktx2 = bytearray(output.read_bytes())
    written = struct.unpack_from("<I", ktx2, KTX2_LEVEL_COUNT_OFFSET)[0]
    if written != len(levels):
        raise RuntimeError(f"basisu wrote {written} levels of {len(levels)}")
    if kind == "normal":
        dfd = struct.unpack_from("<I", ktx2, KTX2_DFD_OFFSET)[0]
        if ktx2[dfd + DFD_COLOUR_MODEL] != KHR_DF_MODEL_UASTC:
            raise RuntimeError("basisu wrote no UASTC data format descriptor")
        ktx2[dfd + DFD_FIRST_CHANNEL] = (ktx2[dfd + DFD_FIRST_CHANNEL] & 0xF0) | UASTC_RRRG
    return bytes(ktx2)


def read_glb(path: Path) -> tuple:
    data = path.read_bytes()
    json_length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + json_length])
    offset = 20 + json_length
    length = struct.unpack_from("<I", data, offset)[0]
    return document, data[offset + 8:offset + 8 + length]


def write_glb(path: Path, document: dict, binary: bytes) -> None:
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary += b"\0" * (-len(binary) % 4)
    length = 12 + 8 + len(text) + 8 + len(binary)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, length)
                     + struct.pack("<II", len(text), 0x4E4F534A) + text
                     + struct.pack("<II", len(binary), 0x004E4942) + binary)


def share_accessors(document: dict, binary: bytes) -> None:
    """Points accessors holding the same bytes at one of them, so the cars
    of a design share their geometry even if the exporter wrote it anew."""
    first, same = {}, {}
    views = document["bufferViews"]
    for index, accessor in enumerate(document["accessors"]):
        view = views[accessor["bufferView"]]
        start = view.get("byteOffset", 0)
        key = (accessor["componentType"], accessor["type"], accessor["count"],
               accessor.get("byteOffset", 0),
               binary[start:start + view["byteLength"]])
        same[index] = first.setdefault(key, index)
    kept = {old: new for new, old in enumerate(sorted(set(same.values())))}
    for mesh in document["meshes"]:
        for primitive in mesh["primitives"]:
            primitive["indices"] = kept[same[primitive["indices"]]]
            primitive["attributes"] = {name: kept[same[a]] for name, a
                                       in primitive["attributes"].items()}
    document["accessors"] = [document["accessors"][old] for old in sorted(kept)]


def repack(document: dict, binary: bytes, images: dict) -> bytes:
    """The buffer with only what is used: accessors' views, and the KTX2
    data of each image in place of its JPEG."""
    views, packed, renumbered = [], bytearray(), {}

    def append(data: bytes, view: dict) -> int:
        packed.extend(b"\0" * (-len(packed) % 4))
        views.append(dict(view, buffer=0, byteOffset=len(packed), byteLength=len(data)))
        packed.extend(data)
        return len(views) - 1

    for accessor in document["accessors"]:
        old = accessor["bufferView"]
        if old not in renumbered:
            view = document["bufferViews"][old]
            start = view.get("byteOffset", 0)
            renumbered[old] = append(binary[start:start + view["byteLength"]], view)
        accessor["bufferView"] = renumbered[old]
    for index, image in enumerate(document["images"]):
        document["images"][index] = {
            "name": image["name"], "mimeType": "image/ktx2",
            "bufferView": append(images[image["name"]], {})}
    document["bufferViews"] = views
    return bytes(packed)


def finish_glb(path: Path) -> None:
    """Swaps every JPEG for a Basis Universal KTX2 image and shares the
    geometry of a design's cars."""
    document, binary = read_glb(path)
    names = {image["name"] for image in document["images"]}
    if names != set(KTX2_SOURCES):
        raise RuntimeError(f"images differ: {sorted(names ^ set(KTX2_SOURCES))}")
    images = {name: encode_ktx2(*KTX2_SOURCES[name]) for name in sorted(names)}
    share_accessors(document, binary)
    binary = repack(document, binary, images)
    for entry in document["textures"]:
        entry.setdefault("extensions", {})[BASISU_EXTENSION] = {"source": entry.pop("source")}
    for key in ("extensionsUsed", "extensionsRequired"):
        document.setdefault(key, []).append(BASISU_EXTENSION)
    document["buffers"][0]["byteLength"] = len(binary)
    write_glb(path, document, binary)


class RacewayExportHooks:
    ran = False

    def post_export_hook(self, export_settings):
        try:
            finish_glb(Path(export_settings["gltf_filepath"]))
            RacewayExportHooks.ran = True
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
    if exporting_in_this_run() and not RacewayExportHooks.ran:
        print("RacewayCars.py: the glTF exporter never ran its hook, so the .glb has no "
              "KTX2 images", file=sys.stderr)
        sys.stderr.flush()
        os._exit(1)


def register_export_hooks() -> None:
    """The exporter calls the hooks of every enabled add-on's module."""
    module = types.ModuleType(HOOK_MODULE)
    module.glTF2ExportUserExtension = RacewayExportHooks
    sys.modules[HOOK_MODULE] = module
    addons = bpy.context.preferences.addons
    if HOOK_MODULE not in addons:
        addons.new().module = HOOK_MODULE
    atexit.register(check_hooks_ran)


def main() -> None:
    if exporting_in_this_run():
        basisu_executable()
    add_design_modules()
    cars = wanted_cars()
    shared = make_shared_materials()
    for name in dict.fromkeys(design for design, _ in cars.values()):
        design = DESIGNS[name][0]
        meshes, atlas = build_design(name), Atlas(design)
        wear = bake_livery_wear(atlas)
        for index, (wearer, livery) in cars.items():
            if wearer != name:
                continue
            suffix = f"{index:02d}"
            albedo = texture(f"Livery_{suffix}", paint_car(livery, atlas), "albedo")
            own = make_car_materials(suffix, livery, albedo, wear)
            place_car(index, livery, design, meshes, {**shared, **own})
    register_export_hooks()


main()
