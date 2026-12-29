"""Generate Assets/OverclockWarden.glb: the Wardens of the Overclock demo (CC0).

A masked guard in a quilted tunic and sash. Everything drawn is modelled,
weighted and textured by this script. The plain base body OverclockWardenBody.glb
beside it, a dependency of the export, is only the form the clothes are cut on:
none of it is exported but its skeleton (Assets/LICENSE.md says where it comes
from). OverclockBaton.py makes the Wardens' baton with `make_baton`.
"""

import json
import math
import random
import tempfile
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector, noise
from mathutils.bvhtree import BVHTree
from mathutils.geometry import convex_hull_2d
from mathutils.kdtree import KDTree

BODY = Path(__file__).resolve().parent / "OverclockWardenBody.glb"
ATLAS_SIZE = 2048

FRONT, UP = Vector((0, -1, 0)), Vector((0, 0, 1))

# Every Warden shares the meshes and textures; these are all that differ.
VARIANTS = {
    "a": {"line": "warden_mask_line_a", "sash": (1.0, 1.0, 1.0), "scale": 1.0},
    "b": {"line": "warden_mask_line_b", "sash": (0.62, 0.42, 0.30), "scale": 0.965},
    "c": {"line": "warden_mask_line_c", "sash": (1.25, 1.35, 1.75), "scale": 1.03},
}


def smoothstep(low, high, value):
    t = min(1.0, max(0.0, (value - low) / (high - low)))
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return a + (b - a) * t


# ---- the prototype body and its skeleton -------------------------------------


class Body:
    def __init__(self, path):
        bpy.ops.wm.read_homefile(use_empty=True)
        bpy.ops.import_scene.gltf(filepath=str(path), bone_heuristic="BLENDER")
        self.rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
        obj = bpy.data.objects["warden_body"]
        self.obj = obj
        self.bm = bmesh.new()
        self.bm.from_mesh(obj.data)
        bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=1e-5)
        bmesh.ops.join_triangles(
            self.bm, faces=self.bm.faces, angle_face_threshold=3.14, angle_shape_threshold=3.14
        )
        self.bm.verts.ensure_lookup_table()
        self.bm.normal_update()
        self.groups = [g.name for g in obj.vertex_groups]
        self.layer = self.bm.verts.layers.deform.active
        self.bvh = BVHTree.FromBMesh(self.bm)
        self.bm.faces.ensure_lookup_table()
        self.bones = {b.name: (b.head_local.copy(), b.tail_local.copy()) for b in self.rig.data.bones}
        self.joints = {name: ends[0] for name, ends in self.bones.items()}

    def weights_of(self, vert):
        return {self.groups[g]: w for g, w in vert[self.layer].items() if w > 0}

    def dominant(self, vert):
        weights = self.weights_of(vert)
        return max(weights, key=weights.get)

    def tree(self, keep):
        faces = [f for f in self.bm.faces if keep(self.dominant(f.verts[0]), f.calc_center_median())]
        verts = [v.co.copy() for v in self.bm.verts]
        return Form(BVHTree.FromPolygons(verts, [[v.index for v in f.verts] for f in faces]), faces, self)

    def discard(self):
        for obj in [o for o in bpy.data.objects if o.type == "MESH"]:
            bpy.data.objects.remove(obj)


class Form:
    """A region of the body that cloth is laid on and takes its weights from."""

    def __init__(self, bvh, faces, body):
        self.bvh, self.faces, self.body = bvh, faces, body

    def weights_at(self, point):
        place, _, index, _ = self.bvh.find_nearest(point)
        total = {}
        for vert in self.faces[index].verts:
            near = 1 / max(1e-4, (vert.co - place).length)
            for name, weight in self.body.weights_of(vert).items():
                total[name] = total.get(name, 0) + weight * near
        return total

    def outside(self, origin, direction, reach=0.4):
        """The outermost surface seen from origin along direction."""
        hit = self.bvh.ray_cast(origin + direction * reach, -direction, reach)
        return (hit[0] - origin).length if hit[0] else None


# ---- parts: loose geometry with everything the bake and the rig need ----------


class Part:
    def __init__(self, zone, piece="costume"):
        self.zone, self.piece = zone, piece
        self.verts, self.faces, self.weights = [], [], []
        self.cloth, self.charts, self.zones = [], [], []
        self.seam, self.fold = [], []

    def add_face(self, face, chart=0, cloth=None, zone=None):
        self.faces.append(tuple(face))
        self.charts.append(chart)
        self.cloth.append(cloth)
        self.zones.append(zone or self.zone)

    def finish_defaults(self):
        self.seam += [1.0] * (len(self.verts) - len(self.seam))
        self.fold += [0.0] * (len(self.verts) - len(self.fold))

    def normals(self):
        total = [Vector() for _ in self.verts]
        for face in self.faces:
            a, b, c = (self.verts[i] for i in (face[0], face[1], face[2]))
            d = self.verts[face[-1]]
            area = (c - a).cross(d - b) if len(face) == 4 else (b - a).cross(c - a)
            for i in face:
                total[i] += area
        return [n.normalized() for n in total]

    def edges(self):
        count = {}
        for face in self.faces:
            for a, b in zip(face, face[1:] + face[:1]):
                key = (min(a, b), max(a, b))
                count.setdefault(key, []).append((a, b))
        return count

    def boundary(self):
        return [uses[0] for uses in self.edges().values() if len(uses) == 1]

    def flip(self):
        self.faces = [tuple(reversed(f)) for f in self.faces]
        self.cloth = [c and list(reversed(c)) for c in self.cloth]

    def add_cap(self, face, chart, outward):
        points = [self.verts[i] for i in face]
        area = sum(((a - points[0]).cross(b - points[0]) for a, b in zip(points, points[1:])), Vector())
        self.add_face(face if area.dot(outward) > 0 else face[::-1], chart)

    def face_away_from(self, centre_of):
        score = 0
        for face in self.faces:
            points = [self.verts[i] for i in face]
            middle = sum(points, Vector()) / len(points)
            normal = (points[1] - points[0]).cross(points[2] - points[0])
            score += normal.dot(middle - centre_of(middle))
        if score < 0:
            self.flip()

    def weigh(self, form):
        self.weights = [form.weights_at(v) for v in self.verts]

    def smooth(self, rounds, strength=0.5, fixed=()):
        pairs = np.array(list(self.edges()), int)
        points = np.array(self.verts)
        degree = np.bincount(pairs.ravel(), minlength=len(points))[:, None]
        still = np.zeros(len(points), bool)
        still[list(fixed)] = True
        for _ in range(rounds):
            total = np.zeros_like(points)
            np.add.at(total, pairs[:, 0], points[pairs[:, 1]])
            np.add.at(total, pairs[:, 1], points[pairs[:, 0]])
            moved = points + (total / degree - points) * strength
            points = np.where(still[:, None], points, moved)
        self.verts = [Vector(p) for p in points]

    def rim(self, thickness, depth):
        """Turns every open edge inwards, so the cloth shows its thickness."""
        normals, boundary = self.normals(), self.boundary()
        ring = {}
        for a, b in boundary:
            for i in (a, b):
                if i not in ring:
                    others = [j for e in boundary if i in e for j in e if j != i]
                    along = (self.verts[others[0]] - self.verts[others[-1]]).normalized()
                    inward = normals[i].cross(along).normalized()
                    toward = sum((self.verts[j] for f in self.faces_at(i) for j in f), Vector())
                    count = sum(len(f) for f in self.faces_at(i))
                    if inward.dot(toward / count - self.verts[i]) < 0:
                        inward = -inward
                    ring[i] = (len(self.verts), len(self.verts) + 1)
                    self.verts.append(self.verts[i] - normals[i] * thickness)
                    self.verts.append(self.verts[i] - normals[i] * thickness + inward * depth)
                    if self.weights:
                        self.weights += [dict(self.weights[i]), dict(self.weights[i])]
        chart = max(self.charts, default=0) + 1
        for a, b in boundary:
            self.add_face((b, a, ring[a][0], ring[b][0]), chart)
            self.add_face((ring[b][0], ring[a][0], ring[a][1], ring[b][1]), chart)

    def faces_at(self, vertex):
        if not hasattr(self, "_around") or self._around_size != len(self.faces):
            self._around, self._around_size = {}, len(self.faces)
            for face in self.faces:
                for i in face:
                    self._around.setdefault(i, []).append(face)
        return self._around.get(vertex, [])

    def thicken(self, thickness):
        """Closes an open sheet into a slab with an inner side."""
        normals, boundary = self.normals(), self.boundary()
        size, count = len(self.verts), len(self.faces)
        self.verts += [v - n * thickness for v, n in zip(self.verts, normals)]
        self.weights += [dict(w) for w in self.weights]
        self.seam += self.seam[:size]
        self.fold += self.fold[:size]
        shift = max(self.charts) + 1
        for i in range(count):
            cloth = self.cloth[i] and list(reversed(self.cloth[i]))
            inner = tuple(j + size for j in reversed(self.faces[i]))
            self.add_face(inner, self.charts[i] + shift, cloth, "lining")
        for a, b in boundary:
            self.add_face((b, a, a + size, b + size), 2 * shift, None, "trim")


def grid(zone, rows, closed, piece="costume", spacing=None, split=1, away=None):
    """A sheet through rows of points; its cloth coordinates are arc lengths."""
    part = Part(zone, piece)
    width = len(rows[0])
    part.verts = [p.copy() for row in rows for p in row]
    columns = width if closed else width - 1
    middle = rows[len(rows) // 2]
    if spacing is None:
        spacing = [0.0]
        for c in range(columns):
            spacing.append(spacing[-1] + (middle[(c + 1) % width] - middle[c]).length)
    heights = [0.0]
    for upper, lower in zip(rows, rows[1:]):
        step = sum((a - b).length for a, b in zip(upper, lower)) / width
        heights.append(heights[-1] + step)
    for r in range(len(rows) - 1):
        for c in range(columns):
            n = (c + 1) % width
            face = (r * width + c, r * width + n, (r + 1) * width + n, (r + 1) * width + c)
            cloth = [(spacing[c], heights[r]), (spacing[c + 1], heights[r]),
                     (spacing[c + 1], heights[r + 1]), (spacing[c], heights[r + 1])]
            part.add_face(face, c * split // columns, cloth)
    if away:
        part.face_away_from(away)
    return part


def tube(zone, path, radius, sides, piece="costume", capped=True, flat=1.0, normal=None):
    """A cord along a path. With normal given, flat squashes it along normal."""
    rows = []
    for i, point in enumerate(path):
        along = (path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]).normalized()
        up = normal(point) if callable(normal) else (normal or UP)
        side = along.cross(up)
        side = side.normalized() if side.length > 1e-4 else along.orthogonal().normalized()
        up = side.cross(along).normalized()
        size = radius(i / (len(path) - 1)) if callable(radius) else radius
        rows.append([point + (side * math.cos(a) + up * math.sin(a) * flat) * size
                     for a in (math.tau * k / sides for k in range(sides))])
    centres = KDTree(len(path))
    for i, p in enumerate(path):
        centres.insert(p, i)
    centres.balance()
    part = grid(zone, rows, True, piece, away=lambda m: centres.find(m)[0])
    if capped:
        size = len(part.verts)
        first, last = tuple(range(sides)), tuple(range(size - sides, size))
        part.add_cap(first, 1, path[0] - path[1])
        part.add_cap(last, 2, path[-1] - path[-2])
    return part


ARMHOLE = 0.203


def shell(body, zone, keep, ease, rounds, piece="costume", subdivide=None, armholes=False):
    """Cloth cut from the body's own surface: smoothed until muscles are gone,
    but never nearer to the skin than ease."""
    bm = body.bm.copy()
    layer = bm.verts.layers.deform.active
    names = body.groups

    def dominant(vert):
        weights = vert[layer]
        return names[max(weights.keys(), key=lambda g: weights[g])]

    bmesh.ops.delete(
        bm, geom=[f for f in bm.faces if not keep(dominant(f.verts[0]), f.calc_center_median())],
        context="FACES",
    )
    if subdivide:
        chosen = {e for f in bm.faces
                  if subdivide(dominant(f.verts[0]), f.calc_center_median()) for e in f.edges}
        bmesh.ops.subdivide_edges(bm, edges=list(chosen), cuts=1, use_grid_fill=True, smooth=0.6)
    if armholes:
        for side in (1, -1):
            near = [f for f in bm.faces if f.calc_center_median().x * side > 0.13
                    and f.calc_center_median().z > 1.36]
            around = {*near, *(e for f in near for e in f.edges), *(v for f in near for v in f.verts)}
            bmesh.ops.bisect_plane(bm, geom=list(around), dist=0.004, plane_co=(ARMHOLE * side, 0, 1.5),
                                   plane_no=(side, 0, 0.06), use_snap_center=True)
        bmesh.ops.connect_verts_nonplanar(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
    bm.normal_update()
    bm.verts.index_update()
    part = Part(zone, piece)
    part.dominants = [dominant(v) for v in bm.verts]
    part.weights = [{names[g]: w for g, w in v[layer].items() if w > 0} for v in bm.verts]
    start = [v.co.copy() for v in bm.verts]
    normals = [v.normal.copy() for v in bm.verts]
    part.verts = [p.copy() for p in start]
    part.starts = [f.calc_center_median() for f in bm.faces]
    for face in bm.faces:
        part.add_face([v.index for v in face.verts])
    eases = [ease(p, d) for p, d in zip(start, part.dominants)]
    open_edges = {i for e in part.boundary() for i in e}
    for _ in range(rounds):
        part.smooth(1, 0.5, open_edges)
        for i, (p0, n, d) in enumerate(zip(start, normals, eases)):
            missing = d - (part.verts[i] - p0).dot(n)
            if missing > 0:
                part.verts[i] += n * missing
    part.smooth(2, 0.4, open_edges)
    bm.free()
    return part


def even_out_charts(part, rounds=6):
    """Majority vote among neighbours, so no speck becomes its own UV island."""
    edge_faces = {}
    for index, face in enumerate(part.faces):
        for a, b in zip(face, face[1:] + face[:1]):
            edge_faces.setdefault((min(a, b), max(a, b)), []).append(index)
    near = [[] for _ in part.faces]
    for faces in edge_faces.values():
        for f in faces:
            near[f] += [g for g in faces if g != f]
    for _ in range(rounds):
        old = list(part.charts)
        for f, others in enumerate(near):
            same = [old[g] for g in others if old[g] // 10 == old[f] // 10] + [old[f]]
            part.charts[f] = max(set(same), key=same.count)


def seam_distance(part, vertices):
    tree = KDTree(len(vertices))
    for i in vertices:
        tree.insert(part.verts[i], i)
    tree.balance()
    known = part.seam or [1.0] * len(part.verts)
    part.seam = [min(k, tree.find(v)[2]) for k, v in zip(known, part.verts)]


def limb_frame(start, end):
    along = (end - start).normalized()
    across = (FRONT - along * FRONT.dot(along)).normalized()
    return along, across, along.cross(across)


def cylinder_cloth(points, start, along, across, other, radius):
    angles = [math.atan2((p - start).dot(other), (p - start).dot(across)) for p in points]
    for i in range(1, len(angles)):
        while angles[i] - angles[0] > math.pi:
            angles[i] -= math.tau
        while angles[i] - angles[0] < -math.pi:
            angles[i] += math.tau
    return [(a * radius, (p - start).dot(along)) for a, p in zip(angles, points)]


def side_name(point):
    return "l" if point.x > 0 else "r"


# ---- the garments ------------------------------------------------------------


def wrinkle(point, across, along, seed=0.0):
    value = noise.noise(Vector((across, along, seed)))
    return 1 - 2 * abs(value) if value > -1 else 0


def make_tunic(body):
    joints = body.joints

    def forearm_place(p):
        side = side_name(p)
        elbow, wrist = joints[f"lowerarm_{side}"], joints[f"hand_{side}"]
        return (p - elbow).dot((wrist - elbow).normalized()) / (wrist - elbow).length

    def keep(bone, p):
        if bone.startswith("lowerarm"):
            return forearm_place(p) < 0.93
        if bone == "neck_01":
            return p.z < 1.68
        return bone.startswith(("spine", "clavicle", "upperarm")) and p.z > 1.13

    def ease(p, bone):
        if p.z > 1.60 and abs(p.x) < 0.10:
            return mix(0.010, 0.002, smoothstep(1.60, 1.64, p.z))
        if bone.startswith("lowerarm"):
            return mix(0.011, 0.005, smoothstep(0.5, 0.9, forearm_place(p)))
        return 0.012 if bone.startswith("upperarm") else 0.013

    part = shell(body, "quilt", keep, ease, 26,
                 subdivide=lambda b, p: b.startswith(("upperarm", "lowerarm")), armholes=True)
    limb = []
    for face, start in zip(part.faces, part.starts):
        names = [part.dominants[i] for i in face]
        name = max(set(names), key=names.count)
        if not name.startswith("lowerarm"):
            beyond = abs(start.x) + 0.06 * (start.z - 1.5) > ARMHOLE and start.z > 1.30
            name = "upperarm" if beyond else "spine_03"
        limb.append(name)
    normals = part.normals()
    pushes = []
    for v, n in zip(part.verts, normals):
        side = side_name(v)
        elbow = joints[f"lowerarm_{side}"]
        near_elbow = math.exp(-(((v - elbow).length / 0.10) ** 2))
        along, across, other = limb_frame(joints[f"upperarm_{side}"], joints[f"hand_{side}"])
        angle = math.atan2((v - elbow).dot(other), (v - elbow).dot(across))
        ridge = wrinkle(v, angle * 0.9, (v - elbow).dot(along) * 26, 3.1 if side == "l" else 8.4)
        pushes.append(n * 0.006 * near_elbow * ridge)
        part.fold.append(max(0.25, near_elbow) + 0.7 * math.exp(-(((v.z - 1.27) / 0.06) ** 2)))
    part.verts = [v + p for v, p in zip(part.verts, pushes)]
    seams = set()
    for index, face in enumerate(part.faces):
        points = [part.verts[i] for i in face]
        middle = sum(points, Vector()) / len(points)
        side = side_name(middle)
        if limb[index].startswith(("upperarm", "lowerarm")):
            fore = limb[index].startswith("lowerarm")
            start = joints[f"{'lowerarm' if fore else 'upperarm'}_{side}"]
            end = joints[f"{'hand' if fore else 'lowerarm'}_{side}"]
            along, across, other = limb_frame(start, end)
            part.cloth[index] = cylinder_cloth(points, start, along, across, other, 0.055)
            part.zones[index] = "sleeve" if fore else "quilt"
            half = (middle - start).dot(other) > 0
            part.charts[index] = (20 if fore else 10) + (100 if side == "l" else 0) + int(half)
        else:
            axis = Vector((0, -0.03, 0))
            part.cloth[index] = cylinder_cloth(points, axis, UP, FRONT, UP.cross(FRONT), 0.17)
            normal = (points[1] - points[0]).cross(points[2] - points[0])
            part.charts[index] = int(normal.y > 0)
    even_out_charts(part)
    kinds = {}
    for index, face in enumerate(part.faces):
        for i in face:
            kinds.setdefault(i, set()).add(part.charts[index] // 10)
    seams |= {i for i, k in kinds.items() if len(k) > 1}
    seam_distance(part, seams)
    part.weights = [held_by_sash(w, v.z, 1.10, 1.22) if abs(v.x) < 0.24 else w for w, v in zip(part.weights, part.verts)]
    return part


def make_trousers(body):
    joints = body.joints

    def keep(bone, p):
        return (bone.startswith(("pelvis", "thigh", "calf")) or bone == "spine_01") \
            and 0.335 < p.z < 1.18

    def ease(p, bone):
        return 0.009 + 0.010 * smoothstep(1.0, 0.75, p.z)

    part = shell(body, "trousers", keep, ease, 30, "trousers",
                 subdivide=lambda b, p: p.z < 0.95)
    normals = part.normals()
    moved = []
    for v, n in zip(part.verts, normals):
        side = side_name(v)
        knee = joints[f"calf_{side}"]
        blouse = math.exp(-(((v.z - 0.435) / 0.045) ** 2))
        near_knee = math.exp(-(((v.z - knee.z) / 0.11) ** 2))
        angle = math.atan2(v.x - knee.x, -(v.y - knee.y))
        seed = 1.7 if side == "l" else 5.2
        ridge = wrinkle(v, angle * 0.8, v.z * 21 + 0.5 * math.sin(angle), seed)
        push = 0.017 * blouse + ridge * (0.004 + 0.007 * max(blouse, near_knee * 0.8))
        push *= smoothstep(1.05, 0.85, v.z)
        gather = smoothstep(0.405, 0.375, v.z)
        moved.append(v + Vector((n.x, n.y, n.z * 0.4)) * (push * (1 - gather) - 0.017 * gather)
                     + Vector((0, 0, -0.018 * blouse)))
        part.fold.append(0.35 + 0.65 * max(blouse, near_knee))
    part.verts = moved
    for index, face in enumerate(part.faces):
        points = [part.verts[i] for i in face]
        middle = sum(points, Vector()) / len(points)
        side = side_name(middle)
        hip, ankle = joints[f"thigh_{side}"], joints[f"foot_{side}"]
        t = (hip.z - middle.z) / (hip.z - ankle.z)
        centre = hip.lerp(ankle, t)
        part.cloth[index] = cylinder_cloth(points, centre * 1.0 - UP * centre.z, UP, FRONT,
                                           UP.cross(FRONT), 0.085)
        normal = (points[1] - points[0]).cross(points[2] - points[0])
        part.charts[index] = (10 if side == "l" else 0) + int(normal.y > 0)
    even_out_charts(part)
    part.weights = [held_by_sash(w, v.z, 1.12, 1.30) for w, v in zip(part.weights, part.verts)]
    return part


def hull_radius(points, centre, angle):
    """Distance from centre to the convex outline of points, seen from above."""
    flat = [(p.x - centre.x, p.y - centre.y) for p in points]
    outline = [Vector(flat[i]) for i in convex_hull_2d(flat)]
    ray = Vector((math.sin(angle), -math.cos(angle)))
    best = 0
    for a, b in zip(outline, outline[1:] + outline[:1]):
        edge = b - a
        cross = ray.x * edge.y - ray.y * edge.x
        if abs(cross) < 1e-9:
            continue
        distance = (a.x * edge.y - a.y * edge.x) / cross
        place = (a.x * ray.y - a.y * ray.x) / cross
        if distance > 0 and -1e-6 <= place <= 1 + 1e-6:
            best = max(best, distance)
    return best


SKIRT_TOP, SKIRT_HEM = 1.165, 0.735


def drape_share(z):
    """How far down a hanging panel is: 0 rides on the pelvis, 1 on its bones."""
    return smoothstep(1.082, 0.95, z), smoothstep(0.96, 0.80, z)


def waist_weights(z):
    up = smoothstep(1.14, 1.22, z)
    return {"pelvis": 1 - up, "spine_01": up}


def held_by_sash(weights, z, low, high):
    """Everything under the sash moves with it, so nothing comes through."""
    hold = smoothstep(low - 0.05, low, z) * smoothstep(high + 0.05, high, z)
    total = {name: w * (1 - hold) for name, w in weights.items()}
    for name, w in waist_weights(z).items():
        total[name] = total.get(name, 0) + w * hold
    return total


def skirt_weights(point, front, side_blend=0.09):
    first, second = drape_share(point.z)
    left = smoothstep(-side_blend, side_blend, point.x)
    name = "front" if front else "back"
    total = {name: w * (1 - first) for name, w in waist_weights(point.z).items()}
    for side, share in (("l", left), ("r", 1 - left)):
        total[f"skirt_{name}_{side}_01"] = share * first * (1 - second)
        total[f"skirt_{name}_{side}_02"] = share * first * second
    return total


def make_skirt(trousers, tunic):
    levels = [mix(SKIRT_TOP, SKIRT_HEM + 0.011, i / 13) for i in range(14)] + [SKIRT_HEM]
    outlines = {}
    for z in levels:
        near = [v for v in trousers.verts + tunic.verts
                if abs(v.z - z) < 0.03 and abs(v.x) < 0.26 and v.y > -0.25]
        outlines[z] = near
    centre = Vector((0, -0.025, 0))
    parts = []
    for front in (True, False):
        rows = []
        for z in levels:
            down = (SKIRT_TOP - z) / (SKIRT_TOP - SKIRT_HEM)
            row = []
            for c in range(27):
                reach = math.radians((95 if front else 90) - 4 * down)
                turn = -reach + 2 * reach * c / 26
                angle = turn if front else turn + math.pi
                radius = hull_radius(outlines[z], centre, angle)
                pleat = math.cos(turn * 9 + (0.6 if front else 2.0) + 0.7 * math.sin(turn * 2.3))
                edge = smoothstep(1.0, 0.8, abs(turn) / reach)
                radius += 0.011 + 0.026 * down ** 1.3 + 0.015 * pleat * down * edge
                radius += (0.004 if front else 0) - 0.009 * smoothstep(1.13, 1.165, z)
                row.append(Vector((math.sin(angle) * radius, centre.y - math.cos(angle) * radius,
                                   z + down * (0.012 * abs(math.sin(turn)) ** 3 + 0.004 * pleat))))
            rows.append(row)
        for column in range(27):
            for r in range(1, 15):
                axis = rows[r][column] - centre
                above = rows[r - 1][column] - centre
                if Vector((axis.x, axis.y)).length < Vector((above.x, above.y)).length - 0.001:
                    scale = (Vector((above.x, above.y)).length - 0.001) / Vector((axis.x, axis.y)).length
                    rows[r][column].x = centre.x + axis.x * scale
                    rows[r][column].y = centre.y + axis.y * scale
        part = grid("quilt", rows, False, away=lambda m: Vector((0, -0.025, m.z)))
        part.weights = [skirt_weights(v, front) for v in part.verts]
        part.fold = [0.35] * len(part.verts)
        border = {i for i in range(len(part.verts)) if i // 27 == 14 or i % 27 in (0, 26)}
        seam_distance(part, border)
        part.seam = [s + (0 if v.z < 1.1 else 0) for s, v in zip(part.seam, part.verts)]
        part.zones[-26:] = ["trim"] * 26
        part.thicken(0.006)
        parts.append(part)
    return parts


def surface_of(parts):
    verts, faces = [], []
    for part in parts:
        base = len(verts)
        verts += part.verts
        faces += [tuple(i + base for i in f) for f in part.faces]
    return BVHTree.FromPolygons(verts, faces)


def make_sash(under):
    """A broad cloth wound twice about the waist, its knot on the left hip."""
    centre = Vector((0, -0.03, 0))
    low, high, columns, rings = 1.098, 1.235, 56, 13
    radii = np.zeros((rings, columns))
    for r in range(rings):
        z = mix(high, low, r / (rings - 1))
        for c in range(columns):
            angle = math.tau * c / columns
            out = Vector((math.sin(angle), -math.cos(angle), 0))
            origin = Vector((centre.x, centre.y, z))
            hit = under.ray_cast(origin + out * 0.27, -out, 0.27)
            radii[r, c] = (hit[0] - origin).length if hit[0] else 0.15
    around = np.stack([np.roll(radii, shift, 1) for shift in range(-3, 4)])
    radii = np.minimum(radii, np.median(around, 0) + 0.003)
    tall = np.pad(radii, ((3, 3), (0, 0)), mode="reflect", reflect_type="odd")
    windows = np.stack([tall[i : i + rings] for i in range(7)])
    radii = np.minimum(radii, np.median(windows, 0) + 0.002)
    for _ in range(4):
        soft = (np.roll(radii, 1, 1) + np.roll(radii, -1, 1) + 2 * radii) / 4
        soft[1:-1] = (soft[:-2] + soft[2:] + 2 * soft[1:-1]) / 4
        radii = np.maximum(radii, soft)
    rows = []
    for r in range(rings):
        t = r / (rings - 1)
        row = []
        for c in range(columns):
            angle = math.tau * c / columns
            slope = 0.008 * math.sin(angle + 0.8)
            fold = 0.0035 * math.sin((t * 4.2 + 0.35 * math.sin(angle * 2)) * math.tau)
            round_off = 0.007 * (1 - (2 * t - 1) ** 6)
            pinch = math.exp(-(((angle - 0.62) / 0.35) ** 2))
            radius = radii[r, c] + 0.006 + round_off + fold * (1 + pinch)
            z = mix(high, low, 0.5 + (t - 0.5) * (1 - 0.28 * pinch)) + slope
            row.append(Vector((centre.x + math.sin(angle) * radius,
                               centre.y - math.cos(angle) * radius, z)))
        rows.append(row)
    inner = [[p + (Vector((centre.x, centre.y, p.z)) - p) * 0.12 for p in row]
             for row in (rows[0], rows[-1])]
    rows = [inner[0], *rows, inner[1]]
    band = grid("sash", rows, True, "sash", split=2, away=lambda m: Vector((0, -0.03, m.z)))
    band.fold = [0.5] * len(band.verts)
    return band


def make_knot(band, skirt):
    surface = surface_of([band])
    angle = 0.62
    out = Vector((math.sin(angle), -math.cos(angle), 0))
    side = Vector((math.cos(angle), math.sin(angle), 0))
    origin = Vector((0, -0.03, 1.165))
    seat = surface.ray_cast(origin + out * 0.3, -out, 0.3)[0]
    parts = []
    loop = [seat + out * 0.012 + side * 0.034 * math.sin(a) + UP * 0.028 * math.cos(a)
            for a in (math.radians(20 + 300 * i / 16) for i in range(17))]
    wrap = [seat + out * (0.004 + 0.026 * math.sin(a)) + UP * 0.050 * math.cos(a) + side * 0.010 * math.cos(a)
            for a in (math.pi * i / 10 for i in range(11))]
    parts.append(tube("sash", loop, 0.0145, 8, "sash", flat=0.9, normal=out))
    parts.append(tube("sash", wrap, lambda t: 0.017 + 0.004 * math.sin(t * math.pi), 8, "sash",
                      flat=0.55, normal=lambda p: (p - seat + out * 0.02).normalized()))
    drape = surface_of(skirt)
    for part in parts:
        part.weights = [{"pelvis": 0.75, "spine_01": 0.25} for _ in part.verts]
        part.fold = [0.6] * len(part.verts)
    for name, lean, length, width, lift in (("a", 0.10, 0.40, 0.040, 0.020),
                                            ("b", -0.13, 0.32, 0.038, 0.011)):
        rows = []
        for r in range(15):
            t = r / 14
            z = seat.z - 0.020 - length * t
            turn = angle + lean * (0.35 + t)
            row = []
            for c in range(6):
                u = c / 5 * 2 - 1
                spread = mix(0.55, 1.0, smoothstep(0, 0.35, t))
                here = turn + u * width * spread / 0.24
                direction = Vector((math.sin(here), -math.cos(here), 0))
                middle = Vector((0, -0.03, z))
                hit = drape.ray_cast(middle + direction * 0.5, -direction, 0.5)
                radius = (hit[0] - middle).length if hit[0] else 0.2
                radius = max(radius, (seat - origin).length * smoothstep(0.16, 0.0, t) if t < 0.16 else 0)
                radius += lift + 0.004 * math.cos(u * 2.6 + t * 3) * smoothstep(0, 0.3, t)
                radius += 0.010 * smoothstep(0.2, 0.0, t)
                row.append(middle + direction * radius)
            rows.append(row)
        strip = grid("sash", rows, False, "sash", away=lambda m: Vector((0, -0.03, m.z)))
        for v in strip.verts:
            first, second = drape_share(v.z)
            strip.weights.append({"pelvis": 1 - first,
                                  f"sash_end_{name}_01": first * (1 - second),
                                  f"sash_end_{name}_02": first * second})
        strip.fold = [0.5] * len(strip.verts)
        strip.seam = [1.0] * len(strip.verts)
        strip.thicken(0.004)
        strip.zones = ["sash"] * len(strip.faces)
        parts.append(strip)
    return parts


def make_collar(form):
    rows, columns = [], 40
    gap = math.radians(9)
    for r in range(7):
        t = r / 6
        row = []
        for c in range(columns):
            angle = gap + (math.tau - 2 * gap + math.radians(26)) * c / (columns - 1) - math.radians(24)
            front = (1 + math.cos(angle)) / 2
            centre_y = mix(-0.008, -0.038, t)
            rx, ry = mix(0.094, 0.079, t), mix(0.094, 0.084, t)
            overlap = 0.006 * smoothstep(columns - 6, columns - 1, c)
            top = mix(1.752, 1.683, front)
            bottom = mix(1.625, 1.588, front)
            bulge = 0.003 * math.sin(math.pi * t)
            row.append(Vector((math.sin(angle) * (rx + overlap + bulge),
                               centre_y - math.cos(angle) * (ry + overlap + bulge),
                               mix(bottom, top, t))))
        rows.append(row)
    part = grid("collar", rows, False, away=lambda m: Vector((0, -0.02, m.z)))
    for v in part.verts:
        t = smoothstep(1.62, 1.73, v.z)
        part.weights.append({"spine_03": 1 - 0.75 * t, "neck_01": 0.75 * t})
    border = {i for i in range(len(part.verts)) if i // columns == 6 or i % columns in (0, columns - 1)}
    seam_distance(part, border)
    part.thicken(0.006)
    return part


def make_hood(form):
    columns, rows = 40, []
    centre = Vector((0, -0.052, 1.79))
    places = [(centre, math.radians(a)) for a in (86, 76, 64, 52, 40, 28, 16, 5, -6, -17)]
    places += [(Vector((0, mix(-0.046, -0.012, t), mix(1.742, 1.60, t))), 0.0)
               for t in (0, 0.18, 0.36, 0.54, 0.76, 1)]
    radii = np.zeros((len(places), columns))
    for r, (origin, pitch) in enumerate(places):
        for c in range(columns):
            angle = math.tau * c / columns
            out = Vector((math.sin(angle) * math.cos(pitch), -math.cos(angle) * math.cos(pitch),
                          math.sin(pitch)))
            radii[r, c] = form.outside(origin, out) or 0.07
    head = radii[:10]
    for _ in range(10):
        soft = (np.roll(head, 1, 1) + np.roll(head, -1, 1) + 2 * head) / 4
        soft[1:-1] = (soft[:-2] + soft[2:] + 2 * soft[1:-1]) / 4
        head = np.maximum(head, soft) * 0.75 + soft * 0.25
    radii[:10] = head
    radii[10:] = np.minimum(radii[10:], 0.078)
    for _ in range(3):
        radii[10:] = (np.roll(radii[10:], 1, 1) + np.roll(radii[10:], -1, 1) + 2 * radii[10:]) / 4
    for r, (origin, pitch) in enumerate(places):
        row = []
        for c in range(columns):
            angle = math.tau * c / columns
            out = Vector((math.sin(angle) * math.cos(pitch), -math.cos(angle) * math.cos(pitch),
                          math.sin(pitch)))
            row.append(origin + out * (radii[r, c] + (0.008 if r < 10 else 0.005)))
        rows.append(row)
    part = grid("hood", rows, True, split=2, away=lambda m: Vector((0, -0.05, min(m.z, 1.8))))
    crown = len(part.verts)
    part.verts.append(sum(rows[0], Vector()) / columns + UP * 0.0015)
    outward = part.faces[0][0] < part.faces[0][1]
    for c in range(columns):
        n = (c + 1) % columns
        part.add_face((crown, n, c) if outward else (crown, c, n), c * 2 // columns)
    part.face_away_from(lambda m: Vector((0, -0.05, min(m.z, 1.8))))
    for v in part.verts:
        t = smoothstep(1.70, 1.765, v.z)
        low = smoothstep(1.66, 1.60, v.z)
        part.weights.append({"head": t, "neck_01": (1 - t) * (1 - 0.6 * low),
                             "spine_03": (1 - t) * 0.6 * low})
        part.fold.append(0.25 + 0.75 * smoothstep(1.76, 1.70, v.z))
    middle = {i for i, v in enumerate(part.verts) if abs(v.x) < 0.002 and v.y > -0.1}
    seam_distance(part, middle)
    return part


class MaskShape:
    WIDTH, CENTRE, HALF = 0.079, 1.789, 0.114

    def __init__(self, hood, face):
        self.hood, self.face = surface_of([hood]), face
        self.front = min(v.y for v in hood.verts if v.z > 1.68) - 0.004
        self.edges = [self.edge_depth(math.tau * i / 96) for i in range(96)]
        for _ in range(40):
            self.edges = [(self.edges[i - 1] + 2 * e + self.edges[(i + 1) % 96]) / 4
                          for i, e in enumerate(self.edges)]

        self.edges = [min(soft, self.edge_depth(math.tau * i / 96) - 0.001) for i, soft in enumerate(self.edges)]
        for _ in range(3):
            self.edges = [(self.edges[i - 1] + 2 * e + self.edges[(i + 1) % 96]) / 4
                          for i, e in enumerate(self.edges)]

    def outline(self, turn):
        """turn 0 is the brow, going to the wearer's left."""
        x, z = math.sin(turn), math.cos(turn)
        narrow = 1 - 0.12 * smoothstep(0.1, -1.0, z) - 0.03 * smoothstep(0.3, 1, z)
        return x * self.WIDTH * narrow, self.CENTRE + z * self.HALF

    def edge_depth(self, turn):
        x, z = self.outline(turn)
        hit = self.hood.ray_cast(Vector((x, -0.4, z)), Vector((0, 1, 0)))
        return min(hit[0].y if hit[0] else -0.09, -0.07) - 0.003

    def at(self, x, z):
        turn = math.atan2(x / self.WIDTH, (z - self.CENTRE) / self.HALF) % math.tau
        for _ in range(3):
            ex, ez = self.outline(turn)
            turn = turn % math.tau
        reach = math.hypot(ex, ez - self.CENTRE)
        rho = min(1.0, math.hypot(x, z - self.CENTRE) / reach)
        place = turn / math.tau * 96
        low = int(place) % 96
        edge = mix(self.edges[low], self.edges[(low + 1) % 96], place - int(place))
        dome = (1 - rho ** 2.3) ** 0.72
        keel = 0.0035 * math.exp(-((x / 0.016) ** 2)) * smoothstep(1.0, 0.3, rho)
        chin = 0.004 * math.exp(-(((z - 1.70) / 0.022) ** 2) - (x / 0.03) ** 2) * (1 - rho ** 4)
        return Vector((x, mix(edge, self.front, dome) - keel - chin, z))


def cut_hood_under_mask(hood, shape):
    """The face opening: nothing is left of the hood where the mask covers it."""
    def covered(face):
        middle = sum((hood.verts[i] for i in face), Vector()) / len(face)
        if middle.y > -0.045:
            return False
        turn = math.atan2(middle.x / shape.WIDTH, (middle.z - shape.CENTRE) / shape.HALF)
        x, z = shape.outline(turn)
        return math.hypot(middle.x, middle.z - shape.CENTRE) < 0.985 * math.hypot(x, z - shape.CENTRE)

    left = [i for i, face in enumerate(hood.faces) if not covered(face)]
    for name in ("faces", "charts", "cloth", "zones"):
        setattr(hood, name, [getattr(hood, name)[i] for i in left])


def make_mask(shape):
    rings, columns = 13, 48
    rows = []
    for r in range(1, rings + 1):
        rho = (r / rings) ** 0.8
        row = []
        for c in range(columns):
            x, z = shape.outline(math.tau * c / columns)
            row.append(shape.at(x * rho, shape.CENTRE + (z - shape.CENTRE) * rho))
        rows.append(row)
    rolled = [p + Vector((-p.x * 0.02, 0.0025, (shape.CENTRE - p.z) * 0.02)) for p in rows[-1]]
    inner = [p + Vector((-p.x * 0.09, 0.0045, (shape.CENTRE - p.z) * 0.06)) for p in rows[-1]]
    rows += [rolled, inner]
    part = grid("porcelain", rows, True, "mask", away=lambda m: Vector((0, 0, shape.CENTRE)))
    centre = len(part.verts)
    part.verts.append(shape.at(0, shape.CENTRE))
    for c in range(columns):
        part.add_face((centre, c, (c + 1) % columns))
    probe = part.faces[-1]
    a, b, c = (part.verts[i] for i in probe)
    if (b - a).cross(c - a).y > 0:
        part.faces[-columns:] = [tuple(reversed(f)) for f in part.faces[-columns:]]
    piping_path = []
    for i in range(49):
        x, z = shape.outline(math.tau * i / 48)
        edge = shape.edges[(i * 2) % 96]
        piping_path.append(Vector((x * 1.035, edge + 0.0035, shape.CENTRE + (z - shape.CENTRE) * 1.03)))
    piping = tube("trim", piping_path[:-1] + [piping_path[0]], 0.0060, 6, capped=False, normal=FRONT)
    piping.weights = [{"head": 1.0} for _ in piping.verts]
    return part, piping


# Mended cracks, in the mask's own width and height: -1 to 1 across and up.
REPAIR_LINES = {
    "a": [[(0.42, 0.99), (0.34, 0.66), (0.45, 0.38), (0.30, 0.10), (0.36, -0.18), (0.20, -0.44)],
          [(0.45, 0.38), (0.66, 0.24), (0.80, 0.02)]],
    "b": [[(-0.97, 0.18), (-0.70, 0.10), (-0.50, 0.24), (-0.30, 0.02), (-0.34, -0.30), (-0.16, -0.58),
           (-0.22, -0.97)], [(-0.34, -0.30), (-0.58, -0.44)]],
    "c": [[(0.16, 0.99), (0.24, 0.74), (0.12, 0.52)],
          [(0.86, -0.36), (0.60, -0.30), (0.46, -0.46), (0.22, -0.52), (0.10, -0.72), (0.12, -0.99)]],
}


def make_repair_line(shape, name):
    rng = random.Random(name)
    parts = []
    for line in REPAIR_LINES[name]:
        points = []
        for (ax, az), (bx, bz) in zip(line, line[1:]):
            steps = max(2, int(math.hypot((bx - ax) * 0.08, (bz - az) * 0.118) / 0.0055))
            for i in range(steps):
                t = i / steps
                wobble = 0.012 * math.sin(math.pi * t)
                points.append((mix(ax, bx, t) + rng.uniform(-1, 1) * wobble,
                               mix(az, bz, t) + rng.uniform(-1, 1) * wobble))
        points.append(line[-1])
        rows = []
        for i, (x, z) in enumerate(points):
            before, after = points[max(0, i - 1)], points[min(len(points) - 1, i + 1)]
            along = Vector(((after[0] - before[0]) * 0.08, (after[1] - before[1]) * 0.118)).normalized()
            across = Vector((-along.y, along.x))
            width = 0.00125 * rng.uniform(0.75, 1.25) * mix(1, 0.45, i / len(points))
            row = []
            for u, lift in ((-1, -0.0006), (-0.45, 0.0006), (0.45, 0.0006), (1, -0.0006)):
                px = x * shape.WIDTH + across.x * width * u
                pz = shape.CENTRE + z * shape.HALF + across.y * width * u
                row.append(shape.at(px, pz) + Vector((px * 1.5, -1, 0)).normalized() * lift)
            rows.append(row)
        part = grid("gold", rows, False, f"mask_line_{name}", away=lambda m: Vector((0, 0.2, 1.78)))
        parts.append(part)
    return parts


def path_on(surface, points, lift):
    """Lays a line, given as seen from the front, on the chest."""
    result = []
    for x, z in points:
        hit = (None,)
        while not hit[0] or hit[0].y > -0.02:
            hit = surface.ray_cast(Vector((x, -0.5, z)), Vector((0, 1, 0)))
            z -= 0.003
        result.append((hit[0] + hit[1] * lift, hit[1]))
    return result


def closure_point(t):
    """From the collar, across the chest, to the wearer's right side."""
    a, b, c, d = Vector((0.026, 1.618)), Vector((-0.040, 1.505)), Vector((-0.150, 1.470)), Vector((-0.142, 1.215))
    s = 1 - t
    return a * s ** 3 + b * 3 * s * s * t + c * 3 * s * t * t + d * t ** 3


def make_placket(tunic, form):
    surface = surface_of([tunic])
    count = 30
    line = [closure_point(i / (count - 1)) for i in range(count)]
    rows = []
    for i, p in enumerate(line):
        along = (line[min(i + 1, count - 1)] - line[max(i - 1, 0)]).normalized()
        across = Vector((-along.y, along.x))
        row = []
        for u, lift in ((-1, -0.002), (-0.92, 0.0045), (0, 0.0055), (0.92, 0.0045), (1, -0.002)):
            q = p + across * 0.0135 * u
            row.append(path_on(surface, [q], lift)[0][0])
        rows.append(row)
    strip = grid("trim", rows, False, away=lambda m: Vector((0, 0, m.z)))
    strip.weigh(form)
    parts = [strip]
    for t in (0.10, 0.28, 0.46, 0.64, 0.82):
        p = closure_point(t)
        along2 = (closure_point(t + 0.02) - closure_point(t - 0.02)).normalized()
        across2 = Vector((-along2.y, along2.x))
        (seat, normal), = path_on(surface, [p], 0.010)
        (left, _), (right, _) = path_on(surface, [p + across2 * 0.03, p - across2 * 0.03], 0.010)
        across = (left - right).normalized()
        parts += toggle(seat, normal, across, form, surface)
    return parts


def toggle(seat, normal, across, form, surface):
    along = normal.cross(across).normalized()
    barrel = tube("brass", [seat + across * 0.0 + along * x for x in (-0.017, -0.0155, -0.006, 0.006, 0.0155, 0.017)],
                  lambda t: (0.0028, 0.0048, 0.0058, 0.0058, 0.0048, 0.0028)[round(t * 5)], 8, normal=normal)
    parts = [barrel]
    for sign in (-1, 1):
        loop = []
        for i in range(11):
            a = math.tau * (i / 10)
            reach = 0.019 - 0.017 * math.cos(a)
            place = seat + across * sign * reach + along * 0.0062 * math.sin(a) * (1 - 0.35 * math.cos(a))
            hit = surface.ray_cast(place + normal * 0.03, -normal, 0.08)
            lift = mix(0.0085, 0.0012, smoothstep(0.011, 0.018, reach))
            loop.append(hit[0] + normal * lift if hit[0] else place)
        parts.append(tube("cord", loop, 0.0024, 5, capped=False, normal=normal))
    weights = form.weights_at(seat)
    for part in parts:
        part.weights = [dict(weights) for _ in part.verts]
    return parts


def make_bindings(body, form, side):
    knee, ankle = body.joints[f"calf_{side}"], body.joints[f"foot_{side}"]
    rows, columns = [], 28
    levels = 31
    for r in range(levels):
        z = mix(0.405, 0.115, r / (levels - 1))
        centre = knee.lerp(ankle, (knee.z - z) / (knee.z - ankle.z))
        row = []
        for c in range(columns):
            angle = math.tau * c / columns
            out = Vector((math.sin(angle), -math.cos(angle), 0))
            radius = form.outside(centre, out, 0.16) or 0.05
            turn = angle if side == "l" else math.tau - angle
            phase = ((0.405 - z) / 0.040 + turn / math.tau) % 1.0
            radius += 0.0075 + 0.0065 * smoothstep(0.17, 0.135, z) + 0.0058 * (phase if phase < 0.86 else (1 - phase) / 0.14 * 0.86)
            radius += 0.002 * noise.noise(Vector((angle, z * 40, 2)))
            row.append(centre + out * radius)
        rows.append(row)
    rows[0] = [p.lerp(Vector((knee.lerp(ankle, 0.31).x, knee.lerp(ankle, 0.31).y, p.z)), 0.12) for p in rows[0]]
    part = grid("binding", rows, True, split=2,
                away=lambda m: knee.lerp(ankle, (knee.z - m.z) / (knee.z - ankle.z)))
    if side == "r":
        part.cloth = [[(-s, t) for s, t in c] for c in part.cloth]
    for i, v in enumerate(part.verts):
        turn = (i % columns) / columns if side == "l" else 1 - (i % columns) / columns
        phase = ((0.405 - v.z) / 0.040 + turn) % 1.0
        part.seam.append(0.040 * min(phase, 1 - phase))
    part.weigh(form)
    part.rim(0.005, 0.012)
    return part


def remeshed_foot(body, side):
    def keep(bone, p):
        return bone in (f"foot_{side}", f"ball_{side}", f"calf_{side}") and p.z < 0.19

    foot = shell(body, "boot", keep, lambda p, b: 0.0, 1)
    normals = foot.normals()
    foot.verts = [v + n * 0.0095 for v, n in zip(foot.verts, normals)]
    mesh = bpy.data.meshes.new("foot")
    mesh.from_pydata(foot.verts, [], foot.faces)
    obj = bpy.data.objects.new("foot", mesh)
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary])
    bm.to_mesh(mesh)
    bm.free()
    mesh.remesh_voxel_size = 0.0045
    bpy.ops.object.voxel_remesh()
    for name, kind, values in (("soft", "SMOOTH", {"factor": 0.6, "iterations": 26}),
                               ("few", "DECIMATE", {"ratio": min(1, 1500 / (2 * len(obj.data.polygons)))})):
        modifier = obj.modifiers.new(name, kind)
        for key, value in values.items():
            setattr(modifier, key, value)
        bpy.ops.object.modifier_apply(modifier=name)
    bmesh_ = bmesh.new()
    bmesh_.from_mesh(obj.data)
    bmesh.ops.delete(bmesh_, geom=[f for f in bmesh_.faces if f.calc_center_median().z > 0.140], context="FACES")
    bmesh_.verts.index_update()
    verts = [v.co.copy() for v in bmesh_.verts]
    faces = [[v.index for v in f.verts] for f in bmesh_.faces]
    bmesh_.free()
    bpy.data.objects.remove(obj)
    return verts, faces


def make_boot(body, form, side):
    verts, faces = remeshed_foot(body, side)
    part = Part("boot")
    part.verts = [Vector((v.x, v.y, max(0.006, v.z))) for v in verts]
    ankle = body.joints[f"foot_{side}"]
    toe = body.bones[f"ball_{side}"][1]
    axis = Vector((toe.x - ankle.x, toe.y - ankle.y, 0)).normalized()
    across = UP.cross(axis)
    for face in faces:
        points = [part.verts[i] for i in face]
        middle = sum(points, Vector()) / len(points)
        normal = (points[1] - points[0]).cross(points[2] - points[0]).normalized()
        chart = 20 if normal.z < -0.75 and middle.z < 0.02 else 10 * int((middle - ankle).dot(across) > 0)
        cloth = [((p - ankle).dot(axis), p.z + abs((p - ankle).dot(across))) for p in points]
        part.add_face(face, chart, cloth)
    even_out_charts(part)
    part.weigh(form)
    top = {i for i, v in enumerate(part.verts)
           if abs((v - ankle).dot(across)) < 0.004 and v.z > 0.03 and (v - ankle).dot(axis) > 0}
    if top:
        seam_distance(part, top)
    part.fold = [0.5] * len(part.verts)
    parts = [part]
    low = [v for v in part.verts if v.z < 0.022]
    heel, front = min((v - ankle).dot(axis) for v in low), max((v - ankle).dot(axis) for v in low)
    for start, end, bone in ((heel, heel + 0.092, f"foot_{side}"), (heel + 0.150, front, None)):
        piece = [v for v in low if start - 0.004 <= (v - ankle).dot(axis) <= end + 0.004]
        flat = [((v - ankle).dot(axis), (v - ankle).dot(across)) for v in piece]
        outline = [Vector(flat[i]) for i in convex_hull_2d(flat)]
        centre = sum(outline, Vector((0, 0))) / len(outline)
        ring = []
        for i in range(28):
            angle = math.tau * i / 28
            ray = Vector((math.cos(angle), math.sin(angle)))
            best = 0
            for a, b in zip(outline, outline[1:] + outline[:1]):
                a2, b2 = a - centre, b - centre
                edge = b2 - a2
                cross = ray.x * edge.y - ray.y * edge.x
                if abs(cross) > 1e-9:
                    d = (a2.x * edge.y - a2.y * edge.x) / cross
                    s = (a2.x * ray.y - a2.y * ray.x) / cross
                    if d > 0 and -1e-6 <= s <= 1 + 1e-6:
                        best = max(best, d)
            ring.append(centre + ray * best)
        rows = []
        for grow, z in ((-0.004, 0.017), (0.0022, 0.0145), (0.0028, 0.004), (-0.001, 0.0), (-0.012, 0.0)):
            rows.append([Vector((ankle.x, ankle.y, z)) + axis * q.x + across * q.y
                         for q in (centre + (p - centre) * (1 + grow / max(0.02, (p - centre).length))
                                   for p in ring)])
        middle = Vector((ankle.x, ankle.y, 0.008)) + axis * centre.x + across * centre.y
        sole = grid("sole", rows, True, away=lambda m: middle)
        size = len(sole.verts)
        bottom = list(range(size - 28, size))
        area = sum(((sole.verts[bottom[i]] - middle).cross(sole.verts[bottom[(i + 1) % 28]] - middle)).z
                   for i in range(28))
        sole.add_face(bottom[::-1] if area > 0 else bottom, 1)
        if bone:
            sole.weights = [{bone: 1.0} for _ in sole.verts]
        else:
            sole.weigh(form)
        parts.append(sole)
    return parts


def make_glove(body, form, side):
    joints = body.joints
    wrist, elbow = joints[f"hand_{side}"], joints[f"lowerarm_{side}"]
    along = (wrist - elbow).normalized()
    fingers = ("index", "middle", "ring", "pinky", "thumb")
    index, pinky = joints[f"index_01_{side}"] - wrist, joints[f"pinky_01_{side}"] - wrist
    palm = index.cross(pinky).normalized()
    if palm.dot(Vector((-0.5 if side == "l" else 0.5, 0, -1))) < 0:
        palm = -palm
    back = -palm
    reach = joints[f"middle_01_{side}"] - wrist

    def keep(bone, p):
        if bone == f"lowerarm_{side}":
            return (p - wrist).dot(along) > -0.075
        return bone == f"hand_{side}" or bone.startswith(fingers) and bone.endswith(side)

    def ease(p, bone):
        return 0.0028 + 0.0095 * smoothstep(0.005, -0.055, (p - wrist).dot(along))

    part = shell(body, "glove", keep, ease, 5)
    for i in {i for e in part.boundary() for i in e}:
        part.verts[i] += along * (-0.080 - (part.verts[i] - wrist).dot(along))
    part = decimated(part, 0.62)
    for index_, face in enumerate(part.faces):
        points = [part.verts[i] for i in face]
        normal = (points[1] - points[0]).cross(points[2] - points[0])
        part.charts[index_] = int(normal.dot(back) > 0)
        side_axis = reach.normalized().cross(back)
        part.cloth[index_] = [((p - wrist).dot(side_axis), (p - wrist).dot(reach.normalized())) for p in points]
    even_out_charts(part)
    part.fold = [0.4] * len(part.verts)
    seam_distance(part, {i for e in part.boundary() for i in e})
    part.rim(0.004, 0.012)
    surface = surface_of([part])
    parts = [part]

    def pad(centre, along_, across_, length, width, height, rows_, columns_, ribs):
        rows = []
        for r in range(rows_ + 1):
            row = []
            for c in range(columns_ + 1):
                u, v = c / columns_ * 2 - 1, r / rows_ * 2 - 1
                shrink = 1 - 0.16 * v * v
                q = centre + along_ * v * length / 2 * (1 - 0.10 * u * u) + across_ * u * width / 2 * shrink
                hit = surface.ray_cast(q + back * 0.05, -back, 0.09)
                base = hit[0] if hit[0] else q
                dome = max(0.0, (1 - u ** 4) * (1 - v ** 4)) ** 0.5
                groove = 1 - 0.35 * (abs(math.sin(math.pi * ribs * (v + 1) / 2)) < 0.3)
                row.append(base + back * (height * dome * groove - 0.0025 * (1 - dome)))
            rows.append(row)
        sheet = grid("pad", rows, False, away=lambda m: centre - back * 0.06)
        sheet.weigh(form)
        return sheet

    across = (index - pinky).normalized()
    parts.append(pad(wrist + reach * 0.56, reach.normalized(), across, 0.078, 0.076, 0.0085, 10, 6, 3))
    parts.append(pad(wrist + along * -0.034 + back * 0.02, along, along.cross(back).normalized(), 0.066, 0.060, 0.007, 6, 6, 2))
    for finger in ("index", "middle", "ring", "pinky"):
        a, b = joints[f"{finger}_01_{side}"], joints[f"{finger}_02_{side}"]
        run = (b - a).normalized()
        cross = (across - run * across.dot(run)).normalized()
        parts.append(pad(a.lerp(b, 0.42) + back * 0.012, run, cross, (b - a).length * 0.86, 0.0165, 0.0055, 4, 4, 1))
    return parts


def decimated(part, ratio):
    mesh = bpy.data.meshes.new("part")
    mesh.from_pydata(part.verts, [], part.faces)
    obj = bpy.data.objects.new("part", mesh)
    bpy.context.scene.collection.objects.link(obj)
    names = sorted({n for w in part.weights for n in w})
    for name in names:
        group = obj.vertex_groups.new(name=name)
        for i, weights in enumerate(part.weights):
            if name in weights:
                group.add([i], weights[name], "REPLACE")
    bpy.context.view_layer.objects.active = obj
    obj.modifiers.new("few", "DECIMATE").ratio = ratio
    bpy.ops.object.modifier_apply(modifier="few")
    result = Part(part.zone, part.piece)
    result.verts = [v.co.copy() for v in obj.data.vertices]
    result.weights = [{names[g.group]: g.weight for g in v.groups} for v in obj.data.vertices]
    for polygon in obj.data.polygons:
        result.add_face(polygon.vertices)
    bpy.data.objects.remove(obj)
    return result


# ---- the skeleton ------------------------------------------------------------


def add_bones(rig):
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    bones = rig.data.edit_bones

    def add(name, parent, head, tail):
        bone = bones.new(name)
        bone.head, bone.tail = head, tail
        bone.parent = bones[parent]
        bone.align_roll(FRONT)

    for side in "lr":
        hip, knee = bones[f"thigh_{side}"].head.copy(), bones[f"calf_{side}"].head.copy()
        elbow, wrist = bones[f"lowerarm_{side}"].head.copy(), bones[f"hand_{side}"].head.copy()
        for name, parent, head, tail in (
            (f"lowerarm_twist_01_{side}", f"lowerarm_{side}", elbow.lerp(wrist, 0.5), wrist),
            (f"thigh_twist_01_{side}", f"thigh_{side}", hip, hip.lerp(knee, 0.5)),
        ):
            add(name, parent, head, tail)
            bones[name].roll = bones[parent].roll
        for face, y in (("front", -0.03), ("back", 0.03)):
            middle = Vector((hip.x, hip.y + y, 0.90))
            add(f"skirt_{face}_{side}_01", "pelvis", hip, middle)
            add(f"skirt_{face}_{side}_02", f"skirt_{face}_{side}_01", middle, Vector((hip.x, hip.y + 1.5 * y, SKIRT_HEM)))
    hip = bones["thigh_l"].head.copy()
    for name in "ab":
        middle = Vector((hip.x, hip.y - 0.06, 0.90))
        add(f"sash_end_{name}_01", "pelvis", hip, middle)
        add(f"sash_end_{name}_02", f"sash_end_{name}_01", middle, Vector((hip.x, hip.y - 0.08, 0.74)))
    bpy.ops.object.mode_set(mode="OBJECT")


def share_with_twist_bones(weights, point, joints):
    result = dict(weights)
    for side in "lr":
        arm, thigh = f"lowerarm_{side}", f"thigh_{side}"
        if arm in result:
            a, b = joints[arm], joints[f"hand_{side}"]
            share = smoothstep(0.1, 0.95, (point - a).dot(b - a) / (b - a).length_squared)
            result[f"lowerarm_twist_01_{side}"] = result[arm] * share
            result[arm] *= 1 - share
        if thigh in result:
            a, b = joints[thigh], joints[f"calf_{side}"]
            share = 1 - smoothstep(0.05, 0.75, (point - a).dot(b - a) / (b - a).length_squared)
            result[f"thigh_twist_01_{side}"] = result[thigh] * share
            result[thigh] *= 1 - share
    return result


def four_strongest(weights):
    top = sorted(weights.items(), key=lambda item: -item[1])[:4]
    total = sum(w for _, w in top)
    return {name: w / total for name, w in top if w / total > 0.002}


# ---- one mesh, its UVs and the bake ------------------------------------------


def assemble(parts, name, materials):
    mesh = bpy.data.meshes.new(name)
    verts, faces, zones, pieces, charts, cloth, seam, fold, weights = [], [], [], [], [], [], [], [], []
    order = list(dict.fromkeys(z for part in parts for z in part.zones))
    piece_names = list(dict.fromkeys(part.piece for part in parts))
    for number, part in enumerate(parts):
        part.finish_defaults()
        base = len(verts)
        verts += part.verts
        seam += part.seam
        fold += part.fold
        weights += part.weights or [{} for _ in part.verts]
        for face, chart, flat, zone in zip(part.faces, part.charts, part.cloth, part.zones):
            faces.append([i + base for i in face])
            charts.append(number * 10000 + chart)
            zones.append(order.index(zone))
            pieces.append(piece_names.index(part.piece))
            cloth += flat or [(part.verts[i].x + part.verts[i].y, part.verts[i].z) for i in face]
    mesh.from_pydata(verts, [], faces)
    for zone in order:
        mesh.materials.append(materials[zone])
    mesh.polygons.foreach_set("material_index", zones)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    for label, values in (("piece", pieces), ("chart", charts)):
        mesh.attributes.new(label, "INT", "FACE").data.foreach_set("value", values)
    for label, values in (("seam", seam), ("fold", fold)):
        mesh.attributes.new(label, "FLOAT", "POINT").data.foreach_set("value", values)
    mesh.uv_layers.new(name="atlas")
    layer = mesh.uv_layers.new(name="cloth")
    layer.data.foreach_set("uv", [x for pair in cloth for x in pair])
    mesh.uv_layers.active = mesh.uv_layers["atlas"]
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    owner = {}
    for polygon in mesh.polygons:
        for key in polygon.edge_keys:
            owner.setdefault(key, set()).add(charts[polygon.index])
    for edge in mesh.edges:
        edge.use_seam = len(owner.get(edge.key, ())) > 1
    return obj, piece_names, weights


def only(obj):
    bpy.context.view_layer.update()
    for other in [o for o in bpy.context.view_layer.objects if o]:
        other.select_set(other == obj)
    bpy.context.view_layer.objects.active = obj


def triangulate(mesh):
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()


def unwrap(obj, margin):
    only(obj)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.unwrap(method="ANGLE_BASED", margin=0.001)
    bpy.ops.uv.average_islands_scale()
    bpy.ops.object.mode_set(mode="OBJECT")
    hidden = [i for i, m in enumerate(obj.data.materials) if m.name == "zone_lining"]
    flat = obj.data.uv_layers.active.data
    for polygon in obj.data.polygons:
        if polygon.material_index in hidden:
            for loop in polygon.loop_indices:
                flat[loop].uv *= 0.4
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.pack_islands(rotate=True, margin_method="FRACTION", margin=margin)
    bpy.ops.object.mode_set(mode="OBJECT")
    triangulate(obj.data)


class Nodes:
    """Arithmetic on shader sockets."""

    def __init__(self, tree):
        self.tree = tree

    def new(self, kind, **settings):
        node = self.tree.nodes.new(kind)
        for key, value in settings.items():
            setattr(node, key, value)
        return node

    def put(self, socket, value):
        if isinstance(value, Term):
            self.tree.links.new(value.socket, socket)
        else:
            socket.default_value = value

    def math(self, operation, *values, clamp=False):
        node = self.new("ShaderNodeMath", operation=operation, use_clamp=clamp)
        for socket, value in zip(node.inputs, values):
            self.put(socket, value)
        return Term(self, node.outputs[0])

    def attribute(self, name):
        return Term(self, self.new("ShaderNodeAttribute", attribute_name=name).outputs["Fac"])

    def cloth(self):
        uv = self.new("ShaderNodeUVMap", uv_map="cloth")
        split = self.new("ShaderNodeSeparateXYZ")
        self.tree.links.new(uv.outputs[0], split.inputs[0])
        return Term(self, split.outputs[0]), Term(self, split.outputs[1])

    def vector(self, x, y, z=0.0):
        node = self.new("ShaderNodeCombineXYZ")
        for socket, value in zip(node.inputs, (x, y, z)):
            self.put(socket, value)
        return Term(self, node.outputs[0])

    def position(self):
        return Term(self, self.new("ShaderNodeNewGeometry").outputs["Position"])

    def noise(self, vector, scale, detail=3.0, rough=0.55):
        node = self.new("ShaderNodeTexNoise")
        self.put(node.inputs["Vector"], vector)
        node.inputs["Scale"].default_value = scale
        node.inputs["Detail"].default_value = detail
        node.inputs["Roughness"].default_value = rough
        return Term(self, node.outputs[0])

    def ramp(self, low, high, value):
        node = self.new("ShaderNodeMapRange", interpolation_type="SMOOTHSTEP")
        self.put(node.inputs[0], value)
        node.inputs[1].default_value, node.inputs[2].default_value = low, high
        return Term(self, node.outputs[0])

    def blend(self, factor, a, b):
        node = self.new("ShaderNodeMix", data_type="RGBA")
        self.put(node.inputs[0], factor)
        self.put(node.inputs[6], a if isinstance(a, Term) else (*a, 1))
        self.put(node.inputs[7], b if isinstance(b, Term) else (*b, 1))
        return Term(self, node.outputs[2])

    def shade(self, colour, amount):
        node = self.new("ShaderNodeMix", data_type="RGBA", blend_type="MULTIPLY")
        node.inputs[0].default_value = 1.0
        self.put(node.inputs[6], colour if isinstance(colour, Term) else (*colour, 1))
        grey = self.new("ShaderNodeCombineColor")
        for socket in grey.inputs[:3]:
            self.put(socket, amount)
        self.tree.links.new(grey.outputs[0], node.inputs[7])
        return Term(self, node.outputs[2])


class Term:
    def __init__(self, nodes, socket):
        self.nodes, self.socket = nodes, socket

    def _do(self, operation, a, b):
        return self.nodes.math(operation, a, b)

    __add__ = lambda s, o: s._do("ADD", s, o)
    __radd__ = lambda s, o: s._do("ADD", o, s)
    __sub__ = lambda s, o: s._do("SUBTRACT", s, o)
    __rsub__ = lambda s, o: s._do("SUBTRACT", o, s)
    __mul__ = lambda s, o: s._do("MULTIPLY", s, o)
    __rmul__ = lambda s, o: s._do("MULTIPLY", o, s)
    __truediv__ = lambda s, o: s._do("DIVIDE", s, o)

    def of(self, operation, *others):
        return self.nodes.math(operation, self, *others)


def line_distance(n, value):
    """0 on the lines at whole numbers, 0.5 half way between them."""
    return 0.5 - (value.of("FRACT") - 0.5).of("ABSOLUTE")


def stitched_seam(n, seam, s, t):
    groove = 1 - n.ramp(0.0, 0.0045, seam)
    row = 1 - n.ramp(0.0006, 0.0018, (seam - 0.008).of("ABSOLUTE"))
    thread = n.ramp(-0.2, 0.5, ((s + t) * (math.tau / 0.006)).of("SINE"))
    return groove, row, thread


def zone_surface(n, zone):
    """Height in metres, colour, roughness and metalness of a zone."""
    s, t = n.cloth()
    seam, fold = n.attribute("seam"), n.attribute("fold")
    place = n.position()
    flat = n.vector(s, t)
    broad = n.noise(place, 7.0, 4)
    slub = n.noise(n.vector(s * 0.35, t * 1.0), 420.0, 2)
    slub2 = n.noise(n.vector(s * 1.0, t * 0.35), 420.0, 2)
    weave = (slub + slub2) * 0.5
    crease = (n.noise(n.vector(s * 0.35, t, 1.3), 24.0, 3, 0.5) - 0.5).of("ABSOLUTE")
    folds = (0.16 - crease).of("MAXIMUM", 0.0) * fold * 0.022
    groove, row, thread = stitched_seam(n, seam, s, t)
    fade = 0.80 + broad * 0.42
    cloth_height = weave * 0.0007 + folds - groove * 0.0022 - row * 0.0009 * thread

    if zone in ("quilt", "sleeve", "collar", "lining"):
        blue = n.blend(broad, (0.062, 0.098, 0.150), (0.092, 0.135, 0.190))
        if zone == "quilt":
            a, b = (s + t * 0.72) / 0.052, (s - t * 0.72) / 0.052
            da, db = line_distance(n, a), line_distance(n, b)
            near = da.of("MINIMUM", db)
            dotted = n.ramp(-0.3, 0.4, ((a + b) * (math.tau * 6)).of("SINE"))
        elif zone in ("sleeve", "collar"):
            near = line_distance(n, t / (0.026 if zone == "sleeve" else 0.021))
            dotted = n.ramp(-0.3, 0.4, (s * (math.tau / 0.0065)).of("SINE"))
        else:
            return weave * 0.0006, n.shade((0.040, 0.052, 0.072), fade), 0.93, 0.0
        puff = n.ramp(0.0, 0.30, near).of("POWER", 0.6)
        stitch = 1 - n.ramp(0.010, 0.034, near)
        pucker = (n.noise(flat, 120.0, 2) - 0.5) * (1 - n.ramp(0.02, 0.25, near))
        height = cloth_height + puff * 0.0052 + pucker * 0.0016 + stitch * dotted * 0.0008
        colour = n.shade(blue, fade * (0.62 + puff * 0.40) * (0.86 + weave * 0.28) * (1 - groove * 0.45))
        colour = n.blend(stitch * dotted * 0.30, colour, (0.17, 0.205, 0.24))
        return height, colour, 0.80 + weave * 0.16 - puff * 0.05, 0.0
    if zone == "hood":
        colour = n.shade((0.078, 0.116, 0.168), fade * (0.84 + weave * 0.32) * (1 - groove * 0.4))
        return cloth_height, colour, 0.84 + weave * 0.12, 0.0
    if zone == "trim":
        colour = n.shade((0.022, 0.032, 0.052), fade * (0.8 + weave * 0.4))
        return weave * 0.0008, colour, 0.62 + weave * 0.2, 0.0
    if zone == "cord":
        twist = ((s * 3 + t * 1.4) * (math.tau / 0.006)).of("SINE")
        return twist * 0.0005, n.shade((0.030, 0.040, 0.060), 0.8 + twist * 0.2), 0.7, 0.0
    if zone == "brass":
        wear = n.noise(place, 160.0, 4)
        colour = n.blend(n.ramp(0.35, 0.65, wear), (0.38, 0.235, 0.080), (0.72, 0.50, 0.20))
        return wear * 0.0003, colour, 0.22 + wear * 0.34, 1.0
    if zone == "trousers":
        dust = n.ramp(0.62, 0.38, t + broad * 0.12)
        colour = n.shade((0.038, 0.047, 0.060), fade * (0.78 + weave * 0.44) * (1 - groove * 0.4))
        colour = n.blend(dust * 0.16, colour, (0.12, 0.11, 0.10))
        return cloth_height + folds * 0.5, colour, 0.86 + weave * 0.1, 0.0
    if zone == "binding":
        ribs = (t * (math.tau / 0.0045)).of("SINE")
        colour = n.shade((0.066, 0.075, 0.088), fade * (0.78 + weave * 0.4))
        colour = n.blend(n.ramp(0.30, 0.10, t * 0.0 + n.noise(place, 18.0, 3)) * 0.4, colour, (0.13, 0.12, 0.10))
        wrap = 1 - n.ramp(0.0, 0.012, seam)
        return ribs * 0.00025 + weave * 0.0007 - wrap * 0.0016, n.shade(colour, 1 - wrap * 0.6), 0.90, 0.0
    if zone == "sash":
        grain = n.noise(n.vector(s * 0.10, t), 300.0, 3)
        long_folds = (n.noise(n.vector(s * 0.12, t, 0.4), 46.0, 2) - 0.5)
        colour = n.shade((0.50, 0.255, 0.052), (0.74 + broad * 0.36) * (0.82 + grain * 0.34) * (1.0 + long_folds * 0.5))
        return grain * 0.0007 + long_folds * 0.006 + folds * 0.4, colour, 0.60 + grain * 0.2, 0.0
    if zone in ("boot", "glove", "pad"):
        pores = n.noise(place, 260.0, 3)
        base = {"boot": (0.026, 0.027, 0.031), "glove": (0.040, 0.043, 0.052), "pad": (0.058, 0.070, 0.090)}[zone]
        scuff = n.ramp(0.58, 0.75, n.noise(place, 34.0, 5))
        colour = n.blend(scuff * 0.30, n.shade(base, 0.7 + broad * 0.6), (0.13, 0.12, 0.11))
        if zone == "pad":
            return pores * 0.0004 + n.noise(place, 60.0, 2) * 0.0008, colour, 0.52 + pores * 0.22, 0.0
        return pores * 0.0006 + folds * 0.8 - groove * 0.0018 - row * thread * 0.0007, colour, \
            0.55 + pores * 0.25 + scuff * 0.1, 0.0
    if zone == "sole":
        tread = ((s * (math.tau / 0.008)).of("SINE")) * 0.0006
        return tread, n.shade((0.030, 0.029, 0.028), 0.7 + broad * 0.6), 0.88, 0.0
    if zone == "porcelain":
        pool = n.noise(place, 16.0, 4)
        specks = n.ramp(0.735, 0.77, n.noise(place, 330.0, 1))
        colour = n.blend(pool, (0.80, 0.795, 0.765), (0.88, 0.875, 0.855))
        colour = n.blend(specks * 0.45, colour, (0.36, 0.33, 0.28))
        return n.noise(place, 26.0, 2) * 0.0012, colour, 0.10 + pool * 0.10, 0.0
    if zone == "wood":
        split = n.new("ShaderNodeSeparateXYZ")
        n.put(split.inputs[0], place)
        x, y, z = (Term(n, o) for o in split.outputs)
        grain = n.noise(n.vector(x * 1.0, y * 0.05, z * 1.0), 260.0, 4)
        band = n.noise(n.vector(x * 1.0, y * 0.12, z * 1.0), 70.0, 3)
        colour = n.blend(band, (0.020, 0.0085, 0.005), (0.105, 0.045, 0.021))
        return grain * 0.0005, n.shade(colour, 0.65 + grain * 0.7), 0.28 + grain * 0.22, 0.0
    raise ValueError(zone)


ZONES = ("quilt", "sleeve", "collar", "lining", "hood", "trim", "cord", "brass", "trousers",
         "binding", "sash", "boot", "glove", "pad", "sole", "porcelain", "wood")


class Bakery:
    """Procedural zone materials, baked into images a glTF material can use."""

    def __init__(self):
        self.materials, self.outputs = {}, {}
        for zone in ZONES:
            material = bpy.data.materials.new(f"zone_{zone}")
            material.use_nodes = True
            tree = material.node_tree
            tree.nodes.clear()
            n = Nodes(tree)
            height, colour, rough, metal = zone_surface(n, zone)
            bump = n.new("ShaderNodeBump")
            bump.inputs["Distance"].default_value = 1.0
            n.put(bump.inputs["Height"], height)
            diffuse = n.new("ShaderNodeBsdfDiffuse")
            tree.links.new(bump.outputs[0], diffuse.inputs["Normal"])
            glow = n.new("ShaderNodeEmission")
            out = n.new("ShaderNodeOutputMaterial")
            target = n.new("ShaderNodeTexImage")
            tree.nodes.active = target
            self.materials[zone] = material
            self.outputs[zone] = (n, colour, rough, metal, diffuse, glow, out, target)

    def show(self, what, image):
        for n, colour, rough, metal, diffuse, glow, out, target in self.outputs.values():
            target.image = image
            if what in ("NORMAL", "AO"):
                n.tree.links.new(diffuse.outputs[0], out.inputs[0])
                continue
            value = {"colour": colour, "rough": rough, "metal": metal}[what]
            for link in list(glow.inputs[0].links):
                n.tree.links.remove(link)
            if isinstance(value, Term):
                n.tree.links.new(value.socket, glow.inputs[0])
            else:
                glow.inputs[0].default_value = (value, value, value, 1)
            n.tree.links.new(glow.outputs[0], out.inputs[0])

    def bake(self, obj, what, size, samples):
        scene = bpy.context.scene
        scene.render.engine = "CYCLES"
        scene.cycles.samples = samples
        scene.cycles.use_denoising = False
        image = bpy.data.images.new(f"bake_{what}", size, size, float_buffer=True, is_data=True)
        self.show(what, image)
        only(obj)
        kind = what if what in ("NORMAL", "AO") else "EMIT"
        bpy.ops.object.bake(type=kind, margin=max(4, size // 256), use_clear=True)
        pixels = np.empty(size * size * 4, np.float32)
        image.pixels.foreach_get(pixels)
        bpy.data.images.remove(image)
        return pixels.reshape(size, size, 4)[..., :3]

    def images(self, obj, name, size, small=2):
        colour = self.bake(obj, "colour", size, 4)
        normal = self.bake(obj, "NORMAL", size, 4)
        occlusion = blurred(self.bake(obj, "AO", size // small, 32))
        rough = self.bake(obj, "rough", size // small, 4)
        metal = self.bake(obj, "metal", size // small, 1)
        surface = np.stack([mix(0.25, 1.0, occlusion[..., 0]), rough[..., 0], metal[..., 0]], -1)
        srgb = np.where(colour < 0.0031308, colour * 12.92, 1.055 * np.maximum(colour, 1e-6) ** (1 / 2.4) - 0.055)
        return {
            "colour": as_jpeg(srgb, f"{name}_colour", False, 88),
            "normal": as_jpeg(normal, f"{name}_normal", True, 88),
            "surface": as_jpeg(surface, f"{name}_surface", True, 88),
        }


def blurred(values):
    for axis in (0, 1):
        values = (np.roll(values, 1, axis) + np.roll(values, -1, axis) + 2 * values) / 4
    return values


def as_jpeg(values, name, is_data, quality):
    size = values.shape[0]
    image = bpy.data.images.new(name, size, size, is_data=is_data)
    pixels = np.ones((size, size, 4), np.float32)
    pixels[..., :3] = np.clip(values, 0, 1)
    image.pixels.foreach_set(pixels.ravel())
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / f"{name}.jpg"
        image.filepath_raw, image.file_format = str(path), "JPEG"
        image.save(quality=quality)
        bpy.data.images.remove(image)
        loaded = bpy.data.images.load(str(path))
        loaded.pack()
    loaded.name = name
    loaded.colorspace_settings.name = "Non-Color" if is_data else "sRGB"
    return loaded


def occlusion_output(tree, socket):
    group = bpy.data.node_groups.get("glTF Material Output")
    if not group:
        group = bpy.data.node_groups.new("glTF Material Output", "ShaderNodeTree")
        group.interface.new_socket("Occlusion", in_out="INPUT", socket_type="NodeSocketFloat")
    node = tree.nodes.new("ShaderNodeGroup")
    node.node_tree = group
    tree.links.new(socket, node.inputs["Occlusion"])


def finished_material(name, images=None, factor=None, colour=(1, 1, 1), rough=0.5, metal=0.0, coat=0.0):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    tree = material.node_tree
    shader = next(n for n in tree.nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Base Color"].default_value = (*colour, 1)
    shader.inputs["Roughness"].default_value = rough
    shader.inputs["Metallic"].default_value = metal
    if coat:
        shader.inputs["Coat Weight"].default_value = coat
        shader.inputs["Coat Roughness"].default_value = 0.04
    material.use_backface_culling = True
    if not images:
        return material

    def texture(key):
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = images[key]
        return node.outputs[0]

    base = texture("colour")
    if factor:
        multiply = tree.nodes.new("ShaderNodeMix")
        multiply.name = "tone"
        multiply.data_type, multiply.blend_type = "RGBA", "MULTIPLY"
        multiply.inputs[0].default_value = 1.0
        multiply.inputs[7].default_value = (*factor, 1)
        tree.links.new(base, multiply.inputs[6])
        base = multiply.outputs[2]
    tree.links.new(base, shader.inputs["Base Color"])
    split = tree.nodes.new("ShaderNodeSeparateColor")
    tree.links.new(texture("surface"), split.inputs[0])
    tree.links.new(split.outputs[1], shader.inputs["Roughness"])
    tree.links.new(split.outputs[2], shader.inputs["Metallic"])
    occlusion_output(tree, split.outputs[0])
    bend = tree.nodes.new("ShaderNodeNormalMap")
    tree.links.new(texture("normal"), bend.inputs["Color"])
    tree.links.new(bend.outputs[0], shader.inputs["Normal"])
    return material


def split_pieces(obj, piece_names, weights, rig, materials):
    """Cuts the baked mesh into its named nodes and skins them."""
    result = {}
    mesh = obj.data
    pieces = np.empty(len(mesh.polygons), int)
    mesh.attributes["piece"].data.foreach_get("value", pieces)
    for number, piece in enumerate(piece_names):
        copy = obj.copy()
        copy.data = mesh.copy()
        copy.name = copy.data.name = f"warden_{piece}"
        bpy.context.scene.collection.objects.link(copy)
        bm = bmesh.new()
        bm.from_mesh(copy.data)
        source = bm.verts.layers.int.new("source")
        for v in bm.verts:
            v[source] = v.index
        bm.faces.ensure_lookup_table()
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if pieces[f.index] != number], context="FACES")
        bm.to_mesh(copy.data)
        bm.free()
        sources = [d.value for d in copy.data.attributes["source"].data]
        copy.data.materials.clear()
        copy.data.materials.append(materials[piece])
        copy.data.polygons.foreach_set("material_index", [0] * len(copy.data.polygons))
        if rig:
            groups = {}
            for index, s in enumerate(sources):
                for name, weight in weights[s].items():
                    groups.setdefault(name, []).append((index, weight))
            for name, members in groups.items():
                group = copy.vertex_groups.new(name=name)
                for index, weight in members:
                    group.add([index], weight, "REPLACE")
            copy.parent = rig
            copy.modifiers.new("Armature", "ARMATURE").object = rig
        tidy(copy.data)
        only(copy)
        bpy.ops.object.shade_smooth_by_angle(angle=math.radians(58))
        result[piece] = (copy, [weights[s] for s in sources])
    bpy.data.objects.remove(obj)
    return result


def tidy(mesh):
    for name in ("source", "piece", "chart", "seam", "fold"):
        if name in mesh.attributes:
            mesh.attributes.remove(mesh.attributes[name])
    if "cloth" in mesh.uv_layers:
        mesh.uv_layers.remove(mesh.uv_layers["cloth"])


def on_head(obj, rig):
    obj.parent, obj.parent_type, obj.parent_bone = rig, "BONE", "head"
    bone = rig.data.bones["head"]
    joint = bone.matrix_local @ Matrix.Translation((0, bone.length, 0))
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = joint.inverted()


# ---- the hip corrective --------------------------------------------------------

HIP_FLEX_FULL = math.radians(110)


def add_hip_morphs(obj, weights, joints):
    """hip_flex_l and _r: what a leg swung forward by 110 degrees needs on top of
    its weights. The posed mesh is relaxed about the hip, then the difference is
    carried back through the skinning into the rest pose."""
    mesh = obj.data
    rest = np.array([v.co for v in mesh.vertices])
    same = {}
    for i, p in enumerate(rest):
        same.setdefault(tuple(np.round(p, 5)), len(same))
    edges = np.array([e.vertices for e in mesh.edges])
    obj.shape_key_add(name="Basis")
    for side in "lr":
        hip = np.array(joints[f"thigh_{side}"])
        turn = np.array(Matrix.Rotation(-HIP_FLEX_FULL, 3, "X"))
        moving = {f"thigh_{side}", f"thigh_twist_01_{side}", f"calf_{side}", f"foot_{side}"}
        share = np.array([sum(w for n, w in row.items() if n in moving) for row in weights])
        blend = share[:, None, None] * turn + (1 - share)[:, None, None] * np.eye(3)
        posed = np.einsum("nij,nj->ni", blend, rest - hip) + hip
        distance = np.linalg.norm(rest - hip, axis=1)
        region = np.clip((0.30 - distance) / 0.14, 0, 1)
        region = region ** 2 * (3 - 2 * region)
        sign = 1 if side == "l" else -1
        region *= np.clip((rest[:, 0] * sign + 0.03) / 0.05, 0, 1)
        region *= np.clip((1.17 - rest[:, 2]) / 0.05, 0, 1)
        degree = np.maximum(1, np.bincount(edges.ravel(), minlength=len(rest)))[:, None]
        region[np.bincount(edges.ravel(), minlength=len(rest)) == 0] = 0
        relaxed = posed.copy()
        for step in range(110):
            total = np.zeros_like(relaxed)
            np.add.at(total, edges[:, 0], relaxed[edges[:, 1]])
            np.add.at(total, edges[:, 1], relaxed[edges[:, 0]])
            pull = (total / degree - relaxed) * (0.55 if step % 2 == 0 else -0.30)
            relaxed += pull * region[:, None]
        delta = np.einsum("nij,nj->ni", np.linalg.inv(blend + 0.15 * np.eye(3) * (share * (1 - share))[:, None, None]), relaxed - posed)
        length = np.linalg.norm(delta, axis=1, keepdims=True)
        delta *= np.minimum(1, 0.07 / np.maximum(length, 1e-9))
        key = obj.shape_key_add(name=f"hip_flex_{side}")
        key.data.foreach_set("co", (rest + delta).ravel())
        print("MORPH", key.name, "largest", round(float(np.linalg.norm(delta, axis=1).max()), 4))


# ---- the baton -----------------------------------------------------------------


def make_baton(bakery):
    """60 cm along Y, the grip's middle at the origin."""
    start = -0.13

    def turned_part(zone, profile, sides=16):
        rows = [[Vector((math.cos(a) * r, start + y, math.sin(a) * r))
                 for a in (math.tau * k / sides for k in range(sides))] for y, r in profile]
        part = grid(zone, rows, True, "baton", split=1, away=lambda m: Vector((0, m.y, 0)))
        size = len(part.verts)
        for ring, chart, outward in ((list(range(sides)), 1, FRONT), (list(range(size - sides, size)), 2, -FRONT)):
            middle = len(part.verts)
            part.verts.append(sum((part.verts[i] for i in ring), Vector()) / sides)
            for k in range(sides):
                part.add_cap((middle, ring[(k + 1) % sides], ring[k]), chart, outward)
        return part

    grip = [(0.045 + i * 0.0165, 0.0142 + (0.0010 if i % 2 else -0.0004)) for i in range(11)]
    wood = turned_part("wood", [(0.028, 0.0140), *grip, (0.225, 0.0150), (0.30, 0.0146), (0.45, 0.0138), (0.572, 0.0130)])
    butt = turned_part("brass", [(0.0, 0.0085), (0.002, 0.0135), (0.006, 0.0165), (0.012, 0.0168), (0.018, 0.0158),
                                 (0.034, 0.0156), (0.036, 0.0170), (0.040, 0.0170), (0.042, 0.0145)])
    tip = turned_part("brass", [(0.555, 0.0136), (0.557, 0.0158), (0.561, 0.0158), (0.563, 0.0146), (0.588, 0.0143),
                                (0.594, 0.0132), (0.599, 0.0095), (0.600, 0.0060)])
    obj, _, _ = assemble([wood, butt, tip], "warden_baton", bakery.materials)
    unwrap(obj, 0.012)
    images = bakery.images(obj, "baton", 512, 1)
    obj.data.materials.clear()
    obj.data.materials.append(finished_material("warden_baton", images))
    obj.data.polygons.foreach_set("material_index", [0] * len(obj.data.polygons))
    tidy(obj.data)
    only(obj)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))
    print("TRIANGLES baton", sum(len(p.vertices) - 2 for p in obj.data.polygons))
    return obj


# ---- all of it -----------------------------------------------------------------


def make_bakery():
    bakery = Bakery()
    bpy.context.scene.world = bpy.data.worlds.new("bake")
    bpy.context.scene.world.light_settings.distance = 0.07
    return bakery


RULES = {
    "lowerarm_twist_01_*": "0.6 of the hand's roll about the forearm",
    "thigh_twist_01_*": "minus 0.6 of the thigh's roll about its own length",
    "skirt_front_*_01": "the thigh's swing while it goes forward; else its sideways part only",
    "skirt_back_*_01": "the thigh's swing while it goes backward; else its sideways part only",
    "sash_end_*_01": "as skirt_front_l_01",
    "*_02": "free, for follow-through",
    "hip_flex_*": "clamp(thigh flexion / 110 degrees)",
}


def main():
    body = Body(BODY)
    joints = body.joints
    torso_form = body.tree(lambda b, p: b.startswith(("spine", "clavicle", "neck")))
    head_form = body.tree(lambda b, p: b in ("head", "neck_01") or b == "spine_03" and p.z > 1.55)

    parts = [make_tunic(body)]
    tunic = parts[0]
    trousers = make_trousers(body)
    parts.append(trousers)
    skirt = make_skirt(trousers, tunic)
    parts += skirt
    band = make_sash(surface_of([tunic, *skirt]))
    band.weights = [waist_weights(v.z) for v in band.verts]
    parts += [band, *make_knot(band, skirt)]
    parts.append(make_collar(torso_form))
    hood = make_hood(head_form)
    parts.append(hood)
    shape = MaskShape(hood, head_form)
    mask, piping = make_mask(shape)
    cut_hood_under_mask(hood, shape)
    parts.append(piping)
    parts += make_placket(tunic, torso_form)
    for side in "lr":
        leg = body.tree(lambda b, p: b in (f"calf_{side}", f"foot_{side}", f"ball_{side}"))
        hand = body.tree(lambda b, p: b.endswith(f"_{side}") and b.startswith(
            ("hand", "index", "middle", "ring", "pinky", "thumb", "lowerarm")))
        parts.append(make_bindings(body, leg, side))
        parts += make_boot(body, leg, side)
        parts += make_glove(body, hand, side)
    for part in parts:
        part.weights = [four_strongest(share_with_twist_bones(w, v, joints))
                        for w, v in zip(part.weights, part.verts)]
        by_zone = sum(len(f) - 2 for f in part.faces)
        if by_zone > 300:
            print("PART", part.zone, part.piece, by_zone)

    rig = body.rig
    rig.name = rig.data.name = "warden_rig"
    body.discard()
    add_bones(rig)
    bakery = make_bakery()

    porcelain, _, _ = assemble([mask], "mask", bakery.materials)
    unwrap(porcelain, 0.01)
    glaze = bakery.images(porcelain, "mask", 512, 1)
    porcelain.name = porcelain.data.name = "warden_mask"
    porcelain.data.materials.clear()
    porcelain.data.materials.append(finished_material("warden_porcelain", glaze, coat=1.0))
    tidy(porcelain.data)
    on_head(porcelain, rig)
    porcelain.hide_render = True

    clothes, names, weights = assemble(parts, "clothes", bakery.materials)
    unwrap(clothes, 0.0022)
    atlas = bakery.images(clothes, "costume", ATLAS_SIZE)
    costume = finished_material("warden_costume", atlas)
    sash = finished_material("warden_sash", atlas, factor=VARIANTS["a"]["sash"])
    pieces = split_pieces(clothes, names, weights, rig, {"costume": costume, "trousers": costume, "sash": sash})
    porcelain.hide_render = False
    add_hip_morphs(*pieces["trousers"], joints)

    objects = {piece: entry[0] for piece, entry in pieces.items()}
    objects["mask"] = porcelain
    gold = finished_material("warden_gold", colour=(0.83, 0.55, 0.16), rough=0.24, metal=1.0)
    for name in VARIANTS:
        line, _, _ = assemble(make_repair_line(shape, name), f"warden_mask_line_{name}",
                              {"gold": gold})
        line.data.uv_layers.remove(line.data.uv_layers["atlas"])
        tidy(line.data)
        on_head(line, rig)
        objects[f"mask_line_{name}"] = line
    rig["overclock_variants"] = json.dumps(VARIANTS)
    rig["overclock_rules"] = json.dumps(RULES)

    total = 0
    for piece, obj in objects.items():
        count = sum(len(p.vertices) - 2 for p in obj.data.polygons)
        total += count
        print("TRIANGLES", piece, count)
    print("TRIANGLES total", total)


if __name__ == "__main__":
    main()
