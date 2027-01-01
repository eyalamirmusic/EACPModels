"""Everyday clothes for the realistic human: a knitted jumper, straight jeans and
plain trainers, made for her body and draped on it.

    from HumanClothes import finish_clothes, wear_clothes

    clothes = wear_clothes(body, rig, folder)   in place of a garment of one's own
    ...                                         export the scene to a .glb file
    finish_clothes(path, clothes.maps)          adds the maps and the surfaces

wear_clothes() also removes the skin that the clothes hide for good. She stands on
the soles of her shoes, which reach `clothes.sole` metres below her feet: raise her
by that much.

HumanClothesPatterns.py cuts the clothes, HumanClothesDrape.py lets them fall on her
with Blender's cloth simulation, and HumanClothesPaint.py draws the folds too fine for
the mesh, the weave, the seams and the wear. All of it is made here, from no assets.

To make them alone, on a .blend file with her "Body" and its armature:

  blender --background --factory-startup --python-exit-code 1 \\
      --python HumanClothes.py -- <her.blend> <output.glb> [full|light]
"""

import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))

from HumanClothesDrape import (Garment, borrowed, drape, evened, finer_corners, make_mesh,
                               strongest, unwrap)
from HumanClothesPaint import finish_clothes, paint_cloth, paint_shoes
from HumanClothesPatterns import (ARMS, CUFF, SOLE, Figure, Solid, averaged, edge_pairs,
                                  even_loop, jeans, jumper, laces, shoe, smoothstep)

SEED = 23

# How far her shoulders come in and down, and how high her chest is.
SHOULDER_IN, SHOULDER_DOWN = 0.017, 0.016
CHEST = 1.20
# How high the ends of the legs are evened, below where they hang straight, how far they
# stay off the laces and the heels, and how much room the front of the jumper has to
# spare.
HEM, FLARE, LACES, HEEL, EASE = 0.130, 0.060, 0.0068, 0.0045, 0.004
SLOPE, SHANK = 0.160, 0.036

DENIM = {"mass": 0.035, "stretch": 60, "shear": 25, "bend": 8.0, "hem": 60.0, "friction": 4,
         "steps": 14}
KNIT = {"mass": 0.030, "stretch": 22, "shear": 6, "bend": 0.08, "friction": 12,
        "steps": 12}
FRAMES = {"Jeans": 70, "Jumper": 80}
THICKNESS = {"Jeans": 0.0019, "Jumper": 0.0030}
CLEARANCE = {"Jeans": 0.0032, "Jumper": 0.0055}

LEGS = ("pelvis", "spine_01", "thigh", "calf")
TRUNK = ("pelvis", "spine", "clavicle", "neck", "thigh")
SHOWS = 0.035


@dataclass
class Clothes:
    parts: dict = field(default_factory=dict)
    maps: dict = field(default_factory=dict)
    sole: float = SOLE


def wear_clothes(body, rig, folder, detail="full"):
    """Dresses her: adds the clothes to the scene, and takes away the skin under them.
    Returns the new objects, their maps as files, and how thick her soles are."""
    slope_shoulders(body, rig)
    figure = Figure(body, rig)
    left = shoe(figure, 1)
    feet = merged([left, left.mirrored()])
    clothes = Clothes()

    stand = figure.standing(rig)
    weights = np.concatenate([shoe_weights(left.points, figure, side) for side in (1, -1)])
    feet = stand.posed(feet[0], weights), feet[1]

    cut = jeans(stand, Solid(*feet))
    legs = between(stand.points, figure.faces, 0.05, 1.03)
    feet = closed_shoes(left, *feet, stand)
    hips = dressed(cut, [legs, feet], DENIM, detail, stand, clothes, folder)
    cut = jumper(stand, Solid(*hips))
    trunk = between(stand.points, figure.faces, 0.80, 1.46)
    hips = between(*hips, 0.80, 1.0)
    dressed(cut, [trunk, hips], KNIT, detail, stand, clothes, folder)
    clothes.parts["Shoes"] = shod(figure, left, detail, clothes, folder)
    hide_skin(body, figure, clothes)

    for thing in clothes.parts.values():
        thing.parent = rig
        thing.matrix_parent_inverse = rig.matrix_world.inverted()
        thing.modifiers.new("Skeleton", "ARMATURE").object = rig

    report(clothes)
    return clothes


def slope_shoulders(body, rig):
    """MakeHuman's shoulders are made for raised arms: with the arms down they stand out
    square. Brings them in and down as they look then, in every face shape alike."""
    figure = Figure(body, rig)
    stand = figure.standing(rig)
    points = stand.points.copy()
    across, high = abs(points[:, 0]), points[:, 2]
    joint = stand.joints["upperarm_l"]
    outer = smoothstep(joint[0] - 0.045, joint[0] + 0.050, across)
    points[:, 0] -= np.sign(points[:, 0]) * SHOULDER_IN * outer * smoothstep(
        joint[2] - 0.20, joint[2] - 0.02, high)
    points[:, 2] -= SHOULDER_DOWN * smoothstep(
        joint[0] - 0.080, joint[0] + 0.030, across) * smoothstep(
        joint[2] - 0.05, joint[2] + 0.05, high)
    change = stand.unposed(points, stand.weights) - stand.unposed(
        stand.points, stand.weights)
    keys = body.data.shape_keys

    for block in [body.data.vertices] + [k.data for k in (keys.key_blocks if keys else ())]:
        places = np.empty(len(change) * 3)
        block.foreach_get("co", places)
        block.foreach_set("co", places + change.ravel())

    body.data.update()


def merged(patterns):
    first, points, quads = 0, [], []

    for pattern in patterns:
        points.append(pattern.points)
        quads.append(pattern.quads + first)
        first += len(pattern.points)

    return np.concatenate(points), np.concatenate(quads)


def closed_shoes(left, points, quads, figure):
    """Both shoes with a slope from the collar up to the leg, for cloth to slide down.
    Without it a hem can fall into the open shoe and stay caught on the heel."""
    rim = np.flatnonzero((left.parts == "upper") & (left.numbers["edge"] < 1e-6))
    rim = np.vstack([rim, rim + len(left.points)])
    points, quads = [points], [quads]
    first = len(points[0])

    for name, low, around in (("l", rim[0], 1), ("r", rim[1], -1)):
        ankle, knee = figure.joints[f"foot_{name}"], figure.joints[f"calf_{name}"]
        middle = ankle + (knee - ankle) * (SLOPE - ankle[2]) / (knee[2] - ankle[2])
        way = points[0][low] - points[0][low].mean(axis=0)
        way[:, 2] = 0
        high = first + np.arange(len(low))
        first += len(low)
        points.append(middle + way / np.linalg.norm(way, axis=1, keepdims=True) * SHANK)
        quads.append(np.column_stack([high, low, np.roll(low, -1), np.roll(high, -1)])
                     [:, ::around])

    return np.concatenate(points), np.concatenate(quads)


def between(points, faces, low, high):
    """The faces between two heights: all the rest only slows the cloth down."""
    near = (points[:, 2] > low) & (points[:, 2] < high)
    return points, [f for f in faces if near[list(f)].any()]


def dressed(cut, solids, cloth, detail, figure, clothes, folder):
    """Drapes one garment on her as she stands, adds it to the clothes as it has to be
    at rest to look like that, and returns its surface."""
    coarse = cut if detail == "light" else cut.finer()
    flat, size = unwrap(coarse)
    fine, fine_flat = coarse, flat

    for _ in range(2 if detail == "light" else 1):
        fine, fine_flat = fine.finer(), finer_corners(fine_flat)

    places = drape(fine, solids, cloth, FRAMES[cut.name], SEED)
    places = settled(fine, places, solids)
    garment = Garment(coarse, places[:len(coarse.points)], flat)

    for loop in coarse.ends:
        garment.fold(loop, THICKNESS[cut.name], 1 if detail == "light" else 2)

    weights = garment_weights(garment, figure)
    thing = built(garment, weights, figure)
    clothes.parts[cut.name] = thing
    clothes.maps |= paint_cloth(garment, thing, places, fine, fine_flat, size, folder)
    at_rest = figure.unposed(garment.points, weights)
    thing.data.vertices.foreach_set("co", at_rest.ravel())
    thing.data.update()
    return places[:len(coarse.points)], coarse.quads


def settled(fine, places, solids):
    """Takes the cloth out of whatever it sank into, and evens out what that left."""
    under = [Solid(*solid) for solid in solids]
    pairs = edge_pairs(fine.quads)
    amounts = np.bincount(pairs.ravel(), minlength=len(places))[:, None]

    for _ in range(3):
        before = places

        for solid in under:
            places = solid.pushed(places, CLEARANCE[fine.name])

        moved = np.linalg.norm(places - before, axis=1, keepdims=True)
        near = np.clip(averaged(moved, pairs, amounts) / 0.001, 0, 1)
        places = places + (averaged(places, pairs, amounts) - places) * 0.5 * near

    if fine.name == "Jeans":
        return even_hems(fine, places, pairs, amounts, solids[1])

    places = ironed(fine, places, pairs, amounts)
    places = hung(fine, places, pairs, amounts, under[0])
    return cuffed(fine, places, pairs, amounts, under[0])


def even_hems(fine, places, pairs, amounts, solid):
    """Opens the folds and points at the ends of the legs into smooth rings, off the
    shoes and their laces."""
    edge = fine.numbers["edge"]
    near = np.char.startswith(fine.parts.astype(str), "leg") & (edge < HEM)
    share = smoothstep(HEM, 0.055, edge)[:, None]
    even, back = places.copy(), np.zeros(len(places), bool)
    shoes = Solid(*solid)

    for part in np.unique(fine.parts[near]):
        above = None

        for level in np.unique(edge[near].round(4))[::-1]:
            row = np.flatnonzero(near & (fine.parts == part) & (edge.round(4) == level))

            if len(row) < 13:
                continue

            way = fine.points[row, :2] - fine.points[row, :2].mean(axis=0)
            turns = np.arctan2(way[:, 1], way[:, 0])
            row, turns = row[np.argsort(turns)], np.sort(turns)
            even[row] = even_loop(places[row], turns)
            along = way[np.argsort(np.arctan2(way[:, 1], way[:, 0])), 1:]
            behind, beside = (smoothstep(a, b, along) for a, b in (
                (-0.02, 0.02), (-0.062, -0.040)))

            if level > FLARE or above is None or len(above) != len(row):
                above = even[row, :2]
            else:
                even[row, :2] += (above - even[row, :2]) * 0.8 * behind

            even[row, :2] += around_heel(even[row], solid) * beside
            back[row] = beside[:, 0] > 0.5

    places = np.where(near[:, None], places + (even - places) * share, places)

    for _ in range(2):
        front = near & ~back
        places[front] = shoes.pushed(places[front], LACES)
        places = places + (averaged(places, pairs, amounts) - places) * 0.4 * (
            near & (edge > 1e-4))[:, None] * share

    return places


def around_heel(loop, solid):
    """How far each point of a loop, in the order of their turns, has to move out to
    pass round the shoe. The shoe is open on top, so its nearest side may be inside."""
    middle = loop[:, :2].mean(axis=0)
    shoe = solid[0][abs(solid[0][:, 2] - loop[:, 2].mean()) < 0.040]
    shoe = shoe[np.linalg.norm(shoe[:, :2] - middle, axis=1) < 0.12]
    way = loop[:, :2] - middle
    wide = np.linalg.norm(way, axis=1, keepdims=True)
    way = way / wide
    needed = np.zeros(len(loop))

    for i, point in enumerate(loop):
        level = shoe[abs(shoe[:, 2] - point[2]) < 0.007, :2] - middle
        ahead = level @ way[i]
        aside = np.linalg.norm(level - ahead[:, None] * way[i], axis=1)
        reached = ahead[(aside < 0.008) & (ahead > 0)]
        needed[i] = max(reached.max(initial=0) + HEEL - wide[i, 0], 0)

    near = [np.roll(needed, n) for n in range(-2, 3)]
    needed = np.mean([np.roll(np.max(near, axis=0), n) for n in range(-2, 3)], axis=0)
    return way * needed[:, None]


def hung(fine, places, pairs, amounts, skin):
    """Lets the front of the jumper hang from her shoulders and span what is under it,
    as a thick knit does, instead of following it."""
    trunk = (fine.parts == "yoke") | (fine.parts == "bodice")
    middle = np.median(places[trunk, 1])
    front = trunk * smoothstep(middle + 0.005, middle - 0.045, places[:, 1])
    step, reach = 0.005, 0.18
    low = places[trunk, 2].min()
    across = np.arange(-reach, reach + step, step)
    up = np.arange(low, places[trunk, 2].max() + step, step)
    total, count = np.zeros((2, len(up), len(across)))
    used = (front > 0.3) & (abs(places[:, 0]) < reach)
    cell = (np.rint((places[used, 2] - low) / step).astype(int),
            np.rint((places[used, 0] + reach) / step).astype(int))
    np.add.at(total, cell, -places[used, 1])
    np.add.at(count, cell, 1)
    deep = np.where(count > 0, total / np.maximum(count, 1), np.nan)

    for _ in range(2):
        deep = np.array([spanned(line) for line in deep])
        deep = np.array([spanned(line) for line in deep.T]).T

    taut, deep = deep, softened(deep, 0.030 / step)
    short = np.nan_to_num(np.maximum(taut - deep, 0))

    for axis in (0, 1):
        short = np.max([np.roll(short, n, axis) for n in range(-8, 9)], axis=0)

    deep = deep + softened(short, 3)
    x, z = (places[:, 0] + reach) / step, (places[:, 2] - low) / step
    i, k = (np.clip(v.astype(int), 0, n - 2) for v, n in zip((z, x), deep.shape))
    v, u = np.clip(z - i, 0, 1), np.clip(x - k, 0, 1)
    wanted = -((deep[i, k] * (1 - u) + deep[i, k + 1] * u) * (1 - v)
               + (deep[i + 1, k] * (1 - u) + deep[i + 1, k + 1] * u) * v) - EASE
    share = (front * smoothstep(0.165, 0.115, abs(places[:, 0]))
             * smoothstep(0.012, 0.060, fine.numbers["down"])
             * smoothstep(0.0, 0.070, places[:, 2] - low))
    places = places.copy()
    places[:, 1] += (wanted - places[:, 1]) * share
    sides = (front * smoothstep(0.075, 0.110, abs(places[:, 0]))
             * smoothstep(0.03, 0.09, places[:, 2] - low)
             * smoothstep(0.04, 0.09, fine.numbers["down"]))[:, None]

    for _ in range(40):
        places = places + (averaged(places, pairs, amounts) - places) * 0.5 * sides

    raised = np.zeros(len(places))
    raised[trunk] = (places[trunk] - skin.pushed(
        places[trunk], CLEARANCE[fine.name]))[:, 1].clip(0)

    for _ in range(12):
        highest = raised.copy()
        np.maximum.at(highest, pairs[:, 0], raised[pairs[:, 1]])
        np.maximum.at(highest, pairs[:, 1], raised[pairs[:, 0]])
        raised = highest

    for _ in range(80):
        raised = averaged(raised[:, None], pairs, amounts)[:, 0]

    places[:, 1] -= raised * share
    return places


def spanned(line):
    """A line of depths with its hollows bridged straight, as by a stretched sheet."""
    known = np.flatnonzero(np.isfinite(line))

    if len(known) < 3:
        return line

    kept = []

    for i in known:
        while len(kept) > 1 and ((line[kept[-1]] - line[kept[-2]]) * (i - kept[-2])
                                 <= (line[i] - line[kept[-2]]) * (kept[-1] - kept[-2])):
            kept.pop()

        kept.append(i)

    result = line.copy()
    inner = np.arange(known[0], known[-1] + 1)
    result[inner] = np.interp(inner, kept, line[kept])
    return result


def softened(values, size):
    """Blurred over that many cells, from the cells that are known only."""
    steps = np.arange(-int(3 * size), int(3 * size) + 1)
    bell = np.exp(-0.5 * (steps / size) ** 2)
    known = np.isfinite(values).astype(float)
    total = np.where(known > 0, values, 0)

    for axis in (0, 1):
        total, known = (np.apply_along_axis(
            lambda line: np.convolve(line, bell)[len(bell) // 2:][:len(line)], axis, part)
            for part in (total, known))

    return total / np.maximum(known, 1e-9)


def cuffed(fine, places, pairs, amounts, arms):
    """Brings the ribbed cuffs close around her wrists."""
    edge = fine.numbers["edge"]
    sleeves = np.char.startswith(fine.parts.astype(str), "sleeve")
    share = sleeves * smoothstep(CUFF + 0.035, CUFF - 0.020, edge)
    places = places.copy()

    for i in np.flatnonzero(share > 0):
        nearest = arms.tree.find_nearest(Vector(places[i]))
        skin, away = np.array(nearest[0]), nearest[3]
        wanted = min(away, CLEARANCE[fine.name])
        places[i] = skin + (places[i] - skin) * (
            1 + (wanted / max(away, 1e-6) - 1) * share[i])

    for _ in range(8):
        places = places + (averaged(places, pairs, amounts) - places) * 0.5 * (
            share * (edge > 1e-4))[:, None]

    near = share > 0
    places[near] = arms.pushed(places[near], 0.0045)
    return places


def ironed(fine, places, pairs, amounts):
    """Takes the small folds across the chest out, and keeps its shape."""
    chest = (fine.parts == "yoke") | (fine.parts == "bodice")
    near = chest * np.exp(-((places[:, 2] - CHEST) / 0.045) ** 2)
    near = (near * smoothstep(0.15, 0.10, abs(places[:, 0])))[:, None]

    for step in range(120):
        amount = -0.616 if step % 2 else 0.6
        places = places + (averaged(places, pairs, amounts) - places) * amount * near

    return places


def garment_weights(garment, figure):
    pattern = garment.pattern
    parts, points = pattern.parts, garment.points[:len(pattern.points)]

    if pattern.name == "Jeans":
        allowed = [(parts == "hips", LEGS)] + [
            (parts == f"leg_{s}", ("pelvis", f"thigh_{s}", f"thigh_twist_{s}", f"calf_{s}"))
            for s in "lr"]
        rounds = 8
    else:
        sleeves = [(parts == f"sleeve_{s}", tuple(
            f"{j}_{s}" for j in ("clavicle", "upperarm", "upperarm_twist", "lowerarm",
                                 "lowerarm_twist", "hand"))) for s in "lr"]
        allowed = [(parts == "bodice", TRUNK), (parts == "yoke", (*TRUNK, *ARMS[:1])),
                   *sleeves]
        rounds = 10

    weights = evened(borrowed(figure, points, allowed), pattern.quads, rounds)
    return strongest(weights)[garment.source]


def built(garment, weights, figure):
    thing = make_mesh(garment.pattern.name, garment.points, garment.quads)
    mesh = thing.data
    mesh.uv_layers.new(name="UVMap").data.foreach_set("uv", garment.flat.ravel())
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.materials.append(bpy.data.materials.new(garment.pattern.name))

    for column, name in enumerate(figure.order):
        rows = np.flatnonzero(weights[:, column])

        if rows.size:
            group = thing.vertex_groups.new(name=name)

            for row in rows:
                group.add([int(row)], float(weights[row, column]), "REPLACE")

    return thing


# ---- shoes -------------------------------------------------------------------


def shod(figure, left, detail, clothes, folder):
    """Both shoes as one object, with their laces. They share their maps."""
    whole = left if detail == "light" else left.finer(1)
    flat, size = unwrap(whole)
    things = []

    for side, cut in ((1, whole), (-1, whole.mirrored())):
        turned = flat if side > 0 else flat[:, ::-1]
        pair = Garment(cut, cut.points, turned), Garment(cut, *laces(cut, figure, side))

        for garment in pair:
            weights = shoe_weights(garment.points, figure, side)
            things.append(built(garment, weights, figure))

        if side > 0:
            clothes.maps |= paint_shoes(pair[0], things[0], figure, size, folder)

    bpy.ops.object.select_all(action="DESELECT")

    for thing in things:
        thing.select_set(True)
        thing.data.materials.clear()
        thing.data.materials.append(bpy.data.materials.get("Shoes")
                                    or bpy.data.materials.new("Shoes"))

    bpy.context.view_layer.objects.active = things[0]
    bpy.ops.object.join()
    things[0].name = things[0].data.name = "Shoes"
    return things[0]


def shoe_weights(points, figure, side):
    """A shoe follows the foot and bends across the ball of it."""
    name = "l" if side > 0 else "r"
    ball = figure.joints[f"ball_{name}"]
    along = np.clip((ball[1] + 0.016 - points[:, 1]) / 0.040, 0, 1)
    along = along * along * (3 - 2 * along)
    weights = np.zeros((len(points), len(figure.order)))
    weights[:, figure.order.index(f"ball_{name}")] = along
    weights[:, figure.order.index(f"foot_{name}")] = 1 - along
    return strongest(weights)


# ---- her skin ----------------------------------------------------------------


def hide_skin(body, figure, clothes):
    """Removes the skin under the clothes, except close to where they end."""
    hidden = hidden_points(figure, clothes)
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    gone = [f for f in mesh.faces if all(hidden[v.index] for v in f.verts)]
    count = len(mesh.faces)
    bmesh.ops.delete(mesh, geom=gone, context="FACES")
    mesh.to_mesh(body.data)
    mesh.free()
    print(f"# skin: {len(gone)} of {count} faces hidden and removed")


def hidden_points(figure, clothes):
    covers = []

    for thing in clothes.parts.values():
        mesh = thing.data
        points = np.array([v.co[:] for v in mesh.vertices])
        covers.append(BVHTree.FromPolygons([Vector(p) for p in points],
                                           [p.vertices[:] for p in mesh.polygons]))

    pins = clothes_ends(figure)
    hidden = np.zeros(len(figure.points), bool)

    for i, (point, normal) in enumerate(zip(figure.points, skin_normals(figure))):
        if min(np.linalg.norm(point - place) - reach for place, reach in pins) < 0:
            continue

        start = Vector(point - normal * 0.010)
        hidden[i] = any(cover.ray_cast(start, Vector(normal), 0.12)[0] for cover in covers)

    return hidden


def clothes_ends(figure):
    """Balls around the places where skin goes in under the clothes."""
    ends = [(figure.joints["neck_01"] + (0, -0.025, 0.02), 0.115)]

    for s in "lr":
        ends.append((figure.joints[f"hand_{s}"], SHOWS + 0.03))
        ends.append((figure.joints[f"foot_{s}"] + (0, 0, 0.045), 0.085))

    return ends


def skin_normals(figure):
    total = np.zeros_like(figure.points)

    for face in figure.faces:
        corners = figure.points[list(face)]
        total[list(face)] += np.cross(corners[2] - corners[0],
                                      corners[-1] - corners[1])

    return total / np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-12)


# ---- alone -------------------------------------------------------------------


def report(clothes):
    total = 0

    for name, thing in clothes.parts.items():
        count = sum(len(p.vertices) - 2 for p in thing.data.polygons)
        total += count
        print(f"# {name}: {count} triangles, {len(thing.data.vertices)} points")

    size = sum(len(m) for m in clothes.maps.values() if isinstance(m, bytes))
    print(f"# clothes: {total} triangles, maps {size / 1e6:.2f} MB, soles {clothes.sole} m")


def main():
    source, output, *rest = sys.argv[sys.argv.index("--") + 1:]
    bpy.ops.wm.open_mainfile(filepath=str(Path(source).resolve()))
    body = bpy.data.objects["Body"]
    rig = body.parent
    path = Path(output).resolve()

    with tempfile.TemporaryDirectory() as folder:
        clothes = wear_clothes(body, rig, folder, *rest[:1])

    bpy.ops.object.select_all(action="DESELECT")

    for thing in (rig, body, *clothes.parts.values()):
        thing.hide_set(False)
        thing.select_set(True)

    bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", use_selection=True, export_yup=True,
        export_animations=False, export_skins=True, export_influence_nb=4,
        export_morph=False, export_tangents=True)
    finish_clothes(path, clothes.maps)


if __name__ == "__main__":
    main()
