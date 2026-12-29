"""Text, icons and boxes on a gray picture."""
import glob, logging, os
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

logging.getLogger("fontTools").setLevel(logging.ERROR)
FONTS = os.environ.get("FONTS", "/usr/share/fonts")
def _find(name):
    hit = glob.glob(f"{FONTS}/**/{name}", recursive=True)
    if not hit: raise SystemExit("font missing: " + name)
    return hit[0]
ICONS = _find(os.environ.get("ICON_FONT", "materialdesignicons-webfont.ttf"))
code = {}
for cp, n in TTFont(ICONS).getBestCmap().items(): code.setdefault(n, chr(cp))
_cache = {}
def font(size, weight="Medium"):
    if (size, weight) not in _cache: _cache[size, weight] = ImageFont.truetype(ICONS if weight == "icon" else _find(f"Roboto-{weight}.ttf"), size)
    return _cache[size, weight]

K, D, L, P = 0, 85, 170, 255


class Draw:
    def __init__(self, im): self.im, self.d = im, ImageDraw.Draw(im)
    def text(self, x, y, s, size=28, weight="Medium", c=K, a="lm", room=None):
        """`room`: shorten with ... to this width."""
        f = font(size, weight)
        if room and f.getlength(s) > room:
            while s and f.getlength(s + "…") > room: s = s[:-1]
            s = s.rstrip() + "…"
        self.d.text((x, y), s, font=f, fill=c, anchor=a); return f.getlength(s)
    def icon(self, x, y, name, size=40, c=K): self.d.text((x, y), code.get(name) or code["help-circle-outline"], font=font(size, "icon"), fill=c, anchor="mm")
    def box(self, x, y, w, h, fill=None, line=K, width=2, r=14): self.d.rounded_rectangle((x, y, x + w - 1, y + h - 1), r, fill=fill, outline=line, width=width)
    def rule(self, y, x0=24, x1=456, c=L, width=2): self.d.line((x0, y, x1, y), fill=c, width=width)
