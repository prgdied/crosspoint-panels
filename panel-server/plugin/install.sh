#!/usr/bin/env bash
# Puts the panel server's address and key on the reader. On the reader: File Transfer > Join a Network, then
#   plugin/install.sh http://SERVER:8093 [ADDRESS-ON-THE-READER'S-SCREEN]
set -euo pipefail
server=${1:?usage: install.sh http://SERVER:8093 [READER-ADDRESS]}; reader=http://${2:-crosspoint.local}
cd "$(dirname "$0")"; try=(--retry 4 --retry-delay 1 --retry-all-errors)
key=$(sed -n 's/^PANEL_KEY=//p' ../.env); [ -n "$key" ] || { echo "No PANEL_KEY in .env" >&2; exit 1; }
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
printf '{"server": "%s", "key": "%s"}\n' "$server" "$key" > "$t/config.json"
curl -fsS -m 10 "${try[@]}" -o /dev/null "$reader/api/status"
for d in "plugins /" "panels /plugins"; do curl -sS -m 10 "${try[@]}" -o /dev/null -d "name=${d% *}" -d "path=${d#* }" "$reader/mkdir" || true; done   # "exists" is fine
for f in panels/manifest.json "$t/config.json"; do curl -fsS -m 30 "${try[@]}" -F "file=@$f" "$reader/upload?path=/plugins/panels&overwrite=1"; echo; done
