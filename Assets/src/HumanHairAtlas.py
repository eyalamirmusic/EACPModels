"""The strand textures of the realistic human's hair, drawn from strand curves.

Every strand is a curve with a width, a depth and a colour, drawn back to front
into one atlas. Strands run along u, root at 0 and tip at 1, so that a mesh's
tangent is the strand's direction. HumanHair.py lays the cards on it.

  colour   Base colour, darker at the root, and the strands' coverage as alpha
  normal   Each strand's round side, in tangent space
  orm      Occlusion from the depth among the strands, and roughness
"""

import bpy
import numpy as np

SIZE = 2048
MARGIN = 7

# kind: cards of it, height in texels, strands, sub-clumps, how far strands
# gather towards the tip, how far they wander, where the shortest ones end
STRIPS = {
    "dense": (2, 290, 300, 11, 0.24, 8.0, 0.70),
    "medium": (3, 240, 125, 9, 0.26, 10.0, 0.55),
    "sparse": (2, 180, 62, 6, 0.38, 11.0, 0.45),
    "wisp": (2, 84, 11, 2, 0.45, 9.0, 0.55),
}
FINE_CARDS, FINE_HEIGHT, SCALP_HEIGHT = 4, 108, 110

# sRGB
ROOT = np.array([0.325, 0.229, 0.168])
MIDDLE = np.array([0.395, 0.279, 0.203])
TIP = np.array([0.470, 0.338, 0.247])
SCALP = np.array([0.345, 0.250, 0.192])
SCALP_EDGE = np.array([0.560, 0.420, 0.335])
# How much of a card the latest strand's root is missing from
LATEST = {"dense": 0.03, "medium": 0.035, "sparse": 0.17, "wisp": 0.05}


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


class Canvas:
    def __init__(self):
        self.colour = np.zeros((SIZE, SIZE, 3), np.float32)
        self.alpha = np.zeros((SIZE, SIZE), np.float32)
        self.normal = np.zeros((SIZE, SIZE, 3), np.float32)
        self.light = np.zeros((SIZE, SIZE), np.float32)

    def strand(self, columns, centre, width, colour, light):
        """A curve over some columns: its centre and width in texels at each."""
        reach = int(np.ceil(width.max() / 2)) + 1
        slope = np.gradient(centre)

        for offset in range(-reach, reach + 1):
            row = np.floor(centre).astype(int) + offset
            apart = row + 0.5 - centre
            cover = np.clip(width / 2 + 0.5 - abs(apart), 0, 1) * np.minimum(width, 1)
            round_side = np.clip(apart / np.maximum(width, 1) * 2, -1, 1) * 0.62
            normal = np.stack([-round_side * slope, round_side,
                               np.sqrt(1 - round_side ** 2)], axis=1)
            keep = 1 - cover
            at = (row, columns)
            self.alpha[at] = cover + self.alpha[at] * keep
            self.colour[at] = colour * cover[:, None] + self.colour[at] * keep[:, None]
            self.normal[at] = normal * cover[:, None] + self.normal[at] * keep[:, None]
            self.light[at] = light * cover + self.light[at] * keep


def strand_colour(t, depth, random):
    base = np.where(t[:, None] < 0.45, ROOT + (MIDDLE - ROOT) * (t / 0.45)[:, None],
                    MIDDLE + (TIP - MIDDLE) * ((t - 0.45) / 0.55)[:, None])
    value = np.exp(random.normal(0, 0.075)) * (0.87 + 0.13 * depth)
    warmth = random.normal(0, 0.025)

    if random.random() < 0.05:
        value *= 1.16

    return base * value * np.array([1 + warmth, 1, 1 - warmth])


def wander(t, random, size):
    """A slow drift across the card."""
    turns = random.uniform(0.5, 2.3, 3)
    phases = random.uniform(0, 2 * np.pi, 3)
    sizes = random.normal(0, 1, 3) / np.array([1, 1.6, 2.4])
    return size * (np.sin(2 * np.pi * np.outer(t, turns) + phases) * sizes).sum(axis=1)


def draw_strip(canvas, bottom, kind, random):
    _, height, count, clumps, gather, drift, shortest = STRIPS[kind]
    low, high = bottom + MARGIN, bottom + height - MARGIN
    middle, half = (low + high) / 2, (high - low) / 2
    homes = np.linspace(-0.86, 0.86, clumps) + random.normal(0, 0.35 / clumps, clumps)
    lengths = random.uniform(shortest + 0.12, 1.0, clumps)
    drifts = [random.integers(1 << 30) for _ in homes]
    t = (np.arange(SIZE) + 0.5) / SIZE
    depths = np.sort(random.uniform(0, 1, count))

    for depth in depths:
        root = random.uniform(-0.96, 0.96)

        if random.random() < 0.55:
            root = random.uniform(-0.48, 0.48) + random.uniform(-0.48, 0.48)

        clump = np.argmin(abs(homes - root) + random.uniform(0, 0.30, clumps))
        stray = random.random() < 0.12
        pull = gather * random.uniform(0.6, 1.25) * (0.3 if stray else 1)
        across = root + (homes[clump] - root) * pull * smoothstep(0.05, 0.95, t)
        shared = wander(t, np.random.default_rng(drifts[clump]), drift)
        centre = middle + half * across + (shared + wander(
            t, random, drift * (0.9 if stray else 0.30))) * smoothstep(0, 0.3, t)
        centre = middle + half * 0.97 * np.tanh((centre - middle) / half * 1.25) / 0.85
        centre = np.clip(centre, low, high)
        start = random.uniform(0, 1) ** 1.4 * LATEST[kind]
        end = np.clip(lengths[clump] + random.normal(0, 0.07), shortest, 0.995)
        seen = (t >= start) & (t <= end)
        width = random.uniform(1.2, 2.1) * (
            1 - 0.80 * smoothstep(end - 0.35, end, t)) * smoothstep(
            start - 0.004, start + 0.015, t)
        light = 0.58 + 0.42 * depth ** 0.8
        columns = np.nonzero(seen)[0]
        canvas.strand(columns, centre[seen], width[seen],
                      strand_colour(t[seen], depth, random), light)


def draw_fine(canvas, bottom, index, random):
    """A few short soft hairs, for the hairline."""
    span = SIZE // FINE_CARDS
    low, high = bottom + MARGIN, bottom + FINE_HEIGHT - MARGIN
    middle, half = (low + high) / 2, (high - low) / 2
    first = index * span + 3
    t = (np.arange(span - 6) + 0.5) / (span - 6)

    for _ in range(4 + 2 * index):
        root = random.uniform(-0.7, 0.7)
        bend = random.normal(0, 0.28 if index else 0.9)
        across = np.clip(root + bend * t ** 2 + random.normal(0, 0.18)
                         * np.sin(3 * t + root * 9), -0.97, 0.97)
        start, end = random.uniform(0, 0.45), random.uniform(0.55, 0.99)
        seen = (t >= start) & (t <= end)
        width = random.uniform(0.9, 1.7) * smoothstep(start - 0.01, start + 0.12, t) * (
            1 - 0.9 * smoothstep(start + 0.1, end, t))
        colour = strand_colour(0.25 + 0.5 * t[seen], 1, random)
        canvas.strand(first + np.nonzero(seen)[0], (middle + half * across)[seen],
                      width[seen], colour, 0.95)


def draw_scalp(canvas, bottom, random):
    """Skin in the shade of hair: a soft shadow at its low edge, whole above."""
    high = np.linspace(0, 1, SCALP_HEIGHT)[:, None]
    streaks = random.uniform(0, 1, (SCALP_HEIGHT, SIZE))

    for _ in range(6):
        streaks = (np.roll(streaks, 1, 0) + streaks + np.roll(streaks, -1, 0)) / 3

    streaks = (streaks - streaks.mean()) / streaks.std()
    cover = smoothstep(0.12, 0.42, high)
    cover = np.clip(cover * (1 + 0.5 * streaks * (1 - cover)), 0, 1)
    rows = slice(bottom, bottom + SCALP_HEIGHT)
    shade = np.exp(0.05 * streaks)[..., None]
    tint = SCALP_EDGE + (SCALP - SCALP_EDGE) * smoothstep(0.16, 0.50, high)[..., None]
    canvas.alpha[rows] = cover
    canvas.colour[rows] = tint * shade * cover[..., None]
    canvas.normal[rows] = np.array([0, 0, 1]) * cover[..., None]
    canvas.light[rows] = 0.70 * cover


def spread(values, alpha):
    """Fills what no strand covers with the colour of the strands around it."""
    total, weight = values * 1.0, alpha * 1.0
    filled = np.where(alpha[..., None] > 1e-3,
                      values / np.maximum(alpha, 1e-3)[..., None], 0)
    known = alpha > 1e-3

    for step in (1, 2, 4, 8, 16, 32, 64):
        for axis in (0, 1):
            total = total + np.roll(total, step, axis) + np.roll(total, -step, axis)
            weight = (weight + np.roll(weight, step, axis)
                      + np.roll(weight, -step, axis))

        fresh = ~known & (weight > 1e-3)
        filled[fresh] = total[fresh] / weight[fresh][:, None]
        known |= fresh
        largest = max(weight.max(), 1)
        total, weight = total / largest, weight / largest

    return filled


def picture(name, pixels, colour):
    side = len(pixels)
    image = bpy.data.images.new(name, side, side, alpha=pixels.shape[2] == 4)
    image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    image.alpha_mode = "CHANNEL_PACKED"
    full = np.ones((side, side, 4), np.float32)
    full[..., :pixels.shape[2]] = np.clip(pixels, 0, 1)
    image.pixels.foreach_set(full.ravel())
    image.update()
    image.pack()
    return image


def draw_atlas(seed):
    """The images, and for each kind its cards as (u0, u1, v0, v1)."""
    random = np.random.default_rng(seed)
    canvas = Canvas()
    places, bottom = {}, 0

    for kind, (cards, height, *_) in STRIPS.items():
        places[kind] = []

        for _ in range(cards):
            draw_strip(canvas, bottom, kind, random)
            places[kind].append((0, 1, (bottom + 2) / SIZE, (bottom + height - 2) / SIZE))
            bottom += height

    places["fine"] = []

    for index in range(FINE_CARDS):
        draw_fine(canvas, bottom, index, random)
        places["fine"].append((index / FINE_CARDS, (index + 1) / FINE_CARDS,
                               (bottom + 2) / SIZE, (bottom + FINE_HEIGHT - 2) / SIZE))

    places["stray"] = places["fine"][:1]
    bottom += FINE_HEIGHT
    draw_scalp(canvas, bottom, random)
    places["scalp"] = [(0, 1, (bottom + 2) / SIZE, (bottom + SCALP_HEIGHT - 2) / SIZE)]

    alpha = canvas.alpha
    colour = spread(canvas.colour, alpha)
    normal = spread(canvas.normal, alpha)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-4)
    light = spread(canvas.light[..., None], alpha)[..., 0]
    orm = np.stack([light, 0.60 - 0.10 * light, np.zeros_like(light)], axis=2)
    orm = orm.reshape(SIZE // 2, 2, SIZE // 2, 2, 3).mean(axis=(1, 3))
    images = {
        "colour": picture("HairColour", np.dstack([colour, alpha]), True),
        "normal": picture("HairNormal", normal * 0.5 + 0.5, False),
        "orm": picture("HairOrm", orm, False),
    }
    return images, places
