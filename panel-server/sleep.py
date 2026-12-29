"""The sleep screen: clock, date, weather and three facts over a landscape. The X4 draws the time itself, every minute, from
the digits in the file, and picks today's date from the ones sent along; the rest is as old as the last download."""
import datetime as dt, math, time
from PIL import Image
import ha, settings
from draw import Draw, K, P, font
from pack import Pack, dither, flat
from scenery import lake, scene

EVERY = 30 * 60                 # seconds between downloads
KEEP = 90 * 60                  # older than this, the X4 shows its calm picture instead
STYLES = ("normal", "christmas")
LAYOUTS = ("vertical", "horizontal", "flipped")


def degrees(v): return "–" if v is None else f"{round(v)}°"


def facts(s, short):
    """Up to three (icon, small line, bold line), the most useful first."""
    out, now = [], dt.datetime.now()
    if s["event"]:
        t, whole, title = s["event"]; out.append(("calendar", title, ha.day_name(t, whole, short)))
    if s["vacuum"] == "error": out.append(("robot-vacuum-alert", "Vacuum", "Needs help"))
    if s["indoor"] is not None: out.append(("home-thermometer-outline", "Indoors", degrees(s["indoor"])))
    n = sum(bool(v) for _, _, _, v, _ in s["lights"])
    if n: out.append(("lightbulb-on", "Lights", f"{n} on"))
    return out[:3]


def turned(rect, layout):
    """A place on the 800x480 picture, on the turned one."""
    x, y, w, h = rect
    return [480 - y - h, x, h, w] if layout == "horizontal" else [y, 800 - x - w, h, w] if layout == "flipped" else [x, y, w, h]


def turn(im, layout): return im if layout == "vertical" else im.transpose(Image.ROTATE_270 if layout == "horizontal" else Image.ROTATE_90)


def digits(size, weight, height):
    """Each digit equally wide, so the time doesn't jump around."""
    f = font(size, weight); wide = max(math.ceil(f.getlength(c)) for c in "0123456789"); out = {}
    for c in "0123456789:":
        im = Image.new("L", (wide if c != ":" else math.ceil(f.getlength(":")), height), 255)
        Draw(im).d.text((im.width / 2, height / 2 + f.getbbox("0", anchor="ls")[1] / -2), c, font=f, fill=0, anchor="ms")
        out[c] = im
    return out


def compose(s, style, layout, day=None):
    """(the picture without time and date, where they go, colors)"""
    tall, w = layout == "vertical", s["weather"]
    W, H = (480, 800) if tall else (800, 480)
    night = bool(w and w["night"]) if w else not 7 <= dt.datetime.now().hour < 18
    kind = ha.SCENE.get(w["now"], "partly") if w else "partly"
    xmas = style == "christmas"
    im = dither(scene(W, H, 478 if tall else 308, (day or dt.date.today()).toordinal(), night, kind, xmas, 690 if tall else 392))
    p, c = Draw(im), P if night else K
    row = facts(s, tall)
    if tall:
        clock, date = (0, 36, 480, 168), (0, 212, 480, 44)
        if w:
            a = f"{degrees(w['temp'])}  {ha.WORDS.get(w['now'], w['now'].title())}"; n = font(34, "Bold").getlength(a)
            p.icon(240 - n / 2 - 8, 290, ha.ICON.get(w["now"], "weather-cloudy"), 46, c); p.text(240 - n / 2 + 26, 290, a, 34, "Bold", c)
            b = "   ".join(x for x in (f"High {degrees(w['high'])}" if w["high"] is not None else "", f"Low {degrees(w['low'])}" if w["low"] is not None else "") if x)
            p.text(240, 330, b, 25, "Regular", c, "mm")
            if w["next"]: p.text(240, 363, w["next"], 25, "Regular", c, "mm")
        x0, room, fy = 14, 452, 748
    else:
        clock, date = (36, 16, 460, 150), (36, 164, 430, 42)
        if w:
            p.icon(548, 56, ha.ICON.get(w["now"], "weather-cloudy"), 78, c); p.text(600, 56, degrees(w["temp"]), 72, "Bold", c)
            p.text(508, 112, ha.WORDS.get(w["now"], w["now"].title()), 28, "Bold", c)
            p.text(508, 146, "   ".join(x for x in (f"High {degrees(w['high'])}" if w["high"] is not None else "", f"Low {degrees(w['low'])}" if w["low"] is not None else "") if x), 24, "Regular", c)
            if w["next"]: p.text(508, 178, w["next"], 24, "Regular", c, room=276)
        x0, room, fy = 40, 720, 440
    c = K if xmas else P        # the ground: snow or dark forest
    f1, f2 = font(22, "Regular"), font(24, "Bold")
    need = [46 + max(min(f1.getlength(a), 170), f2.getlength(b)) for _, a, b in row]; gap = (room - sum(need)) / max(1, len(row))
    x = x0 + gap / 2
    for (icon, a, b), n in zip(row, need):
        p.icon(x + 18, fy, icon, 38, c); p.text(x + 46, fy - 15, a, 22, "Regular", c, room=n - 45); p.text(x + 46, fy + 15, b, 24, "Bold", c); x += n + gap
    return flat(im), clock, date, night


def compose_calm(style, layout, night):
    """The quiet one: time, date, one line of weather, a lake. Also what the X4 keeps for when it reaches nobody."""
    W, H, shore = (480, 800, 590) if layout == "vertical" else (800, 480, 335)
    im = dither(lake(W, H, shore, dt.date.today().toordinal(), night, style == "christmas"))
    return flat(im), *(((0, 58, 480, 168), (0, 240, 480, 96)) if layout == "vertical" else ((0, 6, 800, 146), (0, 156, 800, 46))), night


def calm_strip(day, w, h, tall):
    """Date and what was last heard about that day's weather: measured today, else the saved forecast."""
    im = Image.new("L", (w, h), 255); d = Draw(im); s = ha.remembered(); icon = line = None
    if s:
        at = dt.datetime.fromtimestamp(s["at"]); f = s["days"].get(f"{day:%Y%m%d}")
        if at.date() == day and dt.datetime.now() - at < dt.timedelta(hours=6): icon, line = s["now"], f"{degrees(s['temp'])} at {at:%-I:%M %p}"
        elif f: icon, line = f[0], ha.WORDS.get(f[0], f[0]) + f" {degrees(f[1])}" + (f" / {degrees(f[2])}" if f[2] is not None else "")
    date = f"{day:%A, %B} {day.day}"
    if tall:
        d.text(w / 2, 26 if line else 34, date, 34, "Medium", K, "mm")
        if line: n = font(27, "Regular").getlength(line); d.icon(w / 2 - n / 2 - 6, 72, ha.ICON.get(icon, "weather-cloudy"), 34); d.text(w / 2 - n / 2 + 20, 72, line, 27, "Regular")
    else:
        a, b = font(30, "Medium").getlength(date), font(27, "Regular").getlength(line) if line else 0
        x = (w - a - (b + 74 if line else 0)) / 2; d.text(x, h / 2, date, 30, "Medium")
        if line: d.icon(x + a + 48, h / 2, ha.ICON.get(icon, "weather-cloudy"), 34); d.text(x + a + 74, h / 2, line, 27, "Regular")
    return im


def date_strip(day, w, h, tall):
    im = Image.new("L", (w, h), 255)
    Draw(im).text(w / 2 if tall else 4, h / 2, f"{day:%A, %B} {day.day}", 32, "Medium", K, "mm" if tall else "lm"); return im


def sun(): return (ha.remembered() or {}).get("sun") or [420, 1050]


def pack(style, layout, s=None, calm=None):
    """`calm`: None, "day", "night", or "now" for whichever it is."""
    tall = layout == "vertical"
    if calm:
        n = dt.datetime.now(); r, e = sun(); night = calm == "night" or (calm == "now" and not r <= n.hour * 60 + n.minute < e)
        im, clock, date, night = compose_calm(style, layout, night)
    else: im, clock, date, night = compose(s or ha.snapshot(), style, layout)
    today = dt.date.today()
    p = Pack(turn(im, layout), 2, v=1, again=EVERY, stamp=settings.stamp(), made=int(time.time()), sun=sun(), keep=0 if calm in ("day", "night") else KEEP)
    p.info["clock"] = {"r": turned(clock, layout), "dir": {"vertical": 0, "horizontal": 1, "flipped": 3}[layout], "center": tall or bool(calm), "inv": night,
                       "g": {k: p.add(turn(g, layout)) for k, g in digits(168 if calm else 184 if tall else 178, "Regular" if night else "Light", clock[3]).items()}}
    strip = calm_strip if calm else date_strip
    p.info["days"] = {"r": turned(date, layout), "inv": night,
                      "d": {f"{d:%Y%m%d}": p.add(turn(strip(d, date[2], date[3], tall), layout)) for d in (today + dt.timedelta(days=n) for n in range(8))}}
    return p


def preview(style, layout, s, now=None, calm=None):
    """The whole picture as the X4 shows it, upright. `calm`: None, "day" or "night"."""
    im, clock, date, night = compose_calm(style, layout, calm == "night") if calm else compose(s, style, layout); now, tall = now or dt.datetime.now(), layout == "vertical"
    def put(g, x, y): im.paste(P if night else K, (int(x), y), g.point(lambda v: 255 if v < 128 else 0))
    g = digits(168 if calm else 184 if tall else 178, "Regular" if night else "Light", clock[3]); t = [g[c] for c in now.strftime("%-I:%M")]
    x = clock[0] + ((clock[2] - sum(i.width for i in t)) // 2 if tall or calm else 0)
    for i in t: put(i, x, clock[1]); x += i.width
    put((calm_strip if calm else date_strip)(now.date(), date[2], date[3], tall), date[0], date[1]); return im
