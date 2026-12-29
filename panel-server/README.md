# Panel server for Home Assistant

Draws the pages for Home > Panels and the panel clock (480x800, black and white or four grays) and passes button presses on to Home Assistant.
New or changed pages need no new firmware.

## Set up
1. `cp .env.example .env`, fill in `PANEL_KEY` (`openssl rand -hex 24`), your time zone and Home Assistant's address. Without `HA_TOKEN` it shows sample data.
2. Put your own entities into `entities.json`. Only what is listed there can be switched. Room numbers are the vacuum's segments.
3. `mkdir -p data && docker compose up -d --build` (the folder must be writable for user 1000).
4. On the reader open File Transfer > Join a Network, then `plugin/install.sh http://SERVER:8093 ADDRESS-ON-THE-SCREEN`.

After changing a file: `docker compose restart`; after changing `.env`: `docker compose up -d`.

## Good to know
- **Vacuum**: written for the [dreame_vacuum](https://github.com/Tasshack/dreame-vacuum) integration. `vacuum_mode` is changed for "Vac + mop" and set back afterwards.
- **TV remote**: needs the Android TV Remote integration; its remote is found by itself.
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
