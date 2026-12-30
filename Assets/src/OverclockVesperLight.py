"""Generate Assets/OverclockVesperLight.glb: Vesper, the Overclock demo's
courier, for the web and phones (CC0).

The figure OverclockVesper.py builds, with textures at half their size and
fewer, wider curls. Her proportions, bones, morphs and clothes are the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
OverclockVesper.py, which it reads and changes before running.
"""

import sys
import types
from pathlib import Path

import numpy as np

VESPER = Path(__file__).resolve().parent / "OverclockVesper.py"

# What OverclockVesper.py keeps inside its functions: each text and its lighter
# replacement.
REPLACED = (
    ("bands = ((770, 0.004, 9, 0.02, 10), (490, -0.004, 0.024, 0.0, 6))",
     "bands = ((500, 0.004, 9, 0.02, 8), (360, -0.004, 0.024, 0.0, 5))"),
    ("width = rng.uniform(0.0014, 0.0022) *", "width = rng.uniform(0.0020, 0.0031) *"),
)


def vesper_module() -> types.ModuleType:
    """OverclockVesper.py with nothing built yet."""
    source = VESPER.read_text(encoding="utf-8")

    for text, lighter in REPLACED:
        if source.count(text) != 1:
            raise RuntimeError(f"OverclockVesper.py no longer has one {text!r}")
        source = source.replace(text, lighter)

    module = types.ModuleType("OverclockVesper")
    module.__file__ = str(VESPER)
    sys.modules[module.__name__] = module
    exec(compile(source, str(VESPER), "exec"), module.__dict__)
    return module


def halve_textures(vesper: types.ModuleType) -> None:
    image = vesper.image

    def halved(name: str, pixels, colour=True, quality=90):
        smaller = sum(pixels[y::2, x::2] for y in (0, 1) for x in (0, 1)) / 4

        if name.endswith(("_normal", "_detail")):
            smaller = vesper.unit(smaller * 2 - 1) * 0.5 + 0.5

        return image(name, np.clip(smaller, 0, 1), colour, quality)

    vesper.image = halved


vesper = vesper_module()
halve_textures(vesper)
vesper.main()
