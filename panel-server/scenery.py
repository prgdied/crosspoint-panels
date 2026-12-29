"""Landscapes for the sleep screen: misty mountains and forest, a new one every day. Drawn at twice the size, no pictures needed."""
import math, random
import numpy as np
from PIL import Image, ImageDraw

S = 2  # drawn this much larger, then shrunk


def noise(rng, n, step, octaves=6, rough=.5):
    """A ridge line: n heights from -1 to 1 or so."""
    out, amp = np.zeros(n), 1.0
    for _ in range(octaves):
        pts = rng.uniform(-1, 1, int(n / step) + 3)
        x = np.arange(n) / step + rng.random()
        i = x.astype(int); t = x - i; t = t * t * (3 - 2 * t)
        out += amp * (pts[i % len(pts)] * (1 - t) + pts[(i + 1) % len(pts)] * t)
        amp *= rough; step = max(2, step / 2)
    return out


def layer(sky, top, near, far, depth):
    """Everything below the line `top`: gray `near` at the line, fading to `far` (mist) over `depth` pixels."""
    h, w = sky.shape
    y = np.arange(h)[:, None]
    t = np.clip((y - top[None, :]) / depth, 0, 1) ** 1.3
    shade = near + (far - near) * t
    a = np.clip(y - top[None, :] + .5, 0, 1)
    return sky * (1 - a) + shade * a


def fir(d, r, x, y, h, c, snow=None, wide=1):
    """A conifer with separate, drooping, uneven branches."""
    half = h * r.uniform(.17, .23) * wide
    d.polygon([(x, y - h * 1.03), (x + h * .008, y - h), (x + h * .025, y), (x - h * .025, y)], fill=c)
    n = max(7, int(h / (4.2 * S)))
    for k in range(n):
        t = (k + .4) / n
        by = y - h + h * .95 * t ** 1.05
        for side in (-1, 1):
            reach = half * (t ** .85) * r.uniform(.72, 1.12) + S
            drop = reach * r.uniform(.28, .5)
            thick = h * .95 / n * r.uniform(1.25, 1.75)
            tip = (x + side * reach, by + drop + thick * .35)
            d.polygon([(x, by - thick * .5), (x + side * reach * .55, by + drop * .38), tip,
                       (x + side * reach * .62, by + drop * .8 + thick * .55), (x + side * reach * .25, by + thick * .75), (x, by + thick)], fill=c)
            if snow is not None and k:
                d.line([(x + side * reach * .22, by + drop * .06), (x + side * reach * .55, by + drop * .36), tip], fill=snow, width=max(1, int(thick * .32)), joint="curve")


def forest(im, r, top, lo, hi, gap, c, snow=None, skip=lambda x: False):
    d, w = ImageDraw.Draw(im), im.width
    x, trees = -gap, []
    while x < w + gap:
        if not skip(x / S): trees.append((x, r.uniform(lo, hi) * (1.25 if r.random() < .15 else 1)))
        x += gap * r.uniform(.45, 1.3)
    for x, h in trees: fir(d, r, x, float(top[int(min(max(x, 0), w - 1))]) + 6 * S, h, c, snow)


def glow(im, x, y, radius, power, over=255):
    """Adds light around a point."""
    a = np.asarray(im, float); h, w = a.shape
    yy, xx = np.mgrid[0:h, 0:w]
    g = np.exp(-(((xx - x) ** 2 + (yy - y) ** 2) / (2 * radius ** 2))) * power
    return Image.fromarray((a + (over - a) * np.clip(g, 0, 1)).clip(0, 255).astype("uint8"))


def clouds(rng, w, h, y, height, strength):
    """Soft bands of cloud, as an opacity from 0 to 1."""
    n = np.zeros((h, w))
    for sx, sy, amp in ((260, 60, 1), (120, 30, .55), (50, 14, .3), (22, 7, .15)):
        g = rng.random((h // (sy * S) + 3, w // (sx * S) + 3)).astype("float32")
        n += amp * np.asarray(Image.fromarray(g).resize((w, h), Image.BICUBIC))
    n = (n - n.min()) / (n.max() - n.min())
    yy = np.arange(h)[:, None]
    return np.clip((n - (1 - strength)) / .28, 0, 1) * np.exp(-((yy - y) / height) ** 2)


def big_tree(im, r, x, y, h, night):
    """The Christmas tree: snowy, with lights and a star."""
    d = ImageDraw.Draw(im)
    fir(d, random.Random(5), x, y, h, 0, 225, 1.75)
    lights = []
    for row in range(1, 7):  # garlands: rows of lights hanging down to one side
        t = (row + .3) / 7; half = h * .33 * t ** .85 * .8
        n = 1 + row
        for i in range(n):
            u = (i + .5) / n * 2 - 1
            lights.append((x + u * half, y - h + h * .95 * t + u * 5 * S + abs(u) * half * .3))
    for lx, ly in lights:
        q = 2.8 * S
        d.ellipse((lx - q - 1.6 * S, ly - q - 1.6 * S, lx + q + 1.6 * S, ly + q + 1.6 * S), fill=0)
        d.ellipse((lx - q, ly - q, lx + q, ly + q), fill=255)
    sy, R = y - h - 6 * S, 15 * S
    star = [(x + math.sin(math.pi * i / 5) * (R if i % 2 == 0 else R * .42), sy - math.cos(math.pi * i / 5) * (R if i % 2 == 0 else R * .42)) for i in range(10)]
    d.polygon(star, fill=255 if night else 0, outline=0)
    return im


def scene(w, h, horizon, seed, night=False, kind="clear", christmas=False, ground=None):
    """`horizon`: where the farthest mountains start. `ground`: from here down is plain ground, for text.
    kind: clear, partly, cloudy, rain, snow, fog. Above horizon - 110 the sky stays plain."""
    W, H = w * S, h * S
    rng, r = np.random.default_rng(seed), random.Random(seed)
    ground = ground or h - 110
    size = 1 if h > w else .8      # smaller trees on the wide picture
    top, low = (0, 105) if night else (255, 214)
    yy = np.arange(H)[:, None]
    t = np.clip((yy - (horizon - 90) * S) / (170 * S), 0, 1) ** 1.4
    sky = np.repeat(top + (low - top) * t, W, 1).astype(float)
    side = -1 if christmas else r.choice((-1, 1))
    sx, sy = W * (.5 + side * r.uniform(.2, .3)), (horizon - 44) * S
    if night:
        img = Image.fromarray(sky.astype("uint8")); d = ImageDraw.Draw(img)
        for _ in range(26 if kind in ("clear", "partly") else 0):
            x, y, q = r.uniform(0, W), r.uniform((horizon - 95) * S, (horizon + 30) * S), r.choice((1, 1, 1.5)) * S
            d.ellipse((x - q, y - q, x + q, y + q), fill=255)
        if kind in ("clear", "partly"):
            img = glow(img, sx, sy, 46 * S, .42); q = 27 * S
            ImageDraw.Draw(img).ellipse((sx - q, sy - q, sx + q, sy + q), fill=255)
        sky = np.asarray(img, float)
    elif kind in ("clear", "partly"):
        img = Image.fromarray(sky.astype("uint8")); q = 31 * S
        ImageDraw.Draw(img).ellipse((sx - q, sy - q, sx + q, sy + q), fill=255, outline=95, width=2 * S)
        sky = np.asarray(img, float)
    cover = {"clear": 0, "partly": .5, "fog": .35}.get(kind, .72)
    if cover:
        a = clouds(rng, W, H, (horizon - 14) * S, 46 * S, cover)
        sky = sky * (1 - a) + (150 if night else 176) * a
    # mountains, each nearer one darker, mist at their feet
    span = (ground - horizon) * S
    mist = 120 if night else 236
    tones = (84, 58, 34) if night else (196, 150, 104)
    if kind in ("fog", "rain", "snow"): tones = tuple(int(q + (mist - q) * .35) for q in tones)
    for k, tone in enumerate(tones):
        line = (horizon + 6) * S + span * (.06 + .2 * k) - noise(rng, W, (210 - 45 * k) * S, 7, .48) * (44 - 9 * k) * S
        sky = layer(sky, line, tone, mist, (92 - 10 * k) * S)
        if christmas and k < 2:  # snow on the peaks
            cap = np.clip(1 - (yy - line[None, :]) / ((26 - 8 * k) * S) + noise(rng, W, 14 * S, 3)[None, :] * .5, 0, 1) * (yy >= line[None, :])
            sky = sky * (1 - cap * .85) + 250 * cap * .85
    img = Image.fromarray(sky.clip(0, 255).astype("uint8"))
    a = np.arange(W)
    # two rows of forest standing in the mist, then the dark one in front
    for k, (at, lo, hi, gap, c) in enumerate(((.52, 24, 40, 11, 74 if night else 128), (.7, 38, 62, 17, 38 if night else 72))):
        line = horizon * S + span * at - noise(rng, W, 170 * S, 4, .4) * 9 * S
        forest(img, r, line, lo * S * size, hi * S * size, gap * S, c, 205 if christmas else None)
        img = Image.fromarray(layer(np.asarray(img, float), line, c, mist if not christmas else 225, 40 * S).clip(0, 255).astype("uint8"))
    floor = 255 if christmas else 0
    line = ground * S - 14 * S + np.sin(a / (W / 5.0) + r.random() * 6) * 7 * S + noise(rng, W, 90 * S, 4, .4) * 2.5 * S
    if christmas:
        line = line - 10 * S
        tx = W * (.77 if w < h else .84)
        img = Image.fromarray(layer(np.asarray(img, float), line, 255, 255, S).clip(0, 255).astype("uint8"))
        forest(img, r, line + 2 * S, 62 * S * size, 104 * S * size, 34 * S, 0, 225, lambda x: abs(x * S - tx) < 92 * S or .3 * w < x < .52 * w)
        base = float(line[int(tx)]) + 10 * S
        if night: img = glow(img, tx, base - 92 * S * size, 62 * S, .5)
        big_tree(img, r, tx, base, 176 * S * size, night)
        img = Image.fromarray(np.where(yy > line[None, :] + 9 * S, 255, np.asarray(img)).astype("uint8"))
    else:
        gap_at = .5 + side * .22  # an opening under the sun or moon
        forest(img, r, line, 74 * S * size, 150 * S * size, 25 * S, 0, 190 if kind == "snow" else None, lambda x: abs(x / w - gap_at) < .13)
        forest(img, r, line + 5 * S, 26 * S, 44 * S, 13 * S, 0)
        img = Image.fromarray(layer(np.asarray(img, float), line, 0, 0, S).clip(0, 255).astype("uint8"))
    d = ImageDraw.Draw(img)
    if kind == "rain":
        for _ in range(110):
            x, y, q = r.uniform(0, W), r.uniform((horizon - 70) * S, (ground - 24) * S), r.uniform(9, 20) * S
            d.line((x, y, x - q * .22, y + q), fill=235 if night else 40, width=S)
    if kind == "snow" or christmas:
        for _ in range(90):
            x, y, q = r.uniform(0, W), r.uniform((horizon - 70) * S, (ground - 20) * S), r.choice((1.2, 1.6, 2.2)) * S
            d.ellipse((x - q, y - q, x + q, y + q), fill=255, outline=None if night else 120, width=1)
    small = img.resize((w, h), Image.LANCZOS)
    b = np.asarray(small).copy()
    b[:max(0, horizon - 100)] = top; b[ground + 12:] = floor
    return Image.fromarray(b)


def lake(w, h, shore, seed, night=False, christmas=False):
    """The quiet one: mountains and a low sun or moon mirrored in still water, tall firs at the sides.
    `shore`: where the water starts. Plain sky above shore - 250 (tall) or - 130 (wide)."""
    W, H, tall = w * S, h * S, h > w
    rng, r = np.random.default_rng(seed + 7), random.Random(seed + 7)
    rise = 250 if tall else 130
    yy, a = np.arange(H)[:, None], np.arange(W)
    t = np.clip((yy - (shore - rise + 10) * S) / ((rise - 20) * S), 0, 1) ** 1.6
    sky = np.repeat((0 + 120 * t) if night else (255 - 52 * t), W, 1).astype(float)
    side = r.choice((-1, 1)); q = (40 if tall else 28) * S
    sx, sy = W * (.5 + side * r.uniform(.04, .12)), (shore - rise * .56) * S
    img = Image.fromarray(sky.clip(0, 255).astype("uint8"))
    if night:
        d = ImageDraw.Draw(img)
        for _ in range(46):
            x, y, p = r.uniform(0, W), r.uniform((shore - rise + 6) * S, (shore - rise * .4) * S), r.choice((1, 1, 1.6)) * S
            d.ellipse((x - p, y - p, x + p, y + p), fill=255)
        img = glow(img, sx, sy, q * 1.9, .5)
        ImageDraw.Draw(img).ellipse((sx - q, sy - q, sx + q, sy + q), fill=255)
    else:
        ImageDraw.Draw(img).ellipse((sx - q, sy - q, sx + q, sy + q), fill=255, outline=120, width=2 * S)
    sky = np.asarray(img, float)
    mist = 150 if night else 244
    for k, tone in enumerate((96, 62, 30) if night else (204, 158, 104)):
        # a valley in the middle, below the sun
        valley = np.exp(-((a - sx) / (W * (.2 + .05 * k))) ** 2)
        peak = rise * (.46 - .11 * k) * (1 - .62 * valley)
        line = (shore * S) - peak * S - noise(rng, W, (150 - 30 * k) * S, 7, .47) * rise * (.1 - .02 * k) * S
        line = np.minimum(line, shore * S - 3 * S)
        sky = layer(sky, line, tone, mist, rise * (.4 - .07 * k) * S)
        if christmas:
            cap = np.clip(1 - (yy - line[None, :]) / (rise * .1 * S) + noise(rng, W, 14 * S, 3)[None, :] * .5, 0, 1) * (yy >= line[None, :])
            sky = sky * (1 - cap * .85) + 250 * cap * .85
    img = Image.fromarray(sky.clip(0, 255).astype("uint8"))
    edge = np.full(W, shore * S - 5.0 * S) - np.abs(noise(rng, W, 60 * S, 3)) * 2 * S
    forest(img, r, edge, 14 * S, 30 * S, 8 * S, 26 if night else 70, 215 if christmas else None, lambda x: abs(x * S - sx) < W * .07)
    up = np.asarray(img, float).copy()
    top = shore * S
    # the water: the same upside down, a bit flatter, broken by ripples that grow towards the viewer
    out = up.copy()
    for y in range(top, H):
        far = (y - top) / max(1, H - top)
        src = int(np.clip(top - 1 - (y - top) * 1.12, 0, H - 1))
        shift = int(math.sin(y / (3.4 * S) + 5 * far) * (1 + 9 * far) * S + r.uniform(-1, 1) * (1 + 3 * far) * S)
        row = np.roll(up[src], shift)
        out[y] = row * .8 + (18 if night else 40)
    img = Image.fromarray(out.clip(0, 255).astype("uint8")); d = ImageDraw.Draw(img)
    d.line((0, top, W, top), fill=190 if night else 120, width=S)
    for _ in range(34 if tall else 26):  # glints
        y = top + (H - top) * r.random() ** 1.4 * .8; l = r.uniform(12, 60) * S * (.4 + (y - top) / (H - top)); x = sx + r.gauss(0, 1) * W * .2
        d.line((x - l / 2, y, x + l / 2, y), fill=235 if night else 255, width=S)
    # the near bank with the tall firs
    bank = (h - (96 if tall else 74)) * S
    ink, snow = 0, (225 if christmas else None)
    u = np.abs(a / W - .5) * 2
    line = bank + 14 * S - 26 * S * u ** 2 + noise(rng, W, 70 * S, 4, .45) * 3 * S
    fill = 255 if christmas else ink
    img = Image.fromarray(layer(np.asarray(img, float), line, fill, fill, S).clip(0, 255).astype("uint8")); d = ImageDraw.Draw(img)
    big = (250, 190, 140, 96, 64) if tall else (170, 140, 112, 84, 56)
    for s_, off in ((side, 0), (-side, 2)):
        for k, tree in enumerate(big[off:]):
            x = W * (.5 + s_ * (.5 - (.035 + .072 * k) * (1 if tall else .62))) + r.uniform(-5, 5) * S
            fir(d, r, x, float(line[int(min(max(x, 0), W - 1))]) + 8 * S, tree * r.uniform(.92, 1.06) * S, ink, snow, 1.15)
    if not christmas:
        for _ in range(150):  # grass along the water
            x = r.uniform(0, W); y = float(line[int(min(x, W - 1))]) + 3 * S; l = r.uniform(5, 15) * S
            d.line((x, y, x + r.uniform(-.35, .35) * l, y - l), fill=0, width=S)
    else:
        for _ in range(120):
            x, y, p = r.uniform(0, W), r.uniform((shore - rise + 10) * S, bank), r.choice((1.2, 1.6, 2.2)) * S
            d.ellipse((x - p, y - p, x + p, y + p), fill=255, outline=None if night else 120, width=1)
    b = np.asarray(img.resize((w, h), Image.LANCZOS)).copy()
    b[:max(0, shore - rise)] = 0 if night else 255; b[bank // S + 26:] = fill
    return Image.fromarray(b)
