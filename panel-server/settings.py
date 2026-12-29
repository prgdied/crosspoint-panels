"""The choices made on the X4, kept in /data/settings.json."""
import json, os
FILE = os.path.join(os.environ.get("DATA", "/data"), "settings.json")

def load():
    s = {"style": "normal", "layout": "vertical", "calm": False}
    try: s |= json.load(open(FILE))
    except (FileNotFoundError, ValueError): pass
    return s

def stamp():
    """What the X4 compares to see that the sleep screen has to be fetched again."""
    s = load(); return f"{s['style']} {s['layout']}" + (" calm" if s["calm"] else "")

def save(**new):
    s = load() | new
    with open(FILE + ".tmp", "w") as f: json.dump(s, f)
    os.replace(FILE + ".tmp", FILE)
