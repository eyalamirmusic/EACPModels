#!/usr/bin/env python3
"""Time the live link end to end: save in Blender -> the Viewer has reloaded.

Starts `Viewer --check-live-link <saves - 1> --watch <folder>` (headless) and,
beside it, a headless Blender with the eacp_live_link add-on that saves a scene
<saves> times (live_link_saves.py): first once the Viewer is watching, then
each time the Viewer has shown the save before (or --gap seconds after it).
The first export is shown, the rest must reload in place with the camera kept. Prints each save's latency from the moment Blender
started saving to the moment the Viewer had the new model, and fails when any
exceeds --limit-ms.

    python3 Tools/blender/measure_live_link.py --viewer build/Apps/Viewer/Viewer

Exits 77 (ctest's skip code here) when no Blender is found.
"""

from __future__ import annotations

import argparse
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

SKIP = 77
TOOLS = Path(__file__).resolve().parent
BLENDER_VARIABLE = "EACP_MODELS_BLENDER"
MACOS_BLENDER = Path("/Applications/Blender.app/Contents/MacOS/Blender")

VIEWER_READY = "--check-live-link: ready"
VIEWER_UPDATE = re.compile(r"--check-live-link: update (\d+) (\w+) at ([\d.]+)")
BLENDER_SAVE = re.compile(r"^eacp-save (\d+) ([\d.]+)")
BLENDER_EXPORTED = re.compile(r"^eacp-exported (\d+) ([\d.]+)")


def find_blender(explicit: str | None) -> Path | None:
    named = explicit or os.environ.get(BLENDER_VARIABLE)

    if named:
        path = Path(named)
        if path.suffix == ".app":
            path = path / "Contents" / "MacOS" / "Blender"
        return path if path.is_file() else None

    which = shutil.which("blender")

    if which:
        return Path(which)

    return MACOS_BLENDER if MACOS_BLENDER.is_file() else None


def viewer_executable(path: Path) -> Path:
    if path.suffix == ".app":
        return path / "Contents" / "MacOS" / path.stem
    return path


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--viewer", type=Path, required=True)
    parser.add_argument("--blender", default=None)
    parser.add_argument("--saves", type=int, default=3)
    parser.add_argument(
        "--gap",
        type=float,
        default=0.0,
        help="seconds between saves (default: save again once the Viewer has shown the last)",
    )
    parser.add_argument("--limit-ms", type=float, default=2000.0)
    parser.add_argument(
        "--folder",
        type=Path,
        default=None,
        help="the folder to export to and watch (default: a new temporary one)",
    )
    return parser.parse_args(argv)


def pump(stream, tag: str, lines: queue.Queue) -> None:
    for line in stream:
        lines.put((tag, line.rstrip("\n")))
    lines.put((tag, None))


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    blender = find_blender(args.blender)

    if blender is None:
        print("measure_live_link: skipped, no Blender found")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="eacp_live_link_") as scratch:
        scratch = Path(scratch)
        folder = args.folder or scratch / "watched"
        folder.mkdir(parents=True, exist_ok=True)
        blend = scratch / f"latency_{os.getpid()}.blend"
        return measure(args, blender, folder, blend)


def measure(args, blender: Path, folder: Path, blend: Path) -> int:
    lines: queue.Queue = queue.Queue()
    viewer = subprocess.Popen(
        [
            str(viewer_executable(args.viewer)),
            "--check-live-link",
            str(args.saves - 1),
            "--watch",
            str(folder),
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    threading.Thread(target=pump, args=(viewer.stdout, "viewer", lines), daemon=True).start()

    try:
        blender_process = start_blender(args, blender, folder, blend)
    except OSError:
        viewer.kill()
        raise

    threading.Thread(
        target=pump, args=(blender_process.stdout, "blender", lines), daemon=True
    ).start()

    return watch(args, viewer, blender_process, lines)


def start_blender(args, blender: Path, folder: Path, blend: Path):
    # Blender starts up beside the Viewer and saves first once it is watching.
    return subprocess.Popen(
        [
            str(blender),
            "-b",
            "--factory-startup",
            "--python-exit-code",
            "1",
            "--python",
            str(TOOLS / "eacp_live_link.py"),
            "--python",
            str(TOOLS / "live_link_saves.py"),
            "--",
            str(folder),
            str(blend),
            str(args.saves),
            str(args.gap),
        ],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )


def watch(args, viewer, blender_process, lines: queue.Queue) -> int:
    saves: dict[int, float] = {}
    exports: dict[int, float] = {}
    updates: list[tuple[str, float]] = []
    open_streams = {"viewer", "blender"}
    deadline = time.monotonic() + 60.0 + args.saves * (args.gap + 10.0)

    try:
        while open_streams and time.monotonic() < deadline:
            try:
                tag, line = lines.get(timeout=1.0)
            except queue.Empty:
                continue

            if line is None:
                open_streams.discard(tag)

                if tag == "viewer":
                    stop_saving(blender_process)
                else:
                    # Blender is done or gone: the Viewer has its limit to
                    # show the last save, not the whole deadline.
                    grace = time.monotonic() + args.limit_ms / 1000.0 + 5.0
                    deadline = min(deadline, grace)

                continue

            print(f"[{tag}] {line}")

            if tag == "viewer" and VIEWER_READY in line:
                allow_next_save(blender_process)

            if match := VIEWER_UPDATE.search(line):
                updates.append((match.group(2), float(match.group(3))))

                if args.gap <= 0.0 and len(updates) < args.saves:
                    allow_next_save(blender_process)
            elif match := BLENDER_SAVE.search(line):
                saves[int(match.group(1))] = float(match.group(2))
            elif match := BLENDER_EXPORTED.search(line):
                exports[int(match.group(1))] = float(match.group(2))
    finally:
        for process in (viewer, blender_process):
            if process.poll() is None:
                process.kill()

    viewer_code = viewer.wait()
    blender_code = blender_process.wait()
    return report(args, saves, exports, updates, viewer_code, blender_code)


def allow_next_save(blender_process) -> None:
    try:
        blender_process.stdin.write("next\n")
        blender_process.stdin.flush()
    except (OSError, ValueError):
        print("measure_live_link: Blender stopped listening before saving again")


def stop_saving(blender_process) -> None:
    try:
        blender_process.stdin.close()
    except OSError:
        pass


def report(args, saves, exports, updates, viewer_code, blender_code) -> int:
    latencies = []

    for save in range(1, args.saves + 1):
        if save not in saves or save > len(updates):
            print(f"save {save}: no reload")
            continue

        kind, shown_at = updates[save - 1]
        latency = shown_at - saves[save]
        export = exports.get(save, saves[save]) - saves[save]
        latencies.append(latency)
        print(f"save {save}: {kind} after {latency:.0f} ms (Blender save + export {export:.0f} ms)")

    complete = len(latencies) == args.saves
    worst = max(latencies) if latencies else float("inf")
    passed = complete and worst < args.limit_ms and viewer_code == 0 and blender_code == 0

    if latencies:
        print(
            f"measure_live_link: save -> reload mean {sum(latencies) / len(latencies):.0f} ms, "
            f"worst {worst:.0f} ms (limit {args.limit_ms:.0f} ms), "
            f"Viewer exit {viewer_code}, Blender exit {blender_code} "
            f"[{'PASS' if passed else 'FAIL'}]"
        )

    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
