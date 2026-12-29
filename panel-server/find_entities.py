"""Lists the Home Assistant entities that could go into entities.json:   docker compose exec panel-server python /app/find_entities.py"""
import sys, urllib.error
import ha

if ha.SAMPLE: sys.exit("No HA_TOKEN yet: run setup.sh")
try: found = sorted(ha.call("states"), key=lambda s: s["entity_id"])
except (OSError, ValueError) as e: sys.exit(f"Home Assistant does not answer: {e}")
KINDS = (("lights", ("light.",), None), ("lights (switches work too)", ("switch.",), None), ("weather", ("weather.",), None), ("calendars", ("calendar.",), None),
         ("lists", ("todo.",), None), ("vacuum", ("vacuum.",), None), ("indoor", ("sensor.",), "temperature"), ("humidity", ("sensor.",), "humidity"), ("power", ("sensor.",), "power"))
for title, starts, device in KINDS:
    hits = [s for s in found if s["entity_id"].startswith(starts) and (device is None or s["attributes"].get("device_class") == device)]
    if not hits: continue
    print(f"\n{title}:")
    for s in hits[:40]: print(f"  {s['entity_id']:<48} {s['attributes'].get('friendly_name', '')}")
    if len(hits) > 40: print(f"  ... and {len(hits) - 40} more")
