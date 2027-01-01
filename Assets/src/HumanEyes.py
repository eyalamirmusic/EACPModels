"""The eyes of HumanBase.py: eyeballs, lids that fit them, and what is wet.

MakeHuman's eyes are 31 mm wide, with the face built around them. fit_lids() brings the
lids, in every face shape alike, onto an eyeball of 24 mm and moves the eye joints to
its centre. It also gives the upper lid a crease and the inner corner its room.

  Eyes          Two balls of one mesh, turned by eye_l and eye_r. The iris lies in the
                middle of the texture with a radius of 0.15, flat: the renderer's eye
                shading adds the cornea's refraction.
  EyeWetLine    The tears along the lower lid.
  EyeOcclusion  A dark film over the eyeball, for the shade of the lids. The eyeball
                turns below it, so that the shade stays with the lids.
  Caruncle      The pink inner corner.

The last three are rooted in the lids and follow them in every face shape. All textures
are painted here, apart from the teeth and the tongue, which are MakeHuman's (CC0).

Lengths are in millimetres, around the eye's centre, unless a name says otherwise.
"""

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from HumanHead import Skin, lid_lines, shape_places, smoothstep, unit, write_shapes
from HumanSkin import Glb, as_srgb, encoded, islands

SEED = 77
SIDES = {"eye_l": (1, "Left"), "eye_r": (-1, "Right")}

BALL = 12.0
IRIS = 5.85
CORNEA = 8.3
IRIS_UV = 0.15
# How far the smaller ball's centre lies in front of the old one.
FORWARD = 3.9
SEGMENTS = 40
RINGS = (0, 6, 12, 17, 21, 24, 26, 28, 30, 32, 34.5, 38, 44, 52, 62, 74, 88, 104)

# The share of MakeHuman's blink that closes the eye without passing the lower lid.
BLINK = 0.87
# How far the eye turns in the eyeLook shapes, in degrees.
GAZE = 25
LID_GAP = 0.1
TEXTURE = 1024
PUPIL = 0.32

SHELL_COLUMNS, SHELL_ROWS = 28, 8
CARUNCLE_ROWS = 7

PLAIN = ("Eyes", "EyeWetLine", "EyeOcclusion", "Caruncle", "Teeth", "Tongue")
STOCK = {"Teeth": ("teeth/teeth_base/teeth.png", 512, 0.22),
         "Tongue": ("tongue/tongue01/tongue01_diffuse.png", 256, 0.35)}


def mix(a, b, t):
    t = np.asarray(t)[..., None]
    return np.asarray(a) * (1 - t) + np.asarray(b) * t


def bump(x, width):
    return np.exp(-(x / width) ** 2)


# ---- lids for a smaller eyeball ----------------------------------------------


def eye_linings(body, points, centres):
    """Of each eye, the vertices that line its socket, and those of them along the
    lids, where the socket's own texture island begins."""
    mesh = body.data
    flat = np.empty(len(mesh.loops) * 2, np.float32)
    mesh.uv_layers.active.data.foreach_get("uv", flat)
    numbers = islands(mesh, flat.reshape(-1, 2).astype(float))
    faces = [p.vertices[:] for p in mesh.polygons]
    middles = np.array([points[list(f)].mean(axis=0) for f in faces])
    found = {}

    for name, centre in centres.items():
        away = np.linalg.norm(middles - centre, axis=1)
        own = [n for n in np.unique(numbers[away < 20])
               if away[numbers == n].max() < 22]
        inside = np.isin(numbers, own)
        lining = {v for f, chosen in zip(faces, inside) if chosen for v in f}
        others = {v for f, chosen in zip(faces, inside) if not chosen for v in f}
        found[name] = (np.array(sorted(lining - others)),
                       np.array(sorted(lining & others)))

        if len(found[name][1]) < 20:
            raise RuntimeError("The lids' inner edge was not found")

    return found


def onto_ball(p, side):
    """Moves points near an eye from the old ball onto the new one. It depends on the
    place alone, so the lids slide over the new ball in every shape."""
    across, up = p[:, 0] * side, p[:, 2]
    radius = np.hypot(across, up)
    # Close to how far the smaller ball falls back behind the old one, without its edge.
    push = (2.1 + 1.5 * smoothstep(-9, 9, across)) * (1 - np.exp(-(radius / 10.5) ** 4))
    fade = 1 - smoothstep(7, 19, abs(up))
    fade *= np.where(across < 0, 1 - smoothstep(13, 21, -across),
                     1 - smoothstep(13, 27, across))
    fade *= 1 - smoothstep(4, 14, p[:, 1])
    moved = p.copy()
    moved[:, 1] += push * fade
    front = 1 - smoothstep(-4, 4, p[:, 1])
    moved[:, 0] -= side * 2.6 * front * bump(up + 1.5, 7) * np.where(
        across < -11.5, bump(across + 11.5, 4.5), bump(across + 11.5, 4))
    moved[:, 2] += 0.9 * front * bump(up - 4, 4) * bump(across - 0.5, 9)
    return moved


def gaze(shape, word, side):
    """Where the eye looks in the face shape that goes with it, in degrees: to her
    left, and up."""
    return {f"eyeLookUp{word}": (0, GAZE), f"eyeLookDown{word}": (0, -GAZE),
            f"eyeLookIn{word}": (-GAZE * side, 0),
            f"eyeLookOut{word}": (GAZE * side, 0)}.get(shape, (0, 0))


def clear_of_ball(p):
    """Lifts the lids off the eyeball in the face at rest. Around the ball's centre."""
    ball, reach = ball_radius(off_axis(p, (0, 0))), np.linalg.norm(p, axis=1)
    return p + unit(p) * (np.maximum(ball + LID_GAP - reach, 0)
                          * (reach > ball))[:, None]


def clear_on_the_way(p, rest, turn, depth):
    """Lifts the lids off the eyeball all the way from the face at rest to a shape: a
    lid that only ends well would still meet the cornea before it gets there. The
    skin nearby comes along, which keeps the lids smooth and as thick as they were.
    What lies less than depth over the ball at rest is the lids' inner side, which may
    sink in."""
    over = np.linalg.norm(rest, axis=1) - ball_radius(off_axis(rest, (0, 0)))
    lids = smoothstep(depth - 0.05, depth + 0.1, over)
    out, lift = unit(p), np.zeros(len(p))

    for part in (1.0, 0.8, 0.65, 0.5, 0.4) * 2:
        at = rest + (p + out * lift[:, None] - rest) * part
        needed = ball_radius(off_axis(at, np.array(turn) * part)) + (
            0.03 + 0.12 * smoothstep(0.5, 1, part))
        lift += np.maximum(needed - np.linalg.norm(at, axis=1), 0) * lids / part

    lifted = np.flatnonzero(lift)

    if lifted.size:
        away = np.linalg.norm(p[:, None] - p[None, lifted], axis=2)
        lift = (lift[lifted] * bump(away, 3.5)).max(axis=1)
    return p + out * lift[:, None]


def off_axis(p, turn):
    left, up = np.radians(turn)
    axis = np.array((np.sin(left) * np.cos(up), -np.cos(left) * np.cos(up),
                     np.sin(up)))
    return np.arccos(np.clip(unit(p) @ axis, -1, 1))


def crease(p, side, margin):
    """The fold of the upper lid: a groove that follows the lid's edge, and the skin
    above it hanging over. margin gives the height of the lid's edge."""
    across = p[:, 0] * side
    height = np.interp(across, (-13, -7, 0, 8, 14), (1.9, 2.9, 3.3, 3.1, 2.6))
    above = p[:, 2] - margin(p[:, 0]) - height
    along = smoothstep(-14, -8, across) * (1 - smoothstep(11, 17, across))
    along *= 1 - smoothstep(-6, 0, p[:, 1])
    step = np.zeros_like(p)
    step[:, 1] = along * (0.8 * bump(above, 0.62) - 0.75 * bump(above - 1.5, 1.1))
    step[:, 2] = along * -0.75 * bump(above - 1.2, 1.1)
    return step


def fit_lids(body, rig):
    """Returns the vertices along the inner edge of each eye's lids."""
    places = {n: p * 1000 for n, p in shape_places(body).items()}
    bones = rig.data.bones
    centres = {name: np.array(bones[name].head_local) * 1000 for name in SIDES}
    linings = eye_linings(body, places["Basis"], centres)

    for name, (side, word) in SIDES.items():
        centre, (lining, edge) = centres[name], linings[name]
        near = np.flatnonzero(
            np.linalg.norm(places["Basis"] - centre, axis=1) < 42)
        rest = places["Basis"][near] - centre
        forward = np.array((0, -FORWARD, 0))
        upper = edge[places["Basis"][edge][:, 2] > centre[2] - 1]
        line = onto_ball(places["Basis"][upper] - centre, side)
        line = line[np.argsort(line[:, 0])]
        fold = crease(onto_ball(rest, side), side,
                      lambda x: np.interp(x, line[:, 0], line[:, 2]) - 0.4)

        for shape, points in places.items():
            p = points[near] - centre

            if shape == f"eyeBlink{word}":
                p = rest + (p - rest) * BLINK

            kept = {f"eyeBlink{word}": 0.25, f"eyeLookDown{word}": 0.5}.get(shape, 1)
            p = onto_ball(p, side) + fold * kept - forward

            if shape == "Basis":
                settled = clear_of_ball(p)
                step = settled - p

            p = p + step

            if shape.startswith("eye") and shape.endswith(word):
                p = clear_on_the_way(p, settled, gaze(shape, word, side),
                                     0.55 if "Blink" in shape else 0.05)

            points[near] = p + forward + centre
            arm = points[lining] - centre - forward
            reach = np.linalg.norm(arm, axis=1, keepdims=True)
            points[lining] = centre + forward + arm * np.minimum(1, 8.5 / reach)

    places = {n: p / 1000 for n, p in places.items()}
    body.shape_key_clear()
    body.data.vertices.foreach_set("co", places["Basis"].astype(np.float32).ravel())
    write_shapes(body, places)
    move_joints(rig)
    return {name: edge for name, (_, edge) in linings.items()}


def move_joints(rig):
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")

    for name in SIDES:
        bone = rig.data.edit_bones[name]
        step = Vector((0, -FORWARD / 1000, 0))
        bone.head, bone.tail = bone.head + step, bone.tail + step

    bpy.ops.object.mode_set(mode="OBJECT")


# ---- the eyeballs ------------------------------------------------------------


def ball_radius(angle):
    """From the centre to the surface, at an angle from the pupil: the white's sphere,
    and the cornea's tighter one rising out of it."""
    depth = np.sqrt(BALL ** 2 - IRIS ** 2) - np.sqrt(CORNEA ** 2 - IRIS ** 2)
    inside = CORNEA ** 2 - (depth * np.sin(angle)) ** 2
    cornea = depth * np.cos(angle) + np.sqrt(inside)
    soft = 0.09
    return BALL + soft * np.logaddexp(0, (cornea - BALL) / soft)


def build_balls(rig):
    angles, edge = np.radians(RINGS), np.arcsin(IRIS / BALL)
    turns = 2 * np.pi * np.arange(SEGMENTS) / SEGMENTS
    angle = np.append(np.repeat(angles[1:], SEGMENTS), 0)
    turn = np.append(np.tile(turns, len(angles) - 1), 0)
    radius = ball_radius(angle)[:, None] / 1000
    ball = radius * np.stack([np.sin(angle) * np.cos(turn), -np.cos(angle),
                              np.sin(angle) * np.sin(turn)], axis=1)
    reach = IRIS_UV * angle / edge
    uvs = 0.5 + np.stack([np.cos(turn), np.sin(turn)], axis=1) * np.minimum(
        reach, 0.499)[:, None]
    last, faces = len(ball) - 1, []

    for i in range(SEGMENTS):
        j = (i + 1) % SEGMENTS
        faces.append((last, i, j))
        faces += [(a + i, a + SEGMENTS + i, a + SEGMENTS + j, a + j)
                  for a in range(0, last - SEGMENTS, SEGMENTS)]

    points = np.concatenate([ball + np.array(rig.data.bones[n].head_local)
                             for n in SIDES])
    faces += [tuple(v + len(ball) for v in f) for f in faces]
    thing = new_mesh("Eyes", points, faces, np.tile(uvs, (2, 1)))
    owners = np.repeat(list(SIDES), len(ball))
    return thing, owners


def new_mesh(name, points, faces, uvs):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points.tolist(), [], faces)
    corners = np.array([loop.vertex_index for loop in mesh.loops])
    mesh.uv_layers.new(name="UVMap").data.foreach_set(
        "uv", uvs[corners].astype(np.float32).ravel())
    thing = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(thing)
    return thing


# ---- what follows the lids ---------------------------------------------------


class Roots:
    """Points on the skin that stay with it in every shape."""

    def __init__(self, skin, points):
        found = [skin.nearest(p) for p in points]
        self.skin = skin
        self.corners = skin.triangles[[f[2] for f in found]]
        self.shares = np.array([skin.shares(f[2], f[0]) for f in found])

    def places(self, shape):
        return np.einsum("pc,pcv->pv", self.shares,
                         self.skin.places[shape][self.corners])


def build_grids(name, grids):
    """One mesh of a grid for each eye. A grid is, for every shape, its points by
    column, from -X to +X, and by row, from the top down."""
    faces, uvs, first = [], [], 0

    for grid in grids:
        columns, rows = grid["Basis"].shape[:2]
        at = first + np.arange(columns * rows).reshape(columns, rows)
        faces += [tuple(int(v) for v in (at[i, j], at[i, j + 1], at[i + 1, j + 1],
                                         at[i + 1, j]))
                  for i in range(columns - 1) for j in range(rows - 1)]
        uvs += [(i / (columns - 1), 1 - j / (rows - 1))
                for i in range(columns) for j in range(rows)]
        first += columns * rows

    whole = {shape: np.concatenate([g[shape].reshape(-1, 3) for g in grids])
             for shape in grids[0]}
    rest = whole["Basis"]
    thing = new_mesh(name, rest, faces, np.array(uvs))
    write_shapes(thing, {s: p for s, p in whole.items()
                         if s == "Basis" or abs(p - rest).max() > 2e-5})
    return thing


def resampled(line, count):
    line = line[np.argsort(line[:, 0])]
    steps = np.linspace(0, len(line) - 1, count)
    return np.stack([np.interp(steps, np.arange(len(line)), line[:, k])
                     for k in range(3)], axis=1)


def wet_line(skin, lower, centre, word):
    """From the top of the lower lid over to the eyeball, as tears lie there. A blink
    draws it in between the lids."""
    roots, grid = Roots(skin, resampled(lower, 36)), {}
    rise = np.array((0, 0, 0.00042))

    for shape in skin.places:
        lid = roots.places(shape) - centre
        across = abs(lid[:, :1]) * 1000
        touch = BALL + 0.08 + 0.45 * (1 - smoothstep(4, 7, across))
        ball = unit(lid + rise) * touch / 1000
        start = unit(lid) * np.maximum(
            np.linalg.norm(lid, axis=1, keepdims=True) - 0.00012, touch / 1000)
        middle = (start + ball) / 2 + rise * 0.12
        under = start - rise * 0.5
        rows = np.stack([ball, middle, start, under], axis=1)

        if shape == f"eyeBlink{word}":
            rows = 0.955 * (rows - rise)

        grid[shape] = rows + centre

    return grid


def occlusion(skin, upper, lower, centre, word):
    """Just over the eyeball, from under the upper lid to under the lower one. It keeps
    clear of the cornea wherever the eye turns."""
    top, bottom = (Roots(skin, resampled(line, SHELL_COLUMNS))
                   for line in (upper, lower))
    down, grid = np.linspace(-0.1, 1.06, SHELL_ROWS)[None, :, None], {}

    for shape in skin.places:
        a, b = ((r.places(shape) - centre)[:, None] for r in (top, bottom))
        lids = np.minimum(*(np.linalg.norm(x, axis=2, keepdims=True) for x in (a, b)))
        ahead = unit(unit(a) * (1 - down) + unit(b) * down)
        across = abs(ahead[..., :1]) * BALL
        radius = BALL + 0.12 + 1.08 * (1 - smoothstep(7.5, 10.8, across))

        if shape == f"eyeBlink{word}":
            radius = np.minimum(radius, np.maximum(lids * 1000 - 0.6, BALL + 0.05))

        grid[shape] = centre + ahead * radius / 1000

    return grid


def caruncle(skin, edge, side, centre):
    """A small mound between the lids, where they meet beside the nose."""
    rest = skin.places["Basis"][edge] - centre
    across = rest[:, 0] * side * 1000
    corner = edge[np.argmin(across)]
    tip = skin.places["Basis"][corner] - centre
    upper = edge[(rest[:, 2] >= tip[2]) & (edge != corner)]
    lower = edge[(rest[:, 2] < tip[2]) & (edge != corner)]
    start = across.min()
    steps = np.linspace(0, 5.2, 9)
    grid = {}

    def line(points, chosen):
        chain = np.concatenate([[corner], chosen])
        order = chain[np.argsort(skin.places["Basis"][chain][:, 0] * side)]
        at = (skin.places["Basis"][order] - centre)[:, 0] * side * 1000 - start
        return np.stack([np.interp(steps, at, points[order, k]) for k in range(3)],
                        axis=1)

    down = np.linspace(0, 1, CARUNCLE_ROWS)[None, :, None]
    mound = np.interp(steps, (0, 1.2, 2.6, 4.0, 5.2), (0.6, 1.7, 1.9, 1.1, -1.2))
    lumps = 1 + 0.06 * np.random.default_rng(SEED).normal(
        size=(len(steps), CARUNCLE_ROWS))

    for shape in skin.places:
        points = skin.places[shape]
        a, b = line(points, upper)[:, None], line(points, lower)[:, None]
        place = a * (1 - down) + b * down
        swell = np.sin(np.pi * down[..., 0]) ** 0.6 * mound[:, None] * lumps
        place[..., 1] -= swell / 1000
        grid[shape] = place if side > 0 else place[::-1]

    return grid


def build_wet_parts(body, weights, eyes, edges, rig):
    skin = Skin(body, weights)
    ball = BVHTree.FromPolygons([v.co for v in eyes.data.vertices],
                                [p.vertices for p in eyes.data.polygons])
    grids = {"EyeWetLine": [], "EyeOcclusion": [], "Caruncle": []}

    for name, (side, word) in SIDES.items():
        centre = rig.data.bones[name].head_local
        upper, lower = lid_lines(skin, ball, centre)
        centre = np.array(centre)
        grids["EyeWetLine"].append(wet_line(skin, lower, centre, word))
        grids["EyeOcclusion"].append(occlusion(skin, upper, lower, centre, word))
        grids["Caruncle"].append(caruncle(skin, edges[name], side, centre))

    return {name: build_grids(name, grid) for name, grid in grids.items()}


# ---- the eyeball's texture ---------------------------------------------------


def smooth_noise(random, shape, widths):
    """Noise of about unit strength that wraps around, as wide as asked along each
    axis."""
    noise = np.fft.fft2(random.normal(size=shape))

    for axis, width in enumerate(widths):
        turn = np.fft.fftfreq(shape[axis])
        filtered = np.exp(-2 * (np.pi * turn * width) ** 2)
        noise *= filtered[:, None] if axis == 0 else filtered[None]

    noise = np.fft.ifft2(noise).real
    return noise / noise.std()


def sampled(field, rows, columns):
    """Reads a field between its samples. Columns wrap around."""
    rows = np.clip(rows, 0, field.shape[0] - 1.001)
    r, c = np.floor(rows).astype(int), np.floor(columns).astype(int)
    v, u = rows - r, columns - c
    c0, c1 = c % field.shape[1], (c + 1) % field.shape[1]
    return ((field[r, c0] * (1 - u) + field[r, c1] * u) * (1 - v)
            + (field[r + 1, c0] * (1 - u) + field[r + 1, c1] * u) * v)


def paint_iris(random, out, turn):
    """out goes from 0 at the centre to 1 at the iris's edge."""
    size = (96, 1440)
    around = (turn / (2 * np.pi)) % 1 * size[1]
    along = out / 1.25 * size[0]

    def field(across, length):
        return smooth_noise(random, size, (length, across))

    bend = sampled(field(28, 14), along, around) * 5
    fine = sampled(field(1.5, 11), along, around + bend)
    broad = sampled(field(5.5, 18), along, around + bend)
    patches = sampled(field(60, 16), along, around)
    edge = sampled(field(11, 40), np.full_like(along, 40), around)
    ring = 0.53 + 0.028 * edge

    fibres = 0.55 * np.tanh(fine) + 0.45 * np.tanh(broad)
    outer = mix((0.130, 0.069, 0.026), (0.092, 0.060, 0.026), 0.5 + 0.3 * patches)
    inner = mix((0.165, 0.070, 0.023), (0.120, 0.048, 0.016), 0.5 + 0.3 * patches)
    colour = mix(inner, outer, smoothstep(-0.08, 0.16, out - ring))
    colour *= np.exp(fibres * 0.72)[..., None]
    light = np.clip(fine - 0.9, 0, 1.5) * smoothstep(0.45, 0.65, out)
    colour = mix(colour, (0.27, 0.175, 0.080), np.clip(light * 0.5, 0, 0.6))
    frill = bump(out - ring, 0.045) * (0.6 + 0.4 * np.tanh(fine))
    colour = mix(colour, (0.27, 0.155, 0.062), 0.42 * frill)
    pits = smoothstep(1.15, 2.1, sampled(field(13, 7), along, around))
    colour *= 1 - 0.55 * (pits * bump(out - ring - 0.13, 0.11))[..., None]
    furrows = bump(out - 0.80 - 0.02 * edge, 0.018) + bump(
        out - 0.70 - 0.02 * edge, 0.014)
    colour *= 1 - 0.15 * furrows[..., None]
    colour *= (1 - 0.66 * smoothstep(0.80, 0.98, out))[..., None]
    ruff = PUPIL + 0.010 * np.tanh(sampled(field(7, 40), np.full_like(along, 30),
                                           around))
    colour *= (0.45 + 0.55 * smoothstep(0.0, 0.10, out - ruff))[..., None]
    return mix((0.0025, 0.002, 0.002), colour, smoothstep(-0.012, 0.022, out - ruff))


def draw_veins(random, size):
    """Thin vessels that come in from the corners and branch on their way."""
    sheet = np.zeros((size, size))
    near = np.arange(-4, 5)
    walks = []

    for _ in range(46):
        turn = random.choice((0, np.pi)) + random.normal(0, 0.6)
        start = 0.5 + 0.44 * np.array((np.cos(turn), np.sin(turn)))
        walks.append((start, turn + np.pi + random.normal(0, 0.25),
                      random.uniform(0.6, 1.35), random.uniform(0.35, 1.0), 0))

    while walks:
        place, heading, width, strength, depth = walks.pop()
        curl = 0.0
        stop = random.uniform(0.17, 0.26)

        for _ in range(int(random.uniform(200, 620))):
            away = place - 0.5
            reach = np.hypot(*away)

            if reach < stop or reach > 0.5:
                break

            curl = 0.93 * curl + random.normal(0, 0.019)
            inward = np.arctan2(-away[1], -away[0]) - heading
            heading += curl + 0.022 * np.sin(inward)
            place = place + 0.75 / size * np.array((np.cos(heading), np.sin(heading)))
            x, y = place * size - 0.5
            i, j = int(round(x)), int(round(y))

            if min(i, j) < 4 or max(i, j) > size - 5:
                break

            fade = strength * smoothstep(stop, stop + 0.07, reach)
            dot = fade * np.exp(-((near[None] + i - x) ** 2
                                  + (near[:, None] + j - y) ** 2) / width ** 2)
            part = sheet[j - 4:j + 5, i - 4:i + 5]
            np.maximum(part, dot, out=part)

            if depth < 2 and random.uniform() < 0.008:
                walks.append((place, heading + random.choice((-1, 1))
                              * random.uniform(0.3, 0.9), width * 0.75,
                              strength * 0.75, depth + 1))

    return sheet


def paint_eye():
    random = np.random.default_rng(SEED)
    middle = (np.arange(TEXTURE) + 0.5) / TEXTURE - 0.5
    x, y = np.meshgrid(middle, middle)
    reach, turn = np.hypot(x, y), np.arctan2(y, x)
    out = reach / IRIS_UV

    cloud = smooth_noise(random, x.shape, (38, 38))
    fleck = smooth_noise(random, x.shape, (7, 7))
    white = mix((0.66, 0.595, 0.53), (0.63, 0.54, 0.45), 0.5 + 0.22 * cloud)
    white *= (1 + 0.012 * fleck)[..., None]
    corner = smoothstep(0.18, 0.37, abs(x) + 0.25 * abs(y))
    white = mix(white, (0.60, 0.33, 0.27), 0.45 * corner + 0.05 * np.clip(cloud, 0, 1))
    veins = draw_veins(random, TEXTURE) * (0.55 + 0.50 * corner)
    white = white * np.exp(-veins[..., None] * np.array((0.28, 1.15, 1.05)))
    white *= (1 - 0.20 * bump(np.maximum(out - 1.0, 0), 0.16))[..., None]

    iris = paint_iris(random, np.minimum(out, 1.24), turn)
    return mix(iris, white, smoothstep(0.91, 1.10, out))


def shade_film():
    """How dark the lids make the eyeball: most below the upper lid and in the
    corners."""
    u, v = np.meshgrid((np.arange(128) + 0.5) / 128, (np.arange(64) + 0.5) / 64)
    down = 1.16 * (1 - v) - 0.1
    top = 0.72 * np.exp(-np.maximum(down, 0) / 0.19) + 0.12 * np.exp(-down / 0.5)
    low = 0.30 * np.exp(-np.maximum(1 - down, 0) / 0.07)
    ends = 0.62 * np.exp(-np.minimum(u, 1 - u) / 0.055)
    alpha = 1 - (1 - top) * (1 - low) * (1 - ends)
    colour = np.broadcast_to(as_srgb(np.array((0.075, 0.022, 0.015))), (*u.shape, 3))
    return np.concatenate([colour, alpha[..., None]], axis=2)


def tear_film():
    v = (np.arange(32) + 0.5) / 32
    alpha = 0.75 * smoothstep(0, 0.34, v) * (1 - smoothstep(0.72, 1, v))
    alpha = np.repeat(alpha[:, None], 8, axis=1)
    colour = mix(np.array((0.46, 0.25, 0.20)), np.array((0.55, 0.44, 0.39)), v)
    colour = np.broadcast_to(as_srgb(colour)[:, None], (32, 8, 3))
    return np.concatenate([colour, alpha[..., None]], axis=2)


def stock_picture(path, side):
    image = bpy.data.images.load(str(path))
    image.scale(side, side)
    flat = np.empty(side * side * image.channels, np.float32)
    image.pixels.foreach_get(flat)
    bpy.data.images.remove(image)
    return flat.reshape(side, side, -1)[..., :3]


def paint_eyes(assets, folder):
    maps = {"Eyes": encoded("eye_colour", as_srgb(paint_eye()), folder, 93),
            "EyeOcclusion": encoded("eye_shade", shade_film(), folder, None),
            "EyeWetLine": encoded("eye_tears", tear_film(), folder, None)}

    for name, (path, side, _) in STOCK.items():
        maps[name] = encoded(name.lower(), stock_picture(assets / path, side),
                             folder, 88)

    for name, data in maps.items():
        print(f"# eye map {name}: {len(data)} bytes")

    return maps


def finish_eyes(path, maps):
    """Puts the maps and what Blender cannot write on the surfaces made here."""
    file = Glb(path)
    surfaces = {m["name"]: m for m in file.document["materials"]}

    def dress(name, roughness, **more):
        material = surfaces[name]
        finish = {"metallicFactor": 0, "roughnessFactor": roughness} | more

        if name in maps:
            texture = file.texture(f"{name.lower()}_colour", maps[name])
            finish["baseColorTexture"] = {"index": texture}

        material["pbrMetallicRoughness"] = finish
        return material

    def wet(material, strength=1.0, roughness=0.02):
        file.extend(material, "KHR_materials_clearcoat", {
            "clearcoatFactor": strength, "clearcoatRoughnessFactor": roughness})

    eye = dress("Eyes", 0.45)
    eye["extras"] = {"surfaceModel": "eye", "eyeIrisRadius": IRIS_UV}
    file.extend(eye, "KHR_materials_ior", {"ior": 1.376})
    wet(eye)

    shade = dress("EyeOcclusion", 1.0)
    shade["alphaMode"] = "BLEND"
    file.extend(shade, "KHR_materials_specular", {"specularFactor": 0.0})

    tears = dress("EyeWetLine", 0.06)
    tears["alphaMode"] = "BLEND"
    wet(tears)

    pink = dress("Caruncle", 0.4, baseColorFactor=[0.62, 0.27, 0.22, 1])
    pink["extras"] = {"surfaceModel": "skin",
                      "skinScatterRadius": [0.001835, 0.000685, 0.00034]}
    wet(pink, 0.5, 0.15)

    for name, (_, _, roughness) in STOCK.items():
        dress(name, roughness)

    file.write()
