"""Generate Assets/OverclockWardenLight.glb: the Overclock demo's masked guard for
the web and phones (CC0).

The figure OverclockWarden.py builds, with its costume baked at half the size.
The shapes, bones, morphs and pieces are the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
OverclockWarden.py, whose settings it changes before running.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import OverclockWarden as warden

warden.ATLAS_SIZE = 1024
warden.main()
