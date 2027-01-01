"""Drapes and finishes the clothes of HumanClothesPatterns.py, for HumanClothes.py.

Blender's cloth simulation lets each garment fall into place on a grid finer than the
one she wears. The garment takes its points from there, its hems are folded inwards,
it is laid out flat as it was cut, and its joints follow those of the skin under it.
"""

import bpy
import numpy as np
from mathutils import Vector
from mathutils.geometry import barycentric_transform
from mathutils.bvhtree import BVHTree

from HumanClothesPatterns import averaged, edge_pairs, unit


# ---- meshes ------------------------------------------------------------------


def make_mesh(name, points, faces):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(p) for p in points], [], [tuple(map(int, f)) for f in faces])
    mesh.update()
    thing = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(thing)
    return thing


def normals_of(points, quads):
    a, b, c, d = (points[quads[:, k]] for k in range(4))
    faces = np.cross(c - a, d - b)
    total = np.zeros_like(points)

    for k in range(4):
        np.add.at(total, quads[:, k], faces)

    return unit(total)


# ---- the simulation ----------------------------------------------------------


def solid_object(name, points, faces, friction):
    thing = make_mesh(name, points, faces)
    thing.modifiers.new("Solid", "COLLISION")
    thing.collision.thickness_outer = 0.0015
    thing.collision.thickness_inner = 0.02
    thing.collision.cloth_friction = friction
    return thing


def drape(pattern, solids, cloth, frames, seed):
    """Lets the cloth fall around the solids, each given as (points, faces)."""
    scene = bpy.context.scene
    random = np.random.default_rng(seed)
    start = pattern.points + normals_of(pattern.points, pattern.quads) * random.uniform(
        0, 0.0008, (len(pattern.points), 1))
    obstacles = [solid_object(f"Solid{i}", *solid, cloth["friction"])
                 for i, solid in enumerate(solids)]
    thing = make_mesh("Draping", start, pattern.quads)
    thing.shape_key_add(name="Basis")
    cut = thing.shape_key_add(name="Cut")
    cut.data.foreach_set("co", pattern.slack.ravel())
    pins = thing.vertex_groups.new(name="Pins")
    pins.add(np.flatnonzero(pattern.numbers["held"] > 0.99).tolist(), 1.0, "REPLACE")

    modifier = thing.modifiers.new("Cloth", "CLOTH")
    settings, touch = modifier.settings, modifier.collision_settings
    settings.quality = cloth["steps"]
    settings.mass = cloth["mass"]
    settings.air_damping = 1.0
    settings.tension_stiffness = settings.compression_stiffness = cloth["stretch"]
    settings.shear_stiffness = cloth["shear"]
    settings.bending_stiffness = cloth["bend"]

    if "hem" in cloth:
        stiff = thing.vertex_groups.new(name="Hem")

        for i, edge in enumerate(pattern.numbers["edge"]):
            if edge < 0.06:
                stiff.add([i], 1 - edge / 0.06, "REPLACE")

        settings.vertex_group_bending = "Hem"
        settings.bending_stiffness_max = cloth["hem"]

    settings.tension_damping = settings.compression_damping = 5
    settings.shear_damping, settings.bending_damping = 5, 0.5
    settings.vertex_group_mass, settings.pin_stiffness = "Pins", 1.0
    settings.rest_shape_key = cut
    touch.collision_quality = 2
    touch.distance_min = 0.0015
    touch.use_self_collision = True
    touch.self_distance_min = 0.0018
    touch.self_friction = 5
    modifier.point_cache.frame_start, modifier.point_cache.frame_end = 1, frames

    for frame in range(1, frames + 1):
        scene.frame_set(frame)

    done = thing.evaluated_get(bpy.context.evaluated_depsgraph_get())
    result = np.empty(len(start) * 3)
    done.data.vertices.foreach_get("co", result)
    result = result.reshape(-1, 3)
    scene.frame_set(1)

    for used in (thing, *obstacles):
        bpy.data.objects.remove(used)

    moved = np.linalg.norm(result - start, axis=1)
    print(f"# {pattern.name} draped: {len(start)} points moved",
          f"{moved.mean() * 1000:.1f} mm, {moved.max() * 1000:.1f} at most")
    return result


# ---- laying flat -------------------------------------------------------------


def unwrap(pattern):
    """The pattern pieces laid flat in metres, upright and side by side: where each
    corner of each quad is, and the size of the square they fit in."""
    thing = make_mesh("Flat", pattern.slack, pattern.quads)
    mesh = thing.data

    for edge in mesh.edges:
        edge.use_seam = tuple(sorted(edge.vertices)) in pattern.seams

    mesh.uv_layers.new(name="UVMap")
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = thing
    thing.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.unwrap(method="ANGLE_BASED", margin=0.01)
    bpy.ops.object.mode_set(mode="OBJECT")
    flat = np.empty(len(pattern.quads) * 8)
    mesh.uv_layers[0].data.foreach_get("uv", flat)
    bpy.data.objects.remove(thing)
    flat = flat.reshape(-1, 4, 2)
    return pack(pattern, flat, islands(pattern))


def islands(pattern):
    """A number for each quad: those not parted by a seam share theirs."""
    owner = list(range(len(pattern.quads)))

    def find(i):
        while owner[i] != i:
            owner[i] = owner[owner[i]]
            i = owner[i]
        return i

    seen = {}

    for i, quad in enumerate(pattern.quads.tolist()):
        for k in range(4):
            pair = tuple(sorted((quad[k], quad[(k + 1) % 4])))

            if pair in pattern.seams:
                continue

            if pair in seen:
                owner[find(i)] = find(seen[pair])
            else:
                seen[pair] = i

    return np.array([find(i) for i in range(len(owner))])


def quad_areas(corners):
    if corners.shape[2] == 2:
        corners = np.dstack([corners, np.zeros(corners.shape[:2])])

    return np.linalg.norm(np.cross(corners[:, 2] - corners[:, 0],
                                   corners[:, 3] - corners[:, 1]), axis=1) / 2


def pack(pattern, flat, owner):
    real = quad_areas(pattern.slack[pattern.quads])
    down = pattern.numbers["down"][pattern.quads]
    pieces = []

    for island in np.unique(owner):
        mine = np.flatnonzero(owner == island)
        part = flat[mine] * np.sqrt(real[mine].sum() / quad_areas(flat[mine]).sum())
        fall = down[mine] - down[mine].mean(axis=1, keepdims=True)
        way = (part * fall[..., None]).sum(axis=(0, 1))
        turn = -np.pi / 2 - np.arctan2(way[1], way[0]) if np.linalg.norm(way) > 1e-9 else 0
        c, s = np.cos(turn), np.sin(turn)
        part = part @ np.array([[c, s], [-s, c]])
        part -= part.min(axis=(0, 1))
        pieces.append((mine, part, part.max(axis=(0, 1))))

    pieces.sort(key=lambda p: -p[2][0] * p[2][1])
    size = max(np.sqrt(sum(p[2][0] * p[2][1] for p in pieces)),
               max(p[2].max() for p in pieces))

    while True:
        spots = arranged([p[2] for p in pieces], size)

        if spots:
            break

        size *= 1.015

    for (mine, part, _), spot in zip(pieces, spots):
        flat[mine] = part + spot

    used = sum(real) / size ** 2
    print(f"# {pattern.name} laid flat: {len(pieces)} pieces, {size:.3f} m across,",
          f"{used:.0%} used")
    return flat / size, size


def arranged(sizes, room, cells=160, margin=1):
    taken = np.zeros((cells, cells), bool)
    spots = []

    for size in sizes:
        wide, high = (int(np.ceil(s / room * cells)) + 2 * margin for s in size)
        spot = next(((x, y) for y in range(cells - high + 1)
                     for x in range(cells - wide + 1)
                     if not taken[y:y + high, x:x + wide].any()), None)

        if spot is None:
            return None

        taken[spot[1]:spot[1] + high, spot[0]:spot[0] + wide] = True
        spots.append((np.array(spot) + margin) * room / cells)

    return spots


def finer_corners(values):
    """Values at the corners of quads, for the quads that Pattern.finer() makes."""
    middle = values.mean(axis=1)
    return np.concatenate([np.stack([
        values[:, k], (values[:, k] + values[:, (k + 1) % 4]) / 2, middle,
        (values[:, k] + values[:, k - 1]) / 2], axis=1) for k in range(4)])


# ---- weights -----------------------------------------------------------------


def borrowed(figure, points, allowed):
    """The weights of the skin closest to each point, among the joints allowed."""
    triangles = np.array([[f[0], f[i], f[i + 1]] for f in figure.faces
                          for i in range(1, len(f) - 1)])
    result = np.zeros((len(points), len(figure.order)))

    for chosen, names in allowed:
        rows = np.flatnonzero(chosen)
        columns = np.array([n.startswith(names) for n in figure.order])
        share = (figure.weights * columns).sum(axis=1)
        mine = triangles[(share[triangles] > 0.5).all(axis=1)]
        tree = BVHTree.FromPolygons([Vector(p) for p in figure.points], mine.tolist())

        for row in rows:
            place, _, index, _ = tree.find_nearest(Vector(points[row]))
            a, b, c = mine[index]
            corners = [Vector(figure.points[i]) for i in (a, b, c)]
            part = np.array(barycentric_transform(
                place, *corners, Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))))
            part = np.clip(part, 0, 1)
            mixed = part @ figure.weights[[a, b, c]] * columns
            result[row] = mixed / max(mixed.sum(), 1e-9)

    return result


def evened(weights, quads, rounds):
    pairs = edge_pairs(quads)
    amounts = np.bincount(pairs.ravel(), minlength=len(weights))[:, None]

    for _ in range(rounds):
        weights = weights * 0.5 + averaged(weights, pairs, amounts) * 0.5

    return weights


def strongest(weights, count=4):
    dropped = np.argsort(weights, axis=1, kind="stable")[:, :-count]
    np.put_along_axis(weights, dropped, 0, axis=1)
    weights[weights < 0.004] = 0
    return weights / weights.sum(axis=1, keepdims=True)


# ---- hems --------------------------------------------------------------------


class Garment:
    """What she wears: a pattern with its draped points, laid flat, with its hems
    folded inwards. `source` says which point of the pattern each point follows."""

    def __init__(self, pattern, points, flat, quads=None):
        self.pattern = pattern
        self.points, self.flat = points.copy(), flat
        self.quads = pattern.quads if quads is None else quads
        self.source = np.arange(len(points))

    def fold(self, loop, thickness, rows):
        """Turns the cloth in at an end loop, and back up inside it."""
        pattern = self.pattern
        normals = normals_of(self.points[:len(pattern.points)], pattern.quads)
        rings = inward(pattern.quads, loop, rows)
        corner = corner_of(pattern.quads, self.flat)
        tail = unit(self.points[rings[0]] - self.points[rings[1]])
        first = len(self.points)
        bend = self.points[rings[0]] + tail * thickness * 0.45 - (
            normals[rings[0]] * thickness * 0.5)
        layers, sources = [bend], [rings[0]]

        for i, line in enumerate(rings):
            deep = thickness * (1.0 if i else 0.95)
            layers.append(self.points[line] - normals[line] * deep)
            sources.append(line)

        count, quads, flats = len(loop), [], []
        order = [list(loop)] + [list(range(first + i * count, first + (i + 1) * count))
                                for i in range(len(layers))]

        for level, (above, below) in enumerate(zip(order[:-1], order[1:])):
            for i in range(count):
                j = (i + 1) % count
                a, b = (rings[0], rings[1]) if level < 2 else rings[level - 2:level]
                places = corner((a[i], a[j], b[i], b[j]))
                near, far = places[:2], places[2:]
                step = (near - far) / max(np.linalg.norm(near[0] - far[0]), 1e-9)
                quads.append((above[i], below[i], below[j], above[j]))

                if level == 0:
                    lower = near + step * 0.0008
                    flats.append((near[0], lower[0], lower[1], near[1]))
                elif level == 1:
                    upper, lower = near + step * 0.0016, near + step * 0.0008
                    flats.append((upper[0], lower[0], lower[1], upper[1]))
                else:
                    flats.append((near[0], far[0], far[1], near[1]))

        quads = np.array(quads)

        if flipped(pattern.quads, loop):
            quads, flats = quads[:, ::-1], np.array(flats)[:, ::-1]

        self.points = np.concatenate([self.points, *layers])
        self.source = np.concatenate([self.source, *sources])
        self.quads = np.concatenate([self.quads, quads])
        self.flat = np.concatenate([self.flat, np.array(flats)])


def inward(quads, loop, rows):
    """The rings of points next to an end loop, each in the loop's order."""
    near = {}

    for a, b in edge_pairs(quads).tolist():
        near.setdefault(a, set()).add(b)
        near.setdefault(b, set()).add(a)

    rings, seen = [list(loop)], set(loop)

    for _ in range(rows):
        following = [min(near[i] - seen) for i in rings[-1]]
        seen |= set(following)
        rings.append(following)

    return rings


def corner_of(quads, flat):
    """Where the corners of a quad lie, looked up by two of its points and the two
    across from them."""
    rows = {frozenset(q): i for i, q in enumerate(quads.tolist())}

    def places(key):
        row = rows[frozenset(key)]
        found = dict(zip(quads[row].tolist(), flat[row]))
        return np.array([found[k] for k in key])

    return places


def flipped(quads, loop):
    """Whether quads added beyond the loop would face the other way."""
    a, b = loop[0], loop[1]
    quad = next(q for q in quads.tolist() if a in q and b in q)
    return quad[(quad.index(a) + 1) % 4] != b
