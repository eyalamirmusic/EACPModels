"""Download the 100STYLE takes Assets/src/HumanMoves.json lists.

Reads only those members of the 1.5 GB archive, through HTTP range requests. The
raw takes stay in a cache outside the repository. A take without a sha256 in the
manifest gets one on its first download; every other take has to match its own.

    python3 -I Tools/mocap/fetch_100style.py
    python3 -I Tools/mocap/fetch_100style.py --list Neutral

The 100STYLE Dataset - Ian Mason, CC BY 4.0.
"""

import argparse
import hashlib
import io
import json
import sys
import urllib.request
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from fetch_cmu import USER_AGENT, write_whole

DEFAULT_MANIFEST = Path(__file__).resolve().parents[2] / "Assets/src/HumanMoves.json"
DEFAULT_CACHE = Path.home() / ".cache/eacpmodels/100style"
READ_AHEAD = 1 << 20
LARGEST_MEMBER = 100_000_000


class RemoteFile(io.RawIOBase):
    """A file on a web server, read in ranges."""

    def __init__(self, url: str, size: int):
        self.url = url
        self.size = size
        self.position = 0

    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self.position

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        start = {io.SEEK_SET: 0, io.SEEK_CUR: self.position, io.SEEK_END: self.size}
        self.position = max(0, start[whence] + offset)
        return self.position

    def readinto(self, buffer) -> int:
        end = min(self.position + len(buffer), self.size)

        if end <= self.position:
            return 0

        wanted = f"bytes {self.position}-{end - 1}/{self.size}"
        headers = {
            "User-Agent": USER_AGENT,
            "Range": f"bytes={self.position}-{end - 1}",
        }
        request = urllib.request.Request(self.url, headers=headers)

        with urllib.request.urlopen(request, timeout=60) as response:
            if response.headers.get("Content-Range") != wanted:
                raise OSError(f"{self.url} did not answer with {wanted}")

            content = response.read(end - self.position)

        buffer[: len(content)] = content
        self.position += len(content)
        return len(content)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--cache", type=Path, default=DEFAULT_CACHE)
    parser.add_argument(
        "--list",
        metavar="TEXT",
        help="Only list the archive's members with this text in their names.",
    )
    return parser.parse_args()


def open_archive(manifest: dict) -> zipfile.ZipFile:
    remote = RemoteFile(manifest["archive"], manifest["archiveBytes"])
    return zipfile.ZipFile(io.BufferedReader(remote, READ_AHEAD))


def read_member(archive: zipfile.ZipFile, member: str) -> bytes:
    if archive.getinfo(member).file_size > LARGEST_MEMBER:
        raise ValueError(f"{member} is larger than expected")

    return archive.read(member)


def fetch_file(archive, file: dict, cache: Path) -> str:
    path = cache / Path(file["member"]).name
    cached = path.exists()
    content = path.read_bytes() if cached else read_member(archive(), file["member"])
    digest = hashlib.sha256(content).hexdigest()
    expected = file.get("sha256")

    if expected and digest != expected:
        raise ValueError(f"{path.name}: sha256 is {digest}, the manifest has {expected}")

    if not cached:
        write_whole(path, content)

    file["sha256"] = digest
    return "cached" if cached else f"downloaded, {len(content) / 1e6:.1f} MB unpacked"


def main() -> int:
    args = parse_args()
    before = args.manifest.read_text(encoding="utf-8")
    manifest = json.loads(before)
    opened = []

    def archive() -> zipfile.ZipFile:
        if not opened:
            opened.append(open_archive(manifest))

        return opened[0]

    if args.list:
        for info in archive().infolist():
            if args.list in info.filename:
                print(f"{info.filename}  {info.file_size / 1e6:.2f} MB")

        return 0

    args.cache.mkdir(parents=True, exist_ok=True)
    failures = 0

    for file in manifest["files"]:
        try:
            print(f"{file['member']}: {fetch_file(archive, file, args.cache)}")
        except (OSError, ValueError, KeyError, zipfile.BadZipFile) as error:
            print(f"error: {file['member']}: {error}", file=sys.stderr)
            failures += 1

    after = json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"

    if after != before:
        write_whole(args.manifest, after.encode("utf-8"))

    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
