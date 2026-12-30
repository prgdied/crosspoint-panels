# Panel server for Home Assistant

Draws the pages for Home > Panels and the panel clock (480x800, black and white or four grays) and passes button presses on to Home Assistant.
New or changed pages need no new firmware.

## What is in here
- **Ready-made pages**: overview, lights, vacuum, weather, lists, TV remote and sleep screen (`pages.py`, `sleep.py`). Use them with your own devices, or
- **write your own**: a page is a function that draws a picture and says where the items are. The reader does not care what it shows.

## Set up
You need: a Xteink X4 Classic with this fork's firmware (see [FORK.md](../FORK.md)), Home Assistant, and a machine on the same network that is always on,
with Docker Compose, curl and openssl. It can be the one Home Assistant runs on.

1. **Make a token.** In Home Assistant click your name > Security > Long-lived access tokens > Create token, and copy it.
2. **Start the server.** On that machine, in this folder:
   ```
   ./setup.sh
   ```
   It asks for Home Assistant's address and the token, tries them, saves them in `.env` (readable only by you), starts the server and lists your devices.
3. **Choose your devices.** Put the ones you want into `entities.json`, then `docker compose restart`. Only what is listed there can be switched.
   Leave out or empty what you don't have (no `vacuum`, `"lists": []`, `"tv": false`): its tab disappears.
   `icon` is any name from [Material Design Icons](https://pictogrammers.com/library/mdi/). Room numbers are the segments of the vacuum.
   For the list again: `docker compose exec panel-server python /app/find_entities.py`
4. **Connect the reader.** On the reader open File Transfer > Join a Network and keep it open. Then, with the address it shows:
   ```
   plugin/install.sh http://SERVER:8093 192.0.2.50
   ```
   This writes the server's address and key to `/plugins/panels/config.json` on its card. By hand works too:
   `{"server": "http://SERVER:8093", "key": "the PANEL_KEY from .env"}`
5. **Open Home > Panels.** To have the clock everywhere, set Settings > Display > Sleep Screen to Panel clock.

Another token or address later: run `./setup.sh` again, the reader's key stays the same.
Just looking around without Home Assistant: `cp .env.example .env`, fill in `PANEL_KEY` (`openssl rand -hex 24`), `mkdir -p data`, `docker compose up -d --build`. Everything is sample data then.

## If something is wrong
| | |
|---|---|
| "Sample data" on the pages | no token in `.env`: run `./setup.sh` |
| "The server refused the key" | run `plugin/install.sh` again |
| "No answer" | is the server's port 8093 open in its firewall? `docker logs panel-server` |
| A lamp says "No answer" | its name in `entities.json` is wrong, or it is unavailable in Home Assistant |
| Settings of the sleep screen are not kept | `data` must be writable for user 1000: `sudo chown 1000:1000 data` |

## Good to know
- **Vacuum**: written for the [dreame_vacuum](https://github.com/Tasshack/dreame-vacuum) integration. `vacuum_mode` is changed for "Vac + mop" and set back afterwards.
- **TV remote**: needs the Android TV Remote integration and `"tv": true`; the remote is found by itself.
- **Lights**: holding Confirm goes through 100, 60 and 30%. Pages show what was ordered until the lamp reports back, at most 4 seconds.
- **Themes** of the sleep screen (moon tab): normal or Christmas, vertical or horizontal, calm. Kept in `data/settings.json`.
- Temperatures are shown in whatever unit Home Assistant uses.
- The key and all data travel unencrypted. Keep it on your home network.

## Protocol
`GET /page?id=home`, `POST /page?id=lights&sel=2&act=...`, `POST /press?act=...`, `GET /sleep[?calm=day|night]`, all with the header `X-Panel-Key`.
The answer is a BMP with extra pictures and JSON behind it, see `pack.py` and `src/util/PanelPack.h`. A reader that sends
`X-Panel-Packed: 1` gets it compressed: `PNLZ`, the size (32 bit, little endian), raw deflate.
| JSON | |
|---|---|
| `items` | `r` = x, y, width, height; `act` = pressed, `hold` = held. `go:<page>` opens a page |
| `prev`, `next_page` | the pages left and right |
| `keys` | the page takes the buttons: `up`, `down`, `left`, `right`, `ok`, `back`, each `[tap, hold, repeat]` |
| `hash`, `check` | the same hash = no repaint; look again after so many seconds |
| `clock`, `days`, `sun`, `made`, `keep`, `again` | sleep pictures: digits, dates, day and night, how long it is good |
