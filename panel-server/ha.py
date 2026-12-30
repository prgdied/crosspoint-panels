"""What the panels need from Home Assistant. Without a token everything is sample data."""
import datetime as dt, json, os, queue, threading, time, urllib.request
from concurrent.futures import ThreadPoolExecutor

URL = os.environ.get("HA_URL", "http://homeassistant:8123").rstrip("/")
TOKEN = os.environ.get("HA_TOKEN", "").strip()
SAMPLE = not TOKEN
CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "entities.json")))
for k in ("lights", "calendars", "rooms", "lists"): CFG.setdefault(k, [])     # everything may be left out
for k in ("weather", "indoor", "humidity", "power", "vacuum", "vacuum_sensors", "vacuum_mode", "vacuum_last", "tv"): CFG.setdefault(k, None)
sample_on = {"light.couch_lamp": 80, "light.corner_lamp": 30, "switch.christmas_tree": 100}


def call(path, body=None):
    q = urllib.request.Request(URL + "/api/" + path, None if body is None else json.dumps(body).encode(),
                               {"Authorization": "Bearer " + TOKEN, "Content-Type": "application/json"})
    with urllib.request.urlopen(q, timeout=8) as a: return json.load(a)


def state(eid):
    if not eid: return None
    try: return call("states/" + eid)
    except Exception as e: print("ha:", eid, e, flush=True); return None


# Home Assistant takes a moment to switch a lamp and longer to say so. The X4 doesn't wait for that: orders go into a
# queue, and until the lamp reports back (or a few seconds have passed) the pages show what it was told to do.
believed = {}       # entity -> (value, until)
bright = {}         # light -> the last brightness seen, for showing it when it is switched on again
orders = queue.Queue()


def believe(eid, value, seconds=4): believed[eid] = (value, time.time() + seconds)


def belief(eid, real):
    """What to show for this entity."""
    if eid not in believed: return real
    value, until = believed[eid]
    if time.time() > until or real == value: believed.pop(eid, None); return real
    return value


def settling(*eids): return any(e in believed for e in eids)


def order(path, body, *eids): orders.put((path, body, eids))


def carry_out():
    while True:
        path, body, eids = orders.get()
        try: call(path, body)
        except Exception as e:
            print("ha: order failed:", path, e, flush=True)
            for i in eids: believed.pop(i, None)


threading.Thread(target=carry_out, daemon=True).start()


def lights():
    """[(entity, name, icon, percent or None if unknown, dimmable)]"""
    if SAMPLE: return [(l["id"], l["name"], l["icon"], sample_on.get(l["id"], 0), l["id"].startswith("light.")) for l in CFG["lights"]]
    with ThreadPoolExecutor(8) as p: got = list(p.map(lambda l: state(l["id"]), CFG["lights"]))
    out = []
    for l, s in zip(CFG["lights"], got):
        b = (s or {}).get("attributes", {}).get("brightness"); i = l["id"]
        v = None if not s or s["state"] in ("unavailable", "unknown") else 0 if s["state"] != "on" else max(1, round(b / 2.55)) if b else 100
        if v is not None: v = belief(i, v)
        if v: bright[i] = v
        out.append((i, l["name"], l["icon"], v, i.startswith("light.")))
    return out


def switch(eid, on):
    """Only what is listed in entities.json can be switched. "all" is every one of them."""
    ids = [l["id"] for l in CFG["lights"]]
    targets = ids if eid == "all" else [eid] if eid in ids else []
    if SAMPLE:
        for i in targets: sample_on[i] = 100 if on else 0
        return
    for i in targets: believe(i, bright.get(i, 100) if on else 0)
    if targets: order("services/homeassistant/turn_" + ("on" if on else "off"), {"entity_id": targets}, *targets)


def toggle(eid):
    now = {i: v for i, _, _, v, _ in lights()}
    switch(eid, not (any(now.values()) if eid == "all" else now.get(eid)))


def dim(eid):
    """The next of 100, 60 and 30 percent."""
    now = next((v for i, _, _, v, _ in lights() if i == eid and i.startswith("light.")), None)
    if now is None: return
    to = 60 if now > 60 else 30 if now > 30 else 100
    if SAMPLE: sample_on[eid] = to; return
    believe(eid, to); order("services/light/turn_on", {"entity_id": eid, "brightness_pct": to}, eid)


def number(eid):
    try: return float(state(eid)["state"])
    except (TypeError, ValueError): return None


def when(e):
    v = e.get("dateTime") or e.get("date")
    t = dt.datetime.fromisoformat(v)
    return t.astimezone().replace(tzinfo=None) if t.tzinfo else t


def next_event():
    """(start, whole day, title) of the next thing in the coming week."""
    now = dt.datetime.now()
    if SAMPLE: return ((now + dt.timedelta(days=1)).replace(hour=9, minute=30), False, "Dentist")
    out = []
    for c in CFG["calendars"]:
        try:
            for e in call(f"calendars/{c}?start={now:%Y-%m-%dT%H:%M:%S}&end={now + dt.timedelta(days=7):%Y-%m-%dT%H:%M:%S}"):
                t, day = when(e["start"]), "date" in e["start"] and "dateTime" not in e["start"]
                if t >= now or (day and t.date() >= now.date()): out.append((t, day, e.get("summary") or "Busy"))
        except Exception as x: print("ha:", c, x, flush=True)
    return min(out, default=None)


WORDS = {"clear-night": "Clear", "sunny": "Sunny", "partlycloudy": "Partly cloudy", "cloudy": "Cloudy", "fog": "Fog", "rainy": "Rain",
         "pouring": "Heavy rain", "snowy": "Snow", "snowy-rainy": "Sleet", "lightning": "Thunder", "lightning-rainy": "Storms",
         "hail": "Hail", "windy": "Windy", "windy-variant": "Windy", "exceptional": "Severe"}
SCENE = {"clear-night": "clear", "sunny": "clear", "windy": "clear", "partlycloudy": "partly", "windy-variant": "partly", "cloudy": "cloudy",
         "fog": "fog", "rainy": "rain", "pouring": "rain", "lightning-rainy": "rain", "lightning": "rain", "hail": "rain", "snowy": "snow", "snowy-rainy": "snow"}
ICON = {"clear-night": "weather-night", "sunny": "weather-sunny", "partlycloudy": "weather-partly-cloudy", "cloudy": "weather-cloudy",
        "fog": "weather-fog", "rainy": "weather-rainy", "pouring": "weather-pouring", "snowy": "weather-snowy", "snowy-rainy": "weather-snowy-rainy",
        "lightning": "weather-lightning", "lightning-rainy": "weather-lightning-rainy", "hail": "weather-hail", "windy": "weather-windy",
        "windy-variant": "weather-windy-variant"}


def forecast(kind):
    try:
        r = call("services/weather/get_forecasts?return_response", {"entity_id": CFG["weather"], "type": kind})
        return r["service_response"][CFG["weather"]]["forecast"]
    except Exception as e: print("ha: forecast", kind, e, flush=True); return []


def sample_weather():
    now = dt.datetime.now(); kinds = ("partlycloudy", "rainy", "cloudy", "sunny", "snowy", "partlycloudy")
    return {"now": "partlycloudy", "temp": 38, "high": 41, "low": 29, "next": "Tomorrow: rain, 39°", "night": not 7 <= now.hour < 17,
            "feels": 33, "wind": "9 mph", "wet": 61, "sun": [442, 1009],
            "hours": [(now + dt.timedelta(hours=3 * k + 1), c, t, r) for k, (c, t, r) in enumerate((("partlycloudy", 40, 0), ("cloudy", 37, 10), ("cloudy", 34, 30), ("rainy", 33, 80), ("rainy", 32, 90)))],
            "days": [(now.date() + dt.timedelta(days=k), c, h, l) for k, (c, h, l) in enumerate(zip(kinds, (41, 39, 44, 47, 33, 38), (29, 30, 31, 28, 22, 25)))]}


SAVED = os.path.join(os.environ.get("DATA", "/data"), "weather.json")


def remember(w):
    """The last weather that arrived, for the calm sleep screen."""
    keep = {"at": time.time(), "now": w["now"], "temp": w["temp"], "sun": w["sun"], "days": {f"{d:%Y%m%d}": [c, h, l] for d, c, h, l in w["days"]}}
    with open(SAVED + ".tmp", "w") as f: json.dump(keep, f)
    os.replace(SAVED + ".tmp", SAVED)


def remembered():
    try: return json.load(open(SAVED))
    except (FileNotFoundError, ValueError): return None


def reachable():
    if SAMPLE: return False
    try: call(""); return True
    except Exception as e: print("ha: not reachable:", e, flush=True); return False


def weather():
    if not CFG["weather"]: return None
    if SAMPLE: return sample_weather()
    s = state(CFG["weather"])
    if not s or s["state"] in ("unavailable", "unknown"): return None
    now, days, hours = dt.datetime.now(), forecast("daily"), forecast("hourly")
    day = lambda f: when({"dateTime": f["datetime"]})
    today = [f for f in days if day(f).date() == now.date()]; morrow = [f for f in days if day(f).date() == now.date() + dt.timedelta(days=1)]
    sun = state("sun.sun"); a = s["attributes"]
    if not days:  # some services only have hours
        by = {}
        for f in hours: by.setdefault(day(f).date(), []).append(f)
        days = [{"datetime": f"{d}T12:00:00", "condition": g[len(g) // 2]["condition"], "temperature": max(f["temperature"] for f in g),
                 "templow": min(f["temperature"] for f in g)} for d, g in sorted(by.items())]
        today = [f for f in days if day(f).date() == now.date()]; morrow = [f for f in days if day(f).date() == now.date() + dt.timedelta(days=1)]
    out = {"now": s["state"], "temp": s["attributes"].get("temperature"), "high": None, "low": None, "next": "", "night": bool(sun and sun["state"] == "below_horizon")}
    minutes = lambda k: (lambda t: t.hour * 60 + t.minute)(when({"dateTime": sun["attributes"][k]})) if sun and sun["attributes"].get(k) else None
    out["sun"] = [minutes("next_rising") or 420, minutes("next_setting") or 1050]
    speed = a.get("wind_speed")
    out |= {"feels": a.get("apparent_temperature"), "wet": a.get("humidity"), "wind": None if speed is None else f"{round(speed)} {a.get('wind_speed_unit', '')}".strip()}
    ahead = [f for f in hours if day(f) > now]; step = 3 if len(ahead) > 1 and day(ahead[1]) - day(ahead[0]) <= dt.timedelta(hours=1) else 1
    out["hours"] = [(day(f), f["condition"], f["temperature"], f.get("precipitation_probability")) for f in ahead[::step][:5]]
    out["days"] = [(day(f).date(), f["condition"], f["temperature"], f.get("templow")) for f in days if day(f).date() >= now.date()][:8]
    try: remember(out)
    except OSError as e: print("weather not saved:", e, flush=True)
    if today: out["high"], out["low"] = today[0].get("temperature"), today[0].get("templow")
    wet = lambda c: SCENE.get(c) in ("rain", "snow")
    soon = [f for f in hours if now < day(f) <= now + dt.timedelta(hours=12)]
    if wet(s["state"]): change = next((f for f in soon if not wet(f["condition"])), None); out["next"] = f"Dry from {hour(day(change))}" if change else ""
    else: change = next((f for f in soon if wet(f["condition"])), None); out["next"] = f"{WORDS.get(change['condition'], 'Rain')} from {hour(day(change))}" if change else ""
    if not out["next"] and morrow: out["next"] = f"Tomorrow: {WORDS.get(morrow[0]['condition'], morrow[0]['condition']).lower()}, {round(morrow[0]['temperature'])}°"
    return out


def hour(t): return t.strftime("%-I %p")


def day_name(t, whole, short=False):
    n = (t.date() - dt.date.today()).days
    d = "Today" if n <= 0 else "Tomorrow" if n == 1 and (whole or not short) else t.strftime("%a" if short else "%A")
    return d if whole else d + t.strftime(" %-I:%M" if t.minute else " %-I %p")


def snapshot():
    """Everything Home and the sleep screen show."""
    if SAMPLE: return {"weather": weather(), "event": next_event(), "lights": lights(), "indoor": 70, "humidity": 48, "power": 212, "vacuum": "docked"}
    with ThreadPoolExecutor(8) as p:
        jobs = {"weather": p.submit(weather), "event": p.submit(next_event), "lights": p.submit(lights), "indoor": p.submit(number, CFG["indoor"]),
                "humidity": p.submit(number, CFG["humidity"]), "power": p.submit(number, CFG["power"]), "vacuum": p.submit(state, CFG["vacuum"])}
        out = {k: j.result() for k, j in jobs.items()}
    out["vacuum"] = (out["vacuum"] or {}).get("state")
    return out


# --- vacuum ---
sample_vacuum = {"state": "docked"}


def vacuum():
    """state, battery, room, minutes, area, error, last (datetime)"""
    if SAMPLE:
        s = sample_vacuum["state"]
        return {"state": s, "battery": 100 if s == "docked" else 82, "room": "Kitchen" if s == "cleaning" else None, "minutes": 12, "error": None,
                "last": dt.datetime.now().replace(hour=11, minute=20)}
    pre = CFG["vacuum_sensors"] or "sensor.none_"
    with ThreadPoolExecutor(8) as p:
        v, b, r, t, e, l = p.map(state, (CFG["vacuum"], pre + "battery_level", pre + "current_room", pre + "cleaning_time", pre + "error", CFG["vacuum_last"]))
    val = lambda s: None if not s or s["state"] in ("unavailable", "unknown", "") else s["state"]
    num = lambda s: (lambda x: None if x is None else round(float(x)))(val(s))
    err = val(e)
    try: last = dt.datetime.fromisoformat(val(l))
    except (TypeError, ValueError): last = None
    return {"state": belief(CFG["vacuum"], val(v)), "battery": num(b), "room": val(r), "minutes": num(t), "last": last,
            "error": None if not err or err.lower() in ("no error", "no_error", "none") else err.replace("_", " ").capitalize()}


MOPPED = os.path.join(os.environ.get("DATA", "/data"), "mopping")     # exists while the mode has to go back to vacuum-only


def set_mode(mode): call("services/select/select_option", {"entity_id": CFG["vacuum_mode"]["entity"], "option": mode})


def clean(rooms, mop):
    """Starts in these rooms (none = everywhere). Only from a resting vacuum. Runs in its own thread: the mode takes a while."""
    v, m = CFG["vacuum"], CFG["vacuum_mode"]
    if not v: return
    if SAMPLE: sample_vacuum["state"] = "cleaning"; return
    if (state(v) or {}).get("state") not in ("docked", "idle"): return
    if m:       # without it the vacuum keeps the mode it has
        want = m["mop"] if mop else m["vacuum"]
        if mop: open(MOPPED, "w").close()
        if (state(m["entity"]) or {}).get("state") != want:
            set_mode(want)
            for _ in range(15):
                time.sleep(2)
                if (state(m["entity"]) or {}).get("state") == want: break
            else: print("vacuum: the mode did not change, not starting", flush=True); return
    if rooms: call("services/dreame_vacuum/vacuum_clean_segment", {"entity_id": v, "segments": rooms})
    else: call("services/vacuum/start", {"entity_id": v})


def vacuum_do(what):
    if SAMPLE: sample_vacuum["state"] = {"pause": "paused", "start": "cleaning", "return_to_base": "docked"}[what]; return
    v = CFG["vacuum"]; believe(v, {"pause": "paused", "start": "cleaning", "return_to_base": "returning"}[what], 8)
    order("services/vacuum/" + what, {"entity_id": v}, v)


def mode_back():
    """After mopping the vacuum would mop on every next run: puts it back once the job has ended. Called every minute."""
    if SAMPLE or not CFG["vacuum_mode"] or not os.path.exists(MOPPED) or time.time() - os.path.getmtime(MOPPED) < 300: return
    if (state(CFG["vacuum_sensors"] + "task_status") or {}).get("state") != "completed": return
    if (state(CFG["vacuum"]) or {}).get("state") not in ("docked", "idle", "returning"): return
    m = CFG["vacuum_mode"]
    if (state(m["entity"]) or {}).get("state") == m["vacuum"]: os.remove(MOPPED); print("vacuum: back to vacuum-only", flush=True)
    else: set_mode(m["vacuum"])


# --- lists ---
sample_lists = dict(zip((l["id"] for l in CFG["lists"]), (["Milk", "Eggs", "Coffee beans", "Rice"], ["Call the dentist", "Return package"], [], [])))
ticked = {}     # (list, uid) -> (when, text): stay visible for a while, so a wrong press can be undone


def items(eid):
    """[(uid, text, done)], what was ticked here in the last 10 minutes included. None = no answer."""
    for k in [k for k, (t, _) in ticked.items() if time.time() - t > 600]: del ticked[k]
    if SAMPLE: return [(t, t, (eid, t) in ticked) for t in sample_lists.get(eid, [])]
    try: got = call("services/todo/get_items?return_response", {"entity_id": eid})["service_response"][eid]["items"]
    except Exception as e: print("ha:", eid, e, flush=True); return None
    return [(i.get("uid") or i["summary"], i["summary"], i["status"] == "completed") for i in got if i["status"] != "completed" or (eid, i.get("uid") or i["summary"]) in ticked]


def tick(eid, uid):
    if eid not in [l["id"] for l in CFG["lists"]]: return
    row = next((i for i in items(eid) or [] if i[0] == uid), None)
    if not row: return
    if not SAMPLE: call("services/todo/update_item", {"entity_id": eid, "item": uid, "status": "needs_action" if row[2] else "completed"})
    if row[2]: ticked.pop((eid, uid), None)
    else: ticked[eid, uid] = (time.time(), row[1])


# --- TV ---
TV_KEYS = {"DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT", "DPAD_CENTER", "BACK", "HOME", "MEDIA_PLAY_PAUSE", "VOLUME_UP", "VOLUME_DOWN"}
_tv = {"at": 0, "id": None}


def tv():
    """The remote made by Home Assistant's Android TV Remote integration, None without one."""
    if SAMPLE: return None
    if not _tv["id"] and time.time() - _tv["at"] > 20:
        q = urllib.request.Request(URL + "/api/template", json.dumps({"template": "{{ integration_entities('androidtv_remote') | select('match', 'remote[.]') | first | default('') }}"}).encode(),
                                   {"Authorization": "Bearer " + TOKEN, "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(q, timeout=8) as a: _tv["id"] = a.read().decode().strip() or None
        except Exception as e: print("ha: tv", e, flush=True)
        _tv["at"] = time.time()
    return _tv["id"]


def tv_press(key):
    """Returns what to show on the X4, usually nothing."""
    eid = tv()
    if not eid: return "TV not set up"
    if key == "POWER": call("services/remote/toggle", {"entity_id": eid}); return ""
    if key not in TV_KEYS: return "Unknown button"
    call("services/remote/send_command", {"entity_id": eid, "command": key}); return ""
