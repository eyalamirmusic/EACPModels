"""Download the motion-capture takes Assets/src/OverclockMoves.json lists.

The raw takes stay in a cache outside the repository: CMU's data may be used
freely but not redistributed on its own. A take without a sha256 in the manifest
gets one on its first download; every other take has to match its own.
"""

import argparse
import hashlib
import json
import os
import sys
import urllib.request
from pathlib import Path

DEFAULT_MANIFEST = Path(__file__).resolve().parents[2] / "Assets/src/OverclockMoves.json"
DEFAULT_CACHE = Path.home() / ".cache/eacpmodels/cmu-mocap"
USER_AGENT = "mocap-fetch/1.0"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--cache", type=Path, default=DEFAULT_CACHE)
    return parser.parse_args()


def trial_url(manifest: dict, trial: str) -> str:
    subject = trial.split("_")[0]
    return f"{manifest['mirror']}/{manifest['commit']}/data/{subject:0>3}/{trial}.bvh"


def download(url: str) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})

    with urllib.request.urlopen(request, timeout=60) as response:
        return response.read()


def write_whole(path: Path, content: bytes) -> None:
    partial = path.with_name(path.name + ".partial")
    partial.write_bytes(content)
    os.replace(partial, path)


def fetch_trial(manifest: dict, trial: dict, cache: Path) -> str:
    path = cache / f"{trial['id']}.bvh"
    cached = path.exists()
    content = path.read_bytes() if cached else download(trial_url(manifest, trial["id"]))
    digest = hashlib.sha256(content).hexdigest()
    expected = trial.get("sha256")

    if expected and digest != expected:
        raise ValueError(f"{trial['id']}: sha256 is {digest}, the manifest has {expected}")

    if not cached:
        write_whole(path, content)

    trial["sha256"] = digest
    return "cached" if cached else f"downloaded {len(content) / 1e6:.1f} MB"


def main() -> int:
    args = parse_args()
    before = args.manifest.read_text(encoding="utf-8")
    manifest = json.loads(before)
    args.cache.mkdir(parents=True, exist_ok=True)
    failures = 0

    for trial in manifest["trials"]:
        try:
            print(f"{trial['id']}: {fetch_trial(manifest, trial, args.cache)}")
        except (OSError, ValueError) as error:
            print(f"error: {error}", file=sys.stderr)
            failures += 1

    after = json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"

    if after != before:
        write_whole(args.manifest, after.encode("utf-8"))

    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
