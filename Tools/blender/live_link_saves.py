"""Save a scene repeatedly with the eacp_live_link add-on: the Blender half of
measure_live_link.py.

    blender -b --factory-startup --python Tools/blender/eacp_live_link.py \
        --python Tools/blender/live_link_saves.py -- <folder> <blend> <saves> <gap>

Moves the default cube a little before each save and prints
"eacp-save <n> <ms since the epoch>" just before it, then
"eacp-exported <n> <ms>" once the add-on's save handler has renamed the .glb
into the folder. It saves first on a line from stdin (the measurer's word that
the viewer is watching), then after <gap> seconds or, with a gap of 0, on the
next line: the word that the viewer has shown the save.
"""

import sys
import time
from pathlib import Path

import bpy


def epoch_ms() -> float:
    return time.time() * 1000.0


def main() -> None:
    args = sys.argv[sys.argv.index("--") + 1 :]
    folder, blend, saves, gap = Path(args[0]), Path(args[1]), int(args[2]), float(args[3])

    scene = bpy.context.scene
    settings = scene.eacp_live_link
    settings.folder = str(folder)
    settings.export_on_save = True
    cube = bpy.data.objects["Cube"]

    wait_for_the_measurer()

    for save in range(1, saves + 1):
        cube.location.x = 0.25 * save
        cube.scale.z = 1.0 + 0.1 * save
        print(f"eacp-save {save} {epoch_ms():.1f}", flush=True)
        bpy.ops.wm.save_as_mainfile(filepath=str(blend))
        print(f"eacp-exported {save} {epoch_ms():.1f} {settings.status}", flush=True)

        if save < saves:
            wait_before_next_save(gap)


def wait_for_the_measurer() -> None:
    if not sys.stdin.readline():
        raise SystemExit("live_link_saves: the measurer stopped before the viewer was ready")


def wait_before_next_save(gap: float) -> None:
    if gap > 0.0:
        time.sleep(gap)
    else:
        wait_for_the_measurer()


main()
