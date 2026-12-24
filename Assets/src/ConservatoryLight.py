"""Generate Assets/ConservatoryLight.glb: the Conservatory for the web and
phones (CC0).

The scene Conservatory.py builds, with every texture at half its size, leaves
of fewer triangles, and curves and turned work drawn with only as many steps
as their silhouettes need. Everything stands where it does in the full scene,
and what the demo finds by name is the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
Conservatory.py, which it reads and changes before running.
"""

import copy
import math
import sys
import types
from pathlib import Path

import numpy as np

HOUSE = Path(__file__).resolve().parent / "Conservatory.py"
RUN = "\nmain()\n"

# What Conservatory.py keeps inside its functions: each text and its lighter
# replacement.
REPLACED = (
    ("rows, columns = 9, 6\n", "rows, columns = ACANTHUS_GRID\n"),
    ("b.lathe(shaft, flutes * 6, shape=fluted)", "b.lathe(shaft, flutes * 2, shape=fluted)"),
    ("    steps = 40\n    angles = [math.pi / 2 * k", "    steps = 16\n    angles = [math.pi / 2 * k"),
    ("round_section(0.0045, 4)", "round_section(0.0045, 3)"),
    ("round_section(0.0055, 5)", "round_section(0.0055, 3)"),
    ("    count = 230\n", "    count = 75\n"),
    ("size = rng.uniform(0.018, 0.032, count)", "size = rng.uniform(0.032, 0.052, count)"),
)

ACANTHUS_GRID = (4, 2)
FOUNTAIN_ACANTHUS_GRID = (9, 6)

# How far, in metres, a simplified curve may leave the one it replaces.
IRON_TOLERANCE = 0.004
PROP_TOLERANCE = 0.0008
STEM_TOLERANCE = 0.005
# What repeats most or stands furthest off, by the function that makes it.
TOLERANCES = {"arcade_bay_mesh": 0.008, "grate_mesh": 0.007, "bracket_mesh": 0.006,
              "column_mesh": 0.005, "chain_mesh": 0.006, "egg_and_dart_mesh": 0.005,
              "cresting_mesh": 0.010, "half_rib_mesh": 0.008, "aisle_rib_mesh": 0.008,
              "vault_bay_mesh": 0.008, "aisle_bay_mesh": 0.006,
              "lamp_frame_mesh": 0.005, "hose_reel_mesh": 0.005,
              "basket_of_cuttings": 0.005, "wheelbarrow_mesh": 0.005,
              "garden_seat_mesh": 0.0035, "cafe_chair_mesh": 0.0035}
# The tour stops in front of these, so they keep more of their shape.
CLOSE_IRON = ("balustrade_mesh", "gallery_bay_mesh")
CLOSE_IRON_TOLERANCE = 0.0028
CLOSE_PLANTS = ("orchid_mesh", "bromeliad_mesh")
CLOSE_PLANT_STATIONS = 4

# A coarser ring would shade as facets (Conservatory.py's SHARP).
SMOOTH_SEGMENTS = 10
SMALL_RADIUS = 0.02
SMALL_SEGMENTS = 5
# A flower up to this size is one shallow cone.
SMALL_ROSETTE = 0.05

# Half widths under which a leaf is a strip, creased no more.
NARROW_BLADE = 0.024
NARROW_CUT_BLADE = 0.045
THIN_STEM = 0.01
BEAD_LENGTH = 0.015
FERN_PAIRS = 0.65
CLIPPED_LEAVES_KEPT = 9

# Textures no larger than this keep their size.
SMALLEST_HALVED = 256


def house_module() -> types.ModuleType:
    """Conservatory.py with nothing built yet."""
    source = HOUSE.read_text(encoding="utf-8")
    if not source.endswith(RUN):
        raise RuntimeError("Conservatory.py no longer ends by calling main()")
    source = source.removesuffix(RUN)

    for text, lighter in REPLACED:
        if source.count(text) != 1:
            raise RuntimeError(f"Conservatory.py no longer has one {text!r}")
        source = source.replace(text, lighter)

    module = types.ModuleType("Conservatory")
    module.__file__ = str(HOUSE)
    sys.modules[module.__name__] = module
    exec(compile(source, str(HOUSE), "exec"), module.__dict__)
    return module


def halve_textures(house: types.ModuleType) -> None:
    """Leaves out each larger texture's first mip level. A cutout's levels are
    already made to keep its leaves as full as the first's."""
    mip_chain = house.mip_chain

    def halved_chain(level0, kind: str) -> list:
        levels = mip_chain(level0, kind)
        return levels[1:] if level0.shape[0] > SMALLEST_HALVED else levels

    house.mip_chain = halved_chain


def simplified(points, tolerance: float) -> list:
    """The indices of the points a curve needs to stay within tolerance of all
    of them (Douglas-Peucker, in any number of dimensions)."""
    points = np.asarray(points, dtype=float)
    kept = {0, len(points) - 1}
    spans = [(0, len(points) - 1)]
    while spans:
        first, last = spans.pop()
        if last - first < 2:
            continue
        chord = points[last] - points[first]
        away = points[first + 1:last] - points[first]
        along = np.clip(away @ chord / max(float(chord @ chord), 1e-18), 0.0, 1.0)
        gaps = np.linalg.norm(away - along[:, None] * chord, axis=1)
        furthest = int(gaps.argmax())
        if gaps[furthest] > tolerance:
            middle = first + 1 + furthest
            kept.add(middle)
            spans += [(first, middle), (middle, last)]
    return sorted(kept)


def simplified_loop(points, tolerance: float) -> list:
    points = np.asarray(points, dtype=float)
    kept = simplified(np.concatenate([points, points[:1]]), tolerance)[:-1]
    return kept if len(kept) > 3 else list(range(len(points)))


def segments_for(radius: float, segments: int, tolerance: float) -> int:
    """How many sides keep a circle within tolerance, never more than asked."""
    if radius < SMALL_RADIUS:
        return min(segments, SMALL_SEGMENTS)
    wanted = math.pi / math.acos(1.0 - min(tolerance / radius, 1.0))
    return min(segments, max(SMOOTH_SEGMENTS, 4 * math.ceil(wanted / 4)))


def build_with(house: types.ModuleType, name: str, settings: list, setting) -> None:
    """The house's function name works with setting last in settings."""
    build = getattr(house, name)

    def built(*arguments):
        settings.append(setting)
        mesh = build(*arguments)
        settings.pop()
        return mesh

    setattr(house, name, built)


def simplify_solids(house: types.ModuleType) -> None:
    """Turned and swept work keeps the rings its outline needs, and rivets are
    left to the eye."""
    builder = house.Builder
    lathe, sweep = builder.lathe, builder.sweep
    current = [IRON_TOLERANCE]

    def tolerance_of(b) -> float:
        prop = isinstance(b, house.PropBuilder) and len(current) == 1
        return PROP_TOLERANCE if prop else current[-1]

    round_section = house.round_section

    def lighter_round_section(radius, sides=6):
        far = current[-1] > IRON_TOLERANCE and radius < SMALL_RADIUS
        return round_section(radius, min(sides, SMALL_SEGMENTS) if far else sides)

    def lighter_lathe(self, profile, segments, matrix=house.Matrix(), shape=None, **caps):
        if shape is None:
            tolerance = tolerance_of(self)
            segments = segments_for(max(p[0] for p in profile), segments, tolerance)
            profile = [profile[k] for k in simplified(profile, tolerance)]
        lathe(self, profile, segments, matrix, shape, **caps)

    def lighter_sweep(self, points, section, normal, closed=False, smooth=False,
                      matrix=house.Matrix(), taper=None):
        points = [house.Vector(p) for p in points]
        last = len(points) - 1
        reach = max(math.hypot(*corner) for corner in section)
        up_at = normal if callable(normal) else lambda i: normal
        size_at = taper if taper else lambda t: 1.0
        shape = [(*p, *(house.Vector(up_at(i)) * reach), size_at(i / last) * reach)
                 for i, p in enumerate(points)]
        kept = (simplified_loop if closed else simplified)(shape, tolerance_of(self))
        # sweep asks the taper of k / (count - 1).
        sizes = (lambda t: size_at(kept[round(t * (len(kept) - 1))] / last)) \
            if taper else None
        sweep(self, [points[k] for k in kept], section, lambda i: up_at(kept[i]),
              closed, smooth, matrix, sizes)

    def lighter_rosette(b, matrix, radius, petals=8):
        profile = [(radius, 0.0), (radius * 0.55, radius * 0.30), (0.0, radius * 0.46)]
        weights, sides = (1.0, 0.7, 0.0), 2
        if current[-1] <= CLOSE_IRON_TOLERANCE:
            profile[2:] = [(radius * 0.28, radius * 0.16), (0.0, radius * 0.46)]
            weights, sides = (1.0, 0.7, 0.0, 0.0), 4
        elif radius <= SMALL_ROSETTE:
            profile, weights = [(radius, 0.0), (0.0, radius * 0.42)], (1.0, 0.0)
        lathe(b, profile, petals * sides, matrix,
              lambda angle, index: 1.0 - 0.52 * weights[index] * (
                  0.5 - 0.5 * abs(math.cos(angle * petals / 2.0)) ** 0.6))

    make_filigree = house.Filigree.__init__

    def three_sided_filigree(self, b, width=0.024, thickness=0.008, *placed, **more):
        make_filigree(self, b, width, thickness, *placed, **more)
        if current[-1] <= CLOSE_IRON_TOLERANCE:
            return
        x, y = thickness / 2, width / 2
        self.section = [(x, y), (-x, y), (0.0, -y)]

    def wedge_section(width, height, web, flange):
        """For a glazing bar's T, whose web stands between two panes."""
        return [(-width / 2, 0.0), (width / 2, 0.0), (0.0, height)]

    builder.lathe, builder.sweep = lighter_lathe, lighter_sweep
    builder.rivet = lambda *arguments: None
    house.rosette = lighter_rosette
    house.Filigree.__init__ = three_sided_filigree
    house.tee_section = wedge_section
    house.round_section = lighter_round_section
    for name, tolerance in TOLERANCES.items():
        build_with(house, name, current, tolerance)
    for name in CLOSE_IRON:
        build_with(house, name, current, CLOSE_IRON_TOLERANCE)


def coarsen_acanthus(house: types.ModuleType) -> None:
    """The columns' capitals, but not the fountain the camera goes to."""
    acanthus = house.acanthus
    grid = [ACANTHUS_GRID]

    def lighter_acanthus(*leaf):
        house.ACANTHUS_GRID = grid[-1]
        acanthus(*leaf)

    house.acanthus = lighter_acanthus
    build_with(house, "fountain_mesh", grid, FOUNTAIN_ACANTHUS_GRID)


def simplify_foliage(house: types.ModuleType) -> None:
    """The same leaves, stems and flowers, each of fewer triangles."""
    foliage = house.Foliage
    blades, lobed, tubes = foliage.blades, foliage.lobed, foliage.tubes
    kites, blob = foliage.kites, foliage.blob
    clipped_leaves = house.clipped_leaves

    # Their outline is in the texture, so they need fewer edges.
    cut_slots = (house.CUT, house.CUT_WAXY, house.CUT_PETAL)
    close = [False]

    def stations_kept(count: int, most: int = 3) -> list:
        steps = min(count - 1, CLOSE_PLANT_STATIONS if close[-1]
                    else 2 if count < 8 else most)
        return [math.ceil(k * (count - 1) / steps) for k in range(steps + 1)]

    def lighter_blades(self, points, sides, widths, cell, slot, across=2, fold=0.25,
                       curl=0.0, ripple=0.0, waves=2.0, lobe=0.0, twist=0.0, rng=None,
                       stations=None):
        m, n = points.shape[:2]
        widths = np.broadcast_to(widths, (m, n))
        t = np.linspace(0.0, 1.0, n) if stations is None else np.asarray(stations)
        narrow = widths.max() < (NARROW_CUT_BLADE if slot in cut_slots else NARROW_BLADE)
        kept = stations_kept(n, 2 if narrow else 3)
        full = np.trapezoid(widths, t, axis=1)
        left = np.trapezoid(widths[:, kept], t[kept], axis=1)
        wider = np.clip(full / np.maximum(left, 1e-9), 1.0, 1.35)[:, None]
        across = 1 if narrow and not close[-1] else 4 if across >= 8 else 2
        blades(self, points[:, kept], np.broadcast_to(sides, points.shape)[:, kept],
               widths[:, kept] * wider, cell, slot, across, fold, curl, ripple, waves,
               lobe, twist, rng, t[kept])

    def lighter_lobed(self, points, sides, half, profile, lobes, slant, gaps, cell, slot,
                      rng, columns=6, *shape, **more):
        lobed(self, points, sides, half, profile, lobes, slant, gaps, cell, slot, rng,
              min(columns, 3), *shape, **more)

    def lighter_tubes(self, points, radii, corners, slot, cell=None, tile=0.5):
        m, n = points.shape[:2]
        radii = np.broadcast_to(radii, (m, n))
        thick = float(radii.mean())
        ahead = points[:, -1] - points[:, 0]
        length = np.linalg.norm(ahead, axis=1)

        if m > 1 and n > 2 and length.max() < BEAD_LENGTH:
            heading = house.unit(ahead)
            side = house.unit(np.cross(heading, [0.3, 0.1, 1.0]))
            kites(self, points[::2, 0], heading[::2], side[::2], length[::2] * 1.2,
                  radii.max(axis=1)[::2] * 1.7, cell, slot)
            return

        if m > 1 and n == 2:
            side = house.unit(np.cross(ahead, [0.3, 0.1, 1.0]))[:, None]
            blades(self, points, np.broadcast_to(side, points.shape), radii * 1.3, cell,
                   slot, 1, 0.0)
            return

        if m == 1:
            outline = np.concatenate([points[0], radii[0][:, None]], axis=1)
            kept = simplified(outline, max(STEM_TOLERANCE, 0.12 * thick))
        else:
            kept = stations_kept(n)
        corners = 3 if thick < THIN_STEM else segments_for(
            thick, corners, STEM_TOLERANCE)
        tubes(self, points[:, kept], radii[:, kept], corners, slot, cell, tile)

    def lighter_kites(self, *leaves, crease=0.18, full=False):
        kites(self, *leaves, crease=crease)

    def lighter_blob(self, centre, radii, rows, columns, *shape, **more):
        blob(self, centre, radii, max(3, rows // 2), max(6, round(columns * 0.55)),
             *shape, **more)

    def fewer_clipped_leaves(f, rng, points, normals, size):
        clipped_leaves(f, copy.deepcopy(rng), points[::CLIPPED_LEAVES_KEPT],
                       normals[::CLIPPED_LEAVES_KEPT],
                       size * CLIPPED_LEAVES_KEPT ** 0.45)
        # Draws what the full scene draws, so what follows stands where it does.
        clipped_leaves(foliage(), rng, points, normals, size)

    foliage.blades, foliage.lobed = lighter_blades, lighter_lobed
    foliage.tubes, foliage.kites = lighter_tubes, lighter_kites
    foliage.blob = lighter_blob
    fern_frond = house.fern_frond
    # A frond widens its pinnae to fill the gaps between fewer of them.
    house.fern_frond = lambda f, points, side, pairs, *frond: fern_frond(
        f, points, side, round(pairs * FERN_PAIRS), *frond)
    house.clipped_leaves = fewer_clipped_leaves
    for name in CLOSE_PLANTS:
        build_with(house, name, close, True)


house = house_module()
halve_textures(house)
simplify_solids(house)
coarsen_acanthus(house)
simplify_foliage(house)
house.main()
