#!/usr/bin/env bash
# First setup, and later for changing the Home Assistant address or token. Run it on the machine the panel server runs on.
# Asks for both, tries them, writes .env, starts the server and lists what could go into entities.json.
set -euo pipefail
cd "$(dirname "$0")"
for tool in docker curl openssl; do command -v $tool >/dev/null || { echo "Please install $tool first." >&2; exit 1; }; done
docker compose version >/dev/null 2>&1 || { echo "Docker Compose is missing." >&2; exit 1; }
old() { [ ! -f .env ] || sed -n "s/^$1=//p" .env | tail -1; }

key=$(old PANEL_KEY); [ -n "$key" ] || key=$(openssl rand -hex 24)
zone=$(old TZ); [ -n "$zone" ] || zone=$(timedatectl show -p Timezone --value 2>/dev/null || true)
url=$(old HA_URL); url=${url:-http://host.docker.internal:8123}
echo "Address of Home Assistant. Enter keeps: $url"
echo "(host.docker.internal means: on this same machine)"
read -rp "> " answer; url=${answer:-$url}; url=${url%/}
[[ $url =~ ^https?://[^[:space:]]+$ ]] || { echo "That is not an address like http://192.0.2.10:8123. Nothing changed." >&2; exit 1; }

echo; echo "Token: in Home Assistant click your name > Security > Long-lived access tokens > Create token."
[ -z "$(old HA_TOKEN)" ] || echo "Enter keeps the one you have."
read -rsp "Paste it here (it stays invisible): " token; echo
token=$(tr -d '[:space:]' <<< "$token"); token=${token:-$(old HA_TOKEN)}
[[ $token =~ ^[A-Za-z0-9._-]{40,}$ ]] || { echo "That does not look like a token. Nothing changed." >&2; exit 1; }
# The token goes through standard input, so it does not show up in the list of running programs.
code=$(curl -s -m 10 -o /dev/null -w '%{http_code}' -K - "${url/host.docker.internal/127.0.0.1}/api/" <<< "header = \"Authorization: Bearer $token\"") || true
case $code in
    200) echo "Home Assistant accepts it." ;;
    401|403) echo "Home Assistant does not accept this token. Nothing changed." >&2; exit 1 ;;
    *) echo "No Home Assistant at $url (answer: $code). Nothing changed." >&2; exit 1 ;;
esac

(umask 077; printf 'PANEL_KEY=%s\nHA_TOKEN=%s\nHA_URL=%s\nTZ=%s\n' "$key" "$token" "$url" "${zone:-Etc/UTC}" > .env.new); mv .env.new .env
mkdir -p data
echo; echo "Starting the panel server (the first time takes a minute or two) ..."
docker compose up -d --build --quiet-pull 2>&1 | tail -1
for _ in $(seq 20); do curl -fsS -m 2 -o /dev/null http://127.0.0.1:8093/health 2>/dev/null && break; sleep 1; done
curl -fsS -m 2 -o /dev/null http://127.0.0.1:8093/health || { echo "It did not start: docker logs panel-server" >&2; exit 1; }
docker compose exec -T panel-server python /app/find_entities.py || {
    echo "The server runs, but can't reach Home Assistant from inside Docker. Try the machine's network address instead of" >&2
    echo "host.docker.internal, or allow port 8123 for Docker in the firewall." >&2; exit 1; }
echo
echo "Next: 1. put your devices into entities.json, then: docker compose restart"
echo "      2. on the reader open File Transfer > Join a Network, then: plugin/install.sh http://THIS-MACHINE:8093 ADDRESS-ON-ITS-SCREEN"
