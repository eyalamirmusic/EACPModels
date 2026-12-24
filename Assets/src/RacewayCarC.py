"""Design C of the Raceway cars: an upright, wide-arched touring-style GT coupe
in three boxes, with four liveries. Original and fictional, like all of
RacewayCars.py, which loads this module and hands register() everything it
defines (see DESIGN_MODULES there): the names used here without a definition
are its own.

The shell is a narrow, nearly flat-sided body with its corners rounded; the
arch flares are separate pieces standing proud of it, bolted through a flange,
so their edges stay crisp. DESIGN_C's own field holds shell and flares
together, which is what the livery is painted on.
"""

import math

import numpy as np

AXLES = (-1.36, 1.36)
ARCH_FLOOR = 0.150
# The outer edge of a flare about its axle, (along, height).
FLARE = [(-0.505, ARCH_FLOOR), (-0.468, 0.560), (-0.345, 0.784), (0.345, 0.784),
         (0.468, 0.560), (0.505, ARCH_FLOOR)]


def register(cars):
    """RacewayCars' names join this module's, which keep the upper hand."""
    own = globals()
    own.update({name: value for name, value in vars(cars).items() if name not in own})
    return {"C": (design_c(), build_design_c)}, [("C", livery) for livery in liveries_c()]


# --- Shape --------------------------------------------------------------------


def flare_face(z):
    """How far out a flare's crowned face stands."""
    return 0.987 - 0.020 * ((z - 0.46) / 0.36) ** 2


def shell_field(d, p):
    c = d.curves
    x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]

    # Upright flanks, crowned a little, under a pressed line from lamp to lamp.
    side = c["plan"](y) - 0.060 * ((z - 0.52) / 0.42) ** 2
    pressed = smoothstep(-2.05, -1.9, y) * (1.0 - smoothstep(1.9, 2.05, y))
    side = side - 0.012 * pressed * smoothstep(-0.012, 0.012, z - 0.828)
    hollow = smoothstep(-0.95, -0.80, y) * (1.0 - smoothstep(0.80, 0.95, y))
    side = side - 0.022 * hollow * (1.0 - smoothstep(0.285, 0.325, z))
    flank = x - side

    deck = c["deck"](y) - 0.024 * (x / 0.86) ** 2
    bonnet = smoothstep(-2.20, -2.02, y) * (1.0 - smoothstep(-0.86, -0.70, y))
    deck = deck + 0.020 * bonnet * (1.0 - smoothstep(0.545, 0.585, x))
    deck = deck + 0.016 * c["fender"](y) * smoothstep(0.640, 0.690, x)
    top = z - deck

    nose = -2.270 + 0.165 * (x / 0.88) ** 4 + 0.22 * (z - 0.52) ** 2
    nose = nose + 0.014 * (1.0 - smoothstep(0.332, 0.360, z))
    tail = 2.215 - 0.110 * (x / 0.88) ** 4 - 0.10 * (z - 0.62) ** 2
    tail = tail - 0.026 * (1.0 - smoothstep(0.785, 0.885, z))
    tail = tail + 0.014 * (1.0 - smoothstep(0.540, 0.600, z))
    ends = smax(nose - y, y - tail, 0.03)
    floor = 0.105 + 0.10 * smoothstep(1.85, 2.2, y) - z

    body = smax(flank, top, 0.060)
    body = smax(body, ends, 0.055)
    body = smax(body, floor, 0.025)

    # The greenhouse: a flat screen and back light, bowed in plan, and a roof.
    height = z - 0.90
    screen = (-0.665 + 1.36 * height + 0.17 * x * x - y) / 1.69
    back = (y - 1.60 + 1.45 * height + 0.15 * x * x) / 1.76
    roof = z - c["roof"](y) + 0.045 * (x / 0.6) ** 2
    wall = (x - c["cabin"](y) + 0.27 * height + 0.12 * height**2) / 1.04
    cabin = smax(smax(screen, back, 0.05), roof, 0.085)
    cabin = smax(cabin, wall, 0.075)
    cabin = smax(cabin, 0.60 - z, 0.05)
    return smin(body, cabin, 0.028)


def flare_reach(y, z):
    """Distance outside the outline of the nearer flare, negative in it."""
    distance = np.full(np.shape(y), 9.0)
    corners = np.array(FLARE)
    for axle in AXLES:
        sides = [ARCH_FLOOR - z]
        for (y0, z0), (y1, z1) in zip(corners, corners[1:]):
            length = math.hypot(y1 - y0, z1 - z0)
            sides.append((-(z1 - z0) * (y - axle - y0) + (y1 - y0) * (z - z0)) / length)
        distance = np.minimum(distance, np.max(sides, axis=0))
    return distance


def field_c(d, p):
    shell = shell_field(d, p)
    y, z = p[:, 1], p[:, 2]
    block = np.maximum(flare_reach(y, z), np.abs(p[:, 0]) - flare_face(z))
    return np.minimum(shell, block)


def curves_c():
    return {
        "plan": Curve([(-2.6, 0.845), (-2.0, 0.862), (-1.36, 0.868), (0.0, 0.872),
                       (1.36, 0.870), (2.0, 0.862), (2.6, 0.845)], 0.10),
        "deck": Curve([(-2.6, 0.700), (-2.25, 0.762), (-1.9, 0.826), (-1.36, 0.885),
                       (-0.7, 0.922), (0.0, 0.936), (1.0, 0.944), (1.6, 0.944),
                       (2.0, 0.948), (2.13, 0.960), (2.25, 0.980), (2.6, 0.99)], 0.035),
        "fender": Curve([(-2.3, 0.0), (-2.05, 0.3), (-1.7, 1.0), (-0.95, 1.0),
                         (-0.62, 0.0), (0.0, 0.0)], 0.05),
        "roof": Curve([(-1.0, 1.10), (-0.5, 1.215), (-0.15, 1.270), (0.25, 1.297),
                       (0.6, 1.300), (0.95, 1.288), (1.3, 1.255), (2.0, 1.12)], 0.06),
        "cabin": Curve([(-1.2, 0.735), (-0.4, 0.758), (0.3, 0.768), (0.9, 0.756),
                        (1.6, 0.715), (2.2, 0.69)], 0.08),
    }


def design_c():
    design = Design(name="C", surface=field_c, arch_radius=0.376, length=4.83,
                    width=1.98, curves=curves_c())
    # The wheel this design wears, for build_design.
    design.wheel = build_wheel_c
    return design


def shell_of(design):
    return Design(name="shell", surface=shell_field, arch_radius=design.arch_radius,
                  curves=design.curves)


# --- Building ---------------------------------------------------------------------


def cabin_room(d):
    """The cabin's inside: the shell shrunk by its panels' thickness."""
    def inner(_, p):
        back = 0.88 + 0.64 * smoothstep(0.82, 0.92, p[:, 2])
        room = smax(-0.60 - p[:, 1], p[:, 1] - back, 0.04)
        room = smax(room, 0.13 - p[:, 2], 0.03)
        return smax(shell_field(d, p) + 0.032, room, 0.03)

    rays = 48
    theta = np.arange(rays) * TAU / rays
    radial = np.stack([np.sin(theta), 0 * theta, np.cos(theta)], axis=1)
    ends = np.linspace(0.0, math.pi / 2.0, 12)[1:-1]
    low, high = (0.0, -0.15, 0.83), (0.0, 0.75, 0.98)
    stations = [(-0.15, -a) for a in ends[::-1]]
    stations += [(y, 0.0) for y in np.linspace(-0.15, 0.75, 14)]
    stations += [(0.75, a) for a in ends]
    origins, directions = [], []
    for y, a in stations:
        height = np.interp(y, [low[1], high[1]], [low[2], high[2]])
        origins.append(np.broadcast_to((0.0, y, height), radial.shape))
        directions.append(radial * math.cos(a) + np.array([0.0, math.sin(a), 0.0]))
    origins = np.vstack(origins + [[low, high]])
    directions = np.vstack(directions + [[(0, -1, 0), (0, 1, 0)]])
    distance = cast(Design(name="cabin", surface=inner), origins, directions, 1.3,
                    outward=True)
    points = origins + directions * distance[:, None]
    count = len(stations) * rays
    faces = grid_faces(len(stations), rays, close_columns=True)
    for c in range(rays):
        after = (c + 1) % rays
        faces.append((after, c, count))
        faces.append((count - rays + c, count - rays + after, count + 1))
    return Geo(points, faces)


def build_design_c(design):
    """The body assembly and what the app is told about its shape."""
    d = shell_of(design)
    car = Assembly()
    solid = body_solid(d, 12600)
    side, top = side_view(d), top_view(d)
    front, rear = front_view(d), rear_view(d)

    solid.cut(cabin_room(d), "InteriorDark", "cabin")
    cut_wheel_arches(solid, d)
    glaze_c(car, solid, d, side, top)
    open_nose_c(car, solid, d, front)
    open_bonnet_c(car, solid, d, top)
    open_tail_c(car, solid, d, rear)
    pipes = open_flanks_c(car, solid, d, side)
    cut_panels_c(car, solid, d, side, top, front, rear)
    add_solid(car, solid, d, body_uvs)

    for axle in AXLES:
        add_flare(car, d, side, axle)
    add_floor_c(car, d, front, side)
    add_wing_c(car, d, top)
    add_mirror(car, (0.965, -0.375, 1.015), (0.790, -0.40, 0.925))
    furnish_c(car, d, top)

    lamps = [front(np.array([c]))[0] for c in HEAD_UNITS]
    return car, {
        "exhausts": [side_flip(p, s) for s in (1, -1) for p in pipes],
        "headlamps": [side_flip(p, s) for s in (1, -1) for p in lamps],
        "skidPoints": [(s * 0.55, y, 0.060) for s in (1, -1) for y in (-2.30, 0.0, 1.7)],
    }


def oblong(low, high, radius, steps=5):
    return rounded([low, (high[0], low[1]), high, (low[0], high[1])], radius, steps)


def add_studs(car, view, points, radius=0.0075, lift=0.0, material="Steel"):
    """Cap screws standing square to the body."""
    places = view(np.array(points, dtype=float))
    normals = view.design.normal(places)
    head = lathe([(radius * 1.20, -0.0010), (radius, 0.0046)], 6)
    # Its foot, sunk in the panel, is left open.
    seen = Geo(head.verts, [f for f in head.faces if min(f) > 0 or len(f) == 4])
    for place, normal in zip(places, normals):
        car.add(along_axis(seen, place + normal * lift, normal), material, 28, mirror=True)


def flare_stations(axle, radius, centre):
    """Matching points on a flare's opening and its outer edge."""
    edge = smooth_path(FLARE, 0.008, 0.055)
    angle = np.arctan2(edge[:, 1] - centre, edge[:, 0])
    reach = np.hypot(edge[:, 0], edge[:, 1] - centre)
    upper = np.linspace(0.0, math.pi, 39)[::-1]
    order = np.argsort(angle)
    outer = np.interp(upper, angle[order], reach[order])
    arc = np.column_stack([np.cos(upper), np.sin(upper)])
    middle = np.array([0.0, centre])
    opening, outline = arc * radius + middle, arc * outer[:, None] + middle

    low = np.linspace(ARCH_FLOOR, centre, 5)[:-1]
    inner = np.sqrt(radius**2 - (centre - low) ** 2)
    front, back = edge[edge[:, 0] < -0.4], edge[edge[:, 0] > 0.4][::-1]
    legs = [[np.column_stack([-inner, low]), np.column_stack([inner, low])[::-1]],
            [np.column_stack([np.interp(low, front[:, 1], front[:, 0]), low]),
             np.column_stack([np.interp(low, back[:, 1], back[:, 0]), low])[::-1]]]
    shift = np.array([axle, 0.0])
    return (np.vstack([legs[0][0], opening, legs[0][1]]) + shift,
            np.vstack([legs[1][0], outline, legs[1][1]]) + shift)


def flank_uvs(points, normals, flat):
    """The side views alone, so that a flare is painted in one piece."""
    left = np.repeat(points[:, 0].reshape(-1, 3).mean(axis=1) >= 0.0, 3)[:, None]
    along, up = points[:, 1] + 2.4, points[:, 2] - SIDE_BOTTOM
    return np.where(left, atlas_uv("left", along, up), atlas_uv("right", along, up))


def add_flare(car, d, side, axle):
    """A squared arch flare: a flange bolted to the shell, a steep wall and a
    crowned face turned in round the wheel."""
    opening, outline = flare_stations(axle, d.arch_radius, d.wheel_radius + 0.012)
    away = unit(outline - opening)
    flange = 0.026

    def skin(points):
        return side(points)[:, 0]

    def face(points):
        return flare_face(points[:, 1])

    wide = outline + away * flange
    crest = outline - away * 0.044
    lip = opening + away * 0.007
    half = (crest + lip) * 0.5
    columns = [
        (wide, skin(wide) - 0.008), (wide, skin(wide) + 0.0035),
        (wide - away * 0.002, skin(wide) + 0.0050),
        (outline + away * 0.003, skin(outline) + 0.0050),
        (outline, skin(outline) + 0.0085),
        (outline - away * 0.026, face(outline) - 0.0170),
        (outline - away * 0.030, face(outline) - 0.0080),
        (outline - away * 0.036, face(outline) - 0.0020),
        (crest, face(crest)), (half, face(half) + 0.0015), (lip, face(lip)),
        (opening + away * 0.002, face(opening) - 0.0030),
        (opening, face(opening) - 0.0100), (opening, face(opening) * 0 + 0.800),
    ]
    rings = np.stack([np.column_stack([x, p]) for p, x in columns], axis=1)
    car.add(loft(rings), "Paint", 33, uv=flank_uvs, mirror=True)

    seam = wide + away * 0.0010
    bead = np.stack([np.column_stack([skin(seam + away * a) + h, seam + away * a])
                     for a, h in ((-0.003, -0.003), (-0.003, 0.0016), (0.0024, 0.0008))],
                    axis=1)
    car.add(loft(bead), "Rubber", 60, mirror=True)
    rim = np.stack([np.column_stack([face(opening) + x, opening + away * a])
                    for a, x in ((0.001, -0.0080), (-0.0050, -0.0095), (-0.0040, -0.0400))],
                   axis=1)
    car.add(loft(rim), "BlackPlastic", 40, mirror=True)

    screws = resampled((outline + away * 0.0145)[1:-1], 0.105)
    add_studs(car, side, screws, 0.0052, 0.0050)


def glaze_c(car, solid, d, side, top):
    screen = [(-0.615, -0.505), (-0.35, -0.557), (0.0, -0.576), (0.35, -0.557),
              (0.615, -0.505), (0.535, -0.165), (0.30, -0.198), (0.0, -0.212),
              (-0.30, -0.198), (-0.535, -0.165)]
    add_window(car, solid, top, rounded(screen, 0.045), False, 0.028)
    door = rounded([(-0.375, 0.972), (0.615, 0.980), (0.615, 1.192), (0.02, 1.192),
                    (-0.105, 1.165)], 0.030)
    add_window(car, solid, side, door, True)
    quarter = rounded([(0.695, 0.981), (1.225, 0.985), (0.965, 1.186), (0.695, 1.192)], 0.030)
    add_window(car, solid, side, quarter, True)
    back = [(-0.525, 1.130), (0.0, 1.165), (0.525, 1.130), (0.560, 1.400), (0.0, 1.445),
            (-0.560, 1.400)]
    add_window(car, solid, top, rounded(back, 0.045), False, 0.026)

    # Slide panel and air scoop in the door glass, stays across the back light.
    frame = [(-0.0045, -0.001), (0.0045, -0.001), (0.0045, 0.0016), (-0.0045, 0.0016)]
    car.add(surface_sweep(side, oblong((0.23, 1.005), (0.555, 1.165), 0.02), frame, 0.03, True),
            "BlackPlastic", 40, mirror=True)
    add_studs(car, side, [(0.655, 1.01), (0.655, 1.16)], 0.004, 0.0, "BlackPlastic")
    stay = [(-0.008, 0.0), (0.008, 0.0), (0.008, 0.004), (-0.008, 0.004)]
    car.add(surface_sweep(top, [(0.20, 1.125), (0.215, 1.455)], stay, 0.05), "Aluminium", 40,
            mirror=True)

    def bow(x):
        return -0.206 + 0.17 * x * x

    xs = np.linspace(-0.525, 0.525, 13)
    strip = [(x, bow(x) - 0.082) for x in xs] + [(x, bow(x) - 0.004) for x in xs[::-1]]

    def banner_uvs(points, normals, flat):
        across = points[:, 0]
        return atlas_uv("banner", 0.4 + across * 0.72,
                        0.05 + (points[:, 1] - bow(across) + 0.043) * 1.10)

    car.add(surface_patch(top, strip, -0.0008, 0.05), "Paint", uv=banner_uvs)

    arm_section = [(-0.006, 0.010), (0.006, 0.010), (0.005, 0.018), (-0.005, 0.018)]
    blade = [(-0.0022, 0.0005), (0.0022, 0.0005), (0.0050, 0.012), (-0.0050, 0.012)]
    for x, tip in ((0.30, 0.03), (-0.16, -0.40)):
        foot = -0.590 + 0.17 * x * x
        car.add(surface_sweep(top, [(x, foot), (tip, foot + 0.115)], arm_section, 0.05),
                "BlackPlastic", 40)
        car.add(surface_sweep(top, [(tip + 0.19, foot + 0.050), (tip - 0.19, foot + 0.150)],
                              blade, 0.05), "Rubber", 40)
        pivot = top(np.array([(x, foot - 0.005)]))[0]
        car.add(along_axis(lathe([(0.015, -0.01), (0.015, 0.016), (0.010, 0.021)], 16), pivot,
                           d.normal(pivot[None])[0]), "BlackPlastic", 40)


# The gloss black mask that joins the lamps and drops round the grille.
MASK = [(-0.815, 0.486), (-0.425, 0.476), (-0.330, 0.372), (0.330, 0.372), (0.425, 0.476),
        (0.815, 0.486), (0.815, 0.634), (-0.815, 0.634)]
GRILLE = [(-0.300, 0.392), (0.300, 0.392), (0.375, 0.478), (0.375, 0.614), (-0.375, 0.614),
          (-0.375, 0.478)]
HEAD_LAMP = [(0.425, 0.500), (0.795, 0.502), (0.800, 0.618), (0.405, 0.618)]
HEAD_UNITS = [(0.490, 0.566), (0.598, 0.566)]


def squared_rings(centre, profile, radius=0.32, stretch=1.0):
    """Rounded squares (half size, depth behind the nose) about a point."""
    rings = []
    for half, depth in profile:
        ring = oblong((-half, -half * stretch), (half, half * stretch), half * radius * 2, 3)
        rings.append([(centre[0] + a, centre[1] + depth, centre[2] + b) for a, b in ring])
    return rings


def add_square_lamp(car, solid, front):
    outline = rounded(HEAD_LAMP, 0.022)
    solid.cut(surface_solid(front, outline, 0.03, 0.095, 0.03, (0, 1, 0)), "BlackPlastic",
              "lamp", True)
    car.add(surface_patch(front, inset(outline, 0.0004), -0.001, 0.03), "LampLens", mirror=True)
    car.add(surface_band(front, inset(outline, -0.001), 0.008, -0.003, 0.03), "GlassFrit",
            mirror=True)
    seal = [(-0.0030, 0.0004), (0.0, 0.0022), (0.0030, 0.0004), (0.0030, -0.008),
            (-0.0030, -0.008)]
    car.add(surface_sweep(front, outline, seal, 0.03, closed=True), "BlackPlastic", 60,
            mirror=True)

    for unit_at in HEAD_UNITS:
        at = front(np.array([unit_at]))[0] + (0.0, 0.030, 0.0)
        half = 0.0415
        bowl = [(half * 0.42, 0.048), (half * 0.70, 0.040), (half * 0.90, 0.018), (half, 0.0),
                (half * 1.05, 0.0), (half * 1.05, 0.052)]
        car.add(loft(squared_rings(at, bowl), closed=True), "Chrome", 32, mirror=True)
        trim = [(half * 1.05, -0.005), (half * 1.15, -0.005), (half * 1.15, 0.05),
                (half * 1.05, 0.05)]
        car.add(loft(squared_rings(at, trim), closed=True), "Aluminium", 30, mirror=True)
        ahead = (0.0, -1.0, 0.0)
        emitter = [(0.027, -0.044), (0.025, -0.036), (0.002, -0.034)]
        car.add(along_axis(lathe(emitter, 20), at, ahead), "HeadLamp", 50, mirror=True)
        lens = [(0.032, -0.030), (0.031, -0.020), (0.024, -0.008), (0.013, -0.002),
                (0.002, 0.0)]
        car.add(along_axis(lathe(lens, 24), at, ahead), "LampLens", 60, mirror=True)
        fin = box((at[0] - half, at[1] + 0.004, at[2] - 0.0014),
                  (at[0] + half, at[1] + 0.012, at[2] + 0.0014))
        car.add(fin, "BlackPlastic", 30, mirror=True)

    # The outer cell: raked fins, and the running light round lamp and fins.
    fin = [(-0.0030, -0.012), (0.0030, -0.012), (0.0030, -0.075), (-0.0030, -0.075)]
    for x in np.linspace(0.668, 0.746, 4):
        car.add(surface_sweep(front, [(x - 0.010, 0.524), (x + 0.012, 0.608)], fin, 0.05),
                "Aluminium", 30, mirror=True)
    foot = [(-0.0040, -0.010), (0.0040, -0.010), (0.0040, -0.020), (-0.0040, -0.020)]
    path = smooth_path([(0.436, 0.513), (0.776, 0.515), (0.782, 0.606)], 0.02, 0.015)
    car.add(surface_sweep(front, path, foot, 0.02), "HeadLamp", 30, mirror=True)


def open_nose_c(car, solid, d, front):
    ahead = (0, 1, 0)
    edge = [(-0.0020, -0.003), (-0.0012, 0.0022), (0.0012, 0.0022), (0.0020, -0.003)]
    car.add(surface_sweep(front, rounded(MASK, 0.020), edge, 0.04, True), "BlackPlastic", 60)
    grille = rounded(GRILLE, 0.022)
    solid.cut(surface_solid(front, grille, 0.05, 0.12, 0.05, ahead), "DarkCavity", "grille")
    car.add(surface_patch(front, inset(grille, -0.003), 0.0, 0.07).moved((0, 0.075, 0)),
            "Grille", tile=0.045)
    surround = [(-0.013, 0.000), (-0.011, 0.006), (0.004, 0.006), (0.007, 0.001),
                (0.006, -0.05), (-0.013, -0.05)]
    car.add(surface_sweep(front, grille, surround, 0.03, True), "BlackPlastic", 35)
    # Upright blades that fan out from the foot of the grille.
    blade = [(-0.0060, -0.060), (0.0060, -0.060), (0.0060, -0.012), (0.0030, -0.004),
             (-0.0030, -0.004), (-0.0060, -0.012)]
    for x in np.linspace(-0.330, 0.330, 11):
        car.add(surface_sweep(front, [(x * 0.76, 0.396), (x, 0.610)], blade, 0.06),
                "CarbonFibre", 30, tile=CARBON_TILE)
    badge = front(np.array([(0.0, 0.560)]))[0]
    for size, low, high, material in ((0.030, -0.01, 0.006, "Steel"),
                                      (0.024, -0.01, 0.0085, "BlackPlastic")):
        disc = lathe([(size, low), (size, high - 0.002), (size - 0.002, high)], 6)
        car.add(along_axis(disc, badge, (0, -1, 0)), material, 25)

    add_square_lamp(car, solid, front)

    intake = rounded([(-0.585, 0.150), (0.585, 0.150), (0.585, 0.262), (0.530, 0.318),
                      (-0.530, 0.318), (-0.585, 0.262)], 0.022)
    solid.cut(surface_solid(front, intake, 0.05, 0.12, 0.05, ahead), "DarkCavity", "intake")
    car.add(surface_patch(front, inset(intake, -0.003), 0.0, 0.07).moved((0, 0.065, 0)),
            "Grille", tile=0.045)
    frame = [(-0.005, 0.003), (0.006, 0.003), (0.007, -0.004), (0.005, -0.03), (-0.005, -0.03)]
    car.add(surface_sweep(front, intake, frame, 0.04, True), "BlackPlastic", 40)
    fin = [(-0.006, -0.060), (0.006, -0.060), (0.006, -0.004), (-0.006, -0.004)]
    for x in (0.20, 0.41):
        car.add(surface_sweep(front, [(x, 0.152), (x, 0.316)], fin, 0.05), "CarbonFibre", 30,
                mirror=True, tile=CARBON_TILE)
    duct = rounded([(0.645, 0.150), (0.795, 0.150), (0.795, 0.318), (0.645, 0.318)], 0.022)
    solid.cut(surface_solid(front, duct, 0.05, 0.09, 0.05, ahead), "DarkCavity", "duct", True)
    car.add(surface_sweep(front, duct, frame, 0.03, True), "BlackPlastic", 40, mirror=True)
    slat = [(-0.004, -0.050), (0.004, -0.050), (0.004, -0.004), (-0.004, -0.004)]
    for z in (0.192, 0.234, 0.276):
        car.add(surface_sweep(front, [(0.647, z), (0.793, z)], slat, 0.05), "CarbonFibre", 30,
                mirror=True, tile=CARBON_TILE)
    fog = front(np.array([(0.715, 0.392)]))[0]
    ring = lathe([(0.034, -0.01), (0.034, 0.005), (0.027, 0.006), (0.024, -0.004)], 24)
    car.add(along_axis(ring, fog, d.normal(fog[None])[0]), "BlackPlastic", 35, mirror=True)
    glass = lathe([(0.024, -0.004), (0.022, 0.001), (0.012, 0.004), (0.002, 0.005)], 20)
    car.add(along_axis(glass, fog, d.normal(fog[None])[0]), "Chrome", 60, mirror=True)
    eye = front(np.array([(-0.50, 0.395)]))[0]
    add_tow_eye(car, eye - (0, 0.012, 0), (0, -1, 0))


def open_bonnet_c(car, solid, d, top):
    """Two large extractors in the raised centre, louvres over the wheels."""
    vent = rounded([(0.095, -1.760), (0.475, -1.700), (0.475, -1.330), (0.095, -1.390)], 0.030)
    add_vent(car, solid, top, vent, 6, True, depth=0.075, tilt=0.036)
    lip = [(-0.010, -0.002), (-0.006, 0.009), (0.003, 0.008), (0.004, -0.012)]
    car.add(surface_sweep(top, vent, lip, 0.03, True), "CarbonFibre", 40, mirror=True,
            tile=CARBON_TILE)
    around = inset(vent, -0.022)
    add_studs(car, top, resampled(around, 0.125, True), 0.0042)
    louvre = oblong((0.690, -1.560), (0.795, -1.190), 0.018)
    add_vent(car, solid, top, louvre, 7, True, depth=0.045, tilt=0.028)
    car.add(surface_sweep(top, louvre, lip, 0.03, True), "BlackPlastic", 40, mirror=True)


TAIL_LAMP = [(0.475, 0.655), (0.812, 0.655), (0.812, 0.772), (0.520, 0.772)]


def open_tail_c(car, solid, d, rear):
    outline = rounded(TAIL_LAMP, 0.018)
    solid.cut(surface_solid(rear, outline, 0.03, 0.055, 0.03), "BlackPlastic", "tail lamp",
              True)
    car.add(surface_patch(rear, inset(outline, 0.0004), -0.001, 0.03), "TailLens", mirror=True)
    seal = [(-0.0040, 0.0), (0.0, 0.0030), (0.0040, 0.0), (0.0040, -0.008), (-0.0040, -0.008)]
    car.add(surface_sweep(rear, outline, seal, 0.03, closed=True), "BlackPlastic", 60,
            mirror=True)
    # Three hooked light bars, one inside the other, over dark shelves.
    light = [(-0.0050, -0.012), (0.0050, -0.012), (0.0050, -0.024), (-0.0050, -0.024)]
    shelf = [(-0.0070, -0.0245), (0.0070, -0.0245), (0.0070, -0.055), (-0.0070, -0.055)]
    for k in range(3):
        drop, end = 0.758 - 0.030 * k, 0.798 - 0.032 * k
        hook = smooth_path([(0.527 - 0.0115 * k, drop), (end, drop), (end, 0.669)], 0.02, 0.014)
        for section, material in ((light, "BrakeLamp"), (shelf, "Aluminium")):
            car.add(surface_sweep(rear, hook, section, 0.024), material, 30, mirror=True)

    outlet = rounded([(0.595, 0.330), (0.800, 0.330), (0.800, 0.505), (0.595, 0.505)], 0.022)
    add_vent(car, solid, rear, outlet, 5, True, depth=0.05, tilt=0.016)
    mesh = oblong((-0.42, 0.395), (0.42, 0.515), 0.020)
    solid.cut(surface_solid(rear, mesh, 0.05, 0.05, 0.045), "DarkCavity", "tail mesh")
    car.add(surface_patch(rear, inset(mesh, -0.003), -0.022, 0.06), "Grille", tile=0.045)
    frame = [(-0.005, 0.003), (0.006, 0.003), (0.007, -0.004), (0.005, -0.02), (-0.005, -0.02)]
    car.add(surface_sweep(rear, mesh, frame, 0.04, True), "BlackPlastic", 40)

    tunnel = [(1.62, -0.05), (2.7, -0.05), (2.7, 0.42), (2.10, 0.300), (1.62, 0.085)]
    prism = loft([[(x, y, z) for y, z in tunnel] for x in (-0.62, 0.62)])
    solid.cut(prism, "ArchLiner", "diffuser")
    car.add(box((-0.055, 2.165, 0.315), (0.055, 2.232, 0.385), 0.008), "BlackPlastic", 35)
    for row in range(4):
        for column in range(6):
            x, z = -0.0375 + column * 0.015, 0.328 + row * 0.0145
            car.add(box((x - 0.0055, 2.231, z - 0.005), (x + 0.0055, 2.235, z + 0.005)),
                    "BrakeLamp", 30)
    eye = rear(np.array([(-0.50, 0.555)]))[0]
    add_tow_eye(car, eye + (0, 0.012, 0), (0, 1, 0))


def open_flanks_c(car, solid, d, side):
    """The side exits: twin pipes in a heat-shielded slot ahead of each rear
    wheel. Answers with the left pipes' mouths."""
    slot = rounded([(0.400, 0.158), (0.760, 0.158), (0.760, 0.268), (0.435, 0.268)], 0.022)
    solid.cut(surface_solid(side, slot, 0.05, 0.10, 0.05, (-1, 0, 0)), "DarkCavity", "exhaust",
              True)
    shield = [(-0.016, 0.0005), (-0.016, 0.0030), (0.003, 0.0030), (0.005, -0.004),
              (0.005, -0.03), (0.003, -0.03)]
    car.add(surface_sweep(side, slot, shield, 0.03, True), "Aluminium", 35, mirror=True)
    pipe = lathe([(0.037, -0.13), (0.037, 0.030), (0.041, 0.034), (0.041, 0.040),
                  (0.036, 0.041), (0.033, 0.030), (0.033, -0.10)], 20)
    plug = lathe([(0.034, -0.05), (0.002, -0.05)], 20)
    mouths = []
    for y in (0.515, 0.640):
        at = side(np.array([(y, 0.213)]))[0]
        out = unit((1.0, 0.34, 0.0))
        car.add(along_axis(pipe, at, out), "HotMetal", 38, mirror=True)
        car.add(along_axis(plug, at, out), "DarkCavity", 40, mirror=True)
        mouths.append(tuple(at + out * 0.041))
    return mouths


def cut_gap(solid, view, path, closed=False, mirror=False, label="gap"):
    """A panel gap. The panels here are so nearly flat that it can be cut in
    longer pieces than the shared one, which this stands in for."""
    solid.cut(surface_sweep(view, path, GAP, 0.055, closed), "DarkCavity", label, mirror)


def cut_panels_c(car, solid, d, side, top, front, rear):
    door = rounded([(-0.660, 0.300), (0.655, 0.300), (0.655, 0.910), (-0.500, 0.910),
                    (-0.660, 0.858)], 0.035)
    cut_gap(solid, side, door, True, True, "door")
    bonnet = [(0.700, -0.640), (0.632, -0.80), (0.622, -1.30), (0.610, -2.02), (0.560, -2.135),
              (0.0, -2.170), (-0.560, -2.135), (-0.610, -2.02), (-0.622, -1.30),
              (-0.632, -0.80), (-0.700, -0.640)]
    cut_gap(solid, top, smooth_path(bonnet, 0.03, 0.06), label="bonnet")
    boot = [(0.650, 2.120), (0.640, 1.66), (0.600, 1.615), (0.0, 1.640), (-0.600, 1.615),
            (-0.640, 1.66), (-0.650, 2.120)]
    cut_gap(solid, top, smooth_path(boot, 0.03, 0.05), label="boot")
    cut_gap(solid, rear, smooth_path([(0.80, 0.622), (0.0, 0.622), (-0.80, 0.622)], 0.03, 0.05),
            label="tail bumper")
    cut_gap(solid, front, smooth_path([(0.415, 0.440), (0.800, 0.440)], 0.03, 0.05),
            mirror=True, label="nose bumper")
    cut_gap(solid, side, smooth_path([(-1.905, 0.300), (-1.920, 0.735)], 0.03, 0.05),
            mirror=True, label="nose seam")
    cut_gap(solid, side, smooth_path([(1.905, 0.300), (1.920, 0.790)], 0.03, 0.05),
            mirror=True, label="tail seam")

    handle = oblong((0.440, 0.852), (0.610, 0.886), 0.012)
    solid.cut(surface_solid(side, handle, 0.02, 0.022, 0.05), "BlackPlastic", "handle", True)
    grip = [(-0.007, -0.006), (0.007, -0.006), (0.006, 0.003), (-0.006, 0.003)]
    car.add(surface_sweep(side, [(0.465, 0.869), (0.585, 0.869)], grip, 0.04), "Aluminium", 40,
            mirror=True)

    # Fuel and air couplings in the rear quarter, jack point in the sill.
    for y, radius, material in ((1.500, 0.036, "Aluminium"),):
        place = top(np.array([(0.745, y)]))[0]
        cap = [(radius * 1.35, -0.004), (radius * 1.35, 0.003), (radius * 1.2, 0.005),
               (radius, 0.005), (radius, 0.013), (radius * 0.8, 0.015), (radius * 0.4, 0.015),
               (radius * 0.35, 0.010)]
        car.add(along_axis(lathe(cap, 28), place, d.normal(place[None])[0]), material, 30,
                mirror=True)
    jack = side(np.array([(-0.60, 0.215)]))[0]
    car.add(along_axis(lathe([(0.026, -0.01), (0.026, 0.006), (0.018, 0.007), (0.016, -0.008)],
                             20), jack, (1, 0, 0)), "Steel", 30, mirror=True)

    pin = [(0.019, -0.002), (0.019, 0.0018), (0.016, 0.003), (0.006, 0.003), (0.0055, 0.010),
           (0.004, 0.012)]
    for x, y in ((0.440, -2.060), (0.500, -0.780), (0.540, 2.060)):
        place = top(np.array([(x, y)]))[0]
        normal = d.normal(place[None])[0]
        car.add(along_axis(lathe(pin, 12), place, normal), "Steel", 30, mirror=True)
        clip = tube([place + normal * 0.0075 + np.array(o) for o in
                     ((-0.013, 0, 0), (0.0, 0.004, 0), (0.026, 0.004, 0), (0.030, 0, 0),
                      (0.026, -0.004, 0), (-0.013, -0.003, 0))], 0.0012, 5)
        car.add(clip, "TowRed", 60, mirror=True)
    add_studs(car, side, [(-1.955, 0.42), (-1.960, 0.62), (1.955, 0.42), (1.960, 0.62)], 0.0045)
    add_studs(car, front, [(0.42, 0.355), (0.615, 0.372), (0.0, 0.355)], 0.0045)


def add_floor_c(car, d, front, side):
    """The splitter and its fences, dive planes, skirts and diffuser."""
    xs = np.linspace(-0.90, 0.90, 25)
    lead = [(x, -2.408 + 0.055 * abs(x / 0.9) ** 3) for x in xs]
    outline = [(-0.990, -1.84), (-0.990, -2.315)] + lead + [(0.990, -2.315), (0.990, -1.84)]
    blade = plate(rounded(outline, 0.025, 3), 0.018, ((0, 0, 0.078), (1, 0, 0), (0, 1, 0)), 0.005)
    car.add(blade, "CarbonFibre", 35, tile=CARBON_TILE)
    fence = rounded([(-2.330, 0.082), (-1.845, 0.082), (-1.845, 0.235), (-2.120, 0.215)], 0.02)
    car.add(plate(fence, 0.008, ((0.986, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre",
            30, tile=CARBON_TILE, mirror=True)
    # An accent strip along the splitter's edge.
    strip = [[(x, y + a, 0.078 + b) for a, b in ((0.004, -0.007), (-0.003, -0.006),
                                                 (-0.003, 0.006), (0.004, 0.007))]
             for x, y in lead]
    car.add(loft(strip), "Paint", 40, uv=swatch_uvs("accent"))
    for x in (0.30, 0.62):
        anchor = front(np.array([(x, 0.335)]))[0]
        car.add(tube([(x, anchor[1] - 0.095, 0.086), anchor + (0, 0.01, 0)], 0.0048, 8),
                "Steel", mirror=True)
        foot = lathe([(0.012, -0.002), (0.012, 0.006), (0.007, 0.012)], 12)
        car.add(along_axis(foot, (x, anchor[1] - 0.095, 0.086), (0, 0, 1)), "Aluminium", 30,
                mirror=True)

    for path, reach in (([(-2.085, 0.375), (-1.895, 0.415)], 0.115),
                        ([(-2.080, 0.500), (-1.895, 0.530)], 0.085)):
        points = side(resampled(path, 0.025))
        rings = []
        for t, p in zip(np.linspace(0.0, 1.0, len(points)), points):
            span = np.array([reach * (0.62 + 0.38 * t), 0.0, 0.004])
            inner = p - (0.02, 0, 0)
            tip = p + span
            rings.append([inner, tip, tip + (0.004, 0, 0.0), tip + (0.004, 0, 0.034),
                          tip + (0.0, 0, 0.034), tip + (0, 0, 0.005), inner + (0, 0, 0.005)])
        car.add(loft(rings), "CarbonFibre", 30, tile=CARBON_TILE, mirror=True)

    # Skirts: a wide shelf between the flares under the exhausts.
    rings = []
    for y in np.linspace(-0.845, 0.845, 9):
        rings.append([(0.74, y, 0.072), (0.968, y, 0.072), (0.980, y, 0.080), (0.980, y, 0.098),
                      (0.968, y, 0.108), (0.900, y, 0.118), (0.862, y, 0.150), (0.74, y, 0.150)])
    car.add(loft(rings), "CarbonFibre", 30, tile=CARBON_TILE, mirror=True)
    kick = rounded([(0.42, 0.095), (0.850, 0.095), (0.850, 0.225), (0.760, 0.190)], 0.02)
    car.add(plate(kick, 0.008, ((0.972, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre", 30,
            tile=CARBON_TILE, mirror=True)
    car.add(plate([(-0.76, -1.85), (0.76, -1.85), (0.76, 1.70), (-0.76, 1.70)], 0.012,
                  ((0, 0, 0.076), (1, 0, 0), (0, 1, 0))), "BlackPlastic", 30)

    ramp = [(1.62, 0.070), (1.85, 0.120), (2.10, 0.205), (2.34, 0.305)]
    rings = [[(-0.86, y, z), (0.86, y, z), (0.86, y, z + 0.010), (-0.86, y, z + 0.010)]
             for y, z in ramp]
    car.add(loft(rings), "CarbonFibre", 40, tile=CARBON_TILE)
    strake = rounded([(1.70, 0.075), (2.36, 0.095), (2.36, 0.308), (2.10, 0.203),
                      (1.85, 0.118)], 0.012, 2)
    for x in (0.0, 0.29, 0.58, 0.855):
        car.add(plate(strake, 0.008, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), 0.002), "CarbonFibre",
                30, tile=CARBON_TILE, mirror=x > 0.0)


def add_wing_c(car, d, top):
    """A straight two-element wing on tall upright stands, square end plates."""
    y, z, half = 1.985, 1.235, 0.900
    for section, (dy, dz), pitch in (
            (airfoil(0.300, 0.110, -0.070), (0.0, 0.0), 6.0),
            (airfoil(0.115, 0.110, -0.060), (0.292, 0.052), 26.0)):
        c, s = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
        rings = [[(x, y + dy + a * c - b * s, z + dz + a * s + b * c) for a, b in section]
                 for x in np.linspace(-half, half, 9)]
        car.add(loft(rings), "CarbonFibre", 50, tile=CARBON_TILE)
    gurney = box((-half, y + 0.392, z + 0.098), (half, y + 0.396, z + 0.120))
    car.add(gurney, "BlackPlastic", 30)

    outline = rounded([(y - 0.075, z - 0.185), (y + 0.330, z - 0.185), (y + 0.435, z - 0.085),
                       (y + 0.435, z + 0.140), (y - 0.020, z + 0.140), (y - 0.075, z + 0.070)],
                      0.022, 4)

    def plate_uvs(points, normals, flat):
        outside = flat[:, 0] > 0
        turn = np.where(outside, points[:, 1], 2.0 * y + 0.360 - points[:, 1])
        across = np.where(outside, 0.0, 0.4) + 0.012 + (turn - y + 0.075) * 0.74
        return atlas_uv("plate", across, (points[:, 2] - z + 0.190) * 0.94)

    end = plate(outline, 0.012, ((half + 0.005, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003)
    car.add(end, "Paint", 30, uv=plate_uvs, mirror=True)
    foot = rounded([(y - 0.02, z - 0.235), (y + 0.36, z - 0.235), (y + 0.36, z - 0.187),
                    (y - 0.02, z - 0.187)], 0.01, 2)
    car.add(plate(foot, 0.030, ((half + 0.005, 0, 0), (0, 1, 0), (0, 0, 1)), 0.004),
            "CarbonFibre", 30, tile=CARBON_TILE, mirror=True)
    for dy, dz in ((0.03, 0.005), (0.20, 0.020), (0.335, 0.070)):
        bolt = lathe([(0.009, -0.010), (0.009, 0.010), (0.006, 0.012)], 10)
        car.add(bolt.moved((half + 0.004, y + dy, z + dz)), "Steel", 30, mirror=True)

    x = 0.430
    deck = float(top(np.array([(x, 1.95)]))[0][2])
    legs = (
        [(1.790, deck - 0.02), (1.900, deck - 0.02), (2.095, z - 0.004), (2.020, z - 0.002)],
        [(2.055, deck - 0.02), (2.125, deck - 0.02), (2.185, z + 0.010), (2.110, z + 0.002)],
        [(1.955, deck + 0.075), (2.085, deck + 0.055), (2.090, deck + 0.090),
         (1.980, deck + 0.110)],
    )
    for leg in legs:
        car.add(plate(rounded(leg, 0.008, 2), 0.013, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), 0.003),
                "CarbonFibre", 30, mirror=True, tile=CARBON_TILE)
    for low, high in ((1.780, 1.915), (2.045, 2.135)):
        base = oblong((x - 0.040, low), (x + 0.040, high), 0.012)
        car.add(surface_solid(top, base, 0.008, 0.004, 0.06), "Aluminium", 30, mirror=True)
        for sx in (-0.026, 0.026):
            add_studs(car, top, [(x + sx, low + 0.018), (x + sx, high - 0.018)], 0.0050, 0.008)
    brace = [(x - 0.17, 1.80, deck + 0.004), (x - 0.006, 2.04, z - 0.055)]
    car.add(tube(brace, 0.0075, 8), "Steel", 60, mirror=True)


def furnish_c(car, d, top):
    """Cabin, driver, cage and what stands on the roof."""
    dash = []
    for x in np.linspace(-0.70, 0.70, 15):
        brow = 0.040 * bump(0.33, 0.20, x)
        dash.append([(x, -0.60, 0.42), (x, -0.60, 0.86), (x, -0.42, 0.885),
                     (x, -0.27, 0.880 + brow), (x, -0.245, 0.858 + brow), (x, -0.27, 0.72),
                     (x, -0.34, 0.58), (x, -0.42, 0.42)])
    car.add(loft(dash), "InteriorDark", 45)
    car.add(box((0.23, -0.262, 0.790), (0.43, -0.246, 0.890), 0.006), "BlackPlastic", 30)
    car.add(box((0.243, -0.2465, 0.802), (0.417, -0.2455, 0.878)), "DashScreen", 30)
    car.add(box((-0.10, -0.42, 0.13), (0.09, 0.30, 0.45), 0.03), "CarbonFibre", 40,
            tile=CARBON_TILE)
    for row in range(4):
        for column in range(4):
            low = np.array([-0.075 + column * 0.040, -0.24 + row * 0.05, 0.45])
            car.add(box(low, low + (0.024, 0.024, 0.015), 0.003),
                    ("Belt", "Aluminium", "CageWhite")[(row + 2 * column) % 3], 30)
    lever = tube([(0.0, 0.18, 0.44), (0.02, 0.17, 0.62)], 0.009, 8)
    car.add(lever, "Steel", 60)
    car.add(ellipsoid((0.022, 0.169, 0.64), (0.021, 0.021, 0.026), 14, 10), "BlackPlastic", 60)
    add_driver(car, 0.35, (0.36, 0.26), 1.005)
    add_roll_cage(car, d, 0.72, {
        "pillar": [(-0.44, 0.30), (-0.40, 0.84), (-0.265, 1.02), (-0.06, 1.165), (0.35, 1.185),
                   (0.72, 1.18)]})

    # Hatch with a box scoop, aerials and the lit position panel.
    hatch = oblong((-0.200, 0.055), (0.200, 0.330), 0.030)
    car.add(surface_solid(top, hatch, 0.007, 0.004, 0.06), "CarbonFibre", 35, tile=CARBON_TILE)
    add_studs(car, top, [(0.180, 0.08), (0.180, 0.305), (0.06, 0.312)], 0.0042, 0.007)
    scoop = []
    for y, width, height in ((0.095, 0.150, 0.056), (0.115, 0.156, 0.062), (0.20, 0.150, 0.058),
                             (0.29, 0.135, 0.022), (0.31, 0.130, 0.008)):
        base = float(top(np.array([(0.0, y)]))[0][2])
        ring = rounded([(-width, 0.0), (width, 0.0), (width * 0.92, height + 0.008),
                        (-width * 0.92, height + 0.008)], 0.014, 3)
        scoop.append([(a, y, base + b) for a, b in ring])
    car.add(loft(scoop), "Paint", 40, uv=swatch_uvs("base"))
    base = float(top(np.array([(0.0, 0.095)]))[0][2])
    for sign in (1.0, -1.0):
        mouth = [(sign * 0.072 + a, 0.0935, base + b)
                 for a, b in oblong((-0.060, 0.013), (0.060, 0.054), 0.010)]
        car.add(fan(mouth, (0, -1, 0)), "DarkCavity")
    crown = float(top(np.array([(0.0, 0.92)]))[0][2])
    for x, y, height in ((0.0, 0.92, 0.062), (0.30, 0.94, 0.045)):
        fin = rounded([(y - 0.06, crown - 0.02), (y + 0.06, crown - 0.02),
                       (y + 0.045, crown + height), (y + 0.012, crown + height)], 0.012, 3)
        car.add(plate(fin, 0.012, ((x, 0, 0), (0, 1, 0), (0, 0, 1)), 0.004), "BlackPlastic", 40)
    whip = tube([(-0.30, 0.90, crown - 0.02), (-0.30, 0.945, crown + 0.11),
                 (-0.30, 1.01, crown + 0.24)], np.array([0.003, 0.002, 0.0012]), 6)
    car.add(whip, "Rubber", 60)


# --- Wheels -------------------------------------------------------------------------


def without(assembly, material):
    """The assembly less the pieces of one material."""
    kept = Assembly()
    first, base = 0, 0
    for verts, faces, normals, uvs in zip(assembly.verts, assembly.faces, assembly.normals,
                                          assembly.uvs):
        name = assembly.materials[first]
        if name != material:
            kept.verts.append(verts)
            kept.faces.append(faces - base + kept.count)
            kept.normals.append(normals)
            kept.uvs.append(uvs)
            kept.materials += [name] * len(faces)
            kept.count += len(verts)
        first += len(faces)
        base += len(verts)
    return kept


def build_wheel_c(design):
    """What spins: the shared slick, brake and nut under a three-piece rim, a
    polished dish with a ring of bolts round eight broad waisted blades."""
    wheel = without(build_wheel(design), "Rim")
    dish = [(0.2385, 0.131), (0.216, 0.110), (0.212, 0.0), (0.234, -0.136),
            (0.209, -0.104), (0.203, 0.02), (0.205, 0.060), (0.2075, 0.095), (0.213, 0.118),
            (0.231, 0.138)]
    wheel.add(lathe(dish, 44, closed=True), "Aluminium", 40)
    ring = lathe([(0.2065, 0.074), (0.204, 0.077), (0.184, 0.077), (0.181, 0.073),
                  (0.181, 0.058)], 44, caps=False)
    wheel.add(ring, "Rim", 32)

    def polar(r, a, x):
        return np.array([x, r * math.sin(a), r * math.cos(a)])

    for k in range(16):
        bolt = lathe([(0.0056, 0.074), (0.0050, 0.0825)], 6)
        a = (k + 0.5) * TAU / 16
        wheel.add(bolt.moved(polar(0.1945, a, 0.0)), "Steel", 25)
    for k in range(8):
        angle = k * TAU / 8
        across = np.array([0.0, math.cos(angle), -math.sin(angle)])
        rings = []
        for r, x, width, depth in ((0.044, 0.078, 0.034, 0.034), (0.070, 0.080, 0.038, 0.032),
                                   (0.105, 0.077, 0.034, 0.027), (0.140, 0.073, 0.034, 0.023),
                                   (0.170, 0.069, 0.044, 0.019), (0.186, 0.067, 0.060, 0.017)):
            place, w, t = polar(r, angle, x), width * 0.5, depth * 0.5
            corners = [(w, -t), (w, t - 0.004), (w - 0.004, t), (w * 0.42, t),
                       (w * 0.30, t - 0.005), (-w * 0.30, t - 0.005), (-w * 0.42, t),
                       (0.004 - w, t), (-w, t - 0.004), (-w, -t)]
            rings.append([place + across * s + np.array([h, 0.0, 0.0]) for s, h in corners])
        wheel.add(loft(rings), "Rim", 30)
    wheel.add(lathe([(0.066, 0.040), (0.066, 0.094), (0.062, 0.098), (0.044, 0.098),
                     (0.044, 0.060)], 28), "Rim", 32)
    wheel.add(along_axis(lathe([(0.0055, -0.02), (0.0055, 0.022), (0.003, 0.024)], 8),
                         polar(0.222, 0.35, 0.112), (1, -0.1, -0.3)), "Rubber", 40)
    return wheel


# --- Liveries -----------------------------------------------------------------------

DOOR = (-0.045, 0.600)
NOSE_NAME, TAIL_NAME = 0.674, 0.713
# Just under the pressed line along the flanks, where side graphics end.
CREASE = 0.812
# Where the graphics on top end, short of the boot's lip.
LID_END = 2.080


def painted_sides(view):
    return view.name in ("left", "right", "top", "front", "rear")


def number_c(view, livery, ground, ink, edge=None, roof=None, slant=0.0):
    """The number on doors, bonnet and roof."""
    number = str(livery.number)
    stretch = 0.78 if len(number) < 3 else 0.66
    if view.name == "top":
        view.text(number, (0.0, 0.62), 0.25, roof if roof is not None else ink, 1.35,
                  stretch=stretch)
        centre, height = (0.0, -1.045), 0.270
    elif view.name in SIDES:
        centre, height = (DOOR[0] * SIDES[view.name], DOOR[1]), 0.350
    else:
        return
    width = height * (0.92 if len(number) < 3 else 1.12)
    if ground is not None:
        if edge is not None:
            view.panel(centre, (width + 0.026, height + 0.026), 0.030, edge, slant)
        view.panel(centre, (width, height), 0.020, ground, slant)
    view.text(number, centre, height * 0.74, ink, 1.40, stretch=stretch, slant=slant)


def nose_mask(view):
    """Gloss black about the lamps and the grille, up to its raised edge."""
    if view.name != "front":
        return
    corners = rounded(MASK, 0.020)
    inside = np.zeros(view.a.shape, dtype=bool)
    distance = np.full(view.a.shape, 9.0)
    for (x0, z0), (x1, z1) in zip(corners, np.roll(corners, -1, axis=0)):
        distance = np.minimum(distance, segment_distance(view.a, view.b,
                                                         [((x0, z0), (x1, z1 + 1e-9))]))
        if abs(z1 - z0) > 1e-12:
            crosses = (z0 > view.b) != (z1 > view.b)
            inside ^= crosses & (view.a < (x1 - x0) * (view.b - z0) / (z1 - z0) + x0)
    view.fill(np.where(inside, -distance, distance), srgb("060608"))


def nose_name(view, text, colour, height=0.046, **options):
    if view.name == "front":
        view.text(text, (0.0, NOSE_NAME), height, colour, **options)


def tail_name(view, text, colour, height=0.052, **options):
    if view.name == "rear":
        view.text(text, (0.0, TAIL_NAME), height, colour, **options)


def partners(view, names, colour, first=0.700):
    """Small partner names behind the front flare, on the door."""
    for row, name in enumerate(names):
        side_text(view, name, -0.440, first - row * 0.056, 0.036, colour, weight=1.6,
                  stretch=0.80)


def banner(view, text, ground, ink, height=0.056):
    if view.name == "banner":
        view.colour[:] = ground
        view.text(text, (0.4, 0.05), height, ink, 1.25, stretch=0.75)


def plate_name(view, text, below, ground, ink, line):
    if view.name != "plate":
        return
    view.colour[:] = ground
    for centre in (0.2, 0.6):
        view.text(text, (centre, 0.180), 0.056, ink, 1.3, stretch=min(0.92, 6.3 / len(text)))
        view.fill(np.abs(view.b - 0.128) - 0.003, line)
        view.text(below, (centre, 0.088), 0.028, ink, 1.1)


def paint_corvane(view, livery):
    """Burnt orange over graphite, the two torn apart by raked slashes."""
    graphite, cream = srgb("1C1E22"), srgb("F3E9D6")
    orange = srgb(livery.base)
    if painted_sides(view):
        along = view.y + 0.55 * (view.z - 0.5)
        waist = view.z - 0.415 - 0.040 * view.y
        view.fill(waist, graphite)
        if view.name in SIDES:
            above = view.z - CREASE
            for start, width in ((0.72, 0.050), (0.84, 0.030), (0.92, 0.014)):
                slash = np.maximum(start - along, along - start - width)
                view.fill(np.maximum(slash, above), graphite)
        view.fill(np.abs(waist - 0.022) - 0.006, cream)
    if view.name == "top":
        # The tail's graphite stops short of the edges the side views paint.
        reach = np.abs(view.x) - 0.49 - 0.20 * smoothstep(1.44, 1.56, view.y)
        tail = np.maximum(reach, np.abs(view.y - 1.50) - 0.60)
        view.fill(tail - 0.013, cream)
        view.fill(tail, graphite)
    if view.name in ("top", "front"):
        spine = np.abs(view.x) - 0.075
        ahead = view.y + 0.70 if view.name == "top" else 0.60 - view.z
        view.fill(np.maximum(spine, ahead), graphite)
        view.fill(np.maximum(np.abs(np.abs(view.x) - 0.092) - 0.005, ahead), cream)
    nose_mask(view)
    lower_black(view, 0.155)
    number_c(view, livery, cream, graphite, graphite, roof=cream)
    side_text(view, "CORVANE", 1.40, 0.866, 0.040, cream, weight=1.3, stretch=1.25)
    side_text(view, "HALDRIX TOOLS", 0.0, 0.352, 0.052, cream, weight=1.2)
    side_text(view, "OSTREL", 2.030, 0.700, 0.026, orange, weight=1.2, stretch=0.8)
    partners(view, ("ARDOLIN", "TORVANE", "KARDINE"), graphite)
    if view.name == "front":
        view.panel((0.0, NOSE_NAME), (0.36, 0.050), 0.008, graphite)
    nose_name(view, "CORVANE", cream, 0.034, weight=1.3, stretch=1.1)
    tail_name(view, "CORVANE RACING", cream, 0.050, weight=1.2, stretch=0.95)
    banner(view, "CORVANE RACING", graphite, cream)
    plate_name(view, "HALDRIX", "BUILT TO LAST", graphite, cream, orange)


def paint_verdane(view, livery):
    """Bright green broken into darker facets, white and lime edges."""
    deep, lime = srgb("04331B"), srgb(livery.accent)
    mid = srgb("0B7A3B")
    if painted_sides(view):
        # The flank graphics end in one line, which falls to the nose's mask.
        limit = view.z - CREASE + 0.106 *(1.0 - smoothstep(-2.05, -1.40, view.y))

        def graphic(distance, colour):
            view.fill(np.maximum(distance, limit), colour)

        if view.name != "top":
            up = view.z - 0.5
            for k, start in enumerate((0.48, 0.94, 1.40, 1.86)):
                first = start - 1.15 * up - view.y
                second = view.y - 0.75 * up - start - 0.30
                graphic(np.maximum(first, second), deep if k % 2 else mid)
            edge = view.y + 1.15 * up - 0.48
            graphic(np.abs(edge + 0.030) - 0.012, WHITE)
            graphic(np.abs(edge + 0.066) - 0.006, lime)
            graphic(1.80 - view.y - 0.75 * up, deep)
            nose = view.y + 1.90 - 0.55 * up
            graphic(nose, deep)
            graphic(np.abs(nose - 0.030) - 0.010, WHITE)
            graphic(view.z - 0.300, deep)
            graphic(np.abs(view.z - 0.308) - 0.005, lime)
        else:
            # A dark arrow on the bonnet, its shaft running back over the roof.
            head = np.maximum(np.abs(view.x) * 1.5 - view.y - 1.98, view.y + 0.66)
            head = np.maximum(head, np.abs(view.x) - 0.545)
            shaft = np.maximum(np.abs(view.x) - 0.200, -0.70 - view.y)
            shaft = np.maximum(shaft, view.y - LID_END)
            arrow = np.minimum(head, shaft)
            view.fill(arrow - 0.014, lime)
            view.fill(arrow, deep)
    nose_mask(view)
    lower_black(view, 0.155)
    number_c(view, livery, None, WHITE, slant=0.16)
    side_text(view, "VERDANE", 1.40, 0.866, 0.040, WHITE, weight=1.25, slant=0.18, stretch=1.25)
    side_text(view, "ARDOLIN ENERGY", 0.0, 0.356, 0.050, WHITE, weight=1.15, slant=0.18)
    partners(view, ("QUENBY", "TORVANE", "OSTREL"), WHITE)
    nose_name(view, "VERDANE", WHITE, 0.040, weight=1.25, slant=0.18, stretch=1.1)
    tail_name(view, "VERDANE SPORT", lime, 0.050, weight=1.2, slant=0.18, stretch=0.95)
    banner(view, "VERDANE SPORT", deep, lime)
    plate_name(view, "ARDOLIN", "CLEAN ENERGY", srgb(livery.base), WHITE, lime)


RIBBON = ("5B2A86", "C2185B", "F0641E", "F6B21A", "0E9AA0")


def paint_lumarc(view, livery):
    """Pearl white, five coloured ribbons folding from nose to tail."""
    ink = srgb("17181C")
    if painted_sides(view):
        fold = 0.20 * smoothstep(0.25, 1.05, view.y) - 0.145 * smoothstep(-1.55, -0.75, view.y)
        if view.name in ("left", "right", "rear"):
            path = view.z - 0.585 - fold
        else:
            path = np.full_like(view.a, 9.0)
        for k, code in enumerate(RIBBON):
            view.fill(np.abs(path + 0.036 * (k - 2)) - 0.0155, srgb(code))
        if view.name in ("top", "front"):
            lean = 0.23 + 0.17 * smoothstep(-0.9, 1.7, view.y)
            for k, code in enumerate(RIBBON):
                stripe = np.abs(view.x + lean - 0.036 * (k - 2) - 0.10) - 0.0155
                if view.name == "front":
                    stripe = np.maximum(stripe, 0.60 - view.z)
                else:
                    stripe = np.maximum(stripe, view.y - LID_END)
                view.fill(stripe, srgb(code))
    if view.name == "rear":
        view.panel((0.0, TAIL_NAME + 0.012), (1.06, 0.146), 0.004, srgb(livery.base))
    nose_mask(view)
    lower_black(view, 0.170, ink)
    if view.name in SIDES:
        view.fill(np.where(np.abs(view.y) < 0.82, view.z - 0.288, 9.0), ink)
    number_c(view, livery, ink, WHITE, WHITE, roof=ink)
    side_text(view, "LUMARC", 1.40, 0.866, 0.040, ink, weight=1.2, stretch=1.35)
    partners(view, ("SOLVINE", "TORVANE", "QUENBY"), ink, 0.790)
    if view.name == "front":
        view.panel((0.0, NOSE_NAME), (0.38, 0.060), 0.010, srgb(livery.base))
    nose_name(view, "LUMARC", ink, 0.038, weight=1.2, stretch=1.2)
    tail_name(view, "LUMARC MOTORSPORT", ink, 0.046, weight=1.15, stretch=0.88)
    banner(view, "LUMARC MOTORSPORT", ink, WHITE, 0.050)
    plate_name(view, "SOLVINE", "PRECISION OPTICS", WHITE, ink, srgb(RIBBON[2]))


def paint_marisol(view, livery):
    """Warm yellow over deep claret, parted by a white coachline."""
    claret, white = srgb(livery.accent), WHITE
    if painted_sides(view):
        if view.name == "top":
            band = np.abs(view.x) - 0.200 - 0.025 * (view.y + 2.2)
            band = np.maximum(band, np.abs(view.y) - LID_END)
            view.fill(band, claret)
            view.fill(np.abs(band - 0.020) - 0.007, white)
        else:
            line = view.z - 0.485 - 0.075 * smoothstep(0.55, 1.05, view.y)
            view.fill(line, claret)
            view.fill(np.abs(line - 0.013) - 0.007, white)
        if view.name == "rear":
            view.panel((0.0, TAIL_NAME), (0.80, 0.082), 0.010, claret)
        if view.name == "front":
            view.panel((0.0, NOSE_NAME), (0.38, 0.056), 0.010, claret)
    nose_mask(view)
    lower_black(view, 0.155)
    if view.name in SIDES or view.name == "top":
        side = view.name in SIDES
        cx = DOOR[0] * SIDES[view.name] if side else 0.0
        cy, size = (0.600, 0.196) if side else (-1.045, 0.150)
        ring = np.maximum(np.abs(view.a - cx), np.abs(view.b - cy))
        diamond = np.hypot(view.a - cx, view.b - cy) * 0.55 + ring * 0.45
        view.fill(diamond - size * 0.97, claret)
        view.fill(diamond - size * 0.92, white)
        view.text(str(livery.number), (cx, cy), size * 1.08, claret, 1.35, stretch=0.76)
    if view.name == "top":
        view.text(str(livery.number), (0.0, 0.62), 0.25, white, 1.35, stretch=0.78)
    side_text(view, "MARISOL", 1.40, 0.866, 0.040, claret, weight=1.1, stretch=1.35)
    side_text(view, "FENWORTH", 0.0, 0.350, 0.052, srgb(livery.base), weight=1.15, stretch=1.15)
    partners(view, ("KARDINE", "TORVANE", "HALDRIX"), claret)
    nose_name(view, "MARISOL", srgb(livery.base), 0.037, weight=1.1, stretch=1.2)
    tail_name(view, "MARISOL AUTOSPORT", srgb(livery.base), 0.046, weight=1.1, stretch=0.88)
    banner(view, "MARISOL AUTOSPORT", claret, srgb(livery.base), 0.050)
    plate_name(view, "FENWORTH", "FINE COFFEE", claret, srgb(livery.base), white)


def liveries_c():
    return [
        Livery(41, "Corvane Racing", "E04400", "F3E9D6", paint_corvane,
               (0.30, (1.0, 0.62, 0.30), 0.23), (0.055, 0.055, 0.060)),
        Livery(77, "Verdane Sport", "12A84C", "B6F03C", paint_verdane,
               (0.32, (0.60, 1.0, 0.55), 0.22), (0.72, 0.73, 0.74)),
        Livery(5, "Lumarc Motorsport", "EFEFEC", "C2185B", paint_lumarc,
               (0.22, (0.92, 0.95, 1.0), 0.25), (0.50, 0.34, 0.12)),
        Livery(23, "Marisol Autosport", "FFD000", "5A0A1C", paint_marisol,
               (0.12, (1.0, 0.90, 0.25), 0.25), (0.66, 0.66, 0.67)),
    ]
