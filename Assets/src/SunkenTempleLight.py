"""Generate Assets/SunkenTempleLight.glb: the Sunken Temple for the web and
phones (CC0).

The scene SunkenTemple.py builds, with every texture at half its size, fewer
plants and coarser carvings: a page carries the file inside itself, and a
phone's browser holds all of it in memory. What the demo finds by name, the
flight's clearances and the stones are the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
SunkenTemple.py, which it reads and changes before running.
"""

import sys
import types
from pathlib import Path

TEMPLE = Path(__file__).resolve().parent / "SunkenTemple.py"
RUN = "\nmain()\n"

PLANT_QUALITY = 0.6
RELIEF_DETAIL = 0.035
GUARDIAN_DETAIL = 0.18

# Textures no larger than this keep their size.
SMALLEST_HALVED = 256


def temple_module() -> types.ModuleType:
    """SunkenTemple.py with nothing built yet."""
    source = TEMPLE.read_text(encoding="utf-8")
    if not source.endswith(RUN):
        raise RuntimeError("SunkenTemple.py no longer ends by calling main()")

    module = types.ModuleType("SunkenTemple")
    module.__file__ = str(TEMPLE)
    sys.modules[module.__name__] = module
    exec(compile(source.removesuffix(RUN), str(TEMPLE), "exec"), module.__dict__)
    return module


def halve_textures(temple: types.ModuleType) -> None:
    """Leaves out each larger texture's first mip level. A cutout's levels are
    already made to keep its leaves as full as the first's."""
    plants = temple.SunkenTemplePlants
    encode = temple.encode_ktx2
    cutout_levels = plants.encode_cutout_levels

    def encode_halved(pixels, kind: str) -> bytes:
        if kind != plants.CUTOUT and pixels.shape[0] > SMALLEST_HALVED:
            pixels = temple.halved(pixels, kind)
        return encode(pixels, kind)

    temple.encode_ktx2 = encode_halved
    plants.encode_cutout_levels = lambda t, pixels: cutout_levels(t, pixels)[1:]


def thin_plants(temple: types.ModuleType) -> None:
    plants = temple.SunkenTemplePlants
    add_plants = plants.add_plants
    plants.add_plants = lambda t, m: add_plants(t, m, quality=PLANT_QUALITY)


def coarsen_carvings(temple: types.ModuleType) -> None:
    temple.RELIEF_DETAIL = RELIEF_DETAIL
    temple.GUARDIAN_DETAIL = GUARDIAN_DETAIL


temple = temple_module()
halve_textures(temple)
thin_plants(temple)
coarsen_carvings(temple)
temple.main()
