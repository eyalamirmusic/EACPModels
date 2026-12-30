"""Generate Assets/OverclockBaton.glb: the Wardens' baton in the Overclock demo (CC0).

A turned wooden baton with brass ends, 60 cm along Y with the middle of its grip
at the origin. OverclockWarden.py, a dependency of the export, models and bakes it.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import OverclockWarden as warden


def main() -> None:
    warden.make_baton(warden.make_bakery())


if __name__ == "__main__":
    main()
