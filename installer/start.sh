#!/bin/sh
# Bench candidate, for a reviewed HarmonyNG init hook. No LAN listener.
set -eu
umask 077
app=/data/harmony/spotify-direct
work=/tmp/harmony-spotify-direct
peer=/data/harmony/now_playing.peer
bin=$app/spotify-hub-router
[ -x "$bin" ] || exit 1
[ -f "$peer" ] || peer=-
if [ "$peer" = - ]; then [ -s "$app/local.key" ] || exit 1; fi
if [ ! -d "$work" ]; then mkdir -m 700 "$work"; fi
[ ! -L "$work" ] || exit 1
if [ -s "$work/router.pid" ]; then
    read -r pid < "$work/router.pid" || exit 1
    case "$pid" in ''|*[!0-9]*) exit 1;; esac
    [ "$(readlink "/proc/$pid/exe" 2>/dev/null || :)" != "$bin" ] || exit 0
fi
if ! ip -4 addr show dev lo | grep -q '10[.]254[.]253[.]252/32'; then
    ip addr add 10.254.253.252/32 scope host dev lo
fi
"$bin" 43872 "$peer" "$work" "$app" </dev/null >/dev/null 2>&1 &
printf '%s\n' "$!" > "$work/router.pid"
