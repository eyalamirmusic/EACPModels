"""Generate Assets/OverclockVesper.glb: Vesper of the Overclock demo (CC0).

A street courier in an orange canvas jacket: her costume, hair, skin and rig are
built on the plain base body OverclockVesperBody.glb beside this script, which is
a dependency of the export (Assets/LICENSE.md says where it comes from).
Everything added to it is original procedural work.

In Blender the front is -Y and her left is +X.
"""

import math
import random
import tempfile
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SOURCE = Path(__file__).resolve().parent / "OverclockVesperBody.glb"
SOLE = 0.024  # the shoe sole: the whole figure is raised by it, Root stays at 0
RNG = np.random.default_rng(11)
V3 = lambda *c: np.array(c, float)


def smoothstep(a, b, x):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


# ---- noise -------------------------------------------------------------------


def hashed(cells, seed):
    c = cells.astype(np.int64)
    h = (c[..., 0] * 73856093) ^ (c[..., 1] * 19349663) ^ (c[..., 2] * 83492791) ^ (seed * 2654435)
    h = (h ^ (h >> 13)) * 1274126177 & 0x7FFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFFF) / 0xFFFFF


def noise3(p, seed=0):
    base = np.floor(p)
    f = p - base
    f = f * f * (3 - 2 * f)
    total = 0
    for i in range(8):
        corner = np.array([i & 1, i >> 1 & 1, i >> 2 & 1])
        w = np.prod(np.where(corner, f, 1 - f), axis=-1)
        total = total + w * hashed(base + corner, seed)
    return total * 2 - 1


def cells3(p, seed=0):
    """Distance to the nearest jittered cell point: pits when it is small."""
    base = np.floor(p)
    best = np.full(p.shape[:-1], 9.0)
    for i in range(27):
        cell = base + np.array([i % 3 - 1, i // 3 % 3 - 1, i // 9 - 1])
        point = cell + np.stack([hashed(cell, seed + k) for k in (1, 2, 3)], -1)
        best = np.minimum(best, np.linalg.norm(p - point, axis=-1))
    return best


# ---- images and materials ----------------------------------------------------


def image(name, pixels, colour=True, quality=90):
    h, w = pixels.shape[:2]
    if pixels.ndim == 2:
        pixels = np.repeat(pixels[..., None], 3, 2)
    result = bpy.data.images.new(name, w, h, alpha=pixels.shape[2] == 4)
    if not colour:
        result.colorspace_settings.name = "Non-Color"
    rgba = np.ones((h, w, 4), np.float32)
    rgba[..., : pixels.shape[2]] = pixels
    result.pixels.foreach_set(rgba.ravel())
    settings = bpy.context.scene.render.image_settings
    settings.file_format = "PNG" if pixels.shape[2] == 4 else "JPEG"
    result.file_format = settings.file_format
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / f"{name}.{'png' if pixels.shape[2] == 4 else 'jpg'}"
        result.filepath_raw = str(path)
        result.save(quality=quality)
        result.pack()
    return result


def normal_map(height, strength):
    dx = (np.roll(height, 1, 1) - np.roll(height, -1, 1)) * strength
    dy = (np.roll(height, 1, 0) - np.roll(height, -1, 0)) * strength
    return unit(np.dstack([dx, dy, np.ones_like(dx)])) * 0.5 + 0.5


def srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def material(name, colour=(1, 1, 1), base=None, normal=None, rough=0.7, rough_map=None,
             metal=0.0, painted=True, normal_strength=1.0, double=False):
    result = bpy.data.materials.new(name)
    result.use_nodes = True
    result.use_backface_culling = not double
    nodes, links = result.node_tree.nodes, result.node_tree.links
    shader = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Roughness"].default_value = rough
    shader.inputs["Metallic"].default_value = metal
    shader.inputs["Base Color"].default_value = (*colour, 1)

    def picture(img):
        node = nodes.new("ShaderNodeTexImage")
        node.image = img
        return node

    source = picture(base).outputs["Color"] if base else None
    if painted:
        paint = nodes.new("ShaderNodeVertexColor")
        paint.layer_name = "Color"
        if source is None:
            source = paint.outputs["Color"]
        else:
            mix = nodes.new("ShaderNodeMix")
            mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
            mix.inputs[0].default_value = 1
            links.new(source, mix.inputs[6])
            links.new(paint.outputs["Color"], mix.inputs[7])
            source = mix.outputs[2]
    if source is not None:
        links.new(source, shader.inputs["Base Color"])
    if rough_map:
        split = nodes.new("ShaderNodeSeparateColor")
        links.new(picture(rough_map).outputs["Color"], split.inputs[0])
        links.new(split.outputs["Green"], shader.inputs["Roughness"])
    if normal:
        convert = nodes.new("ShaderNodeNormalMap")
        convert.inputs["Strength"].default_value = normal_strength
        links.new(picture(normal).outputs["Color"], convert.inputs["Color"])
        links.new(convert.outputs["Normal"], shader.inputs["Normal"])
    return result


def tile_noise(n, period, seed):
    """Value noise that repeats over the tile: `period` cells across."""
    rng = np.random.default_rng(seed)
    grid = rng.random((period, period))
    x = np.arange(n) * period / n
    i = x.astype(int)
    f = x - i
    f = f * f * (3 - 2 * f)
    j = (i + 1) % period
    a = grid[np.ix_(i, i)] * (1 - f) + grid[np.ix_(i, j)] * f
    b = grid[np.ix_(j, i)] * (1 - f) + grid[np.ix_(j, j)] * f
    return a * (1 - f[:, None]) + b * f[:, None]


def weave(kind, n=512, threads=64):
    """Tileable thread heights of a cloth, 0 to 1, and slow colour variation."""
    y, x = np.mgrid[0:n, 0:n] / n
    wobble = (tile_noise(n, 16, 5) - 0.5) * 0.35
    u, v = x * threads + wobble, y * threads + np.roll(wobble, 40, 0)
    warp = np.abs(np.sin(np.pi * u)) ** 0.7
    weft = np.abs(np.sin(np.pi * v)) ** 0.7
    iu, iv = np.floor(u).astype(int), np.floor(v).astype(int)
    if kind == "plain":
        over = (iu + iv) % 2 == 0
        height = np.where(over, warp * (0.6 + 0.4 * weft), weft * (0.6 + 0.4 * warp) * 0.9)
    elif kind == "twill":
        over = (iu + iv) % 4 < 3
        height = np.where(over, warp, weft * 0.45)
    elif kind == "rib":
        ribs = np.abs(np.sin(np.pi * x * 28)) ** 0.6
        stitch = np.abs(np.sin(np.pi * (v + np.abs(np.sin(np.pi * u * 0.5)))))
        height = ribs * 0.75 + stitch * 0.25
    elif kind == "gauze":
        height = np.maximum(warp ** 2, weft ** 2) * (0.5 + 0.5 * tile_noise(n, 64, 8))
    else:  # grained leather and rubber
        height = 0.6 * tile_noise(n, 48, 3) + 0.4 * tile_noise(n, 120, 4)
    per_thread = np.random.default_rng(2).random((threads, 2))
    slub = np.where(warp > weft, per_thread[iu % threads, 0], per_thread[iv % threads, 1])
    tone = 0.45 * slub + 0.35 * tile_noise(n, 7, 9) + 0.2 * tile_noise(n, 90, 10)
    return height, tone


def cloth(name, colour, kind, strength, rough, contrast=0.35, threads=64, double=False):
    height, tone = weave(kind, threads=threads)
    shade = (1 - contrast) + contrast * (0.55 * height + 0.45 * tone) * 1.35
    base = image(f"{name}_base", srgb(np.array(colour) * shade[..., None]), quality=88)
    normal = image(f"{name}_normal", normal_map(height, strength), False, 88)
    return material(name, base=base, normal=normal, rough=rough, double=double)


# ---- the source figure -------------------------------------------------------


def weights_of(obj, bones):
    index = {g.index: bones.index(g.name) for g in obj.vertex_groups if g.name in bones}
    table = np.zeros((len(obj.data.vertices), len(bones)))
    for v in obj.data.vertices:
        for g in v.groups:
            if g.group in index:
                table[v.index, index[g.group]] = g.weight
    return table / np.maximum(table.sum(1, keepdims=True), 1e-9)


def load():
    bpy.ops.wm.read_homefile(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(SOURCE))
    objects = {o.name.split(".")[-1] if "." in o.name else o.name: o for o in bpy.data.objects}
    for name in ("Icosphere", "vesper_hair"):
        bpy.data.objects.remove(objects.pop(name))
    rig, body = objects["vesper_rig"], objects["vesper_body"]
    for old in bpy.data.materials:
        if old.name in ("vesper_skin", "vesper_cloth", "vesper_hair"):
            old.name = "old_" + old.name
    for name, obj in objects.items():
        if obj.type == "MESH":
            obj.data.name = obj.name.replace(".", "_")
    for obj in bpy.data.objects:
        if obj.type == "MESH":
            obj.data.transform(__import__("mathutils").Matrix.Translation((0, 0, SOLE)))
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bm.to_mesh(body.data)
    bm.free()
    if "custom_normal" in body.data.attributes:
        body.data.attributes.remove(body.data.attributes["custom_normal"])
    return rig, body, objects


def add_bones(rig):
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    bones = rig.data.edit_bones
    for b in bones:
        b.use_connect = False
    for b in bones:
        if b.name != "Root":
            b.head.z += SOLE
            b.tail.z += SOLE

    def bone(name, parent, head, tail):
        b = bones.new(name)
        b.head, b.tail, b.parent = head, tail, bones[parent]

    for s in "lr":
        a, b = bones[f"lowerarm_{s}"].head.copy(), bones[f"hand_{s}"].head.copy()
        bone(f"lowerarm_twist_{s}", f"lowerarm_{s}", a.lerp(b, 0.55), b)
        bones[f"lowerarm_twist_{s}"].roll = bones[f"lowerarm_{s}"].roll
        a, b = bones[f"thigh_{s}"].head.copy(), bones[f"calf_{s}"].head.copy()
        bone(f"thigh_twist_{s}", f"thigh_{s}", a, a.lerp(b, 0.45))
        bones[f"thigh_twist_{s}"].roll = bones[f"thigh_{s}"].roll
    for name, x, y in (("jacket_front_l", 0.10, -0.15), ("jacket_front_r", -0.10, -0.15),
                       ("jacket_back", 0, 0.09)):
        bone(name, "spine_01", (x, y, 1.10 + SOLE), (x, y, 0.97 + SOLE))
    bone("pouch", "pelvis", (0, 0.095, 1.02 + SOLE), (0, 0.105, 0.90 + SOLE))
    bpy.ops.object.mode_set(mode="OBJECT")
    return [b.name for b in rig.data.bones]


class Skin:
    """A weighted triangle surface other pieces take their weights from."""

    def __init__(self, V, F, W):
        self.V, self.W = V, W
        self.F = [t for f in F for t in ((f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1))]
        self.tree = BVHTree.FromPolygons([Vector(v) for v in V], self.F)

    def sample(self, points):
        out = np.zeros((len(points), self.W.shape[1]))
        for i, p in enumerate(points):
            hit, _, face, _ = self.tree.find_nearest(Vector(p))
            a, b, c = (self.V[k] for k in self.F[face])
            m = np.stack([b - a, c - a], 1)
            s, t = np.linalg.lstsq(m, np.array(hit) - a, rcond=None)[0]
            bary = np.clip([1 - s - t, s, t], 0, 1)
            out[i] = bary @ self.W[list(self.F[face])] / bary.sum()
        return out

    def cast(self, origin, direction, reach=1.0):
        hit, normal, _, _ = self.tree.ray_cast(Vector(origin), Vector(direction).normalized(), reach)
        if hit is None:
            return None, None
        n = np.array(normal)
        return np.array(hit), n if n @ np.array(direction) < 0 else -n


# ---- pieces: numpy meshes with corner UVs, paint and weights -----------------


class Piece:
    def __init__(self, V, F, UV, mat, W=None, paint=None):
        self.V, self.F, self.UV = np.asarray(V, float), [tuple(f) for f in F], UV
        self.mat = [mat] * len(self.F) if isinstance(mat, str) else mat
        self.W = W
        self.paint = np.ones((len(self.V), 3)) if paint is None else paint

    def edges(self):
        e = {}
        for f in self.F:
            for a, b in zip(f, f[1:] + f[:1]):
                e[(min(a, b), max(a, b))] = e.get((min(a, b), max(a, b)), 0) + 1
        return e

    def normals(self):
        N = np.zeros_like(self.V)
        for f in self.F:
            for i in range(1, len(f) - 1):
                a, b, c = self.V[f[0]], self.V[f[i]], self.V[f[i + 1]]
                n = np.cross(b - a, c - a)
                for k in (f[0], f[i], f[i + 1]):
                    N[k] += n
        return unit(N)

    def averaged(self, values, steps, amount=0.5, fixed=None):
        e = np.array(list(self.edges()))
        count = np.bincount(e.ravel(), minlength=len(self.V)).astype(float)
        values = values.copy()
        for _ in range(steps):
            total = np.zeros_like(values)
            np.add.at(total, e[:, 0], values[e[:, 1]])
            np.add.at(total, e[:, 1], values[e[:, 0]])
            step = (total / np.maximum(count, 1)[:, None] - values) * amount
            values += step if fixed is None else step * (1 - fixed[:, None])
        return values

    def skin(self):
        return Skin(self.V, self.F, self.W)


def joined(pieces):
    V, F, UV, mat, W, paint, base = [], [], [], [], [], [], 0
    for p in pieces:
        V.append(p.V); W.append(p.W); paint.append(p.paint)
        F += [tuple(k + base for k in f) for f in p.F]
        UV += p.UV; mat += p.mat; base += len(p.V)
    return Piece(np.vstack(V), F, UV, mat, np.vstack(W), np.vstack(paint))


def grid(points, mat, closed=False, uv=None, flip=False):
    """A sheet from points[row][column]; closed wraps the columns round."""
    P = np.asarray(points, float)
    rows, cols = P.shape[:2]
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(P[:, 0], axis=0), axis=1))])
    ring = np.vstack([P[rows // 2], P[rows // 2][:1]]) if closed else P[rows // 2]
    across = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(ring, axis=0), axis=1))])
    F, UV = [], []
    for r in range(rows - 1):
        for c in range(cols if closed else cols - 1):
            d = (c + 1) % cols
            quad = [(r, c, c), (r, d, c + 1), (r + 1, d, c + 1), (r + 1, c, c)]
            if flip:
                quad = quad[::-1]
            F.append(tuple(a * cols + b for a, b, _ in quad))
            UV.append([(across[k], length[a]) for a, _, k in quad])
    return Piece(P.reshape(-1, 3), F, UV, mat)


def frames(path):
    t = unit(np.gradient(path, axis=0))
    return t


def ribbon(path, normals, width, height, mat, lift=0.0):
    """A raised band lying on a surface along a path."""
    path, normals = np.asarray(path), unit(np.asarray(normals))
    side = unit(np.cross(normals, frames(path)))
    profile = [(-0.5, -0.0015), (-0.42, height), (0.42, height), (0.5, -0.0015)]
    profile = [(a, b if b > 0 else b - 0.003) for a, b in profile]
    P = [[p + s * width * a + n * (b + lift) for a, b in profile]
         for p, n, s in zip(path, normals, side)]
    return grid(P, mat, flip=True)


def cord(path, radius, mat, sides=5):
    path = np.asarray(path)
    t = frames(path)
    a = unit(np.cross(t, V3(0.13, 0.2, 1)))
    b = np.cross(t, a)
    return grid([[p + (u * math.cos(k * math.tau / sides) + v * math.sin(k * math.tau / sides)) * radius
                  for k in range(sides)] for p, u, v in zip(path, a, b)], mat, closed=True)


def on_front(skin, x, z, y=-0.6, direction=(0, 1, 0)):
    return skin.cast((x, y, z), direction, 1.5)


def patch(skin, shape, rows, cols, thick, mat, y=-0.6, direction=(0, 1, 0), puff=0.0):
    """A panel projected on a surface; shape(s, t) gives its x and z."""
    P, last = [], None
    for r in range(rows + 2):
        row = []
        for c in range(cols + 2):
            s = np.clip((c - 1) / (cols - 1), 0, 1)
            t = np.clip((r - 1) / (rows - 1), 0, 1)
            x, z = shape(s, t)
            hit, n = on_front(skin, x, z, y, direction)
            if hit is None:
                hit, n = last
            last = (hit, n)
            edge = r in (0, rows + 1) or c in (0, cols + 1)
            bulge = puff * (16 * s * (1 - s) * t * (1 - t)) ** 0.6
            row.append(hit + n * (-0.002 if edge else thick + bulge))
        P.append(row)
    piece = grid(P, mat)
    if (piece.normals().mean(0) @ np.array(direction)) > 0:
        piece.F = [f[::-1] for f in piece.F]
        piece.UV = [u[::-1] for u in piece.UV]
    return piece


# ---- garment shells ----------------------------------------------------------


def closed_part(V, F, keep):
    bm = bmesh.new()
    vs = [bm.verts.new(v) for v in V]
    for f in F:
        if all(keep[k] for k in f):
            bm.faces.new([vs[k] for k in f])
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context="VERTS")
    bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary], sides=0)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return bm


def add_loft(bm, rings):
    loops = [[bm.verts.new(p) for p in ring] for ring in rings]
    for a, b in zip(loops, loops[1:]):
        for i in range(len(a)):
            j = (i + 1) % len(a)
            bm.faces.new((a[i], a[j], b[j], b[i]))
    bm.faces.new(loops[0][::-1])
    bm.faces.new(loops[-1])


def tube_rings(points, radii, sides=20):
    points = np.asarray(points, float)
    t = frames(points)
    a = unit(np.cross(t, V3(0, 1, 0.01)))
    b = np.cross(t, a)
    return [[p + (u * math.cos(k * math.tau / sides) + v * math.sin(k * math.tau / sides)) * r
             for k in range(sides)] for p, u, v, r in zip(points, a, b, radii)]


def shell(bm, voxel, smoothing):
    mesh = bpy.data.meshes.new("shell")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("shell", mesh)
    bpy.context.scene.collection.objects.link(obj)
    remesh = obj.modifiers.new("remesh", "REMESH")
    remesh.mode, remesh.voxel_size = "VOXEL", voxel
    smooth = obj.modifiers.new("smooth", "SMOOTH")
    smooth.factor, smooth.iterations = 0.5, smoothing
    result = applied(obj)
    out = bmesh.new()
    out.from_mesh(result.data)
    bpy.data.objects.remove(obj)
    return out


def applied(obj):
    bpy.context.view_layer.update()
    graph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(graph))
    obj.modifiers.clear()
    obj.data = mesh
    return obj


def cut(bm, point, normal, drop=True, where=None):
    """Cuts along a plane; with drop, removes the side the normal points to."""
    normal = Vector(normal).normalized()
    faces = [f for f in bm.faces if where is None or where(f.calc_center_median())]
    geom = list({*faces, *(e for f in faces for e in f.edges), *(v for f in faces for v in f.verts)})
    made = bmesh.ops.bisect_plane(bm, geom=geom, dist=0.0008, plane_co=point, plane_no=normal)
    if drop:
        gone = [f for f in bm.faces if (where is None or where(f.calc_center_median()))
                and (f.calc_center_median() - Vector(point)).dot(normal) > 0]
        bmesh.ops.delete(bm, geom=gone, context="FACES")
    return [e for e in made["geom_cut"] if isinstance(e, bmesh.types.BMVert) and e.is_valid]


def seam(bm, point, normal, where=None, depth=0.0022, width=0.004):
    n = Vector(normal).normalized()
    for side in (-1, 1):
        cut(bm, Vector(point) + n * width * side, n, False, where)
    middle = cut(bm, point, n, False, where)
    bm.normal_update()
    for v in middle:
        v.co -= v.normal * depth


def drape(bm, pin, grow, frames_run, stiffness=14, bending=4.0, distance=0.004, smoothing=3):
    """Lets the cloth settle on the figure, so that its folds are simulated."""
    mesh = bpy.data.meshes.new("drape")
    bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("drape", mesh)
    scene = bpy.context.scene
    scene.collection.objects.link(obj)
    group = obj.vertex_groups.new(name="pin")
    for v in mesh.vertices:
        w = float(pin(np.array(v.co)))
        if w > 0:
            group.add([v.index], w, "REPLACE")
    modifier = obj.modifiers.new("cloth", "CLOTH")
    s, c = modifier.settings, modifier.collision_settings
    s.quality, s.mass, s.air_damping = 8, 0.25, 4
    s.tension_stiffness = s.compression_stiffness = stiffness
    s.shear_stiffness, s.bending_stiffness = stiffness * 0.4, bending
    s.vertex_group_mass, s.pin_stiffness = "pin", 1.0
    s.shrink_min = s.shrink_max = -grow
    c.distance_min, c.collision_quality = distance, 4
    c.use_self_collision, c.self_distance_min = True, 0.003
    modifier.point_cache.frame_start, modifier.point_cache.frame_end = 1, frames_run
    scene.frame_start, scene.frame_end = 1, frames_run
    before = np.array([v.co[:] for v in mesh.vertices])
    for frame in range(1, frames_run + 1):
        scene.frame_set(frame)
    applied(obj)
    after = np.array([v.co[:] for v in obj.data.vertices])
    scene.frame_set(1)
    print("DRAPE moved mean/max", np.linalg.norm(after - before, axis=1).mean().round(4),
          np.linalg.norm(after - before, axis=1).max().round(4))
    out = bmesh.new()
    out.from_mesh(obj.data)
    for _ in range(smoothing):
        bmesh.ops.smooth_vert(out, verts=out.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    bpy.data.objects.remove(obj)
    return out


def crease(bm, centre, axis, facing, reach, spacing, depth, seed):
    """Folds gathered where a limb bends: soft pleats across the axis."""
    axis, facing = unit(np.asarray(axis, float)), unit(np.asarray(facing, float))
    bm.normal_update()
    V = np.array([v.co[:] for v in bm.verts])
    N = np.array([v.normal[:] for v in bm.verts])
    rel = V - centre
    t = rel @ axis
    near = np.exp(-((t / reach) ** 2)) * (np.linalg.norm(rel - t[:, None] * axis, axis=1) < 0.14)
    turned = 0.25 + 0.75 * smoothstep(-0.3, 0.8, N @ facing)
    warp = 0.55 * noise3(V * 14, seed) + 0.35 * noise3(V * 30, seed + 1)
    fold = (1 - np.abs(np.sin(math.pi * (t / spacing + warp)))) ** 1.4 - 0.35
    move = depth * near * turned * fold * (0.6 + 0.6 * noise3(V * 11, seed + 2))
    for v, m, n in zip(bm.verts, move, N):
        v.co += Vector(n * m)


def collider(bm):
    mesh = bpy.data.meshes.new("collider")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("collider", mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.modifiers.new("hit", "COLLISION")
    obj.collision.thickness_outer, obj.collision.cloth_friction = 0.004, 12
    return obj


def piece_of(bm, mat, uv):
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0012)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context="VERTS")
    bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.verts.index_update()
    V = np.array([v.co[:] for v in bm.verts])
    F, UV = [], []
    for f in bm.faces:
        F.append(tuple(v.index for v in f.verts))
        UV.append(uv(np.array([v.co[:] for v in f.verts]), np.array(f.normal)))
    bm.free()
    return Piece(V, F, UV, mat)


def tube_uv(axis_point, axis, radius):
    axis = unit(np.asarray(axis, float))
    a = unit(np.cross(axis, V3(0, -1, 0.001)))  # the wrap seam lies at the back
    b = np.cross(axis, a)

    def uv(P, normal=None):
        rel = P - axis_point
        angle = np.arctan2(rel @ a, rel @ b * (1 if b[1] < 0 else -1))
        angle = angle[0] + (angle - angle[0] + math.pi) % math.tau - math.pi
        return [(u * radius, v) for u, v in zip(angle, rel @ axis)]

    return uv


def lined(piece, mat, reach, thick):
    """Turns the open edges in: a rim, and a lining that runs `reach` inside."""
    border = [e for e, n in piece.edges().items() if n == 1]
    ends = sorted({k for e in border for k in e})
    tree = __import__("mathutils").kdtree.KDTree(len(ends))
    for i, k in enumerate(ends):
        tree.insert(Vector(piece.V[k]), i)
    tree.balance()
    near = np.array([tree.find(Vector(v))[2] < reach for v in piece.V])
    N = piece.normals()
    chosen = [i for i, f in enumerate(piece.F) if all(near[k] for k in f)]
    used = sorted({k for i in chosen for k in piece.F[i]} | set(ends))
    new = {k: i for i, k in enumerate(used)}
    n = len(piece.V)
    V = np.vstack([piece.V, piece.V[used] - N[used] * thick])
    F = [tuple(n + new[k] for k in piece.F[i][::-1]) for i in chosen]
    UV = [piece.UV[i][::-1] for i in chosen]
    mats = [mat] * len(F)
    edge_set = set(border)
    rimF, rimUV = [], []
    for f, u in zip(piece.F, piece.UV):
        for i in range(len(f)):
            a, b = f[i], f[(i + 1) % len(f)]
            if (min(a, b), max(a, b)) in edge_set:
                rimF.append((b, a, n + new[a], n + new[b]))
                ua, ub = u[i], u[(i + 1) % len(f)]
                rimUV.append([ub, ua, (ua[0], ua[1] + thick), (ub[0], ub[1] + thick)])
    return Piece(V, piece.F + rimF + F, piece.UV + rimUV + UV,
                 piece.mat + [piece.mat[0]] * len(rimF) + mats, None,
                 np.vstack([piece.paint, piece.paint[used]]))


def ring_around(skin, origin, axis, profile, mat, sides=36, flip=False, fallback=0.05):
    """A band lofted round an axis; profile holds (distance along, offset out)."""
    axis = unit(np.asarray(axis, float))
    a = unit(np.cross(axis, V3(0, -1, 0.001)))
    b = np.cross(axis, a)
    P = []
    for along, out in profile:
        row, centre, radii = [], origin + axis * along, []
        for k in range(sides):
            d = -b * math.cos(k * math.tau / sides) + a * math.sin(k * math.tau / sides)
            hit, _, _, dist = skin.tree.ray_cast(Vector(centre), Vector(d), 0.4)
            radii.append(dist if hit is not None else np.nan)
        radii = np.array(radii)
        radii = np.where(np.isnan(radii), np.nanmean(radii) if (~np.isnan(radii)).any() else fallback, radii)
        for _ in range(3):
            radii = 0.5 * radii + 0.25 * (np.roll(radii, 1) + np.roll(radii, -1))
        for k in range(sides):
            d = -b * math.cos(k * math.tau / sides) + a * math.sin(k * math.tau / sides)
            row.append(centre + d * (radii[k] + out))
        P.append(row)
    piece = grid(P, mat, closed=True, flip=flip)
    mid = len(profile) // 2 * sides
    out = piece.V[mid : mid + sides] - piece.V[mid : mid + sides].mean(0)
    return piece


def outward(piece, centre_line):
    """Makes a band's faces look away from its axis (origin, direction)."""
    o, d = centre_line[0], unit(np.asarray(centre_line[1], float))
    rel = piece.V - o
    out = rel - (rel @ d)[:, None] * d
    if (piece.normals() * unit(out)).sum(1).mean() < 0:
        piece.F = [f[::-1] for f in piece.F]
        piece.UV = [u[::-1] for u in piece.UV]
    return piece


def shade(piece, tint=(1, 1, 1), cavity=9.0, dirt=0.10, seed=1, low=None):
    N = piece.normals()
    bump = ((piece.averaged(piece.V, 3) - piece.V) * N).sum(1)
    c = np.clip(1 - cavity * np.clip(bump, 0, 0.02) * 6 + cavity * np.clip(-bump, 0, 0.004) * 4, 0.55, 1.0)
    c = c * (1 - dirt * (0.5 + 0.5 * noise3(piece.V * 9, seed)) - dirt * 0.4 * (0.5 + 0.5 * noise3(piece.V * 40, seed + 1)))
    if low is not None:
        c = c * low(piece.V)
    piece.paint = np.clip(c[:, None] * np.array(tint), 0, 1)
    return piece


# ---- rig weights -------------------------------------------------------------


class Bones:
    def __init__(self, rig):
        self.names = [b.name for b in rig.data.bones]
        self.head = {b.name: np.array(b.head_local) for b in rig.data.bones}

    def __getitem__(self, name):
        return self.names.index(name)

    def along(self, V, a, b):
        p, q = self.head[a], self.head[b]
        return ((V - p) @ (q - p)) / ((q - p) @ (q - p))


def split_twists(bones, V, W):
    W = W.copy()
    for s in "lr":
        t = smoothstep(0.25, 0.95, bones.along(V, f"lowerarm_{s}", f"hand_{s}"))
        arm = W[:, bones[f"lowerarm_{s}"]].copy()
        W[:, bones[f"lowerarm_twist_{s}"]] += arm * t
        W[:, bones[f"lowerarm_{s}"]] = arm * (1 - t)
        t = 0.85 * (1 - smoothstep(0.05, 0.6, bones.along(V, f"thigh_{s}", f"calf_{s}")))
        leg = W[:, bones[f"thigh_{s}"]].copy()
        W[:, bones[f"thigh_twist_{s}"]] += leg * t
        W[:, bones[f"thigh_{s}"]] = leg * (1 - t)
    return W


def four(W):
    W = W.copy()
    order = np.argsort(-W, axis=1)
    np.put_along_axis(W, order[:, 4:], 0, 1)
    W[W < 0.004] = 0
    return W / W.sum(1, keepdims=True)


def move_weight(bones, W, sources, target, amount=1.0):
    for s in sources:
        w = W[:, bones[s]] * amount
        W[:, bones[s]] -= w
        W[:, bones[target]] += w


# ---- the wardrobe ------------------------------------------------------------

HEM, WAIST, ANKLE = 0.955 + SOLE, 1.035 + SOLE, 0.118 + SOLE
OPEN = V3(-0.055, 0, 1.225 + SOLE)  # where the zip stops
NECK_L, NECK_R = V3(0.062, 0, 1.44 + SOLE), V3(-0.066, 0, 1.44 + SOLE)


def solid_body(V, F, N, keep, ease):
    return closed_part(V + N * ease, F, keep)


def make_jacket(ctx):
    V, F, N, bones, body = ctx["V"], ctx["F"], ctx["N"], ctx["bones"], ctx["skin"]
    keep = (V[:, 2] < 1.475 + SOLE) & (V[:, 2] > 0.90 + SOLE)
    for s in "lr":
        keep &= bones.along(V, f"lowerarm_{s}", f"hand_{s}") < 0.95
    keep &= ~ctx["hands"]
    bm = solid_body(V, F, N, keep, 0.013)
    rings = []
    for z, x, d, cy in ((0.93, 0.176, 0.122, -0.026), (1.0, 0.176, 0.124, -0.032),
                        (1.1, 0.172, 0.121, -0.044), (1.2, 0.166, 0.118, -0.048),
                        (1.28, 0.156, 0.108, -0.040), (1.33, 0.13, 0.085, -0.03)):
        ring = []
        for k in range(40):
            a = k * math.tau / 40
            c, s = math.cos(a), math.sin(a)
            r = (abs(c) ** 2.7 + abs(s) ** 2.7) ** (-1 / 2.7)
            ring.append((c * r * x, cy + s * r * d, z + SOLE))
        rings.append(ring)
    add_loft(bm, rings)
    for s in "lr":
        a, b, c = (bones.head[f"{n}_{s}"] for n in ("upperarm", "lowerarm", "hand"))
        points = [a, a + (b - a) * 0.5, b, b + (c - b) * 0.35, b + (c - b) * 0.6]
        add_loft(bm, tube_rings(points, [0.071, 0.066, 0.059, 0.055, 0.052]))
    bm = shell(bm, 0.0127, 7)
    cut(bm, (0, 0, HEM), (0, 0, -1), where=lambda c: abs(c.x) < 0.25)
    cut(bm, (0, -0.02, 1.432 + SOLE), (0, -0.40, 0.9), where=lambda c: abs(c.x) < 0.12)
    for s in "lr":
        b, c = bones.head[f"lowerarm_{s}"], bones.head[f"hand_{s}"]
        cut(bm, b + (c - b) * 0.36, c - b, where=lambda p, x=b[0]: p.x * x > 0 and abs(p.x) > 0.27)

    def pin(p):
        neck = np.linalg.norm(p - V3(0, -0.02, 1.43 + SOLE))
        t = max(bones.along(p, f"lowerarm_{s}", f"hand_{s}") if p[0] * (1 if s == "l" else -1) > 0.27 else 0 for s in "lr")
        hem = 0.35 * (p[2] < HEM + 0.03) * (abs(p[0]) < 0.25)
        return max(1 - smoothstep(0.09, 0.15, neck), smoothstep(0.24, 0.32, t), hem)

    bm = drape(bm, pin, 0.048, 45, bending=2.6, smoothing=2)
    for s, g in (("l", 1), ("r", -1)):
        a, b, c = (bones.head[f"{n}_{s}"] for n in ("upperarm", "lowerarm", "hand"))
        crease(bm, b, c - a, (-0.3 * g, -1, 0.3), 0.075, 0.036, 0.0085, 40 + g)
        crease(bm, a + (b - a) * 0.22, V3(0.8 * g, 0, -0.5), (0, -1, -0.8), 0.045, 0.034, 0.0055, 50 + g)
        crease(bm, V3(0.13 * g, -0.03, HEM + 0.085), (0, 0, 1), (g, 0, 0), 0.050, 0.040, 0.0070, 60 + g)
    arm = lambda s: (bones.head[f"upperarm_{s}"], unit(bones.head[f"lowerarm_{s}"] - bones.head[f"upperarm_{s}"]))
    for s in "lr":
        sign = 1 if s == "l" else -1
        o, d = arm(s)
        seam(bm, o + d * 0.028, V3(sign * 0.9, 0, -0.28), where=lambda c, g=sign: 0.12 < c.x * g < 0.26 and c.z > 1.22 + SOLE)
        seam(bm, (0, -0.035, 0), (0, 1, 0), where=lambda c, g=sign: c.x * g > 0.12 and c.z < 1.25 + SOLE and c.x * g < 0.21)
    seam(bm, (0, 0, HEM + 0.045), (0, 0, 1), where=lambda c: abs(c.x) < 0.25, depth=0.003)
    seam(bm, (0, 0, 1.30 + SOLE), (0, 0.1, 1), where=lambda c: abs(c.x) < 0.145 and c.y > 0)
    left, right = NECK_L - OPEN, NECK_R - OPEN
    front = lambda c: c.y < -0.03 and c.z > OPEN[2] - 0.004 and -0.085 < c.x < 0.085
    nl, nr = Vector((left[2], 0, -left[0])).normalized(), Vector((right[2], 0, -right[0])).normalized()
    bm.verts.index_update()
    whole_front = [tuple(v.index for v in f.verts) for f in bm.faces]
    uncut = Skin(np.array([v.co[:] for v in bm.verts]), whole_front, np.zeros((len(bm.verts), 1)))
    cut(bm, OPEN, nl, False, front)
    cut(bm, OPEN, nr, False, front)

    def opened(c):
        rise = (c.z - OPEN[2]) / left[2]
        return front(c) and rise > 0 and OPEN[0] + right[0] * rise < c.x < OPEN[0] + left[0] * rise

    gone = [f for f in bm.faces if opened(f.calc_center_median())]
    bmesh.ops.delete(bm, geom=gone, context="FACES")
    body_uv = tube_uv(V3(0, -0.03, 0), V3(0, 0, 1), 0.17)
    sleeve = {s: tube_uv(*arm(s), 0.062) for s in "lr"}

    def uv(P, n):
        c = P.mean(0)
        for s, sign in (("l", 1), ("r", -1)):
            on_arm = c[0] * sign > 0.21 or c[2] > 1.215 + SOLE
            if on_arm and (c - arm(s)[0]) @ V3(sign * 0.9, 0, -0.28) > 0.026:
                return sleeve[s](P)
        if n[2] > 0.72:
            return [(p[0], p[1]) for p in P]
        return body_uv(P)

    outer = piece_of(bm, "canvas", uv)
    shade(outer, cavity=8)
    outer.W = jacket_weights(ctx, outer)
    surface = outer.skin()
    whole = lined(outer, "lining", 0.058, 0.003)
    whole.W = np.vstack([outer.W, surface.sample(whole.V[len(outer.V):])])
    parts = [whole]

    def add(piece, tint=(1, 1, 1), **kw):
        shade(piece, tint, cavity=0, dirt=0.08, **kw)
        piece.W = surface.sample(piece.V)
        parts.append(piece)

    # rolled cuffs, showing the lining
    for s in "lr":
        b, c = bones.head[f"lowerarm_{s}"], bones.head[f"hand_{s}"]
        axis = unit(c - b)
        end = np.linalg.norm(c - b) * 0.36
        profile = [(-0.010, 0.002), (-0.036, 0.005), (-0.034, 0.011), (-0.020, 0.0135), (-0.004, 0.0125),
                   (0.003, 0.0085), (0.003, 0.002), (-0.012, -0.004)]
        base = ring_around(surface, b + axis * (end - 0.012), axis, [(0, 0)], "lining")
        ring = np.array(base.V)
        rows = []
        for along, out in profile:
            d = ring - (b + axis * (end - 0.012))
            pucker = 0.0015 * np.sin(np.arange(len(ring)) * 1.7 + along * 160)
            rows.append(ring + unit(d) * (out + pucker)[:, None] + axis * (along + 0.012))
        add(outward(grid(rows, "lining", closed=True), (b, axis)))
    # stand collar on the neck edge, on both sides of the opening
    rim = [v for e, n in outer.edges().items() if n == 1 for v in e]
    corner = [outer.V[k] for k in set(rim) if outer.V[k][1] < -0.03 and outer.V[k][2] > OPEN[2] + 0.05]
    neck_floor = max(min((v[2] for v in corner if v[0] * g > 0.045), default=0) for g in (-1, 1))
    neck = np.array([outer.V[k] for k in set(rim) if outer.V[k][2] > 1.36 + SOLE and abs(outer.V[k][0]) < 0.12
                     and abs((outer.V[k] - V3(0, -0.02, 1.432 + SOLE)) @ unit(V3(0, -0.4, 0.9))) < 0.012
                     and not (outer.V[k][1] < -0.03 and NECK_R[0] - 0.004 < outer.V[k][0] < NECK_L[0] + 0.004
                              and outer.V[k][2] < neck_floor + 0.004)])
    angle = np.arctan2(neck[:, 0], neck[:, 1] + 0.02)
    order = np.argsort(angle)
    neck, angle = neck[order], angle[order]
    turn = np.linspace(angle[0], angle[-1], 40)
    loop = np.stack([np.interp(turn, angle, neck[:, i]) for i in range(3)], 1)
    for _ in range(3):
        loop[1:-1] = 0.5 * loop[1:-1] + 0.25 * (loop[2:] + loop[:-2])
    centre = V3(0, -0.02, 1.45 + SOLE)
    up = unit(V3(0, -0.30, 0.95))
    out = loop - centre
    out = unit(out - (out @ up)[:, None] * up)
    ends = smoothstep(0, 0.12, np.linspace(0, 1, 40)) * smoothstep(0, 0.12, 1 - np.linspace(0, 1, 40))
    tall = 0.55 + 0.45 * ends
    rows, inner = [], []
    for h, o in ((-0.004, 0.0015), (0.010, 0.004), (0.024, 0.006), (0.036, 0.009), (0.040, 0.0085)):
        rows.append(loop + up * h * tall[:, None] + out * o)
    for h, o in ((0.040, 0.0085), (0.037, 0.0035), (0.024, 0.001), (0.008, -0.002), (-0.006, -0.004)):
        inner.append(loop + up * h * tall[:, None] + out * o)
    for sheet, mat, want in ((rows, "canvas", 1), (inner, "lining", -1)):
        piece = grid(sheet, mat)
        mid = piece.normals().reshape(len(sheet), 40, 3)[2]
        if (mid * out).sum() * want < 0:
            piece.F, piece.UV = [f[::-1] for f in piece.F], [u[::-1] for u in piece.UV]
        add(piece)
    # the lapel: the wide left front folded open, lining side out
    tip = V3(0.118, 0, 1.335 + SOLE)

    def lapel(s, t):
        edge = OPEN + (NECK_L - OPEN) * (0.02 + 0.84 * t) - V3(0.003, 0, 0)
        far = OPEN + (tip - OPEN) * t / 0.62 if t < 0.62 else tip + (OPEN + (NECK_L - OPEN) * 0.90 + V3(0.016, 0, 0) - tip) * (t - 0.62) / 0.38
        p = edge + (far - edge) * s
        return p[0], p[2]

    add(patch(uncut, lapel, 16, 8, 0.0055, "lining", puff=0.004))
    # zip: tape, teeth and pull
    zs = np.linspace(HEM + 0.004, OPEN[2] + 0.002, 30)
    hits = [on_front(uncut, OPEN[0], z) for z in zs]
    path = np.array([h[0] for h in hits]); nrm = np.array([h[1] for h in hits])
    for _ in range(14):
        path[1:-1] = 0.5 * path[1:-1] + 0.25 * (path[2:] + path[:-2])
    nrm = np.array([unit(V3(0.0, -1, 0) + 0.3 * n) for n in nrm])
    path = path + nrm * 0.003
    add(ribbon(path, nrm, 0.026, 0.0022, "canvas"), (0.72, 0.66, 0.62))
    add(ribbon(path, nrm, 0.0065, 0.0034, "metal"))
    top, n = path[-1], nrm[-1]
    add(ribbon(np.array([top + n * 0.004 - V3(0, 0, k) for k in (0, 0.012, 0.026, 0.030)]), [n] * 4, 0.007, 0.002, "metal"))
    # pockets: slanted welt on her right, flap pocket high on her left chest
    welt = lambda s, t: (-0.150 + 0.055 * s, 1.045 + SOLE + 0.050 * s + 0.014 * t)
    add(patch(surface, welt, 3, 8, 0.0035, "canvas"), (0.86, 0.84, 0.82))
    flap = lambda s, t: (0.035 + 0.085 * s, 1.150 + SOLE + 0.045 * t - 0.010 * (1 - abs(2 * s - 1)) * (1 - t))
    add(patch(surface, flap, 5, 8, 0.0040, "canvas", puff=0.0015), (0.9, 0.88, 0.86))
    result = joined(parts)
    result.name = "vesper_jacket"
    ctx["jacket"] = surface
    return result


def jacket_weights(ctx, piece):
    bones = ctx["bones"]
    W = ctx["skin"].sample(piece.V)
    legs = [n for n in bones.names if n.startswith(("thigh", "calf"))]
    move_weight(bones, W, legs, "pelvis")
    x, y, z = piece.V.T
    trunk = np.abs(x) < 0.25
    move = 0.6 * trunk * (1 - smoothstep(HEM, HEM + 0.12, z))
    W[:, bones["spine_01"]] += W[:, bones["pelvis"]] * move
    W[:, bones["pelvis"]] *= 1 - move
    W = piece.averaged(W, 10)
    back = smoothstep(-0.06, 0.03, y)
    left = smoothstep(-0.05, 0.05, x)
    hold = 0.75 * trunk * (1 - smoothstep(HEM - 0.01, HEM + 0.125, z)) ** 1.0
    W *= (1 - hold)[:, None]
    W[:, bones["jacket_back"]] += hold * back
    W[:, bones["jacket_front_l"]] += hold * (1 - back) * left
    W[:, bones["jacket_front_r"]] += hold * (1 - back) * (1 - left)
    return W


def leg_axis(bones, s):
    a, b = bones.head[f"thigh_{s}"], bones.head[f"foot_{s}"]
    return a, unit(b - a)


def make_trousers(ctx):
    V, F, N, bones = ctx["V"], ctx["F"], ctx["N"], ctx["bones"]
    keep = (V[:, 2] < 1.075 + SOLE) & (V[:, 2] > 0.06 + SOLE) & ~ctx["hands"] & (np.abs(V[:, 0]) < 0.26)
    bm = solid_body(V, F, N, keep, 0.009)
    for s in "lr":
        a, k, f = (bones.head[f"{n}_{s}"] for n in ("thigh", "calf", "foot"))
        g = 1 if s == "l" else -1
        points = [a + V3(g * 0.002, 0.005, -0.02), a + (k - a) * 0.4 + V3(g * 0.004, 0, 0), k + V3(g * 0.003, -0.004, 0),
                  k + (f - k) * 0.4 + V3(0, 0.012, 0), k + (f - k) * 0.75 + V3(0, 0.004, 0), f + V3(0, -0.004, 0)]
        add_loft(bm, tube_rings(points, [0.094, 0.095, 0.081, 0.076, 0.066, 0.059], 24))
    bm = shell(bm, 0.0156, 5)
    cut(bm, (0, 0, WAIST), (0, 0, 1))
    cut(bm, (0, 0, ANKLE), (0, 0, -1))
    pin = lambda p: max(smoothstep(WAIST - 0.09, WAIST - 0.03, p[2]), 0.9 * (p[2] < ANKLE + 0.012))
    bm = drape(bm, pin, 0.052, 45, bending=2.2, smoothing=2)
    for s, g in (("l", 1), ("r", -1)):
        a, k, f = (bones.head[f"{n}_{s}"] for n in ("thigh", "calf", "foot"))
        crease(bm, k, f - a, (0, 1, 0), 0.070, 0.040, 0.0085, 70 + g)
        crease(bm, f + V3(0, 0, 0.105), f - k, (0, -1, 0), 0.060, 0.036, 0.0100, 80 + g)
        crease(bm, a + V3(-0.03 * g, 0, -0.045), V3(0.5 * g, 0, 1), (0, -1, 0), 0.045, 0.040, 0.0055, 90 + g)
    side = lambda s: (lambda c, g=(1 if s == "l" else -1): c.x * g > 0.004 and c.z < 0.93 + SOLE)
    for s in "lr":
        a, d = leg_axis(bones, s)
        g = 1 if s == "l" else -1
        k = bones.head[f"calf_{s}"]
        seam(bm, a, np.cross(d, V3(1, 0, 0)), where=side(s))
        panel = lambda c, g=g, y=k[1]: c.x * g > 0 and c.y < y + 0.008
        seam(bm, k + V3(0, 0, 0.085), (0, 0.12, 1), where=panel)
        seam(bm, k - V3(0, 0, 0.095), (0, -0.12, 1), where=panel)
        seam(bm, k + V3(0, 0, 0.005), (0, 0, 1), where=panel, depth=0.0010)
    seam(bm, (0, 0, 0), (1, 0, 0), where=lambda c: c.z > 0.80 + SOLE)
    seam(bm, (0, 0, ANKLE + 0.028), (0, 0, 1))
    uvs = {s: tube_uv(*leg_axis(bones, s), 0.085) for s in "lr"}
    hip = tube_uv(V3(0, -0.02, 0), V3(0, 0, -1), 0.15)

    def uv(P, n):
        c = P.mean(0)
        return hip(P) if c[2] > 0.90 + SOLE else uvs["l" if c[0] > 0 else "r"](P)

    outer = piece_of(bm, "twill", uv)
    shade(outer, cavity=9, low=lambda p: 0.86 + 0.14 * smoothstep(0.1, 0.45, p[:, 2]))
    knee = np.zeros(len(outer.V))
    for s in "lr":
        k = bones.head[f"calf_{s}"]
        inside = (np.abs(outer.V[:, 2] - k[2] + 0.005) < 0.09) & (outer.V[:, 1] < k[1] + 0.006) & (outer.V[:, 0] * k[0] > 0)
        knee = np.maximum(knee, inside)
    outer.paint *= (1 - 0.22 * knee)[:, None]
    outer.W = trouser_weights(ctx, outer)
    surface = outer.skin()
    whole = lined(outer, "twill", 0.045, 0.003)
    whole.W = np.vstack([outer.W, surface.sample(whole.V[len(outer.V):])])
    parts = [whole]
    result = joined(parts)
    result.name = "vesper_trousers"
    ctx["trousers"] = surface
    return result


def trouser_weights(ctx, piece):
    """Hips blend over a wider band than on the body, so a kick folds softly."""
    bones = ctx["bones"]
    W = ctx["skin"].sample(piece.V)
    for s in "lr":
        move_weight(bones, W, [f"foot_{s}", f"ball_{s}"], f"calf_{s}")
    move_weight(bones, W, ["spine_02", "spine_03"], "spine_01")
    soft = piece.averaged(W, 26)
    x, y, z = piece.V.T
    near = np.exp(-(((z - (0.90 + SOLE)) / 0.10) ** 2))
    W = W * (1 - near)[:, None] + soft * near[:, None]
    W = piece.averaged(W, 5)
    return split_twists(bones, piece.V, W)


def rotation(axis, degrees):
    axis = unit(np.asarray(axis, float))
    a = math.radians(degrees)
    K = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + math.sin(a) * K + (1 - math.cos(a)) * K @ K


def hip_morph(ctx, piece, s, degrees=112):
    """The rest-space offsets that make a leg lifted forward fold cleanly."""
    bones = ctx["bones"]
    hip = bones.head[f"thigh_{s}"]
    R = rotation((1, 0, 0), -degrees)
    if (R @ V3(0, 0, -1))[1] > 0:
        R = R.T
    moving = [bones[f"{n}_{s}"] for n in ("thigh", "thigh_twist", "calf")]
    w = piece.W[:, moving].sum(1)
    M = np.eye(3)[None] + w[:, None, None] * (R - np.eye(3))[None]
    posed = np.einsum("nij,nj->ni", M, piece.V - hip) + hip
    distance = np.linalg.norm((piece.V - hip) * V3(1.0, 1, 1), axis=1)
    zone = (1 - smoothstep(0.10, 0.21, distance)) * smoothstep(-0.01, 0.05, piece.V[:, 0] * (1 if s == "l" else -1))
    welded = piece.averaged(posed, 30, 0.6, fixed=1 - zone)
    # linear blending sinks the buttock and hip point: push volume back out
    shaped = Piece(welded, piece.F, piece.UV, piece.mat)
    lost = np.clip(w * (1 - w) * 4, 0, 1) * zone
    welded = welded + shaped.normals() * (0.020 * lost)[:, None]
    offset = np.einsum("nij,nj->ni", np.linalg.inv(M + 1e-6 * np.eye(3)), welded - posed)
    size = np.linalg.norm(offset, axis=1, keepdims=True)
    offset *= np.minimum(1, 0.06 / np.maximum(size, 1e-9))
    return offset


def make_top(ctx):
    V, F, N, bones = ctx["V"], ctx["F"], ctx["N"], ctx["bones"]
    keep = (V[:, 2] > 1.14 + SOLE) & (V[:, 2] < 1.52 + SOLE) & (np.abs(V[:, 0]) < 0.12)
    keep &= (V[:, 1] < -0.02) | (V[:, 2] > 1.385 + SOLE)
    bm = bmesh.new()
    vs = [bm.verts.new(v) for v in V + N * 0.0045]
    for f in F:
        if all(keep[k] for k in f):
            bm.faces.new([vs[k] for k in f])
    line, normal = V3(0, -0.02, 1.452 + SOLE), unit(V3(0, -0.36, 0.93))
    cut(bm, line, normal)
    for side in (-1, 1):
        cut(bm, (side * 0.088, 0, 0), (side, 0, 0), where=lambda c: c.z < 1.40 + SOLE)
    bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    piece = piece_of(bm, "rib", tube_uv(V3(0, -0.03, 0), V3(0, 0, 1), 0.13))
    N2 = piece.normals()
    tucked = smoothstep(0.066, 0.086, np.abs(piece.V[:, 0])) * smoothstep(1.43 + SOLE, 1.39 + SOLE, piece.V[:, 2])
    piece.V += N2 * (0.0025 - 0.009 * tucked)[:, None]
    shade(piece, cavity=4, dirt=0.06)
    piece.W = ctx["skin"].sample(piece.V)
    collar = ring_around(ctx["skin"], line - normal * 0.012, normal,
                         [(-0.004, 0.004), (0.006, 0.0075), (0.016, 0.008), (0.026, 0.0065), (0.029, 0.004), (0.022, 0.001)],
                         "rib", sides=44)
    outward(collar, (line, normal))
    shade(collar, (0.92, 0.92, 0.92), cavity=0)
    collar.W = ctx["skin"].sample(collar.V)
    result = joined([piece, collar])
    result.name = "vesper_top"
    return result


def make_wraps(ctx):
    bones, parts = ctx["bones"], []
    for s in "lr":
        b, c = bones.head[f"lowerarm_{s}"], bones.head[f"hand_{s}"]
        axis, length = unit(c - b), np.linalg.norm(c - b)
        a = unit(np.cross(axis, V3(0, -1, 0.001)))
        d = np.cross(axis, a)
        sides, rows, turns, P = 26, 46, 8.0, []
        for r in range(rows):
            t = 0.27 + (1.07 - 0.27) * r / (rows - 1)
            centre, row, radii = b + axis * length * t, [], []
            for k in range(sides):
                q = a * math.cos(k * math.tau / sides) + d * math.sin(k * math.tau / sides)
                hit, _, _, dist = ctx["skin"].tree.ray_cast(Vector(centre), Vector(q), 0.08)
                radii.append(dist if hit is not None else np.nan)
            radii = np.array(radii)
            radii = np.where(np.isnan(radii), np.nanmedian(radii), radii)
            radii = np.minimum(radii, np.median(radii) * 1.35)
            for _ in range(2):
                radii = 0.5 * radii + 0.25 * (np.roll(radii, 1) + np.roll(radii, -1))
            for k in range(sides):
                q = a * math.cos(k * math.tau / sides) + d * math.sin(k * math.tau / sides)
                phase = (turns * (r / (rows - 1)) * 1.0 + k / sides * (1 if s == "l" else -1)) % 1.0
                step = 0.0042 * (1 - phase) ** 0.8
                wave = 0.0006 * math.sin(k * 2.9 + r * 0.7)
                row.append(centre + q * (radii[k] + 0.0022 + step + wave))
            P.append(row)
        last = np.array(P[-1])
        P.append(last + (last.mean(0) - last) * 0.16)
        piece = outward(grid(P, "wrap", closed=True), (b, axis))
        shade(piece, cavity=26, dirt=0.18, seed=4 + (s == "r"))
        r, k = np.divmod(np.arange(len(piece.V)), sides)
        strip = turns * r / (rows - 1) + k / sides * (1 if s == "l" else -1)
        tone = 0.80 + 0.30 * np.random.default_rng(6).random(40)[np.floor(strip).astype(int) % 40]
        piece.paint = np.clip(piece.paint * (tone * (1 - 0.35 * smoothstep(0.80, 1.0, strip % 1.0)))[:, None], 0, 1)
        piece.W = split_twists(bones, piece.V, ctx["skin_plain"].sample(piece.V))
        parts.append(piece)
    result = joined(parts)
    result.name = "vesper_wraps"
    return result


def outline(points, count=56):
    """A smooth convex outline of 2D points, from its support function."""
    centre = points.mean(0)
    turns = np.linspace(0, math.tau, count, endpoint=False)
    directions = np.stack([np.cos(turns), np.sin(turns)], 1)
    reach = ((points - centre) @ directions.T).max(0)
    for _ in range(6):
        reach = 0.5 * reach + 0.25 * (np.roll(reach, 1) + np.roll(reach, -1))
    slope = (np.roll(reach, -1) - np.roll(reach, 1)) / (2 * math.tau / count)
    rim = centre + directions * reach[:, None] + np.stack([-directions[:, 1], directions[:, 0]], 1) * slope[:, None]
    return centre, directions, reach, rim


def polar(offsets):
    angle = np.arctan2(offsets[:, 1], offsets[:, 0]) % math.tau
    order = np.argsort(angle)
    a, d = angle[order], np.linalg.norm(offsets, axis=1)[order]
    return np.concatenate([a[-1:] - math.tau, a, a[:1] + math.tau]), np.concatenate([d[-1:], d, d[:1]])


def make_shoes(ctx):
    V, F, N, bones, parts = ctx["V"], ctx["F"], ctx["N"], ctx["bones"], []
    for s in "lr":
        g = 1 if s == "l" else -1
        keep = (V[:, 2] < 0.20 + SOLE) & (V[:, 0] * g > 0)
        bm = solid_body(V, F, N, keep, 0.006)
        toes = V[keep & (V[:, 1] < -0.10)]
        hull = bmesh.new()
        for p in toes:
            hull.verts.new(p + V3(0, -0.006, 0.004))
        bmesh.ops.convex_hull(hull, input=hull.verts)
        tmp = bpy.data.meshes.new("toes")
        bmesh.ops.delete(hull, geom=[v for v in hull.verts if not v.link_faces], context="VERTS")
        hull.to_mesh(tmp); hull.free()
        bm.from_mesh(tmp)
        bm = shell(bm, 0.0098, 4)
        for v in bm.verts:
            v.co.z = max(v.co.z, SOLE - 0.004)
        low = np.array([v.co[:2] for v in bm.verts if v.co.z < SOLE + 0.030])
        flat, directions, reach, rim = outline(low)
        for v in bm.verts:  # the upper widens to meet the sole, also at the arch
            off = np.array(v.co[:2]) - flat
            far = np.linalg.norm(off)
            t = 0.92 * (1 - smoothstep(0.016, 0.058, v.co.z - SOLE))
            if far > 0.012 and t > 0:
                edge = np.interp(math.atan2(off[1], off[0]) % math.tau, *polar(rim - flat))
                v.co.x, v.co.y = np.array(v.co[:2]) + off / far * max(edge - 0.002 - far, 0) * t
        for _ in range(2):
            bmesh.ops.smooth_vert(bm, verts=bm.verts, factor=0.4, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        cut(bm, (0, 0, 0.150 + SOLE), (0, -0.12, 1))
        cut(bm, (0, 0, SOLE + 0.001), (0, 0, -1))
        ankle, ball = bones.head[f"foot_{s}"], bones.head[f"ball_{s}"]
        vamp = ball[1] - 0.030  # toe cap line
        seam(bm, (0, vamp, 0), (0, 1, 0.35), depth=0.0026, width=0.003)
        seam(bm, (0, ankle[1] - 0.012, 0), (0, 1, 0.1), where=lambda c: c.z < 0.10 + SOLE, depth=0.0024, width=0.003)
        upper = piece_of(bm, "shoe", tube_uv(ankle, V3(0, -0.25, 1), 0.06))
        shade(upper, cavity=9, dirt=0.20, low=lambda p: 0.80 + 0.20 * smoothstep(0.02, 0.07, p[:, 2]))
        toe = smoothstep(vamp + 0.004, vamp - 0.002, upper.V[:, 1])
        upper.paint *= (1 - 0.10 * toe)[:, None]
        upper = lined(upper, "shoe", 0.022, 0.004)
        surface = Skin(upper.V, upper.F, np.zeros((len(upper.V), 1)))
        group = [upper]
        # sole
        rows = []
        for z, o in ((0.0, -0.030), (0.0, -0.002), (0.004, 0.0035), (0.010, 0.0030), (0.012, 0.0042), (0.017, 0.0040), (0.018, 0.0026), (0.0195, 0.0026),
                     (0.0205, 0.0038), (0.027, 0.0030), (0.0290, 0.0012), (0.0290, -0.008)):
            toe_lift = 0.004 * smoothstep(0.10, 0.17, flat[1] - rim[:, 1]) * (z < 0.02)
            rows.append(np.column_stack([rim + directions * o, np.full(56, z) + toe_lift]))
        sole = outward(grid(rows, "rubber", closed=True), (np.append(flat, 0), V3(0, 0, 1)))
        base = len(sole.V)
        bottom = Piece(rows[0], [tuple(range(56))[::-1]], [[(p[0], p[1]) for p in rows[0]][::-1]], "rubber")
        for p, tint in ((sole, 1.0), (bottom, 0.8)):
            shade(p, (tint,) * 3, cavity=0, dirt=0.22)
            group.append(p)
        # laces over a tongue
        ys = np.linspace(ball[1] - 0.005, ankle[1] - 0.052, 6)
        def top_at(x, y):
            return surface.cast((x, y - 0.10, SOLE + 0.30), (0, 0.42, -1), 0.6)
        def along(x0, x1, y0, y1, n=7):
            pts = []
            for t in np.linspace(0, 1, n):
                hit, nrm = top_at(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t)
                if hit is not None:
                    pts.append(hit + nrm * (0.0042 + 0.002 * math.sin(math.pi * t)))
            return pts
        middle = lambda y: ball[0] + (ankle[0] - ball[0]) * (y - ball[1]) / (ankle[1] - ball[1]) - g * 0.006
        for i, y in enumerate(ys):
            m = middle(y)
            lanes = [(m - 0.017, m + 0.017, y, y)]
            if i + 1 < len(ys):
                m2 = middle(ys[i + 1])
                lanes += [(m - 0.017, m2 + 0.017, y, ys[i + 1])]
            for lane in lanes:
                pts = along(*lane)
                if len(pts) == 7:
                    lace = cord(pts, 0.0021, "wrap", 5)
                    shade(lace, (1, 1, 1), cavity=0, dirt=0.1)
                    lace.mat = ["shoe"] * len(lace.F)
                    group.append(lace)
        # tongue, and the stays the laces run through
        tongue = [top_at(middle(y), y) for y in np.linspace(ys[-1] - 0.004, ankle[1] - 0.036, 6)]
        if all(h[0] is not None for h in tongue):
            points = [h[0] for h in tongue] + [tongue[-1][0] + V3(0, -0.004, 0.022)]
            group.append(shade(ribbon(points, [h[1] for h in tongue] + [tongue[-1][1]], 0.038, 0.005, "shoe"), (0.82, 0.80, 0.77), cavity=0))
        for lean in (-1, 1):
            stay = [top_at(middle(y) + lean * 0.0195, y) for y in np.linspace(ys[0] - 0.006, ys[-1] + 0.006, 8)]
            if all(h[0] is not None for h in stay):
                group.append(shade(ribbon([h[0] for h in stay], [h[1] for h in stay], 0.012, 0.0022, "shoe"), (0.74, 0.70, 0.66), cavity=0))
        # teal heel tab
        zs = np.linspace(0.05, 0.135, 7) + SOLE
        hits = [surface.cast((ankle[0], 0.2, z), (0, -1, 0), 0.4) for z in zs]
        if all(h[0] is not None for h in hits):
            tab = ribbon([h[0] for h in hits], [h[1] for h in hits], 0.020, 0.0022, "rubber")
            group.append(shade(tab, cavity=0))
        shoe = joined([p if p.W is not None else with_blank(p) for p in group])
        forward = unit((ball - ankle) * V3(1, 1, 0))
        t = smoothstep(-0.022, 0.022, (shoe.V - ball) @ forward)
        calf = 0.85 * smoothstep(0.075 + SOLE, 0.145 + SOLE, shoe.V[:, 2])
        W = np.zeros((len(shoe.V), len(bones.names)))
        W[:, bones[f"ball_{s}"]] = t
        W[:, bones[f"foot_{s}"]] = (1 - t) * (1 - calf)
        W[:, bones[f"calf_{s}"]] = (1 - t) * calf
        shoe.W = W
        parts.append(shoe)
    result = joined(parts)
    result.name = "vesper_shoes"
    return result


def with_blank(piece):
    piece.W = np.zeros((len(piece.V), 1))
    return piece


def make_pouch(ctx):
    bones, trousers = ctx["bones"], ctx["trousers"]
    y = trousers.cast((0, 0.4, 0.95 + SOLE), (0, -1, 0), 1)[0][1]
    centre = V3(0.012, y + 0.020, 0.918 + SOLE)
    size, parts = V3(0.082, 0.0145, 0.046), []

    def box(c, half, mat, rows=8, sides=28, power=5.0, bow=0.0):
        P = []
        for r in range(rows + 1):
            v = -1 + 2 * r / rows
            v = math.copysign(abs(v) ** 0.6, v)
            shrink = (1 - abs(v) ** power) ** (1 / power) if abs(v) < 1 else 0.0
            shrink = max(shrink, 0.72)
            row = []
            for k in range(sides):
                a = k * math.tau / sides
                ca, sa = math.cos(a), math.sin(a)
                n = (abs(ca) ** power + abs(sa) ** power) ** (-1 / power)
                x = ca * n
                row.append(c + half * V3(x * shrink ** 0.3, sa * n * shrink, v) - V3(0, bow * x * x, 0))
            P.append(row)
        piece = outward(grid(P, mat, closed=True), (c, V3(0, 0, 1)))
        for ring, top in ((P[0], False), (P[-1], True)):
            ids = tuple(range(sides))
            cap = Piece(ring, [ids], [[(p[0], p[1]) for p in ring]], mat)
            if (cap.normals()[0][2] > 0) != top:
                cap.F, cap.UV = [ids[::-1]], [cap.UV[0][::-1]]
            piece = joined([with_blank(piece), with_blank(cap)])
            piece.W = None
        return piece

    bag = box(centre, size, "shoe", bow=0.012)
    flap = box(centre + V3(0, 0.0045, 0.012), size * V3(1.03, 1.0, 0.76), "shoe", bow=0.012)
    parts.append(shade(bag, (0.30, 0.24, 0.20), cavity=0, dirt=0.2))
    parts.append(shade(flap, (0.36, 0.28, 0.23), cavity=0, dirt=0.2))
    for x in (-0.045, 0.045):
        strip = np.array([centre + V3(x, 0.0225 - 0.012 * (x / 0.082) ** 2, z) for z in (0.040, 0.02, 0.0, -0.02, -0.034)])
        parts.append(shade(ribbon(strip, [V3(0, 1, 0)] * 5, 0.013, 0.0025, "wrap"), cavity=0))
        parts.append(shade(ribbon(strip[2:4] + V3(0, 0.002, 0), [V3(0, 1, 0)] * 2, 0.018, 0.003, "metal"), cavity=0))
    for p in parts:
        p.W = np.zeros((len(p.V), len(bones.names)))
        p.W[:, bones["pouch"]] = 1
    # waist belt that carries it
    belt = ring_around(trousers, V3(0, -0.02, 0.957 + SOLE), V3(0, 0, 1),
                       [(-0.011, -0.004), (-0.0105, 0.0055), (0.0105, 0.0055), (0.011, -0.004)], "wrap", sides=48)
    outward(belt, (V3(0, -0.02, 0), V3(0, 0, 1)))
    shade(belt, (0.24, 0.17, 0.17), cavity=0)
    belt.W = trousers.sample(belt.V)
    parts.append(belt)
    result = joined(parts)
    result.name = "vesper_pouch"
    return result


# ---- skin and hair -----------------------------------------------------------


def hairline(P, eyes):
    front, level = eyes
    line = level + 0.072 - 0.62 * (P[:, 1] - front)
    temple = 0.010 * smoothstep(0.035, 0.065, np.abs(P[:, 0])) * smoothstep(front + 0.055, front + 0.02, P[:, 1])
    return P[:, 2] - line + temple - 0.004 * smoothstep(0.02, 0.0, np.abs(P[:, 0]))


def texel_positions(V, F, UV, keep, n):
    P = np.full((n, n, 3), np.nan, np.float32)
    for f, u in zip(F, UV):
        if not all(keep[k] for k in f):
            continue
        q = np.array(u) * n - 0.5
        lo = np.maximum(np.floor(q.min(0)).astype(int) - 1, 0)
        hi = np.minimum(np.ceil(q.max(0)).astype(int) + 2, n)
        if (hi <= lo).any():
            continue
        y, x = np.mgrid[lo[1]:hi[1], lo[0]:hi[0]]
        a, b, c = q
        area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if abs(area) < 1e-9:
            continue
        s = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / area
        t = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / area
        inside = (s > -0.15) & (t > -0.15) & (s + t < 1.15)
        A, B, C = (V[k] for k in f)
        P[y[inside], x[inside]] = A + s[inside][:, None] * (B - A) + t[inside][:, None] * (C - A)
    return P


def blurred(a, radius):
    for axis in (0, 1):
        k = 2 * radius + 1
        c = np.cumsum(np.concatenate([np.take(a, range(-radius - 1, 0), axis), a, np.take(a, range(radius), axis)], axis), axis)
        a = (np.take(c, range(k, c.shape[axis]), axis) - np.take(c, range(0, c.shape[axis] - k), axis)) / k
    return a


def pixels_of(img):
    w, h = img.size
    a = np.empty(w * h * 4, np.float32)
    img.pixels.foreach_get(a)
    return a.reshape(h, w, 4)[..., :3]


def make_skin(ctx, V, F, UV, keep):
    base = pixels_of(bpy.data.images["vesper_skin"]).copy()
    old = pixels_of(bpy.data.images["vesper_skin_normal"])
    n = base.shape[0]
    P = texel_positions(V, F, UV, keep, n)
    known = ~np.isnan(P[..., 0])
    points = P[known].astype(float)
    eye_front, eye_level = ctx["eyes"]
    density = smoothstep(-0.007, 0.013, hairline(points, ctx["eyes"]) + 0.007 * noise3(points * 260, 3))
    density = density * (points[:, 2] > 1.52 + SOLE) * smoothstep(0.0805, 0.0765, np.abs(points[:, 0]))
    speck = 0.80 + 0.20 * smoothstep(0.25, 0.6, cells3(points * 900, 21))
    mottled = 1 + 0.035 * noise3(points * 55, 5) + 0.03 * noise3(points * 210, 6)
    skin = base[known] * mottled[:, None]
    skin *= (1 - density * 0.80 * speck)[:, None]
    lips = np.exp(-(((points[:, 2] - (eye_level - 0.068)) / 0.011) ** 2) - (points[:, 0] / 0.026) ** 2) * (points[:, 1] < eye_front + 0.01)
    skin *= 1 - np.clip(lips * 1.3, 0, 1)[:, None] * V3(0.20, 0.33, 0.33)
    base[known] = skin
    pits = cells3(points * 1050, 31)
    fine = cells3(points * 2100, 41)
    face = (points[:, 2] > 1.50 + SOLE).astype(float)
    pore = smoothstep(0.02, 0.38, pits)
    height = np.zeros((n, n))
    height[known] = pore * (0.45 + 0.25 * face) + 0.35 * smoothstep(0.0, 0.5, fine) + 0.35 * noise3(points * 700, 8)
    mapped = normal_map(height, 0.42) * 2 - 1
    former = old * 2 - 1
    mixed = unit(np.dstack([former[..., :2] * 0.8 + mapped[..., :2], np.ones((n, n))]))
    luminance = base.mean(2)
    detail = luminance - blurred(luminance, 12)
    rough = np.full((n, n), 0.66)
    oily = np.exp(-(((points[:, 0]) / 0.022) ** 2)) * (points[:, 1] < eye_front + 0.03)
    rough[known] = (0.665 - 0.055 * oily - 0.10 * lips + 0.06 * (1 - pore) + 0.05 * noise3(points * 90, 12)
                    + 0.045 * noise3(points * 600, 13) + 0.20 * density)
    rough = np.clip(rough - detail * 0.5, 0.42, 0.95)
    orm = np.dstack([np.ones((n, n)), rough, np.zeros((n, n))])
    return material("vesper_skin", base=image("vesper_skin_base", base, quality=92),
                    normal=image("vesper_skin_detail", mixed * 0.5 + 0.5, False, 90),
                    rough_map=image("vesper_skin_roughness", orm[::2, ::2], False, 88), painted=False)


def make_hair(ctx, V, F, keep):
    """Tight curls; near the hairline they shorten, thin out and lie flatter."""
    rng = random.Random(7)
    tris = [f for f in F if all(keep[k] for k in f) and all(V[k][2] > 1.53 + SOLE for k in f)]
    A, B, C = (V[[f[i] for f in tris]] for i in range(3))
    N = ctx["N"]
    middle = (A + B + C) / 3
    line = hairline(middle, ctx["eyes"])
    ok = (line > -0.010) & (np.abs(middle[:, 0]) < 0.0785)
    area = np.linalg.norm(np.cross(B - A, C - A), axis=1) * ok
    bands = ((770, 0.004, 9, 0.02, 10), (490, -0.004, 0.024, 0.0, 6))
    verts, faces, paints = [], [], []

    def ribbon_curl(origin, normal, short, steps):
        side = np.array(Vector(normal).orthogonal().normalized())
        other = np.cross(normal, side)
        spin = rng.uniform(0, math.tau)
        side, other = side * math.cos(spin) + other * math.sin(spin), other * math.cos(spin) - side * math.sin(spin)
        length = rng.uniform(0.020, 0.034) * short
        radius = rng.uniform(0.0042, 0.0070) * (0.45 + 0.55 * short)
        width = rng.uniform(0.0014, 0.0022) * (0.45 + 0.55 * short)
        turns = rng.uniform(1.7, 2.3) * (0.6 + 0.4 * short)
        lean = (side * rng.uniform(-1, 1) + other * rng.uniform(-1, 1)) * 0.013
        start = len(verts)
        tone = rng.uniform(0.7, 1.35)
        for i in range(steps + 1):
            t = i / steps
            a = turns * math.tau * t
            ring = (side * math.cos(a) + other * math.sin(a)) * radius * (1 - 0.3 * t)
            centre = origin + normal * (length * t - 0.002) + lean * t * t + ring
            half = unit(normal + lean * 20) * width * (1 - 0.55 * t ** 2)
            verts.extend((centre - half, centre + half))
            paints.extend([[(0.35 + 0.65 * t) * tone] * 3] * 2)
        for i in range(steps):
            k = start + 2 * i
            faces.append((k, k + 1, k + 3, k + 2))

    for count, low, high, floor, steps in bands:
        chance = area * (line > low) * (line < high)
        picks = np.random.default_rng(count).choice(len(tris), count, p=chance / chance.sum())
        for i in picks:
            a, b = sorted((rng.random(), rng.random()))
            w = (a, b - a, 1 - b)
            origin = A[i] * w[0] + B[i] * w[1] + C[i] * w[2]
            normal = unit(sum(N[k] * q for k, q in zip(tris[i], w)))
            here = float(hairline(origin[None], ctx["eyes"])[0])
            if here < low + rng.uniform(-0.002, 0.003):
                continue
            short = float(0.28 + 0.72 * smoothstep(-0.004, 0.032, here))
            ribbon_curl(origin, normal, short, steps)
    piece = Piece(np.array(verts), faces, [[(0, 0)] * 4] * len(faces), "hair",
                  paint=np.clip(np.array(paints) * V3(0.030, 0.020, 0.015), 0, 1))
    piece.W = np.zeros((len(verts), len(ctx["bones"].names)))
    piece.W[:, ctx["bones"]["head"]] = 1
    piece.name = "vesper_hair"
    return piece


# ---- into Blender ------------------------------------------------------------

UV_TILE = {"canvas": 0.075, "lining": 0.06, "rib": 0.09, "twill": 0.05, "wrap": 0.045, "shoe": 0.05,
           "rubber": 0.05, "metal": 0.02, "hair": 1}


def without_ngons(piece):
    F, UV, mat = [], [], []
    for f, u, m in zip(piece.F, piece.UV, piece.mat):
        if len(f) <= 4:
            F.append(f); UV.append(u); mat.append(m)
            continue
        for i in range(1, len(f) - 1):
            F.append((f[0], f[i], f[i + 1])); UV.append([u[0], u[i], u[i + 1]]); mat.append(m)
    piece.F, piece.UV, piece.mat = F, UV, mat


def build_object(piece, rig, bones, materials, morphs=()):
    without_ngons(piece)
    mesh = bpy.data.meshes.new(piece.name)
    mesh.from_pydata([tuple(v) for v in piece.V], [], piece.F)
    names = sorted(set(piece.mat))
    for name in names:
        mesh.materials.append(materials[name])
    layer = mesh.uv_layers.new(name="UVMap")
    for poly, uv, mat in zip(mesh.polygons, piece.UV, piece.mat):
        poly.material_index = names.index(mat)
        for loop, (u, v) in zip(poly.loop_indices, uv):
            layer.data[loop].uv = (u / UV_TILE[mat], v / UV_TILE[mat])
    paint = mesh.color_attributes.new("Color", "FLOAT_COLOR", "POINT")
    paint.data.foreach_set("color", np.column_stack([piece.paint, np.ones(len(piece.V))]).astype(np.float32).ravel())
    mesh.shade_smooth()
    obj = bpy.data.objects.new(piece.name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    bind(obj, rig, bones, piece.W)
    if morphs:
        obj.shape_key_add(name="Basis")
        for name, offset in morphs:
            key = obj.shape_key_add(name=name)
            key.data.foreach_set("co", (piece.V + offset).astype(np.float32).ravel())
            key.value = 0
    return obj


def bind(obj, rig, bones, W):
    obj.vertex_groups.clear()
    W = four(W)
    for i in np.flatnonzero(W.sum(0)):
        group = obj.vertex_groups.new(name=bones.names[i])
        for k in np.flatnonzero(W[:, i]):
            group.add([int(k)], float(W[k, i]), "REPLACE")
    obj.parent = rig
    if not any(m.type == "ARMATURE" for m in obj.modifiers):
        obj.modifiers.new("Armature", "ARMATURE").object = rig


def main():
    rig, body, objects = load()
    add_bones(rig)
    bones = Bones(rig)
    V = np.array([v.co[:] for v in body.data.vertices])
    F = [tuple(p.vertices) for p in body.data.polygons]
    layer = body.data.uv_layers[0].data
    UV = [[tuple(layer[l].uv) for l in p.loop_indices] for p in body.data.polygons]
    W = weights_of(body, bones.names)
    figure = Piece(V, F, UV, "skin", W)
    hands = np.zeros(len(V), bool)
    fingers = [i for i, n in enumerate(bones.names) if n.startswith(("hand", "index", "middle", "ring", "pinky", "thumb"))]
    hands |= W[:, fingers].sum(1) > 0.5
    eye = np.array([v.co[:] for v in objects["low-poly"].data.vertices])
    ctx = dict(V=V, F=F, N=figure.normals(), bones=bones, hands=hands, eyes=(eye[:, 1].min(), eye[:, 2].mean()),
               skin_plain=Skin(V, F, W))
    ctx["skin"] = Skin(V, F, split_twists(bones, V, W))
    stand_in = collider(closed_part(V, F, np.ones(len(V), bool)))

    materials = {
        "canvas": cloth("vesper_canvas", (0.45, 0.115, 0.027), "plain", 0.8, 0.88, 0.40, 40, double=True),
        "lining": cloth("vesper_lining", (0.66, 0.56, 0.42), "plain", 0.7, 0.85, 0.25, 48, double=True),
        "rib": cloth("vesper_rib", (0.036, 0.038, 0.042), "rib", 2.4, 0.92, 0.45, 56),
        "twill": cloth("vesper_twill", (0.066, 0.080, 0.100), "twill", 1.1, 0.86, 0.45, 64),
        "wrap": cloth("vesper_wrap", (0.13, 0.30, 0.30), "gauze", 2.0, 0.93, 0.5, 48),
        "shoe": cloth("vesper_shoe", (0.62, 0.54, 0.42), "grain", 1.1, 0.62, 0.22, 64, double=True),
        "rubber": material("vesper_rubber", rough=0.55),
        "metal": material("vesper_metal", rough=0.35, metal=1.0),
        "hair": material("vesper_hair", rough=0.62, double=True),
    }
    jacket, trousers = make_jacket(ctx), make_trousers(ctx)
    pieces = [jacket, trousers, make_top(ctx), make_wraps(ctx), make_shoes(ctx), make_pouch(ctx)]
    bpy.data.objects.remove(stand_in)
    for p in pieces:
        for i, m in enumerate(p.mat):
            if m in ("rubber", "metal"):
                tint = V3(0.040, 0.225, 0.215) if m == "rubber" else V3(0.55, 0.50, 0.42)
                for k in p.F[i]:
                    if p.paint[k].min() > 0.4:
                        p.paint[k] = p.paint[k] * tint
    # only the skin that shows stays
    keep = (V[:, 2] > 1.428 + SOLE) & (np.abs(V[:, 0]) < 0.12)
    for s in "lr":
        t = bones.along(V, f"lowerarm_{s}", f"hand_{s}")
        keep |= (t > 0.88) & (V[:, 0] * (1 if s == "l" else -1) > 0.35)
    pieces.append(make_hair(ctx, V, F, keep))
    skin = make_skin(ctx, V, F, UV, keep)
    body.data.materials.clear()
    body.data.materials.append(skin)
    for p in body.data.polygons:
        p.material_index = 0
    bind(body, rig, bones, ctx["skin"].W)
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not keep[v.index]], context="VERTS")
    bm.to_mesh(body.data)
    bm.free()
    body.data.shade_smooth()

    for piece in pieces:
        morphs = []
        if piece.name == "vesper_trousers":
            morphs = [(f"hip_flex_{s}", hip_morph(ctx, piece, s)) for s in "lr"]
        build_object(piece, rig, bones, materials, morphs)
    total = 0
    for obj in bpy.data.objects:
        if obj.type == "MESH":
            obj.data.calc_loop_triangles()
            total += len(obj.data.loop_triangles)
            print("TRIS", obj.name, len(obj.data.loop_triangles))
    print("TRIS total", total)
    bpy.ops.outliner.orphans_purge(do_recursive=True)


if __name__ == "__main__":
    main()
