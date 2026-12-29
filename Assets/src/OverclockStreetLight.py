"""Generate Assets/OverclockStreetLight.glb: the Overclock demo's street for the
web and phones (CC0).

The street OverclockStreet.py builds, with textures at half their size, coarser
water, plain walls and windows on the houses past its ends, and no crates out
there. The road, the houses along it, the lamps, the walls that break and all
that the demo finds by name are the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
OverclockStreet.py, which it reads and changes before running.
"""

import sys
import types
from functools import cache
from pathlib import Path

STREET = Path(__file__).resolve().parent / "OverclockStreet.py"

# What OverclockStreet.py keeps inside its functions: each text and its lighter
# replacement.
REPLACED = (
    ("level, cell = water_level(p), 0.08\n", "level, cell = water_level(p), 0.14\n"),
    ('window = window_mesh(m, "sash", 3, False), window_mesh(m, "sash", 1, True)',
     "window = far_window(m, 3, False), far_window(m, 1, True)"),
    ("side = np.linspace(-CROSS_END, -5.2, 63)", "side = np.linspace(-CROSS_END, -5.2, 32)"),
)

# Textures no larger than this keep their size, as do the signs, which are read.
SMALLEST_HALVED = 256
KEPT = ("Signs_Albedo",)

# Texture coordinates and tints end on these grids, which compress.
UV_STEPS = 2048.0
TINT_STEPS = 65535.0 / 128.0

# The houses across the street's ends, by the start of their name.
FAR_HOUSES = ("North", "South")


def street_module() -> types.ModuleType:
    """OverclockStreet.py with nothing built yet."""
    source = STREET.read_text(encoding="utf-8")

    for text, lighter in REPLACED:
        if source.count(text) != 1:
            raise RuntimeError(f"OverclockStreet.py no longer has one {text!r}")
        source = source.replace(text, lighter)

    module = types.ModuleType("OverclockStreet")
    module.__file__ = str(STREET)
    sys.modules[module.__name__] = module
    exec(compile(source, str(STREET), "exec"), module.__dict__)
    return module


def halve_textures(street: types.ModuleType) -> None:
    bake_image = street.c.bake_image

    def bake_smaller(name: str, values, kind: str, size: int):
        halves = size > SMALLEST_HALVED and name not in KEPT
        return bake_image(name, values, kind, size // 2 if halves else size)

    street.c.bake_image = bake_smaller


def simplify_vertices(street: types.ModuleType) -> None:
    """No texture coordinates where the material has no texture, and the rest
    and the tints with fewer digits."""
    np, add = street.np, street.c.Soup.add

    @cache
    def reads_texture(material) -> bool:
        return any(node.type == "TEX_IMAGE" for node in material.node_tree.nodes)

    def snapped(values, steps: float):
        return np.round(np.asarray(values, float) * steps) / steps

    def add_simply(soup, material, points, quads, normals, uv, colour=(1.0, 1.0, 1.0),
                   alpha=1.0, uv2=None) -> None:
        uv = snapped(uv, UV_STEPS) if reads_texture(material) else np.zeros_like(uv, float)
        add(soup, material, points, quads, normals, uv, snapped(colour, TINT_STEPS), alpha,
            None if uv2 is None else snapped(uv2, UV_STEPS))

    street.c.Soup.add = add_simply


def flatten_far_windows(street: types.ModuleType) -> None:
    @cache
    def far_window(m, room: int, lit: bool):
        """A pane showing its room, with no frame."""
        wide, tall = street.WINDOW_SIZES["sash"]
        soup = street.Pieces()
        material, dim = (m.lit, 0.35) if lit else (m.glass, 0.09)
        soup.shown(material, m.rooms, street.ROOMS[room], -wide / 2, wide / 2,
                   street.WINDOW_DEPTH - 0.012, 0, tall, (dim,) * 3)
        return street.c.make_mesh(f"Window_far_{'Lit' if lit else 'Dark'}", soup)

    street.far_window = far_window


def undress_far_houses(street: types.ModuleType) -> None:
    build_house, dress_wall = street.build_house, street.dress_wall

    def build_plainly(m, house, frame, name: str, fronted: str = "") -> None:
        if name.startswith(FAR_HOUSES):
            street.dress_wall = lambda *_: None
        try:
            build_house(m, house, frame, name, fronted)
        finally:
            street.dress_wall = dress_wall

    street.build_house = build_plainly


def leave_out_far_crates(street: types.ModuleType) -> None:
    street.CRATES = [crate for crate in street.CRATES if abs(crate[1]) < street.STREET_END]


street = street_module()
halve_textures(street)
simplify_vertices(street)
flatten_far_windows(street)
undress_far_houses(street)
leave_out_far_crates(street)
street.main()
