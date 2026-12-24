"""Generate Assets/RacewayCarsLight.glb: the Raceway demo's twelve cars for the
web and phones (CC0).

The cars RacewayCars.py and its design modules build, with their liveries a
quarter of the size and curves, panels and wheels turned from fewer pieces.
The shapes are cast from the same fields, the names, places and materials are
the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
RacewayCars.py, which it reads and changes before running.
"""

import sys
import types
from pathlib import Path

CARS = Path(__file__).resolve().parent / "RacewayCars.py"
RUN = "\nmain()\n"

# The most texels a side, for the textures whose name starts so.
LARGEST = {"Livery_ORM": 512, "Livery_": 1024, "Tyre_ORM": 256, "Tyre_Normal": 512,
           "Tyre_Albedo": 1024}

# Triangles the body is cast to before its panels are cut, and the cabin's walls.
BODY_SHARE, BODY_MOST = 0.36, 4800
CABIN_TRIANGLES = 900
# More would sink the windscreen's banner into the glass.
SHEET_SPACING = 1.8
PATH_SPACING = 2.4
AIRFOIL_POINTS = 9

TEXTURED = ("Paint", "CarbonFibre", "Grille", "Tyre")
# Texture coordinates end on this grid, which compresses.
UV_STEPS = 8192.0

# Lathes of so many segments or more, and as wide as this, are the wheel
# arches: their edge is the body's outline.
ARCH_SEGMENTS = 64
ARCH_RADIUS = 0.35


def cars_module() -> types.ModuleType:
    """RacewayCars.py with nothing built yet."""
    source = CARS.read_text(encoding="utf-8")
    if not source.endswith(RUN):
        raise RuntimeError("RacewayCars.py no longer ends by calling main()")

    module = types.ModuleType("RacewayCars")
    module.__file__ = str(CARS)
    sys.modules[module.__name__] = module
    exec(compile(source.removesuffix(RUN), str(CARS), "exec"), module.__dict__)
    return module


def shrink_textures(cars: types.ModuleType) -> None:
    texture = cars.texture

    def shrunk(name: str, pixels, kind: str):
        largest = next((size for start, size in LARGEST.items() if name.startswith(start)),
                       max(pixels.shape))
        while max(pixels.shape[:2]) > largest:
            pixels = cars.mip_chain(pixels, kind)[1]
        return texture(name, pixels, kind)

    cars.texture = shrunk


def coarsen_bodies(cars: types.ModuleType) -> None:
    body_solid, triangulated = cars.body_solid, cars.triangulated
    resampled = cars.resampled

    cars.body_solid = lambda design, triangles, *args, **options: body_solid(
        design, min(round(triangles * BODY_SHARE), BODY_MOST), *args, **options)
    cars.triangulated = lambda outline, spacing: triangulated(
        outline, spacing * SHEET_SPACING)
    cars.resampled = lambda points, spacing, closed=False: resampled(
        points, spacing * PATH_SPACING, closed)

    cut = cars.Solid.cut

    def cut_coarsely(solid, geo, material: str, label: str = "", mirror=False):
        if label == "cabin":
            cabin = cars.Solid(geo, material)
            cabin.decimate(CABIN_TRIANGLES)
            mesh = cabin.obj.data
            geo = cars.Geo(cars.read_verts(mesh), cars.read_faces(mesh))
            cars.bpy.data.objects.remove(cabin.obj)
        cut(solid, geo, material, label, mirror)

    cars.Solid.cut = cut_coarsely


def coarsen_turned_parts(cars: types.ModuleType) -> None:
    lathe, tube, ellipsoid = cars.lathe, cars.tube, cars.ellipsoid
    airfoil, helmet_patch = cars.airfoil, cars.helmet_patch

    def coarse_lathe(profile, segments: int, closed=False, caps=True):
        widest = max(radius for radius, _ in profile)
        if profile is cars.TYRE_PROFILE:
            return lathe(profile[::2], 40, closed, caps)
        if segments >= ARCH_SEGMENTS and widest > ARCH_RADIUS:
            return lathe(profile, segments, closed, caps)
        if segments > 10:
            segments = max(round(segments * (0.5 if widest > 0.15 else 0.4)), 8)
        return lathe(profile, segments, closed, caps)

    cars.lathe = coarse_lathe
    cars.tube = lambda path, radius, sides=10, closed=False: tube(
        path, radius, max(round(sides * 0.6), 3), closed)
    cars.ellipsoid = lambda centre, radii, segments=24, rings=14, power=1.0: ellipsoid(
        centre, radii, max(round(segments * 0.6), 8), max(round(rings * 0.6), 5), power)
    cars.airfoil = lambda chord, thickness, camber, count=14: airfoil(
        chord, thickness, camber, min(count, AIRFOIL_POINTS))
    cars.helmet_patch = lambda turn, height, power, columns, rows: helmet_patch(
        turn, height, power, columns // 2, max(rows // 2, 2))


def leave_out_hidden_parts(cars: types.ModuleType) -> None:
    """The vanes between a brake disc's two faces, and the millimetre grooves
    across them."""
    add = cars.Assembly.add
    # By their material, the vertices of the largest piece to leave out.
    least = {"BrakeDisc": 8, "DarkCavity": 15}

    def add_seen(assembly, geo, material, *args, **options):
        if len(geo.verts) > least.get(material, 0):
            add(assembly, geo, material, *args, **options)

    cars.Assembly.add = add_seen


def simplify_uvs(cars: types.ModuleType) -> None:
    """None where the material has no texture to read with them."""
    add_shaded = cars.Assembly.add_shaded

    def add_simply_mapped(assembly, *args, **options):
        add_shaded(assembly, *args, **options)
        used = assembly.materials[-1] in TEXTURED
        assembly.uvs[-1] = cars.np.round(assembly.uvs[-1] * UV_STEPS) / UV_STEPS * used

    cars.Assembly.add_shaded = add_simply_mapped


cars = cars_module()
shrink_textures(cars)
coarsen_bodies(cars)
coarsen_turned_parts(cars)
leave_out_hidden_parts(cars)
simplify_uvs(cars)
cars.main()
