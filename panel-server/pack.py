"""The picture files the X4 downloads: an ordinary BMP with a description (JSON) and small extra pictures behind it.

BMP | extra pictures (1 bit, rows padded to bytes, 1 = ink) | JSON | "PNL1" | JSON offset | JSON length
"""
import json, struct
import numpy as np
from PIL import Image

W, H = 480, 800
LEVELS = (0, 85, 170, 255)      # what the palette of the file says
SEEN = (0, 43, 125, 255)        # how light the X4 Classic really shows them (measured by CrossPoint)


def _palette(levels):
    p = Image.new("P", (1, 1)); p.putpalette([v for g in levels for v in (g, g, g)] + [0] * (768 - 3 * len(levels)))
    return p


def dither(im, levels=SEEN):
    """A gray picture in the four grays of the screen, finely dotted in between."""
    idx = np.asarray(im.convert("RGB").quantize(palette=_palette(levels), dither=Image.FLOYDSTEINBERG))
    return Image.fromarray(np.array(LEVELS, "uint8")[idx.clip(0, 3)])


def flat(im):
    """The nearest of the four grays: for text and lines."""
    return Image.fromarray(((np.asarray(im.convert("L")).astype(int) * 3 + 127) // 255 * 85).astype("uint8"))


def bmp(im, bits):
    a = np.asarray(im.convert("L")).astype(int)
    assert a.shape == (H, W), a.shape
    if bits == 1:
        colors, body = (0, 255), np.packbits(a[::-1] > 127, axis=1).tobytes()
    else:
        v = ((a * 3 + 127) // 255).reshape(H, W // 4, 4)[::-1]
        colors, body = LEVELS, (v[..., 0] << 6 | v[..., 1] << 4 | v[..., 2] << 2 | v[..., 3]).astype("uint8").tobytes()
    off = 54 + 4 * len(colors)
    return (struct.pack("<2sIHHI", b"BM", off + len(body), 0, 0, off)
            + struct.pack("<IiiHHIIiiII", 40, W, H, 1, bits, 0, len(body), 0, 0, len(colors), len(colors))
            + b"".join(bytes((v, v, v, 0)) for v in colors) + body)


class Pack:
    def __init__(self, im, bits, **info):
        self.data, self.info = bytearray(bmp(im, bits)), info

    def add(self, im):
        """An extra picture (black = ink): its place in the file, width and height."""
        at = len(self.data); self.data += np.packbits(np.asarray(im.convert("L")) < 128, axis=1).tobytes()
        return [at, im.width, im.height]

    def bytes(self):
        j = json.dumps(self.info, separators=(",", ":")).encode()
        return bytes(self.data) + j + b"PNL1" + struct.pack("<II", len(self.data), len(j))
