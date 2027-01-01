"""The close-up parts of HumanBase.py: a finer head, thinner teeth, brows and lashes.

The body arrives as MakeHuman's quads. refine() takes one Catmull-Clark step over
the head, neck and shoulders, on every face shape alike, and splits only the faces
that are large enough to show as facets. It fades out below the shoulders, and the
faces around it take the new edge points in, so the mesh has no crack.

Each brow hair and lash is a tapering ribbon rooted in one triangle of the skin. It
moves with that triangle in every face shape: brow hairs turn with the skin below
them, lashes turn with their lid around the eyeball.
"""

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

TEETH_TRIANGLES = 4500
SEED = 20

# Across the brow from the nose outward: distance from the middle of the face, height
# over the centre of the eye, and half the brow's width, in millimetres.
BROW = ((10.5, 11.6, 2.3), (16, 12.6, 3.3), (25, 14.3, 3.2), (35, 15.6, 2.5),
        (43, 15.1, 1.8), (50, 12.6, 1.2), (56, 9.2, 0.6))
BROW_HAIRS = 400
UPPER_LASHES = 130
LOWER_LASHES = 38


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def shape_places(thing):
    """The vertex positions of every shape of a mesh, by name, the neutral first."""
    keys = thing.data.shape_keys
    sources = {k.name: k.data for k in keys.key_blocks} if keys else {
        "Basis": thing.data.vertices}
    places = {}

    for name, source in sources.items():
        flat = np.empty(len(source) * 3, np.float32)
        source.foreach_get("co", flat)
        places[name] = flat.reshape(-1, 3).astype(float)

    return places


def write_shapes(thing, places):
    for name, points in places.items():
        key = thing.shape_key_add(name=name, from_mix=False)
        key.data.foreach_set("co", points.astype(np.float32).ravel())
        key.value = 0.0


# ---- the mouth at rest -------------------------------------------------------


def lip_gap(body, points, eye, behind):
    """Across the mouth: x, the height of the line between the lips, and how far
    they are apart. Behind: how deep behind the lips there has to be nothing, or none
    to look all the way into the mouth."""
    tree = BVHTree.FromPolygons(points.tolist(), [p.vertices for p in body.data.polygons])
    across, heights = np.linspace(-0.032, 0.032, 81), np.linspace(-0.08, -0.047, 250)
    middle, gap = np.full(len(across), np.nan), np.zeros(len(across))

    for i, x in enumerate(across):
        hits = (tree.ray_cast(Vector((x, -0.4, eye.z + h)), Vector((0, 1, 0)))[0]
                for h in heights)
        depth = np.array([hit.y if hit else 1.0 for hit in hits])
        open_at = heights[depth > (eye.y if behind is None else
                                   nearby_lowest(depth, 20) + behind)]

        if open_at.size and np.ptp(open_at) < 0.004:
            middle[i] = eye.z + (open_at[0] + open_at[-1]) / 2
            gap[i] = open_at[-1] - open_at[0] + 0.0002

    seen = gap > 0
    return across, np.interp(across, across[seen], middle[seen]), gap


def nearby_lowest(values, reach):
    """The larger of the lowest values on either side, as the front of a slit."""
    padded = np.pad(values, reach, mode="edge")
    windows = np.lib.stride_tricks.sliding_window_view(padded, reach + 1)
    return np.maximum(windows[:len(values)].min(axis=1),
                      windows[reach:].min(axis=1))


def close_lips(body, rig, behind=None):
    """MakeHuman's lips stay apart toward the corners. This brings them together, by
    the same small step in every face shape."""
    places = shape_places(body)
    points, eye = places["Basis"], rig.data.bones["eye_l"].head_local
    across, middle, gap = lip_gap(body, points, eye, behind)
    x, away = points[:, 0], points[:, 2] - np.interp(points[:, 0], across, middle)
    half = np.interp(x, across, gap) / 2
    near = np.exp(-(np.maximum(abs(away) - half, 0) / 0.0045) ** 2)
    near *= 1 - smoothstep(-0.105, -0.09, points[:, 1])
    step = np.zeros_like(points)
    step[:, 2] = -np.sign(away) * np.minimum(abs(away), half) * 1.3 * near
    body.shape_key_clear()
    body.data.vertices.foreach_set("co", (points + step).astype(np.float32).ravel())
    write_shapes(body, {name: p + step for name, p in places.items()})


# ---- the finer head ----------------------------------------------------------


class Quads:
    """The quads of a mesh, and one Catmull-Clark step over its vertices."""

    def __init__(self, mesh):
        self.count = len(mesh.vertices)
        self.faces = np.array([p.vertices[:] for p in mesh.polygons])
        sides = np.stack([self.faces, np.roll(self.faces, -1, axis=1)], axis=2)
        self.edges, side_edges, uses = np.unique(
            np.sort(sides.reshape(-1, 2), axis=1), axis=0, return_inverse=True,
            return_counts=True)
        self.face_edges = side_edges.reshape(-1, 4)
        self.inner = uses == 2

    def spread(self, size, index, values):
        total = np.zeros((size, values.shape[1]))
        np.add.at(total, index, values)
        return total

    def split(self, values, smooth):
        """The vertex, edge and face points, where smooth goes from 0, the mesh as
        it was, to 1, the Catmull-Clark surface."""
        middles = values[self.edges].mean(axis=1)
        centres = values[self.faces].mean(axis=1)

        around = self.spread(len(self.edges), self.face_edges.ravel(),
                             np.repeat(centres, 4, axis=0))
        edges = np.where(self.inner[:, None], middles / 2 + around / 4, middles)
        vertices = self.smoothed(values, middles, centres)

        at_edges = smooth[self.edges].mean(axis=1)[:, None]
        return (values + (vertices - values) * smooth[:, None],
                middles + (edges - middles) * at_edges, centres)

    def smoothed(self, values, middles, centres):
        ones = np.ones((self.faces.size, 1))
        faces = self.spread(self.count, self.faces.ravel(), ones)
        ends = self.edges.ravel()
        degree = self.spread(self.count, ends, np.ones((ends.size, 1)))
        centre = self.spread(self.count, self.faces.ravel(),
                             np.repeat(centres, 4, axis=0)) / faces
        middle = self.spread(self.count, ends, np.repeat(middles, 2, axis=0)) / degree
        inside = (centre + 2 * middle + (degree - 3) * values) / degree

        rim = self.edges[~self.inner].ravel()
        rims = self.spread(self.count, rim, np.ones((rim.size, 1)))[:, 0]
        beside = self.spread(self.count, rim,
                             np.repeat(middles[~self.inner], 2, axis=0)) / 2
        edge = (values + beside) / 2
        return np.where((rims == 0)[:, None], inside,
                        np.where((rims == 2)[:, None], edge, values))


def enclosed(quads, points, faces):
    """Whether each face is inside the mouth, the nose or another cavity: skin
    close by in every direction."""
    tree = BVHTree.FromPolygons(points.tolist(), quads.faces.tolist())
    inside = np.zeros(len(quads.faces), bool)

    for i in faces:
        a, b, c, d = points[quads.faces[i]]
        normal, along = unit(np.cross(c - a, d - b)), unit(b - a)
        start = Vector((a + b + c + d) / 4 + normal * 1e-4)
        sides = (along, -along, np.cross(normal, along), np.cross(along, normal))
        inside[i] = all(tree.ray_cast(start, Vector(normal + side * slant), 0.09)[0]
                        for side in sides for slant in (0, 0.8, 1.8))

    return inside


def chosen_faces(quads, points, smooth, neck):
    corners = points[quads.faces]
    longest = np.linalg.norm(corners - np.roll(corners, 1, axis=1), axis=2).max(axis=1)
    height = corners[:, :, 2].mean(axis=1)
    limit = np.where(height > neck, 0.0036, 0.0085)
    chosen = (longest > limit) & (smooth[quads.faces].min(axis=1) > 0.5)
    chosen &= ~enclosed(quads, points, np.flatnonzero(chosen))

    while True:
        surrounded = ~chosen & (split_sides(quads, chosen).sum(axis=1) >= 3)

        if not surrounded.any():
            return chosen

        chosen |= surrounded


def split_sides(quads, chosen):
    split = np.zeros(len(quads.edges), bool)
    split[quads.face_edges[chosen]] = True
    return split[quads.face_edges]


# How a quad is cut when it is split, or when one, two adjacent or two opposite sides
# of it are. A digit is a corner, a letter the middle of the side after corner 0, 1, 2
# or 3, and x the middle of the face. No piece has a split side as its long edge, which
# would leave a sliver there.
CUTS = {
    "": ("0123",),
    "a": ("0a3", "a12", "a23"),
    "ab": ("a1b", "0a3", "ab3", "b23"),
    "ac": ("0ac3", "a12c"),
    "abcd": ("0axd", "1bxa", "2cxb", "3dxc"),
}


def cut_of(sides):
    """The cut for these split sides, and how far to turn the quad to match it."""
    for turn in range(4):
        name = "".join("abcd"[i] for i in range(4) if sides[(i + turn) % 4])

        if name in CUTS:
            return CUTS[name], turn

    raise RuntimeError("No cut for a quad with three split sides")


def finer_faces(quads, chosen):
    """Faces as rows of points, counted over the vertices, then edges, then faces.
    Each comes with the corners of the old face its points are made of."""
    first_edge, first_face = quads.count, quads.count + len(quads.edges)
    faces, corners = [], []

    for i, sides in enumerate(split_sides(quads, chosen)):
        pieces, turn = cut_of(sides)

        for piece in pieces:
            face, made_of = [], []

            for mark in piece:
                if mark == "x":
                    face.append(first_face + i)
                    made_of.append(None)
                elif mark.isdigit():
                    c = (int(mark) + turn) % 4
                    face.append(quads.faces[i, c])
                    made_of.append((c, c))
                else:
                    c = ("abcd".index(mark) + turn) % 4
                    face.append(first_edge + quads.face_edges[i, c])
                    made_of.append((c, (c + 1) % 4))

            faces.append(tuple(face))
            corners.append((i, made_of))

    return faces, corners


def finer_uvs(mesh, corners):
    flat = np.empty(len(mesh.loops) * 2, np.float32)
    mesh.uv_layers.active.data.foreach_get("uv", flat)
    old = flat.reshape(-1, 4, 2)
    return np.array([old[i].mean(axis=0) if pair is None else
                     (old[i, pair[0]] + old[i, pair[1]]) / 2
                     for i, made_of in corners for pair in made_of])


def refine(body, rig, weights):
    """Replaces the body's mesh by the finer one and returns its skin weights."""
    bones, old = rig.data.bones, body.data
    shoulder, neck = bones["upperarm_l"].head_local, bones["neck_01"].head_local.z
    quads, places = Quads(old), shape_places(body)
    points = places["Basis"]
    across, low = abs(points[:, 0]), shoulder.z - 0.10
    smooth = smoothstep(low - 0.04, low + 0.01, points[:, 2]) * (
        1 - smoothstep(shoulder.x + 0.07, shoulder.x + 0.12, across))

    faces, corners = finer_faces(
        quads, chosen_faces(quads, points, smooth, neck - 0.01))
    used = np.unique([v for face in faces for v in face])
    number = np.zeros(quads.count + len(quads.edges) + len(quads.faces), int)
    number[used] = np.arange(len(used))

    def finer(values):
        return np.concatenate(quads.split(values, smooth))[used]

    places = {name: finer(p) for name, p in places.items()}
    mesh = bpy.data.meshes.new(old.name)
    mesh.from_pydata(places["Basis"], [], [number[list(f)].tolist() for f in faces])
    layer = mesh.uv_layers.new(name=old.uv_layers.active.name)
    layer.data.foreach_set("uv", finer_uvs(old, corners).astype(np.float32).ravel())

    body.shape_key_clear()
    body.data, name = mesh, old.name
    bpy.data.meshes.remove(old)
    mesh.name = name
    write_shapes(body, places)
    return finer(weights)


# ---- the teeth ---------------------------------------------------------------


def jaw_side(teeth, jaw):
    return np.array([any(g.group == jaw and g.weight > 0.5 for g in v.groups)
                     for v in teeth.data.vertices])


def thin_teeth(teeth):
    """Rounds the corners and takes the triangles down. The shapes then come from the closest old vertex of
    the same row of teeth."""
    places = shape_places(teeth)
    jaw = teeth.vertex_groups["jaw"].index
    old_points, old_lower = places["Basis"], jaw_side(teeth, jaw)
    teeth.shape_key_clear()

    bpy.context.view_layer.objects.active = teeth
    teeth.modifiers.new("Rounder", "SUBSURF").levels = 1
    teeth.modifiers.move(len(teeth.modifiers) - 1, 0)
    bpy.ops.object.modifier_apply(modifier="Rounder")
    triangles = sum(len(p.vertices) - 2 for p in teeth.data.polygons)
    modifier =teeth.modifiers.new("Fewer", "DECIMATE")
    modifier.ratio = TEETH_TRIANGLES / triangles
    teeth.modifiers.move(len(teeth.modifiers) - 1, 0)
    bpy.ops.object.modifier_apply(modifier="Fewer")

    points = shape_places(teeth)["Basis"]
    lower = jaw_side(teeth, jaw)
    source = np.empty(len(points), int)

    teeth.vertex_groups.clear()

    for name, row in (("head", False), ("jaw", True)):
        teeth.vertex_groups.new(name=name).add(
            np.flatnonzero(lower == row).tolist(), 1.0, "REPLACE")
        tree = KDTree(int((old_lower == row).sum()))

        for i in np.flatnonzero(old_lower == row):
            tree.insert(old_points[i], i)

        tree.balance()

        for i in np.flatnonzero(lower == row):
            source[i] = tree.find(points[i])[1]

    write_shapes(teeth, {name: points + (p - old_points)[source]
                         for name, p in places.items()})


# ---- hair ribbons ------------------------------------------------------------


class Skin:
    """The body's surface in every face shape, for hair to grow from."""

    def __init__(self, body, weights):
        body.data.calc_loop_triangles()
        self.triangles = np.array([t.vertices[:] for t in body.data.loop_triangles])
        self.places = shape_places(body)
        self.weights = weights
        points = self.places["Basis"]
        self.tree = BVHTree.FromPolygons(points.tolist(), self.triangles.tolist())
        self.normals = {n: self.vertex_normals(p) for n, p in self.places.items()}

    def vertex_normals(self, points):
        a, b, c = (points[self.triangles[:, i]] for i in range(3))
        normals = np.zeros_like(points)

        for i in range(3):
            np.add.at(normals, self.triangles[:, i], np.cross(b - a, c - a))

        return unit(normals)

    def facing(self, x, z):
        """The point of the face in front at x and z."""
        return self.tree.ray_cast(Vector((x, -0.4, z)), Vector((0, 1, 0)))

    def nearest(self, point):
        place, normal, triangle, _ = self.tree.find_nearest(Vector(point))
        return np.array(place), np.array(normal), triangle

    def shares(self, triangle, point):
        a, b, c = self.places["Basis"][self.triangles[triangle]]
        solved = np.linalg.lstsq(np.stack([b - a, c - a], axis=1), point - a,
                                 rcond=None)[0]
        return np.array([1 - solved.sum(), *solved])


# A face shape that moves no hair this far, in metres, on either side is left out.
LEAST_SHAPE = 1e-5


def other_side(shape):
    """The same face shape of her other side, or the shape itself if it has none."""
    for side, other in (("Left", "Right"), ("Right", "Left")):
        if shape.endswith(side):
            return shape[:-len(side)] + other

    return shape


class Hairs:
    """Ribbons of one length of points each, with what they are rooted in."""

    def __init__(self, skin):
        self.skin = skin
        self.lines, self.sides, self.triangles, self.shares = [], [], [], []
        self.pivots = []

    def add(self, line, side, pivot=None):
        """line: points from the root to the tip. side: half the width at the root.
        pivot: what the hair turns around, or nothing to turn with the skin."""
        root, _, triangle = self.skin.nearest(line[0])
        self.lines.append(line)
        self.sides.append(side)
        self.triangles.append(self.skin.triangles[triangle])
        self.shares.append(self.skin.shares(triangle, root))
        self.pivots.append(np.full(3, np.nan) if pivot is None else pivot)

    def rooted(self, values):
        return np.einsum("hc,hcv->hv", np.array(self.shares),
                         values[np.array(self.triangles)])

    def headings(self, name):
        """Where each root faces: out from its pivot, or along the skin's normal."""
        pivots = np.array(self.pivots)
        outward = unit(self.rooted(self.skin.places[name]) - pivots)
        normals = unit(self.rooted(self.skin.normals[name]))
        return np.where(np.isnan(pivots), normals, outward)

    def points(self):
        lines = np.array(self.lines)
        steps = np.linspace(0, 1, lines.shape[1])[None, :, None]
        width = np.array(self.sides)[:, None] * (1 - steps ** 1.6)
        ribbon = np.stack([lines - width, lines + width], axis=2)
        return ribbon.reshape(len(lines), -1, 3)[:, :-1]

    def moved(self, points, name):
        before, after = self.headings("Basis"), self.headings(name)
        axis = np.cross(before, after)
        cosine = (before * after).sum(axis=1)[:, None, None]
        origin = self.rooted(self.skin.places["Basis"])[:, None]
        arm, axis = points - origin, axis[:, None]
        turned = (arm * cosine + np.cross(axis, arm)
                  + axis * (arm * axis).sum(axis=2, keepdims=True) / (1 + cosine))
        return self.rooted(self.skin.places[name])[:, None] + turned

    def faces(self):
        rows = len(self.lines[0]) - 1
        one = [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2) for i in range(rows - 1)]
        one.append((2 * rows - 2, 2 * rows - 1, 2 * rows))
        size = 2 * rows + 1
        return [tuple(h * size + v for v in face)
                for h in range(len(self.lines)) for face in one]

    def build(self, name):
        points = self.points()
        size = points.shape[1]
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(points.reshape(-1, 3), [], self.faces())
        layer = mesh.uv_layers.new(name="UVMap")
        rows = (size - 1) // 2
        across = np.append(np.tile([0.0, 1.0], rows), 0.5)
        along = np.append(np.repeat(np.arange(rows) / rows, 2), 1.0)
        corner = np.array([loop.vertex_index % size for loop in mesh.loops])
        layer.data.foreach_set(
            "uv", np.stack([across[corner], along[corner]], axis=1)
            .astype(np.float32).ravel())

        thing = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(thing)
        moved = {shape: self.moved(points, shape) for shape in self.skin.places}
        most = {shape: abs(places - points).max() for shape, places in moved.items()}
        shapes = {"Basis": points} | {
            shape: places for shape, places in moved.items()
            if max(most[shape], most.get(other_side(shape), 0)) > LEAST_SHAPE}
        write_shapes(thing, {n: p.reshape(-1, 3) for n, p in shapes.items()})
        return thing, np.repeat(self.rooted(self.skin.weights), size, axis=0)


# ---- brows -------------------------------------------------------------------


def brow_hair(skin, root, along, angle, length, bend, lift):
    """Lays a hair on the skin: it starts at an angle to the brow and bends to it."""
    line, place, normal = [root - lift * 0.2 * skin.nearest(root)[1]], root, None

    for step in range(1, 4):
        normal = skin.nearest(place)[1]
        ahead = unit(along - normal * (along @ normal))
        up = np.cross(normal, ahead)
        up = up if up[2] > 0 else -up
        turn = angle * (1 - bend * (step - 1) / 2)
        place = place + length / 3 * (ahead * np.cos(turn) + up * np.sin(turn))
        surface, normal, _ = skin.nearest(place)
        line.append(surface + normal * lift * (0.5, 1.0, 0.8)[step - 1])

    return np.array(line), normal


def grow_brow(skin, hairs, eye, side, raised, random):
    across, height, half = np.array(BROW).T / 1000
    across = across * side

    def place(t, v):
        x = np.interp(t, np.linspace(0, 1, len(BROW)), across)
        over = np.interp(abs(x), abs(across), height) + raised * smoothstep(0, 0.6, t)
        z = eye.z + over + v * np.interp(abs(x), abs(across), half)
        return np.array(skin.facing(x, z)[0])

    steps = np.linspace(0, 1, 101)
    hairy = np.cumsum((np.interp(steps, np.linspace(0, 1, len(BROW)), half) + 0.0004)
                      * (0.3 + 0.7 * smoothstep(0, 0.25, steps)))
    hairy = (hairy - hairy[0]) / (hairy[-1] - hairy[0])

    for i in range(BROW_HAIRS):
        t = np.interp((i + random.uniform()) / BROW_HAIRS, hairy, steps)
        v = np.clip(random.normal(0, 0.5), -1, 1)
        root = place(t, v)
        along = unit(place(min(t + 0.06, 1), 0) - place(max(t - 0.06, 0), 0))
        angle = np.radians(np.interp(t, (0, 0.12, 0.35, 1), (72, 50, 26, 8))
                           - 20 * v * smoothstep(0.05, 0.3, t) + random.normal(0, 9))
        length = np.interp(t, (0, 0.2, 0.6, 1), (4.5, 7.5, 7.5, 4.5)) / 1000
        line, normal = brow_hair(skin, root, along, angle,
                                 length * random.uniform(0.7, 1.15),
                                 random.uniform(0.3, 0.8),
                                 random.uniform(0.2, 0.55) / 1000)
        across_hair = unit(np.cross(line[2] - line[0], normal))
        hairs.add(line, across_hair * random.uniform(0.038, 0.066) / 1000)


# ---- lashes ------------------------------------------------------------------


def lid_lines(skin, eyeball, eye):
    """The edges of the upper and the lower lid, seen from the front: where the skin
    stops hiding the eyeball."""
    upper, lower = [], []

    for x in np.linspace(eye.x - 0.019, eye.x + 0.019, 96):
        open_at = []

        for z in np.linspace(eye.z - 0.011, eye.z + 0.011, 180):
            skin_hit = skin.facing(x, z)[0]
            ball_hit = eyeball.ray_cast(Vector((x, -0.4, z)), Vector((0, 1, 0)))[0]

            if ball_hit and (not skin_hit or ball_hit.y < skin_hit.y):
                open_at.append(z)

        if open_at:
            upper.append(np.array(skin.facing(x, open_at[-1] + 0.0003)[0]))
            lower.append(np.array(skin.facing(x, open_at[0] - 0.0003)[0]))

    return (even_line(np.array(upper)), even_line(np.array(lower)))


def even_line(points):
    for _ in range(4):
        points[1:-1] = (points[:-2] + 2 * points[1:-1] + points[2:]) / 4

    return points


def grow_lashes(hairs, line, eye, count, upper, random):
    """u goes from the inner corner of the eye to the outer one."""
    eye = np.array(eye)
    line = line if abs(line[0, 0]) < abs(line[-1, 0]) else line[::-1]
    steps = np.linspace(0, 1, len(line))
    span = (0.10, 0.985) if upper else (0.30, 0.95)
    clump, lean, left = 0.0, 0.0, 0

    for i in range(count):
        part = (i + random.uniform(0.15, 0.85)) / count
        u = span[0] + part * (span[1] - span[0])
        root = np.array([np.interp(u, steps, line[:, k]) for k in range(3)])
        along = unit(np.array([np.interp(u + d, steps, line[:, k]) for k in range(3)
                               for d in (-0.05, 0.05)]).reshape(3, 2) @ (-1, 1))

        if left == 0:
            left = random.integers(3, 7)
            clump = u + (left / 2 - 0.5) / count * (span[1] - span[0])
            lean = random.normal(0, 0.10)

        left -= 1
        short = random.random() < 0.3

        out = unit(root - eye)
        rise = np.cross(out, along)
        rise = rise if (rise[2] > 0) == upper else -rise
        fan = (0.75 * (u - 0.45) if upper else 0.6 * (u - 0.5)) + lean
        fan += (clump - u) * 7 + random.normal(0, 0.05)

        if upper:
            length = np.interp(u, (0, 0.3, 0.75, 1), (3.5, 6.6, 8.2, 6.2))
            start, end = -0.15, 1.15
        else:
            length, start, end = np.interp(u, (0, 0.7, 1), (2.2, 3.6, 3.0)), 0.5, 0.75

        length *= random.uniform(0.78, 1.08) * (0.55 if short else 1) / 1000
        place, points = root - out * 0.0002, [root - out * 0.0002]

        for step in range(4):
            turn = start + (end - start) * (step + 0.5) / 4
            ahead = unit(out * np.cos(turn) + rise * np.sin(turn) + along * fan)
            place = place + ahead * length / 4
            points.append(place)

        roll = random.uniform(-0.8, 0.8)
        side = unit(along - ahead * (along @ ahead))
        side = side * np.cos(roll) + np.cross(ahead, side) * np.sin(roll)
        width = (0.040 if upper else 0.026) * random.uniform(0.8, 1.15) / 1000
        hairs.add(np.array(points), side * width, eye)


def grow_hairs(body, weights, eyes, rig):
    """The brows and the lashes, each as an object and its skin weights."""
    random = np.random.default_rng(SEED)
    skin = Skin(body, weights)
    brows, lashes = Hairs(skin), Hairs(skin)
    eyeball = BVHTree.FromPolygons([v.co for v in eyes.data.vertices],
                                   [p.vertices for p in eyes.data.polygons])

    for name, side, raised in (("eye_l", 1, 0.0), ("eye_r", -1, 0.0007)):
        eye = rig.data.bones[name].head_local
        grow_brow(skin, brows, eye, side, raised, random)
        upper, lower = lid_lines(skin, eyeball, eye)
        grow_lashes(lashes, upper, eye, UPPER_LASHES, True, random)
        grow_lashes(lashes, lower, eye, LOWER_LASHES, False, random)

    return {"Eyebrows": brows.build("Eyebrows"), "Eyelashes": lashes.build("Eyelashes")}
