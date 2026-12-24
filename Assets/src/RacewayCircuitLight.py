"""Generate Assets/RacewayCircuitLight.glb: the Raceway demo's circuit for the
web and phones (CC0).

The circuit RacewayCircuit.py and RacewayStadium.py build, with most textures
at half their size, a simpler and thinner crowd, sparser leaves, grass and
parked cars, and a coarser far landscape. The road, its layout, the kerbs' and
barriers' places and the stands are the same.

blender_export_assets (CMake/BlenderExport.cmake) runs it as it runs
RacewayCircuit.py, whose settings and helpers it changes before running.
"""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import RacewayCircuit as circuit
import RacewayStadium as stadium

# Textures no larger than this keep their size and the others halve it, but for
# the ones with a size of their own here: the boards are read, and a normal map
# is by far the largest of its set in the file.
SMALLEST_HALVED = 512
SIZES = {"Signs_Albedo": 2048, "Concrete_Normal": 256, "KerbPaint_Normal": 256,
         "Gravel_Normal": 256}

# Stations between the road's cross-sections: a divisor of the layout's step,
# so that every point of the layout stays one of the mesh's.
ROAD_STRIDE = 2
FAR_STEP = 32.0
CROWD_SHARE = 0.66
PARKED_SHARE = 0.5
TREE_DETAIL = 0.28
LOW_TREE_DETAIL = 0.07
GROVE_TREES, GROVE_CARDS = 6, 4
BUSH_SHARE = 0.4
BLADE_SHARE, FEWEST_BLADES = 0.13, 5
TYRE_TURNS = 8

# Places (to half a millimetre), texture coordinates and tints end on these
# grids, which compress.
PLACE_STEPS = 2048.0
UV_STEPS = 2048.0
TINT_STEPS = 65535.0 / 128.0


def halve_textures() -> None:
    bake_image = circuit.bake_image

    def bake_smaller(name: str, values, kind: str, size: int):
        wanted = SIZES.get(name, size // 2 if size > SMALLEST_HALVED else size)
        while values.shape[0] > wanted:
            levels = [values, circuit.halved(values, kind)]
            if kind == "cutout":
                circuit.keep_coverage(levels)
            values = levels[1]
        return bake_image(name, values, kind, wanted)

    circuit.bake_image = bake_smaller


def with_fewer_leaves(build, share: float):
    """build with every crown of a share of its cards, each the larger."""
    crown = circuit.crown

    def sparse_crown(soup, m, rng, blobs, cards, size, *args):
        crown(soup, m, rng, blobs, max(round(cards * share), 4), size / share ** 0.42, *args)

    def built(*args):
        circuit.crown = sparse_crown
        try:
            return build(*args)
        finally:
            circuit.crown = crown

    return built


def thin_plants() -> None:
    def thinned(tree):
        return lambda m, name, detail, low: tree(
            m, name, LOW_TREE_DETAIL if low else detail * TREE_DETAIL, low)

    for name in ("birch", "oak", "spruce", "pine", "autumn_oak"):
        setattr(circuit, name, thinned(getattr(circuit, name)))

    circuit.bush = with_fewer_leaves(circuit.bush, BUSH_SHARE)
    circuit.hedge = with_fewer_leaves(circuit.hedge, BUSH_SHARE)

    grove, tuft_patch = circuit.grove, circuit.tuft_patch
    circuit.grove = lambda m, name, firs, trees, cards: grove(
        m, name, firs, GROVE_TREES, GROVE_CARDS)
    circuit.tuft_patch = lambda m, name, blades, *args: tuft_patch(
        m, name, max(round(blades * BLADE_SHARE), FEWEST_BLADES), *args)


def simplify_ground() -> None:
    circuit.FAR_STEP = FAR_STEP
    circuit.KERB_SECTION = circuit.KERB_SECTION[[0, 2, 3, 5, 6]]
    circuit.KERB_RIDGES = 2

    if circuit.LAYOUT_STEP % ROAD_STRIDE:
        raise RuntimeError("the road's sections would miss the layout's points")

    def sparse_chunks():
        count = circuit.math.ceil(circuit.track.count / circuit.CHUNK)
        edges = np.linspace(0, circuit.track.count // ROAD_STRIDE, count + 1)
        edges = edges.round().astype(int) * ROAD_STRIDE
        for k in range(count):
            yield k, np.arange(edges[k], edges[k + 1] + 1, ROAD_STRIDE)

    circuit.lap_chunks = sparse_chunks


def simplify_vertices() -> None:
    """No texture coordinates where the material has no texture, and the rest,
    the places and the tints with fewer digits."""
    add = circuit.Soup.add
    textured = {}

    def reads_texture(material) -> bool:
        if material.name not in textured:
            textured[material.name] = any(
                node.type == "TEX_IMAGE" for node in material.node_tree.nodes)
        return textured[material.name]

    def add_simply(soup, material, points, quads, normals, uv, colour=(1.0, 1.0, 1.0),
                   alpha=1.0, uv2=None) -> None:
        def snapped(values, steps: float):
            return np.round(np.asarray(values, float) * steps) / steps

        uv = snapped(uv, UV_STEPS) if reads_texture(material) else np.zeros_like(uv, float)
        add(soup, material, snapped(points, PLACE_STEPS), quads, normals, uv,
            snapped(colour, TINT_STEPS), alpha,
            None if uv2 is None else snapped(uv2, UV_STEPS))

    circuit.Soup.add = add_simply


def light_tyre(soup, m, centre, radius: float, colour) -> None:
    section = np.array([(0.66, -0.12), (1.0, -0.10), (1.0, 0.10), (0.66, 0.12)])
    turn = np.linspace(0.0, circuit.TAU, TYRE_TURNS + 1)
    round_it = np.stack([np.cos(turn), np.sin(turn), np.zeros(len(turn))], -1)
    points = (np.asarray(centre) + round_it[:, None] * section[None, :, :1] * radius
              + np.array((0.0, 0.0, 1.0)) * section[None, :, 1:])
    lift = np.array([-1.0, -0.6, 0.6, 1.0])[None, :, None]
    normals = round_it[:, None] * np.array([0.0, 0.8, 0.8, 0.0])[None, :, None]
    normals = normals + np.array((0.0, 0.0, 1.0)) * lift
    normals /= np.linalg.norm(normals, axis=-1, keepdims=True)
    uv = np.stack(np.broadcast_arrays(turn[:, None], section[None, :, 1]), -1)
    soup.grid(m.tyre, points, normals, uv, np.broadcast_to(colour, points.shape),
              np.ones(points.shape[:2]))


def fill_half_the_car_park() -> None:
    build_car_park = circuit.build_car_park

    def build_half_full(m) -> None:
        place, rng = circuit.place, circuit.array_rng("light car park")

        def place_some(name, *args):
            if name != "Prop_ParkedCar" or rng.random() < PARKED_SHARE:
                place(name, *args)

        circuit.place = place_some
        try:
            build_car_park(m)
        finally:
            circuit.place = place

    circuit.build_car_park = build_half_full


def light_person(c, p, name: str, sitting: bool, arms: str, top, trousers, skin, hair,
                 cap=None, holds=None, **_):
    """stadium.person as a figure of some sixty triangles."""
    soup, cloth = c.Soup(), p.clothes
    hip = 0.50 if sitting else 0.93
    lean = -0.05 if sitting else 0.0
    stadium.loft(soup, cloth, [(0.0, 0, hip - 0.09), (lean, 0, hip + 0.38), (lean, 0, hip + 0.57)],
                 [(0.135, 0.185), (0.140, 0.215), (0.05, 0.07)], 4,
                 np.array([trousers, top, top])[:, None])
    head = hip + 0.705
    cover = np.asarray(hair if cap is None else cap)
    stadium.loft(soup, cloth, [(lean + 0.02, 0, head - 0.16), (lean + 0.03, 0, head + 0.02),
                               (lean + 0.01, 0, head + 0.13)],
                 [(0.075, 0.070), (0.120, 0.110), (0.050, 0.050)], 5,
                 np.array([skin, skin, cover])[:, None])

    def tube(points, radii, colour):
        c.add_tube(soup, cloth, points, radii, 3, colour)

    if sitting:
        tube([(0.42, 0.0, hip + 0.02), (0.36, 0.0, 0.04)], (0.15, 0.13), trousers)
    raised = {"up": (-1, 1), "one": (1,), "cheer": (-1, 1)}.get(arms, ())
    for side in (-1, 1):
        if sitting:
            tube([(0.0, side * 0.09, hip - 0.03), (0.42, side * 0.12, hip + 0.02)],
                 (0.10, 0.08), trousers)
        else:
            tube([(0.0, side * 0.09, hip - 0.03), (0.0, side * 0.11, 0.04)],
                 (0.09, 0.06), trousers)
        shoulder = np.array((lean, side * 0.20, hip + 0.45))
        hand = shoulder + ((0.10, side * 0.14, 0.44) if side in raised
                           else (0.30, side * -0.13, -0.28) if arms in ("lap", "clap", "one")
                           else (0.32, side * -0.12, 0.16) if arms == "front"
                           else (0.08, side * 0.08, -0.48))
        tube([shoulder, hand], (0.065, 0.040), top)
        if holds and holds != "phone" and side < 0:
            tip = hand + (0.10, 0.0, 0.62)
            tube([hand, tip], (0.012, 0.012), stadium.CREAM)
            low, away = np.array((0.0, 0.0, -0.40)), np.array((0.05, -0.62, -0.05))
            stadium.picture(soup, p.cloth, p.signs, holds, [tip + away + low, tip + low, tip,
                                                            tip + away])
    return c.make_mesh(name, soup)


def lighten_crowd() -> None:
    spectators, seat_people = stadium.spectators, stadium.seat_people
    person = stadium.person

    def light_spectators(c, p):
        stadium.person = light_person
        try:
            return spectators(c, p)
        finally:
            stadium.person = person

    stadium.spectators = light_spectators
    stadium.seat_people = lambda c, people, places, yaw, share, key: seat_people(
        c, people, places, yaw, share * CROWD_SHARE, key)


class SeatFronts:
    """Takes a seat's pan, its lip and its back's faces, not its underside and
    ends."""

    KEPT = 4

    def __init__(self, soup):
        self.soup, self.taken = soup, 0

    def add(self, *args) -> None:
        self.taken += 1
        if self.taken <= self.KEPT:
            self.soup.add(*args)


def lighten_seats() -> None:
    add_seats = stadium.add_seats
    stadium.add_seats = lambda soup, *args: add_seats(SeatFronts(soup), *args)


halve_textures()
thin_plants()
simplify_ground()
simplify_vertices()
circuit.add_tyre = light_tyre
fill_half_the_car_park()
lighten_crowd()
lighten_seats()
circuit.main()
