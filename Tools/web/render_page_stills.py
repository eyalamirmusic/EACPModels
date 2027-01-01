#!/usr/bin/env python3
"""Render the GitHub Pages index's still of each demo from a build directory.

    python3 Tools/web/render_page_stills.py build [demo ...] [--output folder]

Each demo draws its still off-screen at twice the size, and ffmpeg (on PATH)
scales it down to Assets/web/stills/<demo>.jpg.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parents[2]
ASSETS = REPOSITORY / "Assets"
WIDTH, HEIGHT = 1280, 720
SUPERSAMPLING = 2
LARGEST_BYTES = 150_000

DEMOS = {
    "AnimatedCharacter": [str(ASSETS / "TwoBoneRig.glb"), "--frames", "80"],
    "BlocksScene": ["--frames", "1300"],
    "ClockworkWorkshop": ["--frames", "240"],
    "Conservatory": ["--at", "126"],
    "Human": ["--camera", "portrait", "--at", "34.2"],
    "LitScene": ["--frames", "300"],
    "MaterialShowcase": [],
    "Overclock": ["--at", "6"],
    "Raceway": ["--at", "26"],
    # The web starts without ray tracing, whose occlusion darkens the cabin.
    "RallyCockpit": ["--no-rt"],
    "SunkenTemple": ["--time", "46"],
    "Vault": ["--frames", "2140"],
    "Viewer": [str(ASSETS / "MultiMaterial.glb")],
}


def find_executable(build: Path, demo: str) -> Path:
    folder = build / "Apps" / demo
    candidates = [
        folder / f"{demo}.app" / "Contents" / "MacOS" / demo,
        folder / demo,
        folder / f"{demo}.exe",
    ]

    for candidate in candidates:
        if candidate.is_file():
            return candidate

    raise FileNotFoundError(f"{demo} is not built in {folder}")


def size_options(demo: str) -> list[str]:
    width, height = WIDTH * SUPERSAMPLING, HEIGHT * SUPERSAMPLING

    if demo == "Vault":
        return ["--width", str(width), "--height", str(height)]

    return ["--size", f"{width}x{height}"]


def write_jpeg(picture: Path, output: Path) -> None:
    for quality in range(2, 32):
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-i", picture]
            + ["-vf", f"scale={WIDTH}:{HEIGHT}:flags=lanczos"]
            + ["-pix_fmt", "yuvj420p", "-q:v", str(quality), output],
            check=True,
        )

        if output.stat().st_size <= LARGEST_BYTES:
            return


def render_still(build: Path, demo: str, output: Path) -> None:
    with tempfile.TemporaryDirectory() as folder:
        picture = Path(folder) / f"{demo}.png"
        command = [find_executable(build, demo), "--still", picture]
        subprocess.run(
            command + size_options(demo) + DEMOS[demo],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        write_jpeg(picture, output)

    print(f"{output.name}: {output.stat().st_size // 1000} KB", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build", type=Path, help="the build directory")
    parser.add_argument("demos", nargs="*", help="the demos to draw (all)")
    parser.add_argument("--output", type=Path, default=ASSETS / "web" / "stills")
    options = parser.parse_args()

    unknown = set(options.demos) - set(DEMOS)
    if unknown:
        parser.error(f"unknown demos: {', '.join(sorted(unknown))}")

    options.output.mkdir(parents=True, exist_ok=True)
    failed = []

    for demo in options.demos or DEMOS:
        try:
            render_still(
                options.build.resolve(), demo, options.output / f"{demo}.jpg"
            )
        except (FileNotFoundError, subprocess.CalledProcessError) as error:
            print(f"{demo}: {error}", file=sys.stderr)
            failed.append(demo)

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
