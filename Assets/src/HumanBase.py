"""Generate the realistic human: Human.glb, or the lighter HumanLight.glb.

An adult woman in everyday clothes. This file makes her body, face shapes and
skeleton and puts the rest together: HumanHead.py beside it makes the finer head, the
brows and the lashes, HumanEyes.py the eyes, HumanSkin.py the skin's two surfaces and
their maps, HumanClothes.py the clothes, HumanHair.py the hair, and HumanPacking.py
the small file.

She stands on the soles of her shoes at height 0, with the root joint there too.

She is made with MPFB2, MakeHuman's Blender add-on (GPL-3.0-or-later, used as a
tool only), from CC0 MakeHuman assets. None of it is in this repository:
download these three files into a folder of their own, and the script checks
their hashes before it opens them.

  add-on-mpfb-v2.0.18.zip      https://extensions.blender.org/add-ons/mpfb/
  makehuman_system_assets_cc0.zip
      https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/
  faceunits01.zip              https://files.makehumancommunity.org/functional/

The add-on is installed into BLENDER_USER_RESOURCES, which has to be a folder
made for this, so that nobody's own Blender is changed:

  BLENDER_USER_RESOURCES=<folder> blender --background --factory-startup \\
      --python-exit-code 1 --python HumanBase.py -- \\
      <downloads> <output.glb> [full | light]

In Blender the front is -Y and her left is +X. Joints carry Unreal's names
(pelvis, spine_01, upperarm_l ...), as the library's BodyPose expects, and:

  jaw, eye_l, eye_r    The jawOpen, jawLeft, jawRight and jawForward morphs move
                       the jaw too: drive either the joint or the morphs. Only
                       the joints turn the eyeballs; the eyeLook morphs move the
                       lids around them.
  upperarm_twist_*     The upper half of the upper arm, pivoting at the shoulder:
  thigh_twist_*        turn it back against its parent's twist. Likewise for the
                       upper part of the thigh.
  lowerarm_twist_*     The wrist half of the forearm: give it part of the hand's
                       twist.
"""

import hashlib
import importlib
import os
import sys
import tempfile
import zipfile
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))

from HumanClothes import finish_clothes, wear_clothes
from HumanEyes import (PLAIN, build_balls, build_wet_parts, finish_eyes, fit_lids,
                       paint_eyes)
from HumanHair import grow_scalp_hair
from HumanHead import close_lips, grow_hairs, refine, smoothstep, thin_teeth
from HumanPacking import pack
from HumanSkin import finish_skin, paint_skin

ADDON = "add-on-mpfb-v2.0.18.zip"
SYSTEM_ASSETS = "makehuman_system_assets_cc0.zip"
FACE_UNITS = "faceunits01.zip"

DOWNLOADS = {
    ADDON: "c075b3e9b94b8e5556a5f03f4653602d02ea306de08126e8f55ed6dee28a2dad",
    SYSTEM_ASSETS: "b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107",
    FACE_UNITS: "d113107bd7eb59f3af4df6fc0ec29bfcc593f496d0b336aec14f086a80ce7146",
}

# MPFB's own scale: 0 to 1, with 0.5 the average. An age of 0.5 is 25 years and
# 1 is 90.
BUILD = {
    "gender": 0.04,
    "age": 0.56,
    "muscle": 0.62,
    "weight": 0.48,
    "proportions": 0.62,
    "height": 0.54,
    "cupsize": 0.42,
    "firmness": 0.55,
    "race": {"caucasian": 0.58, "african": 0.24, "asian": 0.18},
}

# The targets that make her somebody, each with its strength.
SHAPE = {
    "head/head-oval": 0.35,
    "head/head-fat-decr": 0.22,
    "forehead/forehead-scale-vert-decr": 0.12,
    "forehead/forehead-trans-backward": 0.10,
    "eyebrows/eyebrows-trans-up": 0.12,
    "mouth/mouth-angles-up": 0.34,
    "eyes/l-eye-corner2-up": 0.12,
    "eyes/r-eye-corner2-up": 0.20,
    "eyes/l-eye-bag-incr": 0.18,
    "eyes/r-eye-bag-incr": 0.14,
    "nose/nose-hump-incr": 0.22,
    "nose/nose-point-up": 0.10,
    "nose/nose-scale-vert-incr": 0.16,
    "nose/nose-width2-decr": 0.14,
    "nose/nose-flaring-incr": 0.10,
    "mouth/mouth-scale-horiz-incr": 0.16,
    "mouth/mouth-lowerlip-volume-incr": 0.18,
    "mouth/mouth-upperlip-volume-decr": 0.10,
    "cheek/l-cheek-bones-incr": 0.34,
    "cheek/r-cheek-bones-incr": 0.28,
    "cheek/l-cheek-volume-decr": 0.18,
    "cheek/r-cheek-volume-decr": 0.24,
    "chin/chin-width-incr": 0.14,
    "chin/chin-prominent-incr": 0.18,
    "chin/chin-jaw-drop-decr": 0.12,
    "ears/l-ear-wing-incr": 0.18,
    "ears/r-ear-wing-incr": 0.08,
    "ears/l-ear-scale-decr": 0.10,
    "ears/r-ear-scale-decr": 0.14,
    "neck/neck-scale-horiz-decr": 0.10,
    "torso/measure-shoulder-dist-incr": 0.14,
    "hip/hip-scale-horiz-incr": 0.08,
    "arms/r-lowerarm-muscle-incr": 0.14,
    "arms/l-lowerarm-muscle-incr": 0.08,
    "asym/asym-brown-1-l": 0.34,
    "asym/asym-eye-4-r": 0.28,
    "asym/asym-nose-1-l": 0.30,
    "asym/asym-nose-4-r": 0.22,
    "asym/asym-mouth-1-r": 0.05,
    "asym/asym-jaw-1-l": 0.34,
    "asym/asym-cheek-1-r": 0.28,
    "asym/asymm-trunk-1-r": 0.15,
}

# How much of these face shapes her face at rest already holds. Each of them still
# ends where it would on a face without any expression.
AT_REST = {
    "browInnerUp": 0.16,
    "eyeBlinkLeft": 0.02,
    "eyeBlinkRight": 0.05,
    "mouthSmileLeft": 0.20,
    "mouthSmileRight": 0.18,
}

PARTS = {
    "Teeth": "teeth/teeth_base/teeth_base.mhclo",
    "Tongue": "tongue/tongue01/tongue01.mhclo",
}

# Name: linear colour, roughness.
PLAIN_SURFACES = {
    "Eyebrows": ((0.15, 0.082, 0.046), 0.65),
    "Eyelashes": ((0.040, 0.021, 0.012), 0.60),
}

FINGERS = ("thumb", "index", "middle", "ring", "pinky")
INFLUENCES = 4


# ---- the add-on and its assets -----------------------------------------------


def checked_downloads(folder):
    for name, expected in DOWNLOADS.items():
        found = hashlib.sha256((folder / name).read_bytes()).hexdigest()

        if found != expected:
            raise RuntimeError(f"{name} is not the file this script was written for")


def mpfb(module):
    return importlib.import_module(f"bl_ext.user_default.mpfb.{module}")


def install_mpfb(downloads):
    if "BLENDER_USER_RESOURCES" not in os.environ:
        raise RuntimeError("Set BLENDER_USER_RESOURCES to a folder made for this")

    if not (Path(bpy.utils.user_resource("EXTENSIONS")) / "user_default/mpfb").exists():
        bpy.ops.extensions.package_install_files(
            filepath=str(downloads / ADDON), repo="user_default",
            enable_on_install=False)

    bpy.ops.preferences.addon_enable(module="bl_ext.user_default.mpfb")
    location = mpfb("services.locationservice").LocationService
    assets = Path(location.get_user_data())
    assets.mkdir(parents=True, exist_ok=True)

    for pack in (SYSTEM_ASSETS, FACE_UNITS):
        with zipfile.ZipFile(downloads / pack) as archive:
            archive.extractall(assets)

    return assets


# ---- the figure as MPFB makes it ---------------------------------------------


def load_shape(body, assets):
    targets = mpfb("services.targetservice").TargetService
    folder = Path(mpfb("services.locationservice").LocationService.get_mpfb_data(
        "targets"))

    for name, strength in SHAPE.items():
        targets.load_target(body, str(folder / f"{name}.target.gz"), weight=strength)

    for name, strength in AT_REST.items():
        targets.load_target(
            body, str(assets / f"targets/faceunits/{name}.target"), weight=strength)

    targets.bake_targets(body)


def round_skull(body):
    """Fills out the skull above the ears and the crown, which MakeHuman's narrow."""
    points = positions(body)
    head = np.array([in_group(body, v, "body") for v in body.data.vertices])
    eye = points[[in_group(body, v, "joint-l-eye") for v in body.data.vertices]]
    eye, top = eye[:, 2].mean(), points[head, 2].max()
    up = (points[:, 2] - eye) / (top - eye)
    behind = smoothstep(-0.13, -0.05, points[:, 1])

    points[:, 2] += 0.008 * smoothstep(0.5, 1.0, up) * np.exp(
        -(points[:, 0] / 0.05) ** 2)
    points[:, 0] *= 1 + smoothstep(0.06, 0.5, up) * (0.02 + 0.055 * behind) * (
        1 + 0.25 * smoothstep(0.5, 0.95, up))
    body.data.vertices.foreach_set("co", points.astype(np.float32).ravel())


def stand_on_ground(body):
    lowest = min(v.co.z for v in body.data.vertices if in_group(body, v, "body"))
    body.data.transform(Matrix.Translation((0, 0, -lowest)))


def in_group(body, vertex, name):
    index = body.vertex_groups[name].index
    return any(g.group == index and g.weight > 0.5 for g in vertex.groups)


def fitted_rig(body, name):
    rigs = Path(mpfb("services.locationservice").LocationService.get_mpfb_data("rigs"))
    rig = mpfb("entities.rig").Rig.from_json_file_and_basemesh(
        str(rigs / "standard" / f"rig.{name}.json"), body)
    return rig.create_armature_and_fit_to_basemesh()


def load_face_units(body, assets):
    targets = mpfb("services.targetservice").TargetService
    names = sorted(p.stem for p in (assets / "targets/faceunits").glob("*.target"))

    for name in names:
        targets.load_target(
            body, str(assets / f"targets/faceunits/{name}.target"), name=name)

    keys = body.data.shape_keys.key_blocks

    for name, held in AT_REST.items():
        for point, start in zip(keys[name].data, keys[0].data):
            point.co = point.co.lerp(start.co, held)


def make_figure(assets):
    humans = mpfb("services.humanservice").HumanService
    body = humans.create_human(
        mask_helpers=False, feet_on_ground=False, macro_detail_dict=BUILD)
    load_shape(body, assets)
    stand_on_ground(body)
    round_skull(body)

    detailed = humans.add_builtin_rig(body, "default")
    parts = {"Body": body}

    for name, path in PARTS.items():
        parts[name] = humans.add_mhclo_asset(
            str(assets / path), body, asset_type=path.split("/")[0].capitalize(),
            subdiv_levels=0, material_type="NONE")

    load_face_units(body, assets)
    mpfb("services.faceservice").FaceService.interpolate_targets(body)
    return parts, detailed, fitted_rig(body, "game_engine")


# ---- the skeleton ------------------------------------------------------------


def sided(names):
    return {f"{old}.{side.upper()}": f"{new}_{side}"
            for old, new in names.items() for side in "lr"}


def joint_map():
    """The joint each bone of MPFB's detailed rig becomes part of. A bone that is
    not here goes where its parent goes."""
    joints = {"root": "pelvis", "spine05": "pelvis", "spine04": "spine_01",
              "spine03": "spine_02", "spine02": "spine_03", "spine01": "spine_03",
              "neck01": "neck_01", "head": "head", "jaw": "jaw"}
    joints |= sided({"clavicle": "clavicle", "upperarm01": "upperarm",
                     "lowerarm01": "lowerarm", "wrist": "hand",
                     "upperleg01": "thigh", "lowerleg01": "calf", "foot": "foot",
                     "eye": "eye"})
    joints |= sided({f"toe{i}-1": "ball" for i in range(1, 6)})
    joints |= sided({f"finger{i + 1}-{j}": f"{finger}_0{j}"
                     for i, finger in enumerate(FINGERS) for j in (1, 2, 3)})
    return joints


def joint_of(bone, joints):
    while bone.name not in joints:
        bone = bone.parent

    return joints[bone.name]


def build_skeleton(rig, detailed):
    places = {b.name: (b.head_local.copy(), b.tail_local.copy())
              for b in detailed.data.bones}

    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bones = rig.data.edit_bones

    def add(name, parent, head, tail, roll=0.0):
        bone = bones.new(name)
        bone.head, bone.tail, bone.roll = head, tail, roll
        bone.parent = bones[parent]

    def add_part(name, whole, start, end):
        a, b = bones[whole].head.copy(), bones[whole].tail.copy()
        add(name, whole, a.lerp(b, start), a.lerp(b, end), bones[whole].roll)

    add("jaw", "head", *places["jaw"])

    for side in "lr":
        eye = places[f"eye.{side.upper()}"][0]
        add(f"eye_{side}", "head", eye, eye + Vector((0, -0.03, 0)))
        add_part(f"upperarm_twist_{side}", f"upperarm_{side}", 0, 0.5)
        add_part(f"lowerarm_twist_{side}", f"lowerarm_{side}", 0.5, 1)
        add_part(f"thigh_twist_{side}", f"thigh_{side}", 0, 0.45)

    bones["Root"].name = "root"
    bpy.ops.object.mode_set(mode="OBJECT")
    rig.name = rig.data.name = "Human"


# ---- skin weights ------------------------------------------------------------


def positions(thing):
    flat = np.empty(len(thing.data.vertices) * 3, np.float32)
    thing.data.vertices.foreach_get("co", flat)
    return flat.reshape(-1, 3).astype(float)


def gathered_weights(thing, detailed, order):
    joints = joint_map()
    column = {}

    for group in thing.vertex_groups:
        bone = detailed.data.bones.get(group.name)

        if bone:
            column[group.index] = order[joint_of(bone, joints)]

    weights = np.zeros((len(thing.data.vertices), len(order)))

    for vertex in thing.data.vertices:
        for entry in vertex.groups:
            if entry.group in column:
                weights[vertex.index, column[entry.group]] += entry.weight

    return weights


def along(rig, bone, points):
    a, b = (np.array(p) for p in (rig.data.bones[bone].head_local,
                                  rig.data.bones[bone].tail_local))
    return (points - a) @ (b - a) / ((b - a) @ (b - a))


def share(weights, order, source, target, part):
    moved = weights[:, order[source]] * part
    weights[:, order[source]] -= moved
    weights[:, order[target]] += moved


def split_limbs(rig, points, weights, order):
    for side in "lr":
        arm, forearm, thigh = (f"{n}_{side}" for n in ("upperarm", "lowerarm", "thigh"))
        share(weights, order, arm, f"upperarm_twist_{side}",
              1 - smoothstep(0.1, 0.8, along(rig, arm, points)))
        share(weights, order, forearm, f"lowerarm_twist_{side}",
              smoothstep(0.2, 0.95, along(rig, forearm, points)))
        share(weights, order, thigh, f"thigh_twist_{side}",
              0.85 * (1 - smoothstep(0.05, 0.6, along(rig, thigh, points))))

    share(weights, order, "neck_01", "head",
          0.5 * smoothstep(0.3, 1.0, along(rig, "neck_01", points)))


def strongest(weights):
    if (weights.sum(axis=1) < 0.01).any():
        raise RuntimeError("A vertex follows no joint")

    dropped = np.argsort(weights, axis=1)[:, :-INFLUENCES]
    np.put_along_axis(weights, dropped, 0, axis=1)
    weights[weights < 0.002] = 0
    return weights / weights.sum(axis=1, keepdims=True)


def write_weights(thing, weights, order):
    thing.vertex_groups.clear()

    for name, column in order.items():
        rows = np.flatnonzero(weights[:, column])

        if rows.size:
            group = thing.vertex_groups.new(name=name)

            for row in rows:
                group.add([int(row)], float(weights[row, column]), "REPLACE")


def bind(thing, rig):
    for modifier in list(thing.modifiers):
        thing.modifiers.remove(modifier)

    thing.parent = rig
    thing.matrix_parent_inverse.identity()
    thing.modifiers.new("Skeleton", "ARMATURE").object = rig


def skin(thing, rig, detailed, order):
    weights = gathered_weights(thing, detailed, order)
    split_limbs(rig, positions(thing), weights, order)

    if thing.name == "Body":
        weights = refine(thing, rig, weights)

    weights = strongest(weights)
    write_weights(thing, weights, order)
    bind(thing, rig)
    return weights


def add_hairs(parts, rig, weights, order):
    for name, (thing, shares) in grow_hairs(
            parts["Body"], weights, parts["Eyes"], rig).items():
        write_weights(thing, strongest(shares), order)
        bind(thing, rig)
        parts[name] = thing


# ---- geometry ----------------------------------------------------------------


def remove_helpers(body):
    index = body.vertex_groups["body"].index
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    layer = mesh.verts.layers.deform.verify()
    bmesh.ops.delete(
        mesh, geom=[v for v in mesh.verts if v[layer].get(index, 0) < 0.5],
        context="VERTS")
    mesh.to_mesh(body.data)
    mesh.free()


def raise_onto_soles(parts, rig, sole):
    """Lifts all of her by the thickness of her soles. The root stays on the ground."""
    lift = Matrix.Translation((0, 0, sole))

    for thing in parts.values():
        thing.data.transform(lift, shape_keys=True)
        thing.data.update()

    rig.data.transform(lift)
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    root = rig.data.edit_bones["root"]

    for child in root.children:
        child.use_connect = False

    root.tail.z -= root.head.z
    root.head.z = 0
    bpy.ops.object.mode_set(mode="OBJECT")

    lowest = min(v.co.z for thing in parts.values() for v in thing.data.vertices)
    heights = {name: round(rig.data.bones[name].head_local.z, 4)
               for name in ("root", "pelvis", "calf_l", "foot_l", "ball_l", "head")}
    print(f"# lowest point {lowest:.5f} m, joint heights {heights}")


def add_eyes(parts, rig, weights, edges, order):
    """The eyeballs, each on its own joint, and what lies between them and the lids."""
    parts["Eyes"], owners = build_balls(rig)
    wet = build_wet_parts(parts["Body"], weights, parts["Eyes"], edges, rig)

    for name, thing in (("Eyes", parts["Eyes"]), *wet.items()):
        parts[name] = thing
        held = owners if name == "Eyes" else ["head"] * len(thing.data.vertices)
        write_weights(thing, np.eye(len(order))[[order[j] for j in held]], order)
        bind(thing, rig)


# ---- surfaces ----------------------------------------------------------------


def plain_surface(name, colour, roughness):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*colour, 1)
    shader.inputs["Roughness"].default_value = roughness
    return material


def give_surfaces(parts):
    """Plain surfaces. finish_skin() and finish_eyes() fill most of them in later."""
    for name, thing in parts.items():
        thing.data.materials.clear()

        if name == "Body":
            for part in ("Head", "Body"):
                thing.data.materials.append(plain_surface(part, (0.6, 0.4, 0.3), 0.5))
        else:
            look = PLAIN_SURFACES.get(name, ((0.5, 0.5, 0.5), 0.5))
            thing.data.materials.append(plain_surface(name, *look))
            thing.data.materials[0].use_backface_culling = name in PLAIN

        thing.data.polygons.foreach_set(
            "use_smooth", [True] * len(thing.data.polygons))
        thing.data.update()


# ---- the file ----------------------------------------------------------------


def export(path, rig, parts):
    bpy.ops.object.select_all(action="DESELECT")

    for thing in (rig, *parts.values()):
        thing.hide_set(False)
        thing.select_set(True)

    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", use_selection=True,
        export_yup=True, export_animations=False, export_skins=True,
        export_influence_nb=INFLUENCES, export_morph=True,
        export_morph_normal=True, export_morph_tangent=False, export_tangents=True,
        export_try_sparse_sk=True, export_extras=True,
        export_image_format="AUTO")


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:]
    downloads, output = (Path(p).resolve() for p in arguments[:2])
    detail = arguments[2] if len(arguments) > 2 else "full"
    checked_downloads(downloads)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    assets = install_mpfb(downloads)
    parts, detailed, rig = make_figure(assets)
    build_skeleton(rig, detailed)
    order = {b.name: i for i, b in enumerate(rig.data.bones)}

    weights = {}

    for name, thing in parts.items():
        thing.name = thing.data.name = name

        if name == "Body":
            remove_helpers(thing)
            close_lips(thing, rig)

        weights[name] = skin(thing, rig, detailed, order)

    close_lips(parts["Body"], rig, behind=0.0025)
    add_eyes(parts, rig, weights["Body"], fit_lids(parts["Body"], rig), order)
    thin_teeth(parts["Teeth"])
    add_hairs(parts, rig, weights["Body"], order)
    bpy.data.objects.remove(detailed)

    with tempfile.TemporaryDirectory() as folder:
        clothes = wear_clothes(parts["Body"], rig, folder, detail)
        give_surfaces(parts)
        parts.update(clothes.parts)
        eye_maps = paint_eyes(assets, folder)
        skin_maps = paint_skin(
            parts["Body"], [parts["Eyes"], parts["Teeth"]], rig, assets, folder)

    parts["Hair"] = grow_scalp_hair(
        parts["Body"], rig, detail, garment=parts["Jumper"])
    raise_onto_soles(parts, rig, clothes.sole)
    export(output, rig, parts)
    finish_eyes(output, eye_maps)
    finish_skin(output, skin_maps)
    finish_clothes(output, clothes.maps)
    pack(output, detail)


if __name__ == "__main__":
    main()
