#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 stage.py
base=source/payload/source
music=$base/music
gcc -DMUSIC_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
 -I"$base" -I"$base/remote" -I"$music" test_native.c \
 "$music"/music_hub.c "$music"/music_remote.c "$music"/music_ha.c "$music"/native_peer.c "$music"/now_playing.c "$music"/cover_rf_bridge.c "$music"/cover_radio.c "$music"/cover_session.c "$music"/cover_provider.c "$music"/cover_touch_view.c "$music"/cover_codec.c "$music"/cover_display.c "$base"/sha256.c -pthread -lm \
 -o test_native
