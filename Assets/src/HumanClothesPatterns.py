"""The cut of her clothes, for HumanClothes.py: grids of cloth laid around her body.

A garment is a Pattern: rings of points joined into quads, each ring going around a
part of her body. The jumper is made like a jumper knitted from the collar down: a
yoke that parts into the body and two sleeves. The jeans are a hip piece that parts
into two legs at the crotch.

Every point has two places. `points` is where the cloth starts, a little away from
the skin, and `slack` is the size it was cut to, which is longer where a garment has
cloth to spare. The cloth simulation finds out where that cloth goes.

Lengths are in metres. The front is -Y and her left is +X.
"""

from copy import copy

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SOLE = 0.020
SHOE = 0.0045
TURNS = 180

# Further behind an open surface than this, a point is not inside but elsewhere.
DEEPEST = 0.04

# How far her arms and legs come down from the pose she was modelled in before the
# clothes fall on her, in degrees. They then fit best the way she mostly stands.
LOWERED = {"upperarm": 28.0, "thigh": 4.0}

ARMS = ("upperarm", "lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky")
FEET = ("foot", "ball")


def smoothstep(a, b, x):
    t = np.clip((np.asarray(x) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def resampled(line, count):
    """A line as count points, evenly spaced."""
    line = np.asarray(line, float)
    along = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
    wanted = np.linspace(0, along[-1], count)
    return np.stack([np.interp(wanted, along, axis) for axis in line.T], axis=1)


# ---- her body ----------------------------------------------------------------


class Solid:
    """A surface that cloth stays outside of."""

    def __init__(self, points, faces):
        self.tree = BVHTree.FromPolygons([Vector(p) for p in points],
                                         [[int(i) for i in f] for f in faces])

    def height(self, point):
        place, normal, _, away = self.tree.find_nearest(Vector(point))
        return away if (Vector(point) - place).dot(normal) >= 0 else -away

    def pushed(self, points, clearance):
        result = np.array(points, float)

        for i, point in enumerate(result):
            at = Vector(point)
            place, normal, _, away = self.tree.find_nearest(at)
            side = at - place
            height = away if side.dot(normal) >= 0 else -away
            need = clearance if np.isscalar(clearance) else clearance[i]

            if -DEEPEST < height < need:
                way = normal if height < 1e-4 else side / away
                result[i] = place + way * need

        return result


class Figure:
    """Her body, its joints, and which part each of its points belongs to."""

    def __init__(self, body, rig):
        self.points = np.array([v.co[:] for v in body.data.vertices])
        self.faces = [p.vertices[:] for p in body.data.polygons]
        self.solid = Solid(self.points, self.faces)
        self.joints = {b.name: np.array(b.head_local) for b in rig.data.bones}
        self.order = [b.name for b in rig.data.bones]
        column = {name: i for i, name in enumerate(self.order)}
        groups = [column.get(g.name, -1) for g in body.vertex_groups]
        self.weights = np.zeros((len(self.points), len(self.order)))

        for vertex in body.data.vertices:
            for share in vertex.groups:
                if groups[share.group] >= 0:
                    self.weights[vertex.index, groups[share.group]] = share.weight

        owner = [self.order[i] for i in self.weights.argmax(axis=1)]
        self.arm = np.array([n.startswith(ARMS) for n in owner])
        self.foot = np.array([n.startswith(FEET) for n in owner])
        middle = (abs(self.points[:, 0]) < 0.006) & ~self.arm
        self.crotch = self.points[middle, 2].min()
        self.turns = np.broadcast_to(np.eye(4), (len(self.order), 4, 4)).copy()

    def standing(self, rig):
        """Her with her arms and legs lowered. The feet stay level."""
        result = copy(self)
        result.turns = self.turns.copy()
        children = {b.name: [c.name for c in b.children_recursive] for b in rig.data.bones}

        for joint, degrees in LOWERED.items():
            for name, side in (("l", 1), ("r", -1)):
                turn = turned(self.joints[f"{joint}_{name}"], degrees * side)

                for moved in (f"{joint}_{name}", *children[f"{joint}_{name}"]):
                    result.turns[self.order.index(moved)] = turn

                if joint == "thigh":
                    level = turn @ turned(self.joints[f"foot_{name}"], -degrees * side)

                    for moved in (f"foot_{name}", f"ball_{name}"):
                        result.turns[self.order.index(moved)] = level

        result.points = result.posed(self.points, self.weights)
        result.solid = Solid(result.points, self.faces)
        result.joints = {name: (result.turns[self.order.index(name)]
                                @ np.append(place, 1))[:3]
                         for name, place in self.joints.items()}
        return result

    def posed(self, points, weights):
        moves = np.einsum("nj,jab->nab", weights, self.turns)
        return np.einsum("nab,nb->na", moves, np.column_stack([points, np.ones(len(points))])
                         )[:, :3]

    def unposed(self, points, weights):
        """Where points have to be at rest to end up here."""
        moves = np.einsum("nj,jab->nab", weights, self.turns)
        ends = np.column_stack([points, np.ones(len(points))])[..., None]
        return np.linalg.solve(moves, ends)[:, :3, 0]

    def section(self, height, side=0, ease=0.0, reach=0.014):
        """How far the body goes in each direction at a height: all of it, or the
        leg on one side."""
        near = (abs(self.points[:, 2] - height) < reach) & ~self.arm

        if side:
            near &= self.points[:, 0] * side > 0.002

        return widest(self.points[near, :2]) + ease


def turned(pivot, degrees):
    """A turn about a line from front to back, lowering her left side when above 0."""
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    result = np.eye(4)
    result[:3, :3] = ((c, 0, s), (0, 1, 0), (-s, 0, c))
    result[:3, 3] = pivot - result[:3, :3] @ pivot
    return result


def directions():
    turn = np.arange(TURNS) * 2 * np.pi / TURNS
    return np.stack([np.cos(turn), np.sin(turn)], axis=1)


def widest(points):
    return (points @ directions().T).max(axis=0)


def outline(reach):
    """The rounded outline that touches as far as `reach` in every direction."""
    wave = np.fft.rfft(reach)
    wave[17:] = 0
    wave *= np.exp(-(np.arange(len(wave)) / 11.0) ** 2)
    reach = np.fft.irfft(wave, TURNS)
    slope = np.fft.irfft(wave * 1j * np.arange(len(wave)), TURNS)
    out = directions()
    return reach[:, None] * out + slope[:, None] * out[:, ::-1] * (-1, 1)


def ring(reach, count, start):
    """count points around an outline, half of them on either side of the direction
    `start`, given in turns."""
    line = outline(reach)
    way = np.array([np.cos(start * 2 * np.pi), np.sin(start * 2 * np.pi)])
    across = np.array([-way[1], way[0]])
    middle = (line @ across).max() + (line @ across).min()
    line = np.roll(line, -int(round(start * TURNS)), axis=0)
    offset = line @ across - middle / 2
    ahead = (line @ way) > (line @ way).mean()
    first = int(np.argmin(np.where(ahead, abs(offset), 9)))
    last = int(np.argmin(np.where(ahead, 9, abs(offset))))
    line, last = np.roll(line, -first, axis=0), (last - first) % TURNS
    half = count // 2
    return np.concatenate([resampled(line[:last + 1], half + 1)[:-1],
                           resampled(np.vstack([line[last:], line[:1]]), half + 1)[:-1]])


def at_height(flat, height):
    return np.column_stack([flat, np.broadcast_to(height, len(flat))])


# ---- a pattern ---------------------------------------------------------------


class Pattern:
    """Rings of points and the quads between them, with a few numbers per point.

    part    which piece of the garment
    down    how far along the cloth, from its top
    round   how far around, from the seam or middle the piece is measured from
    edge    how far from the hem, cuff or collar that ends the piece
    cut     near 1 where the rings already have the right shape, and 0 where pieces
            part, so that relax() has to find it
    rib     1 on ribbed bands and on the waistband
    held    1 where a pin holds the cloth
    """

    NUMBERS = ("down", "round", "edge", "rib", "held", "cut")

    def __init__(self, name):
        self.name = name
        self.points, self.slack, self.parts, self.quads = [], [], [], []
        self.numbers = {key: [] for key in self.NUMBERS}
        self.seams, self.ends = set(), []

    def add(self, points, part, slack=None, **numbers):
        first, count = len(self.points), len(points)
        self.points += list(np.asarray(points, float))
        self.slack += list(np.asarray(points if slack is None else slack, float))
        self.parts += [part] * count

        for key, values in self.numbers.items():
            values += list(np.broadcast_to(numbers.get(key, 0.0), count).astype(float))

        return list(range(first, first + count))

    def join(self, above, below, closed=True):
        count = len(above)

        for i in range(count if closed else count - 1):
            j = (i + 1) % count
            self.quads.append((above[i], below[i], below[j], above[j]))

    def seam(self, line):
        self.seams |= {tuple(sorted(pair)) for pair in zip(line[:-1], line[1:])}

    def freeze(self):
        self.points, self.slack = np.array(self.points), np.array(self.slack)
        self.quads, self.parts = np.array(self.quads), np.array(self.parts)
        self.numbers = {k: np.array(v) for k, v in self.numbers.items()}
        return self

    def neighbours(self):
        return edge_pairs(self.quads)

    def relax(self, solids, clearance, rounds, fixed):
        """Evens the cloth out, as if stretched, and keeps it outside the solids."""
        pairs = self.neighbours()
        amounts = np.bincount(pairs.ravel(), minlength=len(self.points))[:, None]
        move = np.where(fixed, 0.0, 0.6 - 0.57 * self.numbers["cut"])[:, None]
        move[[i for end in self.ends for i in end]] = 0
        free = ~np.broadcast_to(fixed, len(self.points))[:, None]
        spare = self.slack - self.points

        for step in range(rounds):
            self.points += (averaged(self.points, pairs, amounts) - self.points) * move

            if step % 4 == 3 or step == rounds - 1:
                for solid in solids:
                    pushed = solid.pushed(self.points, clearance)
                    self.points = np.where(free, pushed, self.points)

        self.slack = self.points + spare

    def mirrored(self):
        result = Pattern(self.name)
        vars(result).update(vars(self))
        result.points, result.slack = (v * (-1, 1, 1) for v in (self.points, self.slack))
        result.quads = self.quads[:, ::-1]
        return result

    def finer(self, rounds=2):
        """Four quads for each one. The old points keep their numbers."""
        pairs = self.neighbours()
        first, count = len(self.points), len(pairs)
        lookup = {tuple(pair): first + i for i, pair in enumerate(pairs)}
        corners = self.quads
        sides = np.array([[lookup[tuple(sorted((q[k], q[(k + 1) % 4])))]
                           for k in range(4)] for q in corners.tolist()])
        middles = first + count + np.arange(len(corners))
        result = Pattern(self.name)
        result.quads = np.concatenate([np.stack(
            [corners[:, k], sides[:, k], middles, sides[:, k - 1]], axis=1)
            for k in range(4)])

        def spread(values):
            return np.concatenate([values, values[pairs].mean(axis=1),
                                   values[corners].mean(axis=1)])

        result.numbers = {k: spread(v) for k, v in self.numbers.items()}
        result.parts = np.concatenate([self.parts, self.parts[pairs[:, 1]],
                                       self.parts[corners[:, 1]]])
        result.seams = {tuple(sorted((end, lookup[seam])))
                        for seam in self.seams for end in seam}
        result.ends = [twice(end, lookup) for end in self.ends]
        result.points, result.slack = spread(self.points), spread(self.slack)
        finer = result.neighbours()
        amounts = np.bincount(finer.ravel(), minlength=len(result.points))[:, None]
        loose = np.ones((len(result.points), 1))
        loose[[i for end in result.ends for i in end]] = 0

        for _ in range(rounds):
            for values in (result.points, result.slack):
                values += (averaged(values, finer, amounts) - values) * 0.5 * loose

        return result


def edge_pairs(quads):
    quads = np.asarray(quads)
    pairs = np.concatenate([quads[:, [k, (k + 1) % 4]] for k in range(4)])
    return np.unique(np.sort(pairs, axis=1), axis=0)


def averaged(values, pairs, amounts):
    total = np.zeros_like(values)
    np.add.at(total, pairs[:, 0], values[pairs[:, 1]])
    np.add.at(total, pairs[:, 1], values[pairs[:, 0]])
    return total / amounts


def twice(loop, lookup):
    """A closed loop of points with the new ones in between."""
    result = []

    for a, b in zip(loop, loop[1:] + loop[:1]):
        result += [a, lookup[tuple(sorted((a, b)))]]

    return result


def along_ring(points, start=0):
    """How far around a closed ring each of its points is, both ways from `start`."""
    steps = np.linalg.norm(np.roll(points, -1, axis=0) - points, axis=1)
    there = np.concatenate([[0], np.cumsum(steps)])
    around = (there[:-1] - there[start]) % there[-1]
    return np.where(around > there[-1] / 2, around - there[-1], around)


# ---- jeans -------------------------------------------------------------------

HIPS = 40
LEG = 26
OUTER = 10
INNER = 23


def jeans(figure, shoes):
    """Straight legs, a middle rise, and some length to spare over the shoes."""
    pattern = Pattern("Jeans")
    top, split = 0.985, figure.crotch + 0.045
    levels = np.concatenate([[top, top - 0.019, top - 0.038],
                             np.linspace(top - 0.038, split, 9)[1:]])
    rings = []

    for i, level in enumerate(levels):
        ease = 0.0035 + 0.009 * smoothstep(top - 0.03, top - 0.14, level)
        flat = ring(figure.section(level, ease=ease), HIPS, -0.25)
        placed = at_height(flat, level)
        rings.append(pattern.add(
            placed, "hips", down=top - level, round=along_ring(placed),
            edge=level, rib=float(i < 3), held=float(i < 3)))

    for above, below in zip(rings[:-1], rings[1:]):
        pattern.join(above, below)

    pattern.ends.append(rings[0])
    last = rings[-1]
    front, back = pattern.points[last[0]], pattern.points[last[HIPS // 2]]
    turn = np.linspace(0, np.pi, 7)[1:-1]
    under = np.column_stack([
        np.zeros(5), (front[1] + back[1]) / 2 - np.cos(turn) * (back[1] - front[1]) / 2,
        split - np.sin(turn) * (split - figure.crotch + 0.014)])
    under = pattern.add(under, "hips", down=top - under[:, 2], edge=under[:, 2])

    for side in (1, -1):
        leg(pattern, figure, side, last, under, top)

    for row in zip(*rings):
        if row[0] in (rings[0][0], rings[0][HIPS // 4], rings[0][HIPS // 2],
                      rings[0][3 * HIPS // 4]):
            pattern.seam(row)

    pattern.seam(rings[2] + rings[2][:1])
    pattern.seam([last[0], *under, last[HIPS // 2]])
    pattern.freeze()
    waist = pattern.numbers["rib"] > 0
    pattern.relax([figure.solid, shoes], 0.006, 16, waist)
    return pattern


def leg(pattern, figure, side, last, under, top):
    knee = figure.joints["calf_l"][2]
    half = HIPS // 2

    if side > 0:
        ids = last[:half + 1] + under[::-1]
    else:
        ids = last[half:] + last[:1] + under

    split = np.array([pattern.points[i] for i in ids])
    drop, hem = split[OUTER][2], 0.026
    rows = 29
    previous = ids
    columns = [[ids[i]] for i in range(LEG)]

    for row in range(1, rows + 1):
        t = row / rows
        level = drop + (hem - drop) * t
        ease = 0.011 + 0.008 * smoothstep(drop, knee, level)
        below = smoothstep(knee + 0.10, knee - 0.10, level)
        reach = figure.section(max(level, 0.10), side, ease)
        straight = figure.section(0.10, side)
        centre = (straight - np.roll(straight, TURNS // 2)) / 2
        reach = np.maximum(reach, centre + 0.069 * below)
        flat = ring(reach, LEG, 0 if side > 0 else 0.5)
        flat = np.roll(flat, OUTER, axis=0)
        instep = centre[TURNS // 4]
        lift = smoothstep(instep + 0.06, instep - 0.05, flat[:, 1])
        lift *= smoothstep(0.85, 1, t)
        placed = split.copy()
        placed[:, :2] += (flat - split[:, :2]) * min(1, t / 0.16)
        placed[:, 2] += (hem - split[:, 2]) * t + 0.052 * lift
        slack = placed.copy()
        slack[:, 2] -= 0.008 * smoothstep(knee + 0.10, knee - 0.06, level)
        slack[:, 2] -= 0.002 * smoothstep(knee - 0.10, hem + 0.05, level) + 0.012 * lift
        new = pattern.add(placed, f"leg_{'l' if side > 0 else 'r'}", slack=slack,
                          cut=smoothstep(0.10, 0.28, t),
                          down=top - level, edge=level - hem,
                          round=along_ring(placed, OUTER))
        pattern.join(previous, new)
        previous = new

        for column, point in zip(columns, new):
            column.append(point)

    pattern.seam(columns[OUTER])
    pattern.seam(columns[INNER])
    pattern.ends.append(previous)


# ---- jumper ------------------------------------------------------------------

BODICE = 40
FRONT, SLEEVE, UNDER = 16, 12, 4
ARM = SLEEVE + UNDER


def falling(figure, levels, eases):
    """Outlines that hang: each is nearly as wide as the one above it."""
    result, above = [], None

    for level, ease in zip(levels, eases):
        reach = figure.section(level, ease=ease)
        above = reach if above is None else np.maximum(reach, above - 0.0030)
        result.append(above)

    return result


def jumper(figure, jeans_solid):
    """A plain knitted jumper with ribbed collar, cuffs and hem, a size too large."""
    pattern = Pattern("Jumper")
    armpit, hem = 1.196, 0.892
    levels = np.linspace(armpit, hem, 15)
    eases = 0.018 + 0.014 * smoothstep(armpit, hem + 0.05, levels)
    flats = falling(figure, levels, eases)
    band = figure.section(hem, ease=0.0195)
    tight = smoothstep(hem + 0.060, hem + 0.025, levels)
    flats = [reach + (band - reach) * t for reach, t in zip(flats, tight)]
    bodice = [ring(reach, BODICE, -0.25) for reach in flats]
    split = at_height(bodice[0], armpit)

    collar, yoke = yoke_rings(pattern, figure, split)
    half = FRONT // 2
    left = yoke[half:half + SLEEVE + 1]
    right = yoke[half + SLEEVE + FRONT:half + 2 * SLEEVE + FRONT + 1]
    under = {}

    for side, start in ((1, half), (-1, half + UNDER + FRONT)):
        places = split[start + 1:start + UNDER] + (0.004 * side, 0, 0.004)
        under[side] = pattern.add(places, "bodice", edge=armpit - hem)
        pattern.seam([yoke[start if side > 0 else half + SLEEVE + FRONT], *under[side],
                      yoke[half + SLEEVE if side > 0 else half + 2 * SLEEVE + FRONT]])

    previous = (yoke[:half + 1] + under[1] + yoke[half + SLEEVE:half + SLEEVE + FRONT + 1]
                + under[-1] + yoke[half + 2 * SLEEVE + FRONT:])
    columns = [[i] for i in previous]
    length = pattern.numbers["down"][yoke[0]]

    for i, level in enumerate(levels[1:], 1):
        placed = at_height(bodice[i], level)
        rib = float(level < hem + 0.055)
        dip = smoothstep(-0.06, 0.06, bodice[i][:, 1]) * 0.012 * i / (len(levels) - 1)
        placed[:, 2] -= dip
        slack = placed.copy()
        fall = armpit - level
        slack[:, 2] = level - 0.10 * fall * smoothstep(0, 0.14, fall) - dip
        new = pattern.add(placed, "bodice", slack=slack, down=length + armpit - level,
                          held=float(i >= len(levels) - 2), cut=smoothstep(1, 5, i),
                          round=along_ring(placed), edge=level - hem, rib=rib)
        pattern.join(previous, new)
        previous = new

        for column, point in zip(columns, new):
            column.append(point)

    pattern.ends.append(previous)
    pattern.seam(columns[half + UNDER // 2])
    pattern.seam(columns[half + UNDER + FRONT + UNDER // 2])
    sleeve(pattern, figure, 1, left + under[1][::-1], length)
    sleeve(pattern, figure, -1, right + under[-1][::-1], length)
    pattern.ends.append(collar)
    pattern.freeze()
    held = pattern.numbers["held"] > 0
    pattern.relax([figure.solid, jeans_solid], 0.0075, 18, held)
    round_chest(pattern, length)
    pattern.points = np.where(held[:, None], pattern.points, jeans_solid.pushed(
        figure.solid.pushed(pattern.points, 0.0075), 0.0075))
    return pattern


def round_chest(pattern, length):
    """Cloth keeps the folds it was cut with, and the yoke meets the body at an angle:
    bends the cloth over the chest and the back in a wide curve instead."""
    pairs = pattern.neighbours()
    amounts = np.bincount(pairs.ravel(), minlength=len(pattern.points))[:, None]
    near = np.exp(-((pattern.numbers["down"] - length) / 0.055) ** 2)
    near *= (pattern.parts == "yoke") | (pattern.parts == "bodice")
    near = near * smoothstep(0.150, 0.105, abs(pattern.points[:, 0]))

    for step in range(60):
        amount = -0.63 if step % 2 else 0.6  # every other step gives back the size

        for values in (pattern.points, pattern.slack):
            values += (averaged(values, pairs, amounts) - values) * amount * near[:, None]


def even_loop(points, turns):
    """The smoothest loop close to points around a middle: no corner and no notch."""
    waves = np.column_stack([np.ones(len(turns))] + [
        wave(turns * k) for k in (1, 2, 3) for wave in (np.sin, np.cos)])
    return waves @ np.linalg.lstsq(waves, points, rcond=None)[0]


def yoke_rings(pattern, figure, split):
    """From the collar to where the sleeves part from the body."""
    half, count = FRONT // 2, 2 * (FRONT + SLEEVE)
    centre = np.array([0, -0.036, figure.joints["neck_01"][2] - 0.022])
    lean = np.radians(27)
    shares = np.concatenate([np.linspace(0, 62, half + 1)[:-1],
                             np.linspace(62, 118, SLEEVE + 1)[:-1],
                             np.linspace(118, 180, half + 1)])
    turns = np.radians(np.concatenate([shares, 360 - shares[-2:0:-1]]))
    ways = np.stack([np.sin(turns), -np.cos(turns) * np.cos(lean),
                     -np.cos(turns) * np.sin(lean)], axis=1)
    reach = np.array([figure.solid.tree.ray_cast(Vector(centre), Vector(w))[3]
                      for w in ways])
    reach = np.array([np.roll(reach, k)[:] for k in range(-3, 4)]).mean(axis=0)
    reach *= 1 - 0.28 * abs(ways[:, 0]) ** 3
    neck = centre + ways * (reach + 0.005)[:, None]
    up = np.array([0, -np.sin(lean), np.cos(lean)])
    close = 0.005 + 0.015 * abs(ways[:, :1]) ** 2

    for _ in range(3):
        neck = even_loop(figure.solid.pushed(neck, 0.006), turns)

    band = neck + up * 0.018 - ways * close

    for _ in range(3):
        band = even_loop(figure.solid.pushed(band, 0.005), turns)

    arm = figure.joints["lowerarm_l"] - figure.joints["upperarm_l"]
    target = np.empty((count, 3))
    target[:half + 1] = split[:half + 1]
    target[half + SLEEVE:half + SLEEVE + FRONT + 1] = (
        split[half + UNDER:half + UNDER + FRONT + 1])
    target[half + 2 * SLEEVE + FRONT:] = split[half + 2 * UNDER + FRONT:]

    for side, first in ((1, half), (-1, half + SLEEVE + FRONT)):
        a, b = target[first].copy(), target[(first + SLEEVE) % count].copy()
        way = unit(arm * (side, 1, 1))
        centre = figure.joints[f"upperarm_{'l' if side > 0 else 'r'}"] + way * 0.085
        circle = arm_ring(figure, side, centre, way, outwards(way), 0.056)
        target[first + 1:first + SLEEVE] = circle[1:SLEEVE]
        target[first], target[(first + SLEEVE) % count] = (
            (a + circle[0]) / 2, (b + circle[SLEEVE]) / 2)

    rings, rows = [], 10
    rings.append(pattern.add(band, "yoke", edge=0.0, rib=1.0, held=1.0,
                             round=along_ring(band)))
    rings.append(pattern.add(neck, "yoke", edge=0.019, down=0.019, rib=1.0, held=1.0,
                             round=along_ring(neck)))

    for row in range(1, rows + 1):
        t = row / rows
        placed = neck + (target - neck) * t
        down = 0.019 + np.linalg.norm(placed[0] - neck[0])
        rings.append(pattern.add(placed, "yoke", down=down, edge=down,
                                 round=along_ring(placed)))

    for above, below in zip(rings[:-1], rings[1:]):
        pattern.join(above, below)

    for i in (half, half + SLEEVE, half + SLEEVE + FRONT, half + 2 * SLEEVE + FRONT):
        pattern.seam([r[i] for r in rings])

    return rings[0], rings[-1]


CUFF = 0.058


def arm_ring(figure, side, centre, way, up, radius, close=0.0):
    """A ring around an arm, from its front over the outside to the back and under:
    a circle, or as `close` nears 1 the shape of the arm with a little room."""
    back = np.cross(up, way) * side
    back *= np.sign(back[1])
    away = figure.points - centre
    near = figure.arm & (abs(away @ way) < 0.010) & (np.linalg.norm(away, axis=1) < 0.08)
    flat = np.column_stack([away[near] @ up, away[near] @ back * side])
    body = widest(flat)
    middle = (body - np.roll(body, TURNS // 2)) / 2
    resting = body[0] + 0.007 - middle[0] - radius
    room = np.maximum(middle + radius + resting * directions()[:, 0], body + 0.008)
    reach = room + (body + 0.0035 - room) * close
    flat = ring(reach, ARM, -SLEEVE / 2 / ARM)
    return centre + flat[:, :1] * up + flat[:, 1:] * back * side


def outwards(way, up=(0, 0, 1)):
    """The direction closest to `up` that goes straight away from an arm."""
    return unit(np.asarray(up, float) - way * (way @ np.asarray(up, float)))


def sleeve(pattern, figure, side, ids, length):
    name = "l" if side > 0 else "r"
    shoulder, elbow, wrist = (figure.joints[f"{j}_{name}"]
                              for j in ("upperarm", "lowerarm", "hand"))
    past = wrist + unit(elbow - wrist) * 0.006
    line = resampled([shoulder + unit(elbow - shoulder) * 0.085, elbow, past], 200)

    for _ in range(300):
        line[1:-1] = (line[:-2] + line[2:]) / 2 * 0.5 + line[1:-1] * 0.5

    rows = 24
    path = resampled(line, rows + 1)
    total = np.linalg.norm(np.diff(path, axis=0), axis=1).sum()
    first = np.array([pattern.points[i] for i in ids])
    t = np.linspace(0, 1, rows + 1)
    elbows = np.exp(-((t - 0.40) / 0.11) ** 2)
    spare = np.cumsum(0.05 + 0.11 * elbows + 0.07 * smoothstep(0.5, 0.9, t)) * total / rows
    up = outwards(unit(path[1] - path[0]))
    previous = ids
    column = [ids[SLEEVE + UNDER // 2]]

    for row in range(1, rows + 1):
        t = row / rows
        way = unit(path[min(row + 1, rows)] - path[row - 1])
        edge = total * (1 - t)
        rib = float(edge < CUFF)
        up = outwards(way, up)
        placed = arm_ring(figure, side, path[row], way, up, 0.056 - 0.010 * t,
                          float(smoothstep(CUFF + 0.030, CUFF - 0.012, edge)))
        blend = min(1, t / 0.2)
        placed = (first + (path[row] - path[0])) * (1 - blend) + placed * blend
        last = unit(past - elbow)
        slack = placed + last * spare[row]
        new = pattern.add(placed, f"sleeve_{name}", slack=slack, edge=edge, rib=rib,
                          cut=smoothstep(0.08, 0.26, t),
                          down=length + total * t, held=float(row >= rows - 1),
                          round=along_ring(placed, SLEEVE // 2))
        pattern.join(previous, new)
        previous = new
        column.append(new[SLEEVE + UNDER // 2])

    pattern.seam(column)
    pattern.ends.append(previous)


# ---- shoes -------------------------------------------------------------------

ROUND = 40

# Laces take their colour from the bottom left corner of the shoes' maps.
LACE_CORNER = 0.012


def shoe(figure, side):
    """A plain low trainer around one foot: sole, upper and padded collar."""
    name = "l" if side > 0 else "r"
    pattern = Pattern(f"Shoe_{name}")
    mine = figure.foot & (figure.points[:, 0] * side > 0)
    foot = figure.points[mine]
    low = foot[foot[:, 2] < 0.05][:, :2]
    toe, heel = low[:, 1].min(), low[:, 1].max()
    reach = widest(low)
    forward = np.clip(-directions()[:, 1], 0, 1)
    flat = ring(reach + 0.0055 + 0.008 * forward ** 3, ROUND, -0.25)
    middle = flat.mean(axis=0)
    spring = 0.008 * smoothstep(toe + 0.055, toe - 0.012, flat[:, 1])

    def level(grow, height, part, lift=1.0, **numbers):
        out = unit(flat - middle) * grow
        return pattern.add(at_height(flat + out, height + spring * lift), part, **numbers)

    rows = [level(-0.012, -SOLE, "under"), level(0.0005, -SOLE, "under"),
            level(0.0035, -SOLE + 0.004, "wall"), level(0.0040, -0.004, "wall"),
            level(0.0032, 0.010, "wall"), level(0.0005, 0.0115, "welt")]
    ankle = figure.joints[f"foot_{name}"]
    leg_reach = figure.section(0.085, side, 0.0075, 0.02)
    opening = ring(leg_reach, ROUND, -0.25)
    opening[:, 1] = np.where(opening[:, 1] < ankle[1],
                             ankle[1] + (opening[:, 1] - ankle[1]) * 1.22, opening[:, 1])
    fore = smoothstep(ankle[1] - 0.005, opening[:, 1].min(), opening[:, 1])
    aft = smoothstep(ankle[1] + 0.01, heel, opening[:, 1])
    rim = at_height(opening, 0.053 + 0.032 * fore + 0.021 * aft)
    base = np.array([pattern.points[i] for i in rows[-1]])
    count = 9

    for row in range(1, count + 1):
        t = row / count
        placed = base + (rim - base) * t
        placed[:, 2] = base[:, 2] + (rim - base)[:, 2] * (1 - (1 - t) ** 1.7)
        rows.append(pattern.add(placed, "upper", edge=np.linalg.norm(rim - placed, axis=1)))

    inward = np.append(ankle[:2], 0) - rim
    inward[:, 2] = 0
    inward = unit(inward)

    for depth, drop in ((0.0025, -0.0018), (0.0048, 0.0), (0.0055, 0.016)):
        rows.append(pattern.add(rim + inward * depth - (0, 0, drop), "lining", held=1.0))

    for lower, upper in zip(rows[:-1], rows[1:]):
        pattern.join(upper, lower)

    bottom = rows[0]
    half = ROUND // 2

    for i in range(half - 1):
        pattern.quads.append((bottom[ROUND - 1 - i], bottom[ROUND - 2 - i],
                              bottom[i + 1], bottom[i]))

    pattern.seam([r[half] for r in rows[2:]])
    pattern.seam(rows[2] + rows[2][:1])
    pattern.seam(rows[4] + rows[4][:1])
    pattern.seam(rows[5] + rows[5][:1])
    pattern.seam(rows[-3] + rows[-3][:1])
    pattern.seam([rows[1][half], rows[2][half]])
    pattern.ends.append(rows[-1])
    pattern.freeze()
    fixed = pattern.parts != "upper"
    fixed[rows[-4]] = True
    last = np.array([flat[:, 0].mean(), toe + 0.046, 0.012])
    last[0] = low[low[:, 1] < toe + 0.07][:, 0].mean()
    relax_shoe(pattern, figure, last, fixed)
    return pattern


def relax_shoe(pattern, figure, last, fixed):
    size = np.array((0.043, 0.056, 0.037))

    for _ in range(14):
        pattern.relax([figure.solid], SHOE, 4, fixed)
        away = (pattern.points - last) / size
        far = np.linalg.norm(away, axis=1)
        inside = (far < 1) & ~fixed & (pattern.points[:, 2] > 0.011)
        pattern.points[inside] = last + away[inside] / far[inside, None] * size


def laces(pattern, figure, side):
    """Flat laces across the tongue, as points and quads of their own."""
    solid = Solid(pattern.points, pattern.quads)
    name = "l" if side > 0 else "r"
    ankle = figure.joints[f"foot_{name}"]
    ball = figure.joints[f"ball_{name}"]
    points, quads = [], []
    up = np.array((0, 0, 1.0))

    def tube(line, wide, thick):
        line = np.asarray(line)
        ways = unit(np.gradient(line, axis=0))
        first = len(points)

        for i, (place, way) in enumerate(zip(line, ways)):
            _, normal, _, _ = solid.tree.find_nearest(Vector(place))
            normal = np.array(normal)
            across = unit(np.cross(way, normal))
            end = 0.35 if i in (0, len(line) - 1) else 1.0

            for turn in np.arange(6) * np.pi / 3:
                points.append(place + across * np.cos(turn) * wide * end
                              + normal * np.sin(turn) * thick)

        for i in range(len(line) - 1):
            for k in range(6):
                a, b = first + i * 6 + k, first + i * 6 + (k + 1) % 6
                quads.append((a, b, b + 6, a + 6))

    def on_top(x, y, clear):
        hit = solid.tree.ray_cast(Vector((x, y, 0.3)), Vector(-up))
        return np.array(hit[0]) + np.array(hit[1]) * clear

    front = np.linspace(ball[1] + 0.030, ankle[1] - 0.077, 4)

    for i, y in enumerate(front):
        x = np.interp(y, (ball[1], ankle[1]), (ball[0], ankle[0]))
        half = 0.0188 + 0.055 * (y - ball[1] - 0.018)
        lean = 0.004 * (-1) ** i
        offsets = np.linspace(-1, 1, 9)
        tube([on_top(x + o * half, y + lean * o, 0.0024 - 0.0034 * abs(o) ** 6)
              for o in offsets], 0.0036, 0.0011)

    quads = np.array(quads)
    corner = np.array(((0.2, 0.2), (0.2, 0.8), (0.8, 0.8), (0.8, 0.2))) * LACE_CORNER
    return np.array(points), np.broadcast_to(corner, (len(quads), 4, 2)).copy(), quads
