"""The pages: black and white, 480x800. Each returns a Pack whose `items` are the places Up and Down move between;
the X4 inverts the chosen one itself. `act` goes back to the server when it is pressed, `hold` when it is held."""
import datetime as dt, time, zlib
from PIL import Image
import ha, settings, sleep
from draw import Draw, K, P, font
from pack import Pack, W, H

TABS = (("home", "home-variant"), ("lights", "lightbulb"), ("vacuum", "robot-vacuum"), ("weather", "weather-partly-cloudy"),
        ("lists", "format-list-checks"), ("remote", "remote-tv"), ("sleep", "power-sleep"))


def tabs():
    """Only what is set up in entities.json gets a tab. Home and the sleep screen are always there."""
    return [t for t in TABS if t[0] in ("home", "sleep") or ha.CFG.get("tv" if t[0] == "remote" else t[0])]


chosen, current, started = set(), {"n": 0, "page": 0}, 0      # rooms ticked, the list on show, when a cleaning was asked for


class Page(Draw):
    def __init__(self, name, ok, footer=None):
        super().__init__(Image.new("L", (W, H), P)); self.name, self.items, self.keys, self.check = name, [], None, 0      # check: seconds until the X4 looks again, 0 = no need
        shown = tabs(); step = min(96, 384 // (len(shown) - 1))
        for k, (n, icon) in enumerate(shown):       # the open tab: a thick line under it, like the workspaces on the desktop
            x = k * step + 48
            self.icon(x, 40, icon, 38)
            if n == name: self.d.rounded_rectangle((x - 24, 65, x + 24, 72), 4, fill=K, corners=(True, True, False, False))
        self.d.line((0, 72, W, 72), fill=K, width=2); self.d.line((0, 752, W, 752), fill=K, width=2)
        for k, v in enumerate(footer or ("Exit", ok, "< Tab", "Tab >")):
            self.text(k * 120 + 60, 776, v, 22, "Medium", K, "mm")
            if k: self.d.line((k * 120, 760, k * 120, 792), fill=K, width=1)
        if name not in ("sleep", "remote"): self.text(240, 736, ("Sample data, " if ha.SAMPLE else "") + dt.datetime.now().strftime("as of %-I:%M %p"), 20, "Regular", K, "mm")

    def item(self, x, y, w, h, act, hold=None):
        self.items.append({"r": [x, y, w, h], "act": act} | ({"hold": hold} if hold else {}))

    def radio(self, x, y, on):
        self.d.ellipse((x - 14, y - 14, x + 14, y + 14), outline=K, width=3)
        if on: self.d.ellipse((x - 7, y - 7, x + 7, y + 7), fill=K)

    def pack(self, sel=0):
        names = [n for n, _ in tabs()]; k = names.index(self.name) if self.name in names else 0
        # light gray becomes dots, text stays sharp
        a = self.im.point(lambda v: 255 if v > 200 else v if 130 < v else 0)
        im = a.convert("1", dither=Image.FLOYDSTEINBERG).convert("L")
        # `hash`: everything but the "as of" line, so the X4 can skip a repaint that would change nothing
        same = im.copy(); same.paste(P, (0, 724, W, 750)); same = zlib.crc32(repr((self.items, self.keys, settings.stamp())).encode(), zlib.crc32(same.tobytes()))
        return Pack(im, 1, v=1, hash=same, made=int(time.time()), check=self.check, id=self.name, prev=names[k - 1], next_page=names[(k + 1) % len(names)],
                    stamp=settings.stamp(), **({"keys": self.keys} if self.keys else {}),
                    sel=min(sel, max(0, len(self.items) - 1)), items=self.items)


def home(sel=0):
    s, p, now = ha.snapshot(), Page("home", "Open"), dt.datetime.now()
    p.text(24, 128, now.strftime("%A"), 60, "Bold"); p.text(24, 184, now.strftime("%B %-d"), 32, "Regular"); p.rule(218, c=K)
    w = s["weather"]
    if w:
        p.icon(72, 284, ha.ICON.get(w["now"], "weather-cloudy"), 92); n = p.text(136, 284, sleep.degrees(w["temp"]), 84, "Bold")
        p.text(456, 264, ha.WORDS.get(w["now"], w["now"].title()), 28, "Medium", K, "rm")
        if w["high"] is not None: p.text(456, 302, f"High {sleep.degrees(w['high'])}  Low {sleep.degrees(w['low'])}", 26, "Regular", K, "rm")
    elif ha.CFG["weather"]: p.text(24, 284, "No weather right now", 30, "Regular")
    on = sum(bool(v) for _, _, _, v, _ in s["lights"])
    rows = [("lightbulb-on" if on else "lightbulb-outline", "Lights", f"{on} on" if on else "All off", "go:lights")] if s["lights"] else []
    rows += [("power-sleep", "Sleep screen", settings.load()["style"].capitalize(), "go:sleep")]
    if ha.CFG.get("vacuum"): rows.append(("robot-vacuum", "Vacuum", (s["vacuum"] or "No answer").replace("_", " ").capitalize(), "go:vacuum"))
    if s["indoor"] is not None: rows.append(("home-thermometer-outline", "Indoors", sleep.degrees(s["indoor"]) + (f"  {round(s['humidity'])}%" if s["humidity"] is not None else ""), None))
    if s["event"]: rows.append(("calendar", s["event"][2], ha.day_name(s["event"][0], s["event"][1]), None))
    elif s["power"] is not None: rows.append(("flash", "Power now", f"{round(s['power'])} W", None))
    y = 356 if ha.CFG["weather"] else 236
    for icon, a, b, act in rows:
        p.icon(50, y + 34, icon, 42); n = p.text(446, y + 34, b, 30, "Bold", K, "rm"); p.text(92, y + 34, a, 32, "Medium", room=446 - 92 - n - 14)
        if act: p.item(12, y, 456, 66, act)
        y += 73
    return p.pack(sel)


def lights(sel=0):
    p, all_ = Page("lights", "On / off"), ha.lights()
    p.text(24, 108, "Lights", 36, "Bold"); p.text(456, 108, f"{sum(bool(l[3]) for l in all_)} of {len(all_)} on", 28, "Regular", K, "rm")
    y, h = 136, min(86, 570 // (len(all_) + 1)); r = min(28, h // 2 - 8)
    for k, (eid, name, icon, v, dim) in enumerate([("all", "All lights", "power", 0, False)] + all_):
        m = y + h // 2 - 3
        if eid != "all": p.d.ellipse((52 - r, m - r, 52 + r, m + r), fill=K if v else None, outline=K, width=2)
        p.icon(52, m, icon, 36, P if v else K); p.text(98, m, name, 32, "Bold" if v else "Medium", room=250)
        if eid != "all": p.text(446, m, "No answer" if v is None else "Off" if not v else f"{v}%" if dim else "On", 30, "Bold" if v else "Regular", K, "rm")
        if 0 < k < len(all_): p.rule(y + h - 2)
        p.item(12, y, 456, h - 6, ("off:" if (any(l[3] for l in all_) if eid == "all" else v) else "on:") + eid, "dim:" + eid if eid.startswith("light.") else None); y += h
    if ha.settling(*(l[0] for l in all_)): p.check = 3
    p.text(240, 708, "Hold On / off for brightness", 22, "Regular", K, "mm")
    return p.pack(sel)


def sleep_page(sel=0, used=True):
    p, now, s = Page("sleep", "Choose"), settings.load(), ha.snapshot()
    p.text(24, 108, "Sleep screen", 36, "Bold")
    if not used: p.text(240, 738, "Shown when it falls asleep in Panels", 22, "Regular", K, "mm")
    tall = now["layout"] == "vertical"; tw, th = (174, 290) if tall else (212, 127)
    for k, (style, name) in enumerate((("normal", "Normal"), ("christmas", "Christmas"))):
        x, y = 24 + k * 222, 140; im = sleep.preview(style, now["layout"], s, calm=("night" if s["weather"] and s["weather"]["night"] else "day") if now["calm"] else None).resize((tw, th), Image.LANCZOS)
        ox, oy = x + (210 - tw) // 2 if tall else x - 1, y + 12 + (0 if tall else 80)
        p.im.paste(im.convert("1").convert("L"), (ox, oy)); p.d.rectangle((ox - 1, oy - 1, ox + tw, oy + th), outline=K, width=2)
        on = style == now["style"]
        p.radio(x + 24, 480, on); p.text(x + 48, 480, name, 28, "Bold" if on else "Medium")
        p.item(x, 454, 210, 52, "style:" + style)
    y = 516
    for layout, name in (("vertical", "Vertical"), ("horizontal", "Horizontal"), ("flipped", "Horizontal, other way up")):
        on = layout == now["layout"]; p.radio(48, y + 24, on); p.text(78, y + 24, name, 28, "Bold" if on else "Medium")
        p.item(12, y, 456, 48, "layout:" + layout); y += 50
    p.rule(y + 2); p.icon(48, y + 32, "checkbox-marked" if now["calm"] else "checkbox-blank-outline", 36)
    p.text(78, y + 32, "Calm: only time, date and sky", 28, "Bold" if now["calm"] else "Medium"); p.item(12, y + 8, 456, 48, "calm:")
    return p.pack(sel)


def vacuum(sel=0):
    p, v = Page("vacuum", "Choose"), ha.vacuum(); s, now = v["state"], dt.datetime.now()
    away = s in ("cleaning", "returning", "paused")
    starting = not away and time.time() - started < 60
    if starting or ha.settling(ha.CFG["vacuum"]): p.check = 8
    name = "Starting" if starting else {None: "No answer", "error": "Needs help"}.get(s, (s or "").replace("_", " ").capitalize())
    if v["error"] and s == "error": line = v["error"]
    elif s == "cleaning": line = ", ".join(x for x in ((v["room"] or "").replace("_", " ").capitalize(), f"{v['minutes']} min" if v["minutes"] is not None else "") if x)
    elif v["last"]: n = (now.date() - v["last"].date()).days; line = "Last cleaned " + ("today" if n == 0 else "yesterday" if n == 1 else f"{n} days ago" if n < 60 else "long ago")
    else: line = ""
    p.icon(78, 140, "robot-vacuum-alert" if s == "error" else "robot-vacuum", 96); p.text(146, 118, name, 44, "Bold"); p.text(146, 166, line, 26, "Regular", room=310)
    if v["battery"] is not None:
        p.icon(40, 222, "battery", 32); p.text(62, 222, f"{v['battery']}%", 28, "Bold"); p.box(150, 212, 306, 20, r=10)
        p.d.rounded_rectangle((154, 216, 154 + max(12, 298 * min(100, v["battery"]) // 100), 227), 6, fill=K)
    y = 262
    def button(x, y, w, h, icon, text, act):
        p.box(x, y, w, h); n = font(27, "Bold").getlength(text); m = x + (w - n - 38) / 2
        p.icon(m + 14, y + h // 2, icon, 32); p.text(m + 38, y + h // 2, text, 27, "Bold"); p.item(x, y, w, h, act)
    if away:
        go = ("play", "Continue", "vacuum:start") if s == "paused" else ("pause", "Pause", "vacuum:pause")
        if s != "returning": button(24, y + 20, 432, 84, *go); y += 104
        if s != "returning": button(24, y + 20, 432, 84, "home-import-outline", "Send to dock", "vacuum:return_to_base")
        else: button(24, y + 20, 432, 84, "pause", "Stop here", "vacuum:pause")
        return p.pack(sel)
    if ha.CFG["rooms"]: p.text(24, y + 16, "Rooms", 28, "Bold"); p.text(456, y + 16, f"{len(chosen)} chosen" if chosen else "Everywhere", 26, "Regular", K, "rm"); y += 42
    for r in ha.CFG["rooms"]:
        on = r["id"] in chosen
        p.icon(50, y + 32, "checkbox-marked" if on else "checkbox-blank-outline", 38); p.text(90, y + 32, r["name"], 31, "Bold" if on else "Medium"); p.icon(436, y + 32, r["icon"], 36)
        p.item(12, y, 456, 64, f"room:{r['id']}"); y += 68
    if s in ("docked", "idle") and not starting:
        if ha.CFG["vacuum_mode"]: button(24, y + 14, 210, 76, "play", "Vacuum", "clean:vacuum"); button(246, y + 14, 210, 76, "water", "Vac + mop", "clean:mop")
        else: button(24, y + 14, 432, 76, "play", "Vacuum", "clean:vacuum")
    elif s: button(24, y + 14, 432, 76, "home-import-outline", "Send to dock", "vacuum:return_to_base")
    return p.pack(sel)


def weather(sel=0):
    p, w = Page("weather", "Refresh"), ha.weather()
    if not w: p.text(240, 380, "No weather right now", 32, "Regular", K, "mm"); return p.pack()
    p.icon(76, 146, ha.ICON.get(w["now"], "weather-cloudy"), 100); p.text(138, 142, sleep.degrees(w["temp"]), 80, "Bold")
    p.text(456, 118, ha.WORDS.get(w["now"], w["now"].title()), 27, "Bold", K, "rm")
    if w["high"] is not None: p.text(456, 154, f"{sleep.degrees(w['high'])} / {sleep.degrees(w['low'])}", 28, "Regular", K, "rm")
    x = 24
    for icon, t in (("thermometer", "Feels " + sleep.degrees(w["feels"]) if w["feels"] is not None else None), ("weather-windy", w["wind"]), ("water-percent", f"{round(w['wet'])}%" if w["wet"] is not None else None)):
        if t: p.icon(x + 14, 226, icon, 30); x += 36 + p.text(x + 34, 226, t, 25, "Regular") + 26
    p.rule(256, c=K); y = 256
    if w["hours"]:
        for k, (t, c, deg, wet) in enumerate(w["hours"]):
            x = 57 + k * 91
            p.text(x, 284, ha.hour(t), 24, "Regular", K, "mm"); p.icon(x, 326, ha.ICON.get(c, "weather-cloudy"), 44); p.text(x, 370, sleep.degrees(deg), 30, "Bold", K, "mm")
            if wet and wet >= 20: p.text(x, 400, f"{round(wet)}%", 22, "Regular", K, "mm")
        p.rule(422, c=K); y = 422
    days = w["days"][:6 if y > 300 else 7]; hi = [d[2] for d in days if d[2] is not None]; lo = [d[3] for d in days if d[3] is not None]
    if days and hi:
        a, b = min(lo or hi), max(hi); h = min(56, (718 - y) // len(days)); at = lambda v: 252 + 132 * (v - a) / max(1, b - a)
        for d, c, top, low in days:
            m = y + h // 2 + 4
            p.text(24, m, "Today" if d == dt.date.today() else f"{d:%a}", 28, "Bold" if d == dt.date.today() else "Medium"); p.icon(140, m, ha.ICON.get(c, "weather-cloudy"), 38)
            if low is not None: p.text(232, m, sleep.degrees(low), 27, "Regular", K, "rm"); p.d.rounded_rectangle((at(low) - 5, m - 5, at(top) + 5, m + 5), 5, fill=K)
            p.text(456, m, sleep.degrees(top), 28, "Bold", K, "rm"); y += h
    return p.pack()


def lists(sel=0):
    all_ = ha.CFG["lists"]; n = current["n"] % len(all_); l = all_[n]; got = ha.items(l["id"]); p = Page("lists", "Choose")
    p.text(24, 114, l["name"], 38, "Bold"); left = [i for i in got or [] if not i[2]]
    p.text(400, 114, "No answer" if got is None else f"{len(left)} open" if left else "All done", 27, "Regular", K, "rm"); p.icon(436, 114, "chevron-right", 40)
    p.item(12, 82, 456, 62, f"list:{n + 1}"); p.rule(150, c=K)
    per = 8; pages = max(1, -(-len(got or []) // per)); at = current["page"] % pages; y = 158
    for uid, text, done in (got or [])[at * per:at * per + per]:
        p.icon(48, y + 31, "checkbox-marked" if done else "checkbox-blank-outline", 38); text = " ".join(text.split()); f = "Regular" if done else "Medium"
        rows, size = [(text, y + 31)], 30
        if font(30, f).getlength(text) > 370:       # two smaller lines
            size, a = 24, text
            while font(24, f).getlength(a) > 370: a = a.rpartition(" ")[0] if " " in a else a[:-1]
            rows = [(a, y + 18), (text[len(a):].strip(), y + 45)] if len(a) < len(text) else [(text, y + 31)]
        for t, m in rows:
            w = p.text(84, m, t, size, f, room=370)
            if done: p.d.line((84, m + 2, 84 + w, m + 2), fill=K, width=2)
        p.item(12, y, 456, 62, f"tick:{l['id']}|{uid}"); y += 64
    if got == []: p.icon(240, 380, "check-circle-outline", 96); p.text(240, 460, "Nothing on this list", 28, "Regular", K, "mm")
    if pages > 1: p.text(240, y + 22, f"More ({at + 1} of {pages})", 26, "Bold", K, "mm"); p.item(12, y, 456, 44, "more:")
    return p.pack(sel)


def remote(sel=0):
    if not ha.tv():
        p = Page("remote", "Try again"); p.icon(240, 190, "remote-tv", 120); p.text(240, 290, "TV not connected yet", 34, "Bold", K, "mm")
        for k, t in enumerate(("In Home Assistant:", "Settings > Devices & services", "> Add integration", "> Android TV Remote", "Then type the code the TV shows.")): p.text(240, 360 + k * 42, t, 27, "Regular", K, "mm")
        return p.pack()
    p = Page("remote", "", ("Back", "OK", "Left", "Right"))
    p.keys = {"up": ["tv:DPAD_UP", "tv:VOLUME_UP", 1], "down": ["tv:DPAD_DOWN", "tv:VOLUME_DOWN", 1], "left": ["tv:DPAD_LEFT", "tv:HOME"], "right": ["tv:DPAD_RIGHT", "tv:MEDIA_PLAY_PAUSE"],
              "ok": ["tv:DPAD_CENTER", "tv:POWER"], "back": ["tv:BACK", "go:home"]}
    p.text(24, 112, "TV remote", 36, "Bold"); p.text(300, 162, "Tap", 25, "Regular", K, "mm"); p.text(410, 162, "Hold", 25, "Regular", K, "mm"); p.rule(184, c=K); y = 188
    for name, tap, icon, hold in (("Side up", "chevron-up", "volume-plus", "Volume"), ("Side down", "chevron-down", "volume-minus", "Volume"), ("Left", "chevron-left", "home-outline", "Home"),
                                  ("Right", "chevron-right", "play-pause", "Play"), ("OK", "circle-outline", "power", "On / off"), ("Back", "arrow-left", "exit-to-app", "Leave")):
        p.text(24, y + 42, name, 31, "Medium")
        if name == "OK": p.text(300, y + 42, "OK", 34, "Bold", K, "mm")
        else: p.icon(300, y + 42, tap, 50)
        p.icon(410, y + 30, icon, 40); p.text(410, y + 66, hold, 21, "Regular", K, "mm"); y += 88
        if name != "Back": p.rule(y)
    return p.pack()


def page(name, sel=0, used=True):
    if name not in [n for n, _ in tabs()]:      # the reader may still remember a tab that is gone
        p = Page(name, "Refresh"); p.text(240, 380, "Not set up", 34, "Bold", K, "mm"); p.text(240, 430, "It belongs in entities.json", 26, "Regular", K, "mm"); return p.pack()
    return sleep_page(sel, used) if name == "sleep" else PAGES[name](sel)


PAGES = {"home": home, "lights": lights, "vacuum": vacuum, "weather": weather, "lists": lists, "remote": remote, "sleep": sleep_page}
