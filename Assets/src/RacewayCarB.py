"""Design B of RacewayCars.py: a mid-engined, cab-forward GT3 wedge (CC0).

A module of RacewayCars.py, which loads it and hands it its own names through
register(cars). The car is original and fictional, like the teams and sponsors
painted on it. Its shape: a low nose between two raised front wings, a screen
that starts over the front wheels, a cabin tapering into a louvred spine, a
waisted door feeding a tall intake in the rear haunch, a full-width dark tail
panel with hooked lamps, and twin central exhausts over a deep diffuser.
"""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np


def adopt_toolkit(cars) -> None:
    """RacewayCars.py's names as if they were defined here."""
    globals().update({name: value for name, value in vars(cars).items()
                      if not name.startswith("__") and name not in globals()})


# --- Shape --------------------------------------------------------------------------

NOSE = -2.24
TAIL = 2.20


def nose_line(x):
    """How far forward the nose reaches at a distance from the centre line."""
    return NOSE + 0.31 * np.power(np.abs(x) / 0.97, 2.5)


def field_b(d: Design, p):
    c = d.curves
    x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]

    # Flanks: a waisted door between the front wing and the rear haunch.
    side = c["plan"](y)
    side = side - 0.120 * np.maximum((z - 0.56) / 0.40, 0.0) ** 2
    side = side - 0.040 * np.maximum((0.40 - z) / 0.36, 0.0) ** 2
    side = side + c["front_flare"](y) * (1.0 - smoothstep(0.52, 0.86, z))
    side = side + c["rear_flare"](y) * (1.0 - smoothstep(0.66, 0.98, z))
    waist = smoothstep(-0.95, -0.25, y) * (1.0 - smoothstep(0.62, 0.92, y))
    side = side - 0.062 * waist * bump(0.50 + 0.10 * y, 0.17, z)
    # The sill's edge under the waist, rising to the intake.
    sill = smoothstep(-0.95, -0.60, y) * (1.0 - smoothstep(0.70, 0.95, y))
    side = side + 0.030 * sill * (1.0 - smoothstep(-0.03, 0.03, z - 0.255 - 0.06 * y))
    flank = x - side

    # Deck: a low centre, with the wheels under wings that stand above it.
    deck = c["deck"](y) - 0.025 * (x / 0.9) ** 2
    wing = smoothstep(0.32, 0.70, x) - 0.10 * smoothstep(0.80, 1.0, x)
    deck = deck + c["front_wing"](y) * wing
    haunch = smoothstep(0.36, 0.78, x) - 0.15 * smoothstep(0.80, 1.0, x)
    deck = deck + c["rear_wing"](y) * haunch
    keel = smoothstep(-2.02, -1.80, y) * (1.0 - smoothstep(-1.30, -1.0, y))
    deck = deck + 0.014 * keel * (1.0 - smoothstep(0.03, 0.10, x))
    top = z - deck

    nose = nose_line(x) + 0.55 * np.maximum(z - 0.40, 0.0) ** 1.3
    nose = nose + 0.10 * np.maximum(0.30 - z, 0.0)
    tail = TAIL - 0.11 * np.power(x / 0.97, 3.0) - 0.26 * np.maximum(0.58 - z, 0.0)
    ends = smax(nose - y, y - tail, 0.05)
    floor = 0.075 + 0.20 * smoothstep(1.65, 2.2, y) - z

    body = smax(flank, top, 0.075)
    body = smax(body, ends, 0.060)
    body = smax(body, floor, 0.035)

    # Cabin: a visor in front, narrowing to a spine over the engine.
    bow = 0.30 * x * x * (1.0 - smoothstep(-0.55, 0.30, y))
    roof = z - c["roof"](y - bow) + 0.055 * (x / 0.6) ** 2
    lean = np.maximum(z - 0.80, -0.05)
    wall = x - (c["cabin"](y) - 0.46 * lean - 0.45 * np.maximum(lean, 0.0) ** 2)
    cabin = smax(roof, wall, 0.085)
    cabin = smax(cabin, smax(0.55 - z, y - 2.02, 0.05), 0.05)
    return smin(body, cabin, 0.040 + 0.08 * smoothstep(0.6, 1.4, y))


def make_design_b() -> Design:
    return Design(
        name="B", surface=field_b, length=4.66, width=2.02, curves={
            "plan": Curve([(-2.6, 0.92), (-2.0, 0.950), (-1.4, 0.955), (-0.9, 0.940),
                           (-0.4, 0.915), (0.2, 0.895), (0.55, 0.895), (0.85, 0.930),
                           (1.15, 0.958), (1.6, 0.960), (2.1, 0.940), (2.6, 0.90)], 0.07),
            "front_flare": Curve([(-2.3, 0.0), (-1.98, 0.018), (-1.74, 0.046),
                                  (-1.36, 0.054), (-0.97, 0.046), (-0.90, 0.026),
                                  (-0.84, 0.0), (0.0, 0.0)], 0.022),
            "rear_flare": Curve([(0.3, 0.0), (0.62, 0.0), (0.84, 0.030), (1.00, 0.050),
                                 (1.36, 0.054), (1.75, 0.050), (2.2, 0.030), (2.6, 0.02)],
                                0.035),
            "deck": Curve([(-2.6, 0.400), (-2.24, 0.455), (-2.0, 0.520), (-1.7, 0.590),
                           (-1.36, 0.655), (-1.0, 0.725), (-0.6, 0.780), (0.0, 0.810),
                           (0.6, 0.832), (1.0, 0.845), (1.4, 0.852), (1.85, 0.862),
                           (2.05, 0.885), (2.3, 0.925)], 0.05),
            "front_wing": Curve([(-2.4, 0.0), (-2.15, 0.030), (-1.90, 0.112), (-1.65, 0.165),
                                 (-1.36, 0.178), (-1.05, 0.120), (-0.75, 0.055),
                                 (-0.3, 0.012), (0.1, 0.0)], 0.07),
            "rear_wing": Curve([(0.1, 0.0), (0.6, 0.012), (1.0, 0.045), (1.36, 0.062),
                                (1.75, 0.050), (2.1, 0.020), (2.4, 0.0)], 0.08),
            "roof": Curve([(-1.9, 0.20), (-1.30, 0.530), (-1.05, 0.690), (-0.80, 0.835),
                           (-0.50, 0.975), (-0.22, 1.068), (0.03, 1.115), (0.28, 1.122),
                           (0.60, 1.092), (1.0, 1.020), (1.4, 0.940), (1.8, 0.860),
                           (2.3, 0.74)], 0.055),
            "cabin": Curve([(-1.6, 0.60), (-1.0, 0.690), (-0.5, 0.735), (0.0, 0.745),
                            (0.35, 0.725), (0.7, 0.645), (1.1, 0.525), (1.5, 0.425),
                            (2.0, 0.35), (2.6, 0.30)], 0.08),
        })


def cavity_b(design: Design) -> Geo:
    """The cabin's inside: the body shrunk by its panels' thickness."""
    def inner(d, p):
        shell = design.inside(p) + 0.030
        back = 0.50 + 0.10 * smoothstep(0.74, 0.86, p[:, 2])
        room = smax(-0.86 - p[:, 1], p[:, 1] - back, 0.04)
        room = smax(room, 0.13 - p[:, 2], 0.03)
        return smax(shell, room, 0.03)

    room = Design(name="cavity", surface=inner)
    rays, front, rear = 72, -0.50, 0.36
    theta = np.arange(rays) * TAU / rays
    radial = np.stack([np.sin(theta), 0 * theta, np.cos(theta)], axis=1)
    angles = np.linspace(0.0, math.pi / 2.0, 12)[1:-1]
    stations = [(front, -a) for a in angles[::-1]]
    stations += [(y, 0.0) for y in np.linspace(front, rear, 14)]
    stations += [(rear, a) for a in angles]
    origins, directions = [], []
    for y, a in stations:
        origins.append(np.broadcast_to((0.0, y, np.interp(y, [front, 0.0], [0.70, 0.78])),
                                       radial.shape))
        directions.append(radial * math.cos(a) + np.array([0.0, math.sin(a), 0.0]))
    origins = np.vstack(origins + [[(0.0, front, 0.70), (0.0, rear, 0.78)]])
    directions = np.vstack(directions + [[(0, -1, 0), (0, 1, 0)]])
    distance = cast(room, origins, directions, 1.3, outward=True)
    points = origins + directions * distance[:, None]
    rows = len(stations)
    faces = grid_faces(rows, rays, close_columns=True)
    for c in range(rays):
        d = (c + 1) % rays
        faces.append((d, c, rows * rays))
        faces.append(((rows - 1) * rays + c, (rows - 1) * rays + d, rows * rays + 1))
    return Geo(points, faces)


def build_design_b(d: Design) -> tuple:
    """The body assembly and what the app is told about its shape."""
    car = Assembly()
    solid = body_solid(d, 17000, heights=((-1.7, -1.1, -0.3, 1.7), (0.22, 0.25, 0.50, 0.55)))
    side, top = side_view(d), top_view(d)
    front, rear = front_view(d), rear_view(d)

    solid.cut(cavity_b(d), "InteriorDark", "cabin")
    # The front wells stop short of the wings' inner slopes.
    for axle, reach in ((d.front_axle, 0.635), (d.rear_axle, 0.56)):
        well = lathe([(d.arch_radius, reach), (d.arch_radius, 1.3)], 64)
        solid.cut(well.moved((0.0, axle, d.wheel_radius + 0.012)), "ArchLiner", "arch", True)
    glaze_b(car, solid, d, side, top)
    open_nose_b(car, solid, d, front, top, side)
    open_flanks_b(car, solid, side)
    open_engine_cover_b(car, solid, top)
    open_tail_b(car, solid, rear)
    cut_panels_b(car, solid, d, side, top)
    add_solid(car, solid, d, body_uvs)

    add_arch_lips(car, d, side)
    add_floor_b(car, d, front, side)
    add_wing_b(car, (2.00, 1.150), 1.84, (1.86, 0.850))
    add_mirror(car, (0.930, -0.560, 0.935), (0.735, -0.545, 0.795))
    furnish_b(car, d, top)

    info = {
        "exhausts": [(s * PIPE_X, 2.225, PIPE_Z) for s in (1, -1)],
        "headlamps": [side_flip(p, s) for s in (1, -1) for p in lamp_points_b(d)],
        "skidPoints": [(s * 0.55, y, 0.055) for s in (1, -1) for y in (-2.15, 0.0, 1.6)],
    }
    return car, info


# --- Glass --------------------------------------------------------------------------


def glaze_b(car, solid, d, side, top):
    screen = np.array([(-0.635, -0.695), (-0.50, -0.845), (-0.28, -0.930), (0.0, -0.957),
                       (0.28, -0.930), (0.50, -0.845), (0.635, -0.695), (0.520, -0.175),
                       (0.38, -0.140), (0.0, -0.120), (-0.38, -0.140), (-0.520, -0.175)])
    add_window(car, solid, top, rounded(screen, 0.05), False, 0.028)
    door = rounded([(-0.600, 0.836), (0.36, 0.850), (0.385, 0.900), (0.31, 0.985),
                    (0.10, 1.010), (-0.12, 1.000), (-0.36, 0.940)], 0.030)
    add_window(car, solid, side, door, True)

    strip = [(-0.530, -0.275), (-0.30, -0.250), (0.0, -0.240), (0.30, -0.250),
             (0.530, -0.275), (0.516, -0.181), (0.375, -0.146), (0.0, -0.126),
             (-0.375, -0.146), (-0.516, -0.181)]

    def banner_uvs(points, normals, flat):
        bow = points[:, 1] + 0.190 + 0.10 * points[:, 0] ** 2
        return atlas_uv("banner", 0.4 + points[:, 0] * 0.76, 0.05 + bow * 1.05)

    car.add(surface_patch(top, inset(rounded(strip, 0.02, 2), 0.002), -0.0008, 0.05), "Paint",
            uv=banner_uvs)

    arm_section = [(-0.006, 0.010), (0.006, 0.010), (0.005, 0.018), (-0.005, 0.018)]
    car.add(surface_sweep(top, [(0.0, -0.965), (0.006, -0.76), (0.012, -0.58)], arm_section,
                          0.05), "BlackPlastic", 40)
    blade = [(-0.0022, 0.0005), (0.0022, 0.0005), (0.0050, 0.012), (-0.0050, 0.012)]
    car.add(surface_sweep(top, [(0.010, -0.87), (0.014, -0.36)], blade, 0.05), "Rubber", 40)
    pivot = top(np.array([(0.0, -0.985)]))[0]
    car.add(along_axis(lathe([(0.016, -0.01), (0.016, 0.016), (0.011, 0.021)], 16), pivot,
                       d.normal(pivot[None])[0]), "BlackPlastic", 40)


# --- Nose ---------------------------------------------------------------------------

LAMP_AT = (0.70, -1.95, 0.60)
LAMP_LOOKING = (-0.30, 0.78, -0.55)
LAMP_RADIUS = 0.0185
LAMP_ROW = [(-0.140, -0.008), (-0.088, -0.004), (-0.036, 0.001)]


def lamp_points_b(d: Design):
    view = oblique_view(d, LAMP_AT, LAMP_LOOKING)
    return [tuple(view(np.array([c]))[0]) for c in LAMP_ROW]


def add_slim_lamp(car, solid, d):
    """A slot in the wing's leading slope: three small projectors in a row
    close under the lens, then a blade of light running up to the wheel."""
    view = oblique_view(d, LAMP_AT, LAMP_LOOKING)
    outline = rounded([(-0.185, -0.044), (0.000, -0.036), (0.130, 0.024), (0.205, 0.118),
                       (0.125, 0.092), (0.000, 0.040), (-0.170, 0.026)], 0.012)
    solid.cut(surface_solid(view, outline, 0.03, 0.050, 0.03), "BlackPlastic", "lamp", True)
    car.add(surface_patch(view, inset(outline, 0.0004), -0.001, 0.03), "LampLens", mirror=True)
    seal = [(-0.0026, 0.0004), (0.0, 0.0016), (0.0026, 0.0004), (0.0026, -0.010),
            (-0.0026, -0.010)]
    car.add(surface_sweep(view, outline, seal, 0.03, closed=True), "BlackPlastic", 60,
            mirror=True)

    r = LAMP_RADIUS
    bowl = lathe([(r * 0.30, -0.016), (r * 0.70, -0.010), (r * 0.92, 0.000), (r, 0.010),
                  (r * 1.22, 0.008), (r * 1.22, -0.030), (r * 0.30, -0.030)], 24, closed=True)
    emitter = lathe([(r * 0.62, -0.012), (r * 0.56, -0.006), (0.002, -0.003)], 16)
    glass = lathe([(r * 0.70, -0.004), (r * 0.60, 0.006), (r * 0.34, 0.012), (0.002, 0.0135)], 18)
    for spot in LAMP_ROW:
        surface = view(np.array([spot]))
        normal = d.normal(surface)[0]
        aim = unit(unit((0.10, -1.0, 0.02)) + 1.5 * normal)
        at = surface[0] - normal * 0.022
        for piece, material, angle in ((bowl, "Chrome", 40), (emitter, "HeadLamp", 50),
                                       (glass, "LampLens", 60)):
            car.add(along_axis(piece, at, aim), material, angle, mirror=True)

    # A carbon sill under the row, and the blade on its bright shelf.
    tray = [(-0.0035, -0.004), (0.0035, -0.004), (0.0045, -0.048), (-0.0045, -0.048)]
    car.add(surface_sweep(view, [(-0.172, -0.034), (-0.004, -0.026)], tray, 0.03), "CarbonFibre",
            40, tile=CARBON_TILE, mirror=True)
    blade = [(0.010, 0.000), (0.112, 0.046), (0.176, 0.100)]
    light = [(-0.0045, -0.0055), (0.0045, -0.0055), (0.0045, -0.013), (-0.0045, -0.013)]
    car.add(surface_sweep(view, blade, light, 0.02), "HeadLamp", 30, mirror=True)
    shelf = [(-0.0095, -0.008), (0.0095, -0.008), (0.0095, -0.040), (-0.0095, -0.040)]
    car.add(surface_sweep(view, blade, shelf, 0.02), "Aluminium", 30, mirror=True)


def open_nose_b(car, solid, d, front, top, side):
    frame = [(-0.004, 0.004), (0.006, 0.004), (0.008, -0.004), (0.004, -0.030),
             (-0.004, -0.030)]
    inner = rounded([(0.050, 0.150), (0.470, 0.150), (0.535, 0.215), (0.500, 0.325),
                     (0.085, 0.345)], 0.028)
    outer = rounded([(0.625, 0.155), (0.830, 0.180), (0.880, 0.300), (0.850, 0.425),
                     (0.665, 0.345), (0.590, 0.235)], 0.030)
    for label, outline, depth in (("mouth", inner, 0.12), ("duct", outer, 0.09)):
        solid.cut(surface_solid(front, outline, 0.05, depth, 0.05, (0, 1, 0)), "DarkCavity",
                  label, True)
        car.add(surface_patch(front, inset(outline, -0.004), 0.0, 0.06).moved((0, 0.055, 0)),
                "Grille", tile=0.045, mirror=True)
        car.add(surface_sweep(front, outline, frame, 0.035, True), "CarbonFibre", 40,
                tile=CARBON_TILE, mirror=True)
    for outline, z in ((inner, 0.245), (outer, 0.270)):
        reach = crossings(outline, z, 0)
        ends = np.linspace(reach[0] - 0.008, reach[1] + 0.008, 7)
        path = front(np.array([(x, z) for x in ends])) + np.array([0, 0.022, 0])
        section = ((0, -0.014, 0), (0, 0.0, 0.004), (0, 0.030, 0.007), (0, 0.030, 0.003),
                   (0, 0.0, -0.004))
        car.add(loft([[q + np.array(o) for o in section] for q in path]), "CarbonFibre", 40,
                tile=CARBON_TILE, mirror=True)

    add_slim_lamp(car, solid, d)

    # The radiator breathes out over the bonnet, through a pair of outlets.
    outlet = rounded([(0.050, -1.80), (0.300, -1.74), (0.400, -1.50), (0.385, -1.36),
                      (0.055, -1.46)], 0.030)
    add_vent(car, solid, top, outlet, 3, True, depth=0.075, tilt=0.034)
    gills = rounded([(0.700, -1.52), (0.860, -1.50), (0.860, -1.20), (0.715, -1.18)], 0.020)
    add_vent(car, solid, top, gills, 6, True, depth=0.036, tilt=0.020)
    behind_wheel = rounded([(-0.880, 0.300), (-0.790, 0.300), (-0.760, 0.520),
                            (-0.800, 0.680), (-0.870, 0.640)], 0.020)
    add_vent(car, solid, side, behind_wheel, 2, True, depth=0.05, tilt=0.024, along=1)
    add_tow_eye(car, (0.565, -2.185, 0.40), (0, -1, 0))


# --- Flanks and engine cover ----------------------------------------------------------


def open_flanks_b(car, solid, side):
    """The intake behind the door, split by a blade, and a smaller one
    where the side window would end."""
    intake = rounded([(0.600, 0.300), (0.830, 0.300), (0.905, 0.480), (0.985, 0.745),
                      (0.830, 0.772), (0.690, 0.620)], 0.032)
    inward = (-1.0, 0.0, 0.0)
    solid.cut(surface_solid(side, intake, 0.05, 0.17, 0.05, inward), "DarkCavity", "intake",
              True)
    car.add(surface_patch(side, inset(intake, -0.003), 0.0, 0.06).moved((-0.115, 0, 0)),
            "Grille", tile=0.045, mirror=True)
    lip = [(-0.004, 0.005), (0.006, 0.006), (0.010, -0.004), (0.004, -0.045), (-0.004, -0.045)]
    car.add(surface_sweep(side, intake, lip, 0.035, True), "CarbonFibre", 45,
            tile=CARBON_TILE, mirror=True)
    for z in (0.440, 0.590):
        reach = crossings(intake, z, 0)
        path = [(reach[0] - 0.004, z - 0.012), (reach[1] + 0.004, z + 0.012)]
        vane = [(-0.004, -0.006), (0.004, -0.006), (0.005, -0.070), (-0.005, -0.070)]
        car.add(surface_sweep(side, path, vane, 0.05), "CarbonFibre", 40, tile=CARBON_TILE,
                mirror=True)

    gill = rounded([(0.455, 0.868), (0.800, 0.880), (0.600, 0.945), (0.425, 0.965)], 0.018)
    add_vent(car, solid, side, gill, 4, True, depth=0.045, tilt=0.022, along=1)


def open_engine_cover_b(car, solid, top):
    louvres = rounded([(-0.330, 0.800), (0.330, 0.800), (0.240, 1.760), (-0.240, 1.760)], 0.045)
    solid.cut(surface_solid(top, louvres, 0.03, 0.070, 0.06), "DarkCavity", "louvres")
    car.add(surface_patch(top, inset(louvres, -0.003), -0.060, 0.08), "Grille", tile=0.045)
    seal = [(-0.006, 0.0), (-0.003, 0.004), (0.004, 0.004), (0.006, 0.0), (0.004, -0.030),
            (-0.004, -0.030)]
    car.add(surface_sweep(top, louvres, seal, 0.04, True), "CarbonFibre", 45, tile=CARBON_TILE)
    for y in np.linspace(0.865, 1.690, 10):
        reach = crossings(louvres, y, 0)
        slat = [(-0.052, -0.026), (0.030, 0.004), (0.036, 0.001), (0.030, -0.003),
                (-0.050, -0.031)]
        car.add(surface_sweep(top, [(reach[0] + 0.004, y), (reach[1] - 0.004, y)], slat, 0.06),
                "CarbonFibre", 35, tile=CARBON_TILE)
    spine = [(-0.008, 0.006), (0.008, 0.006), (0.006, -0.040), (-0.006, -0.040)]
    car.add(surface_sweep(top, [(0.0, 0.806), (0.0, 1.754)], spine, 0.06), "Paint", 40,
            uv=swatch_uvs("accent"))


# --- Tail ---------------------------------------------------------------------------

PIPE_X, PIPE_Z = 0.083, 0.470


def open_tail_b(car, solid, rear):
    panel = rounded([(-0.800, 0.600), (-0.140, 0.600), (-0.100, 0.625), (0.100, 0.625),
                     (0.140, 0.600), (0.800, 0.600), (0.870, 0.690), (0.850, 0.785),
                     (0.560, 0.800), (-0.560, 0.800), (-0.850, 0.785), (-0.870, 0.690)], 0.024)
    solid.cut(surface_solid(rear, panel, 0.05, 0.060, 0.045), "BlackPlastic", "tail panel")
    car.add(surface_patch(rear, inset(panel, -0.003), -0.045, 0.06), "Grille", tile=0.045)
    frame = [(-0.004, 0.003), (0.004, 0.003), (0.006, -0.004), (0.004, -0.035), (-0.004, -0.035)]
    car.add(surface_sweep(rear, panel, frame, 0.04, True), "CarbonFibre", 45, tile=CARBON_TILE)
    add_hooked_lamp(car, rear)

    outlet = rounded([(0.660, 0.330), (0.860, 0.350), (0.865, 0.540), (0.740, 0.540)], 0.025)
    add_vent(car, solid, rear, outlet, 4, True, depth=0.050, tilt=0.016)

    tunnel = [(1.50, -0.05), (2.7, -0.05), (2.7, 0.470), (2.10, 0.340), (1.50, 0.085)]
    solid.cut(loft([[(x, y, z) for y, z in tunnel] for x in (-0.66, 0.66)]), "ArchLiner",
              "diffuser")

    # One surround for both pipes.
    hold = rounded([(-0.165, 0.405), (0.165, 0.405), (0.185, 0.470), (0.150, 0.540),
                    (-0.150, 0.540), (-0.185, 0.470)], 0.035)
    solid.cut(surface_solid(rear, hold, 0.05, 0.075, 0.05, (0, -1, 0)), "DarkCavity",
              "exhaust surround")
    ring = [(-0.005, 0.004), (0.005, 0.006), (0.008, -0.002), (0.005, -0.050), (-0.005, -0.050)]
    car.add(surface_sweep(rear, hold, ring, 0.03, True), "CarbonFibre", 45, tile=CARBON_TILE)
    for s in (1.0, -1.0):
        at = np.array([s * PIPE_X, 2.115, PIPE_Z])
        pipe = lathe([(0.055, -0.10), (0.055, 0.095), (0.058, 0.103), (0.058, 0.110),
                      (0.052, 0.110), (0.049, 0.090), (0.048, -0.09)], 32)
        car.add(along_axis(pipe, at, (0, 1, 0.05)), "HotMetal", 40)
        car.add(along_axis(lathe([(0.0485, -0.055), (0.002, -0.055)], 20), at, (0, 1, 0.05)),
                "DarkCavity", 40)
    add_tow_eye(car, (-0.56, 2.165, 0.500), (0, 1, 0))


def add_hooked_lamp(car, rear):
    """A thin bar of light that turns down at the car's corner, with a
    ladder of brake cells inside the turn."""
    path = smooth_path(np.array([(0.235, 0.768), (0.780, 0.758), (0.822, 0.735),
                                 (0.808, 0.640)]), 0.022, 0.035)
    housing = [(-0.016, -0.006), (-0.013, -0.002), (0.013, -0.002), (0.016, -0.006),
               (0.014, -0.050), (-0.014, -0.050)]
    car.add(surface_sweep(rear, path, housing, 0.022), "BlackPlastic", 40, mirror=True)
    glow = [(-0.0065, 0.0005), (0.0065, 0.0005), (0.0065, -0.004), (-0.0065, -0.004)]
    car.add(surface_sweep(rear, path, glow, 0.022), "BrakeLamp", 40, mirror=True)
    lens = [(-0.0100, -0.0025), (-0.0085, 0.0030), (0.0085, 0.0030), (0.0100, -0.0025)]
    car.add(surface_sweep(rear, path, lens, 0.022), "TailLens", 60, mirror=True)
    shelf = [(-0.036, -0.012), (0.036, -0.012), (0.034, -0.050), (-0.034, -0.050)]
    car.add(surface_sweep(rear, [(0.545, 0.692), (0.780, 0.690)], shelf, 0.03), "BlackPlastic",
            40, mirror=True)
    for column in range(9):
        x = 0.562 + column * 0.0252
        cell = [(-0.0088, -0.0045), (0.0088, -0.0045), (0.0088, -0.014), (-0.0088, -0.014)]
        lean = 0.012
        car.add(surface_sweep(rear, [(x - lean, 0.668), (x + lean, 0.714)], cell, 0.03),
                "BrakeLamp", 30, mirror=True)


# --- Panels -------------------------------------------------------------------------


def cut_panels_b(car, solid, d, side, top):
    door = rounded([(-0.690, 0.330), (0.515, 0.330), (0.540, 0.560), (0.520, 0.800),
                    (0.30, 0.806), (-0.520, 0.786), (-0.700, 0.730), (-0.730, 0.520)], 0.05)
    cut_gap(solid, side, door, True, True, "door")
    bonnet = rounded([(-0.505, -1.065), (-0.545, -1.30), (-0.515, -1.62), (-0.420, -1.93),
                      (-0.25, -1.995), (0.25, -1.995), (0.420, -1.93), (0.515, -1.62),
                      (0.545, -1.30), (0.505, -1.065), (0.0, -1.105)], 0.05)
    cut_gap(solid, top, bonnet, True, label="bonnet")
    for seam in ([(-1.780, 0.420), (-1.850, 0.520), (-1.815, 0.650)],
                 [(1.775, 0.420), (1.870, 0.570), (2.020, 0.600)]):
        cut_gap(solid, side, smooth_path(np.array(seam), 0.03, 0.08), mirror=True)

    handle = rounded([(0.330, 0.738), (0.478, 0.742), (0.474, 0.774), (0.335, 0.770)], 0.013)
    solid.cut(surface_solid(side, handle, 0.02, 0.022, 0.05), "BlackPlastic", "handle", True)
    grip = [(-0.006, -0.006), (0.006, -0.006), (0.005, 0.002), (-0.005, 0.002)]
    car.add(surface_sweep(side, [(0.350, 0.755), (0.460, 0.758)], grip, 0.04), "Aluminium", 40,
            mirror=True)

    filler = (0.660, 1.12)
    cut_gap(solid, top, [(filler[0] + 0.055 * math.cos(a), filler[1] + 0.055 * math.sin(a))
                         for a in np.arange(28) * TAU / 28], True, label="filler")
    p = top(np.array([filler]))[0]
    cap = lathe([(0.040, -0.004), (0.040, 0.003), (0.034, 0.005), (0.016, 0.005),
                 (0.014, 0.010), (0.010, 0.011)], 24)
    car.add(along_axis(cap, p, d.normal(p[None])[0]), "Aluminium", 30)

    latch = lathe([(0.015, -0.002), (0.015, 0.0015), (0.006, 0.0025), (0.005, 0.007)], 16)
    bolt = lathe([(0.008, -0.002), (0.008, 0.001), (0.005, 0.002)], 10)
    for view, piece, spots in (
            (top, latch, ((0.34, -1.93), (0.45, -1.14), (0.44, 1.98))),
            (top, bolt, ((0.41, 0.93), (0.375, 1.25), (0.34, 1.60))),
            (side, bolt, ((-1.93, 0.43), (-0.77, 0.755), (0.57, 0.80), (1.93, 0.48),
                          (0.575, 0.36)))):
        for spot in spots:
            p = view(np.array([spot]))[0]
            car.add(along_axis(piece, p, d.normal(p[None])[0]), "Steel", 30, mirror=True)


# --- Floor, wing and roof ---------------------------------------------------------------


def upright(outline, x, thickness=0.007):
    """A thin fence standing along the car."""
    return plate(outline, thickness, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), thickness * 0.3)


def add_floor_b(car, d, front, side):
    """Splitter, dive planes, sills and the deep diffuser, all carbon."""
    def carbon(geo, angle=35, mirror=False):
        car.add(geo, "CarbonFibre", angle, tile=CARBON_TILE, mirror=mirror)

    edge = [(x, nose_line(x) - 0.075 - 0.035 * bump(0.0, 0.22, x))
            for x in np.linspace(-0.95, 0.95, 27)]
    outline = [(-1.0, -1.79), (-1.0, -1.97)] + edge[1:-1] + [(1.0, -1.97), (1.0, -1.79)]
    carbon(plate(rounded(outline, 0.03, 2), 0.015, ((0, 0, 0.066), (1, 0, 0), (0, 1, 0)), 0.005))
    carbon(upright(rounded([(-2.05, 0.072), (-1.79, 0.072), (-1.79, 0.245), (-1.90, 0.225)],
                           0.035), 1.0), 30, True)
    for x in (0.30, 0.68):
        foot = front(np.array([(x, 0.135)]))[0]
        car.add(tube([(x, foot[1] - 0.060, 0.070), foot + (0, 0.01, 0)], 0.0042, 8), "Steel",
                mirror=True)

    for path, reach in (([(-1.98, 0.330), (-1.89, 0.350), (-1.785, 0.430)], 0.080),
                        ([(-1.93, 0.470), (-1.87, 0.485), (-1.79, 0.540)], 0.050)):
        points = side(smooth_path(np.array(path), 0.03, 0.08))
        rings = []
        for t, p in zip(np.linspace(0.0, 1.0, len(points)), points):
            out = unit((0.92, -0.38, 0.0)) * reach * (0.40 + 0.60 * smoothstep(0.0, 0.6, t))
            inner, tip = p - (0.02, 0, 0), p + out + (0, 0, 0.010)
            rings.append([inner, tip, tip + (0.003, 0, 0.020), tip + (-0.002, 0, 0.020),
                          tip + (0, 0, 0.0045) - out * 0.05, inner + (0, 0, 0.0045)])
        carbon(loft(rings), 30, True)

    sill = rounded([(0.70, -0.97), (0.985, -0.93), (0.965, -0.40), (0.955, 0.30), (0.990, 0.93),
                    (0.70, 0.97)], 0.04)
    carbon(plate(sill, 0.018, ((0, 0, 0.080), (1, 0, 0), (0, 1, 0)), 0.006), 35, True)
    carbon(upright(rounded([(-0.92, 0.084), (-0.30, 0.084), (-0.60, 0.150), (-0.92, 0.275)],
                           0.035), 0.972), 30, True)
    carbon(upright(rounded([(0.30, 0.084), (0.93, 0.084), (0.93, 0.180), (0.70, 0.215)],
                           0.030), 0.968), 30, True)
    car.add(plate([(-0.72, -1.79), (0.72, -1.79), (0.72, 1.55), (-0.72, 1.55)], 0.012,
                  ((0, 0, 0.069), (1, 0, 0), (0, 1, 0))), "BlackPlastic", 30)

    ramp = [(1.50, 0.066), (1.78, 0.130), (2.08, 0.245), (2.36, 0.385)]
    half = [0.70, 0.70, 0.80, 0.86]
    carbon(loft([[(-w, y, z), (w, y, z), (w, y, z + 0.010), (-w, y, z + 0.010)]
                 for (y, z), w in zip(ramp, half)]), 40)
    strake = rounded([(1.62, 0.076), (2.30, 0.088), (2.405, 0.160), (2.365, 0.381),
                      (2.08, 0.243), (1.78, 0.128)], 0.018, 3)
    for x in (0.16, 0.40, 0.62):
        carbon(upright(strake, x), 30, True)
    fence = rounded([(1.80, 0.076), (2.33, 0.076), (2.430, 0.170), (2.400, 0.430),
                     (2.18, 0.370), (2.06, 0.230)], 0.035)
    carbon(upright(fence, 0.845, 0.009), 30, True)
    carbon(box((-0.86, 2.352, 0.380), (0.86, 2.366, 0.412), 0.004), 30)

    rain = (2.350, 0.318)
    car.add(box((-0.040, rain[0] - 0.05, rain[1] - 0.032), (0.040, rain[0], rain[1] + 0.032),
                0.008), "BlackPlastic", 35)
    for row in range(4):
        for column in range(5):
            x, z = (column - 2) * 0.0135, rain[1] + (row - 1.5) * 0.0135
            car.add(box((x - 0.005, rain[0] - 0.001, z - 0.005),
                        (x + 0.005, rain[0] + 0.003, z + 0.005)), "BrakeLamp", 30)


def add_wing_b(car, at, span, foot):
    """A two-element wing hung from tall swan necks, between end plates cut
    back at the bottom. at: its leading edge (y, z); foot: where its necks
    stand."""
    y, z = at
    half = span * 0.5
    for section, (dy, dz), pitch in (
            (airfoil(0.285, 0.115, -0.080), (0.0, 0.0), 6.0),
            (airfoil(0.110, 0.11, -0.06), (0.276, 0.050), 26.0)):
        c, s = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
        rings = []
        for x in np.linspace(-half, half, 21):
            # The middle meets the air the roof throws up, so it is flatter.
            middle = 1.0 - smoothstep(0.30, 0.62, abs(x))
            rings.append([(x, y + dy + a * c - b * s,
                           z + dz + a * s + b * c - 0.020 * middle * (1.0 - a / 0.4))
                          for a, b in section])
        car.add(loft(rings), "CarbonFibre", 50, tile=CARBON_TILE)

    outline = rounded([(y - 0.060, z - 0.045), (y + 0.075, z - 0.175), (y + 0.275, z - 0.175),
                       (y + 0.375, z + 0.020), (y + 0.405, z + 0.135), (y + 0.235, z + 0.135),
                       (y - 0.045, z + 0.050)], 0.038, 5)

    def plate_uvs(points, normals, flat):
        left = flat[:, 0] > 0
        turn = np.where(left, points[:, 1] - y + 0.060, y + 0.405 - points[:, 1])
        return atlas_uv("plate", np.where(left, 0.0, 0.4) + turn * 0.86,
                        (points[:, 2] - z + 0.180) * 1.0)

    car.add(upright(outline, half + 0.004, 0.010), "Paint", 30, uv=plate_uvs, mirror=True)

    fy, fz = foot
    neck = rounded([(fy - 0.17, fz - 0.03), (fy - 0.125, fz + 0.120), (y - 0.115, z + 0.075),
                    (y + 0.010, z + 0.128), (y + 0.165, z + 0.105), (y + 0.178, z + 0.045),
                    (y + 0.095, z + 0.030), (y + 0.020, z + 0.055), (y - 0.050, z - 0.010),
                    (fy + 0.010, fz + 0.100), (fy + 0.03, fz - 0.03)], 0.050, 5)
    car.add(upright(neck, 0.300, 0.011), "CarbonFibre", 30, tile=CARBON_TILE, mirror=True)
    for dy in (0.035, 0.130):
        bolt = lathe([(0.008, -0.010), (0.008, 0.010), (0.006, 0.012)], 8)
        car.add(bolt.moved((0.300, y + dy, z + 0.075)), "Steel", 30, mirror=True)


def add_snorkel(car, top):
    """The engine's air box, standing on the roof ahead of the louvres."""
    rings = []
    for y, w, h in ((0.270, 0.142, 0.060), (0.288, 0.151, 0.067), (0.370, 0.148, 0.070),
                    (0.500, 0.127, 0.066), (0.640, 0.092, 0.050), (0.770, 0.052, 0.022)):
        base = top(np.array([(0.0, y)]))[0][2] - 0.014
        rings.append([(w * math.cos(a), y - 0.10 * (h - 0.004) * math.sin(a),
                       base + (h + 0.014) * math.sin(a) ** 0.55)
                      for a in np.linspace(0.0, math.pi, 18)])
    car.add(loft(rings), "Paint", 50, uv=swatch_uvs("base"))
    mouth = [np.array(p) + (0.0, -0.002, 0.0) for p in rings[0]]
    centre = np.mean(mouth, axis=0)
    car.add(tube(mouth, 0.0055, 8), "CarbonFibre", 60, tile=CARBON_TILE)
    car.add(fan([centre + (p - centre) * 0.97 for p in mouth], (0, -1, 0)), "DarkCavity")
    base = mouth[0][2]
    car.add(box((-0.004, 0.250, base), (0.004, 0.270, base + 0.066), 0.001), "CarbonFibre", 30,
            tile=CARBON_TILE)


def furnish_b(car, d, top):
    """Cabin, driver, cage and what stands on the roof."""
    dash = []
    for x in np.linspace(-0.67, 0.67, 15):
        brow = 0.040 * bump(0.33, 0.20, x)
        dash.append([(x, -0.850, 0.40), (x, -0.850, 0.690), (x, -0.700, 0.755),
                     (x, -0.565, 0.770 + brow), (x, -0.540, 0.750 + brow), (x, -0.565, 0.62),
                     (x, -0.630, 0.50), (x, -0.710, 0.40)])
    car.add(loft(dash), "InteriorDark", 45)
    car.add(box((0.245, -0.557, 0.690), (0.425, -0.543, 0.788), 0.006), "BlackPlastic", 30)
    car.add(box((0.257, -0.5435, 0.701), (0.413, -0.5425, 0.777)), "DashScreen", 30)
    car.add(box((-0.11, -0.70, 0.13), (0.07, 0.10, 0.40), 0.03), "CarbonFibre", 40,
            tile=CARBON_TILE)
    for row in range(4):
        for column in range(3):
            low = np.array([-0.08 + column * 0.045, -0.50 + row * 0.05, 0.40])
            car.add(box(low, low + (0.025, 0.025, 0.015), 0.003),
                    ("Belt", "Aluminium", "CageWhite")[(row + column) % 3], 30)
    add_driver(car, 0.335, (0.055, 0.165), 0.880)
    add_cage_b(car, d, top)

    add_snorkel(car, top)
    whip = np.array([(-0.24, 0.10, 1.100), (-0.24, 0.135, 1.215), (-0.24, 0.190, 1.330)])
    car.add(tube(whip, np.array([0.003, 0.002, 0.0012]), 6), "Rubber", 60)
    puck = top(np.array([(0.24, 0.12)]))[0]
    car.add(along_axis(lathe([(0.034, -0.006), (0.034, 0.010), (0.026, 0.018), (0.004, 0.020)],
                             24), puck, (0, 0, 1)), "BlackPlastic", 40)


def add_cage_b(car, d, top):
    """Tubes just inside the roof and the pillars."""
    hoop, side = 0.40, side_view(d)

    def inner(y, z):
        p = side(np.array([(y, z)]))
        return (p - d.normal(p) * 0.068)[0]

    def bar(points, radius=0.0195, mirror=True):
        car.add(tube(smooth_path(points, 0.09, 0.08), radius, 8), "CageWhite", 60,
                mirror=mirror)

    flip = np.array([-1.0, 1.0, 1.0])
    roof = top(np.array([(x, hoop) for x in np.linspace(-0.36, 0.36, 7)]))
    roof = roof - d.normal(roof) * 0.062
    leg = [np.array([0.655, hoop, 0.16]), inner(hoop, 0.84), inner(hoop, 0.94)]
    bar(leg + list(roof[::-1]) + [p * flip for p in leg[::-1]], 0.021, False)
    # Up the pillar between the panes, then along the roof's edge.
    rail = top(np.array([(0.545, -0.36), (0.505, -0.14), (0.495, 0.10), (0.480, hoop)]))
    rail = rail - d.normal(rail) * 0.050
    bar([np.array([0.68, -0.72, 0.30]), np.array([0.660, -0.69, 0.68]), *rail])
    low = np.array([0.69, hoop, 0.22])
    for a, b in ((low, (0.70, -0.66, 0.52)), ((0.69, hoop, 0.56), (0.70, -0.66, 0.24)),
                 ((0.55, hoop, 0.86), (-0.62, hoop, 0.25))):
        bar([a, (np.array(a) + b) * 0.5, b], 0.018)


# --- Wheel --------------------------------------------------------------------------


def build_wheel_b(design: Design) -> Assembly:
    """What spins: seven spokes that fork halfway out, each fork leaning
    into its neighbour, on a rim with a bright machined lip."""
    wheel = Assembly()
    wheel.add(lathe(TYRE_PROFILE, 64, caps=False), "Tyre", 70, uv=tyre_uvs)
    barrel = [(0.2340, 0.124), (0.222, 0.116), (0.214, 0.098), (0.210, 0.02), (0.216, -0.10),
              (0.234, -0.136), (0.228, -0.140), (0.209, -0.104), (0.203, 0.02), (0.205, 0.093),
              (0.216, 0.122), (0.229, 0.130)]
    wheel.add(lathe(barrel, 48, closed=True), "Rim", 40)
    lip= [(0.2365, 0.136), (0.2385, 0.131), (0.2335, 0.1235), (0.2245, 0.120), (0.2235, 0.126),
           (0.2300, 0.1375)]
    wheel.add(lathe(lip, 48, closed=True), "Aluminium", 40)

    def at(r, a, x):
        return np.array([x, r * math.sin(a), r * math.cos(a)])

    def spoke(stations):
        rings = []
        for r, a, x, width, depth in stations:
            across = np.array([0.0, math.cos(a), -math.sin(a)])
            rings.append(spoke_ring(at(r, a, x), None, across, width, depth))
        return loft(rings)

    count = 7
    for k in range(count):
        a = k * TAU / count
        wheel.add(spoke([(0.046, a, 0.060, 0.030, 0.040), (0.080, a, 0.064, 0.026, 0.036),
                         (0.112, a, 0.074, 0.028, 0.032), (0.136, a, 0.083, 0.034, 0.028)]),
                  "Rim", 35)
        for sign in (-1.0, 1.0):
            wheel.add(spoke([(0.118, a + sign * 0.050, 0.0765, 0.016, 0.030),
                             (0.150, a + sign * 0.115, 0.0890, 0.014, 0.026),
                             (0.185, a + sign * 0.215, 0.1000, 0.013, 0.022),
                             (0.210, a + sign * 0.290, 0.1070, 0.015, 0.020),
                             (0.223, a + sign * 0.320, 0.1110, 0.022, 0.016)]), "Rim", 35)
        pocket = lathe([(0.0075, 0.0), (0.0075, 0.0015), (0.0050, 0.0020)], 12)
        wheel.add(pocket.moved(at(0.094, a, 0.0855)), "Aluminium", 30)

    wheel.add(lathe([(0.066, 0.030), (0.068, 0.070), (0.060, 0.081), (0.045, 0.085),
                     (0.045, 0.060)], 40), "Rim", 35)
    wheel.add(lathe([(0.041, 0.060), (0.041, 0.096), (0.037, 0.102), (0.026, 0.104),
                     (0.023, 0.090)], 8), "WheelNut", 25)
    wheel.add(lathe([(0.021, 0.080), (0.021, 0.110), (0.018, 0.114)], 20), "Steel", 30)

    for low, high in ((-0.016, -0.007), (0.007, 0.016)):
        wheel.add(lathe([(0.186, low), (0.186, high), (0.108, high), (0.108, low)], 64,
                        closed=True), "BrakeDisc", 30)
    for k in range(32):
        vane = box((-0.0075, -0.002, 0.112), (0.0075, 0.002, 0.182))
        wheel.add(vane.turned(rotation(0, k * TAU / 32)), "BrakeDisc", 30)
    for k in range(12):
        turn = [k * TAU / 12 - (r - 0.11) * 5.0 for r in np.linspace(0.116, 0.178, 5)]
        path = [at(r, a, 0.0163) for r, a in zip(np.linspace(0.116, 0.178, 5), turn)]
        wheel.add(tube(path, 0.0011, 4), "DarkCavity", 60)
    wheel.add(lathe([(0.112, -0.006), (0.112, 0.006), (0.090, 0.012), (0.084, 0.034),
                     (0.060, 0.036), (0.060, -0.006)], 36, closed=True), "BlackPlastic", 35)
    return wheel


# --- Liveries -------------------------------------------------------------------------

DOOR_AT = (-0.380, 0.545)
ROOF_AT = (0.0, 0.055)
BONNET_AT = (0.0, -1.235)
SPONSOR_Y = 0.170


def girth(view: View):
    """How far round the body from its flank a point is: rises up the side
    and on over the top to the centre line, without a step between."""
    return view.z + 0.92 - np.abs(view.x)


# The axis each projection looks along, and where on it the look starts.
LOOKS = {"left": (0, 1.2), "right": (0, -1.2), "top": (2, 1.5), "front": (1, -2.6),
         "rear": (1, 2.6)}
DEPTHS = {}


def settled(view: View) -> View:
    """The view with its points on the body itself. The atlas lets a depth
    fall no steeper than 45 degrees (its envelope), which leaves small steps
    in the paint round this car's sloping corners."""
    if view.name not in LOOKS:
        return view
    axis, start = LOOKS[view.name]
    names, stride = "xyz", 4
    kept = getattr(view, names[axis])
    if view.name not in DEPTHS:
        points = np.stack([view.x[::stride, ::stride], view.y[::stride, ::stride],
                           view.z[::stride, ::stride]], axis=-1)
        shape = points.shape[:2]
        points[..., axis] = start
        ahead = np.zeros((1, 3))
        ahead[0, axis] = -math.copysign(1.0, start)
        reach = cast(view.design, points.reshape(-1, 3), ahead, 1.4, 0.03)
        depth = start - math.copysign(1.0, start) * reach.reshape(shape)
        rows, columns = np.arange(kept.shape[0]) / stride, np.arange(kept.shape[1]) / stride
        i = np.minimum(rows.astype(int), shape[0] - 2)
        j = np.minimum(columns.astype(int), shape[1] - 2)
        s, t = np.minimum(rows - i, 1.0)[:, None], np.minimum(columns - j, 1.0)[None]
        fine = ((depth[i][:, j] * (1 - t) + depth[i][:, j + 1] * t) * (1 - s)
                + (depth[i + 1][:, j] * (1 - t) + depth[i + 1][:, j + 1] * t) * s)
        # Past an edge of the body the envelope's answer stands.
        DEPTHS[view.name] = np.where(np.abs(fine - kept) < 0.03, fine, kept)
    # An end's texels lie on slopes, so its edges need a wider ramp.
    softness = 2.2 if axis == 1 else 1.3
    return replace(view, pixel=view.pixel * softness, **{names[axis]: DEPTHS[view.name]})


# The clamshell's edge behind the cabin, down to the intakes, and the tail
# lid's, as (x, y).
DECK_SEAMS = (((0.840, 0.90), (0.68, 0.835), (0.50, 0.735), (0.0, 0.715), (-0.50, 0.735),
               (-0.68, 0.835), (-0.840, 0.90)),
              ((0.800, 2.030), (0.560, 1.930), (0.0, 1.915), (-0.560, 1.930), (-0.800, 2.030)))


def deck_seams(view: View) -> None:
    """The seams across the tail are painted, not cut: from the chase camera a
    cut is a small part of a pixel high and breaks up into black dots, where a
    texture fades."""
    if view.name not in ("top", *SIDES):
        return
    for seam in DECK_SEAMS:
        path = smooth_path(np.array(seam), 0.03, 0.09)
        near = ((np.abs(view.y - path[:, 1].mean()) < 0.20)
                & (np.abs(view.x) < np.abs(path[:, 0]).max() + 0.01))
        distance = np.full(view.x.shape, 1e9)
        distance[near] = segment_distance(view.x[near], view.y[near],
                                          list(zip(path, path[1:])))
        view.fill(distance - 0.0024, (0.002, 0.002, 0.002))


def on_settled(paint: Callable) -> Callable:
    def painted(view: View, livery: Livery) -> None:
        body = settled(view)
        paint(body, livery)
        deck_seams(body)
    return painted


def lip_text(view: View, text: str, height, colour, at=-1.185, **options):
    """Words on the nose's rounded lip. They are laid along (y + z), so they
    run unbroken from the front projection into the top one."""
    if view.name in ("front", "top"):
        ahead = np.where(view.y < -1.85, (view.y + view.z) * math.sqrt(0.5), 9.0)
        replace(view, a=view.x, b=ahead).text(text, (0.0, at), height, colour, **options)


def on_body(view: View) -> bool:
    return view.name not in ("plate", "banner")


def race_number(view: View, livery: Livery, ink, height=0.27, roof=None, bonnet=None):
    """The bare number on the doors, roof and bonnet; the livery has
    painted what stands behind it."""
    number = str(livery.number)
    style = dict(weight=1.35, stretch=0.78)
    if view.name in SIDES:
        view.text(number, (DOOR_AT[0] * SIDES[view.name], DOOR_AT[1]), height, ink, **style)
    if view.name == "top":
        view.text(number, ROOF_AT, 0.200, ink if roof is None else roof, **style)
        view.text(number, BONNET_AT, 0.165, ink if bonnet is None else bonnet, **style)


def door_partners(view: View, colour, first="BRAVIK", second="NIMBRA OIL"):
    for row, name in enumerate(("TORVANE", first, second)):
        side_text(view, name, SPONSOR_Y, 0.520 - row * 0.050, 0.030, colour, weight=1.25)


def end_text(view: View, team: str, colour):
    """The team across both halves of the rear bumper."""
    if view.name == "rear":
        for centre in (-0.40, 0.40):
            view.text(team, (centre, 0.565), 0.034, colour, 1.2)


def plate_text(view: View, words: str, height, colour, small=None, **options):
    if view.name == "plate":
        for centre in (0.2, 0.6):
            view.text(words, (centre, 0.215), height, colour, **options)
            if small is not None:
                view.text(small, (centre, 0.135), 0.024, colour, 1.0)


def banner_text(view: View, words: str, ground, ink, height=0.056):
    if view.name == "banner":
        view.colour[:] = ground
        view.text(words, (0.4, 0.05), height, ink, 1.25, stretch=0.75)


def paint_cinder(view: View, livery: Livery) -> None:
    """Molten orange broken into shards that go out into soot at the tail."""
    soot, ember = srgb("121214"), srgb("8E1505")
    pale = srgb(livery.accent)
    if on_body(view):
        g = girth(view)
        teeth = np.abs((g * 2.6) % 1.0 - 0.5) * 2.0
        line = view.y - 0.55 * g - 0.62 * teeth
        view.fill(0.02 - line, ember)
        view.fill(np.abs(line - 0.30) - 0.030, pale)
        view.fill(0.38 - line, soot)
        for k, (start, width) in enumerate(((0.62, 0.050), (0.86, 0.030), (1.06, 0.016))):
            shard = np.abs(line - start) - width * teeth
            view.fill(shard, (srgb(livery.base), ember, ember)[k])
        view.fill(view.y + 2.02 + 0.45 * np.abs(view.x), soot)
        view.fill(np.abs(view.y + 1.99 + 0.45 * np.abs(view.x)) - 0.010, pale)
    lower_black(view, 0.215)
    if view.name in SIDES:
        centre = DOOR_AT[0] * SIDES[view.name]
        view.panel((centre, DOOR_AT[1]), (0.40, 0.345), 0.012, soot, slant=0.22)
        view.panel((centre, DOOR_AT[1]), (0.375, 0.320), 0.008, WHITE, slant=0.22)
    race_number(view, livery, soot, 0.235, WHITE, soot)
    side_text(view, "PYRALIS", SPONSOR_Y, 0.625, 0.082, WHITE, weight=1.35, slant=0.22,
              stretch=0.90)
    door_partners(view, WHITE)
    side_text(view, "CINDER", 1.925, 0.700, 0.034, pale, weight=1.3, slant=0.2)
    lip_text(view, "CINDER", 0.044, pale, weight=1.3)
    end_text(view, "CINDER RACEWORKS", pale)
    banner_text(view, "CINDER RACEWORKS", soot, srgb(livery.base))
    if view.name == "plate":
        view.colour[:] = soot
        view.fill(np.abs(view.b - 0.170) - 0.004, srgb(livery.base))
    plate_text(view, "PYRALIS", 0.056, srgb(livery.base), "RACE FUELS", weight=1.35, slant=0.2)


def paint_sorelle(view: View, livery: Livery) -> None:
    """Brushed silver under magenta contour lines that crowd to the tail."""
    pink, coal = srgb(livery.accent), srgb("1A1B20")
    if on_body(view):
        g = girth(view)
        swell = 0.20 * np.sin(2.6 * g + 0.4) + 0.11 * np.sin(2.1 * view.y + 3.4 * g)
        flow = view.y + swell
        view.fill(1.02 - flow, pink)
        for k in range(9):
            at = 0.98 - 0.052 * k - 0.0105 * k * k
            view.fill(np.abs(flow - at) - 0.0145 * (1.0 - k / 10.0), pink)
        for k in range(3):
            view.fill(np.abs(flow - 1.10 - 0.055 * k) - 0.0060, WHITE)
        # The nose's edge meets the flanks behind the corner, just ahead of
        # the wheel, where one atlas projection holds the whole line.
        nose = view.y + 2.03 - 0.31 * (np.abs(view.x) / 0.95) ** 2
        view.fill(nose, coal)
        view.fill(np.abs(nose - 0.035) - 0.012, pink)
    lower_black(view, 0.235, coal)
    if view.name in SIDES:
        ring = np.hypot(view.a - DOOR_AT[0] * SIDES[view.name], view.b - DOOR_AT[1])
        view.fill(ring - 0.178, coal)
        view.fill(np.abs(ring - 0.187) - 0.0035, pink)
    race_number(view, livery, WHITE, 0.200, coal, coal)
    side_text(view, "SORELLE", SPONSOR_Y - 0.015, 0.625, 0.070, coal, weight=0.90,
              stretch=0.95)
    door_partners(view, coal, "KOVANT", "BRAVIK")
    side_text(view, "SORELLE", 1.925, 0.700, 0.030, WHITE, weight=1.0)
    lip_text(view, "SORELLE", 0.040, WHITE, weight=1.0)
    end_text(view, "SORELLE SPORT", WHITE)
    banner_text(view, "SORELLE SPORT", pink, WHITE)
    if view.name == "plate":
        view.colour[:] = pink
        view.fill(np.abs(view.b - 0.170) - 0.003, WHITE)
    plate_text(view, "SORELLE", 0.050, WHITE, "ATELIER", weight=0.95)


def hexagons(u, v, size: float):
    """For each point the distance in from its hexagon's edge, and a value
    in 0..1 and a centre u of that hexagon's own."""
    p = np.stack([u, v], axis=-1) / size
    step = np.array([1.0, math.sqrt(3.0)])
    first = np.mod(p, step) - step * 0.5
    second = np.mod(p - step * 0.5, step) - step * 0.5
    nearer = (first**2).sum(axis=-1) < (second**2).sum(axis=-1)
    local = np.where(nearer[..., None], first, second)
    cell = np.round((p - local) * np.array([2.0, 2.0 / math.sqrt(3.0)]))
    a = np.abs(local)
    edge = 0.5 - np.maximum(a[..., 0], a[..., 0] * 0.5 + a[..., 1] * math.sqrt(3.0) * 0.5)
    chance = np.mod(np.sin(cell[..., 0] * 12.9898 + cell[..., 1] * 78.233) * 43758.5453, 1.0)
    return edge * size, chance, cell[..., 0] * 0.5 * size


def paint_arctis(view: View, livery: Livery) -> None:
    """Glacier teal that breaks up into white and navy hexagons."""
    navy, ice = srgb("0A1A33"), srgb("DDF4F1")
    if on_body(view):
        along, around = view.y, girth(view)
        if view.name == "rear":
            # Round the corner and on across the tail.
            along, around = 3.02 - np.abs(view.x), view.z
        edge, chance, middle = hexagons(along, around, 0.118)
        inside = view.cover(0.0045 - edge)
        rear = smoothstep(0.35, 1.75, middle)
        ahead = 1.0 - smoothstep(-2.15, -1.35, middle)
        view.paint(inside * (chance < rear), navy)
        view.paint(inside * (chance > 1.0 - 0.30 * rear), ice)
        view.paint(inside * (chance < ahead), ice)
    lower_black(view, 0.225, navy)
    if view.name in ("left", "right"):
        view.fill(np.abs(view.z - 0.236) - 0.006, ice)
        a = np.abs(view.a - DOOR_AT[0] * SIDES[view.name])
        b = np.abs(view.b - DOOR_AT[1])
        shape = np.maximum(b, b * 0.5 + a * math.sqrt(3.0) * 0.5)
        view.fill(shape - 0.180, navy)
        view.fill(shape - 0.170, ice)
    race_number(view, livery, navy, 0.225, ice, navy)
    side_text(view, "NIMBRA", SPONSOR_Y, 0.625, 0.082, ice, weight=1.15, stretch=0.95)
    door_partners(view, ice, "QUILLON", "BRAVIK")
    if view.name in ("front", "top"):
        lip = np.abs((view.y + view.z) * math.sqrt(0.5) + 1.185) - 0.046
        view.fill(np.where(view.y < -1.85, np.maximum(lip, np.abs(view.x) - 0.200), 9.0), ice)
    lip_text(view, "ARCTIS", 0.050, navy, weight=1.35)
    if view.name == "rear":
        for centre in (-0.40, 0.40):
            view.panel((centre, 0.565), (0.500, 0.050), 0.020, navy)
    end_text(view, "ARCTIS COMPETITION", ice)
    banner_text(view, "ARCTIS COMPETITION", navy, ice, 0.052)
    if view.name == "plate":
        view.colour[:] = navy
        view.fill(np.abs(view.b - 0.170) - 0.004, srgb(livery.base))
    plate_text(view, "NIMBRA", 0.060, ice, "LUBRICANTS", weight=1.2)


def paint_nightjar(view: View, livery: Livery) -> None:
    """Deep violet struck by one lime bolt from the nose to the haunch."""
    lime, ink = srgb(livery.accent), srgb("12061F")
    if on_body(view):
        g = girth(view)
        beat = view.y * 1.15 + 0.12
        saw = np.mod(beat, 1.0)
        bolt = np.where(saw < 0.72, saw / 0.72, (1.0 - saw) / 0.28) - 0.5
        height = 0.40 + 0.085 * (view.y + 0.2) + 0.115 * bolt
        width = 0.012 + 0.036 * smoothstep(-2.1, 1.7, view.y)
        flash = np.abs(g - height - 0.03) - width
        view.fill(g - height + 0.035, ink)
        view.fill(flash, lime)
        fade = view.y - 0.95 - 0.75 * (g - 0.8)
        for k in range(6):
            view.fill(np.maximum(np.abs(fade - 0.115 * k) - 0.010 - 0.0085 * k,
                                 height + 0.10 - g), ink)
        if view.name in ("top", "front"):
            arrow = view.y + 2.03 - 0.80 * np.abs(view.x)
            short = view.y + 1.42
            view.fill(np.maximum(np.abs(arrow - 0.045) - 0.042, short), lime)
            view.fill(np.maximum(np.abs(arrow - 0.130) - 0.026, short), ink)
            view.fill(np.maximum(np.abs(arrow - 0.180) - 0.010, short), lime)
    lower_black(view, 0.215, ink)
    race_number(view, livery, WHITE, 0.250, lime, WHITE)
    side_text(view, "QUILLON", SPONSOR_Y, 0.690, 0.072, lime, weight=1.25, slant=0.18,
              stretch=0.90)
    lip_text(view, "NIGHTJAR", 0.042, lime, weight=1.25, slant=0.18)
    end_text(view, "NIGHTJAR MOTORSPORT", lime)
    banner_text(view, "NIGHTJAR MOTORSPORT", lime, ink, 0.052)
    if view.name == "plate":
        view.colour[:] = lime
        view.fill(np.abs(view.b - 0.170) - 0.004, ink)
    plate_text(view, "QUILLON", 0.056, ink, "SECURITY", weight=1.3, slant=0.18)


def register(cars) -> tuple:
    adopt_toolkit(cars)
    liveries = [
        Livery(19, "Cinder Raceworks", "E63A04", "FFB13D",paint_cinder,
               (0.25, (1.0, 0.72, 0.35), 0.24), (0.035, 0.034, 0.036)),
        Livery(44, "Sorelle Sport", "A9AEB5", "D90F68", paint_sorelle,
               (0.55, (0.95, 0.97, 1.0), 0.20), (0.62, 0.63, 0.65)),
        Livery(7, "Arctis Competition", "009C98", "E8FBFA", paint_arctis,
               (0.30, (0.55, 1.0, 0.95), 0.22), (0.70, 0.71, 0.72)),
        Livery(92, "Nightjar Motorsport", "3C1184", "B6F000", paint_nightjar,
               (0.45, (0.80, 0.45, 1.0), 0.20), (0.46, 0.80, 0.02)),
    ]
    design = make_design_b()
    # build_wheel uses a design's own wheel where it has one.
    design.wheel = build_wheel_b
    for livery in liveries:
        livery.paint = on_settled(livery.paint)
    return {"B": (design, build_design_b)},[("B", livery) for livery in liveries]
