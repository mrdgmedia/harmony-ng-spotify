#!/bin/sh
set -eu
cd "$(dirname "$0")"
sh paired-native/build-test.sh
make -C art-radio integration
cd spotify-radio-candidate
gcc -std=c99 -O2 -DTEST_LOCAL_HA -DCJSON_NESTING_LIMIT=32 -I../art-radio \
 router.c spotify.c cover.c cJSON.c sha256.c ../art-radio/cover_codec.c ../art-radio/cover_radio.c \
 -o router-host -pthread -lm -lz
gcc -std=c99 -O2 -I../art-radio -shared -fPIC native_peer.c sha256.c -o native_peer-host.so
HARMONY_NATIVE_TEST=1 python3 -m unittest -v test_router.py
