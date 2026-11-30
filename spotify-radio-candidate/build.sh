#!/bin/sh
set -eu
base=../art-radio
src="../direct-touch"
mips="$src/mips32--uclibc--stable/bin/mips-buildroot-linux-uclibc-gcc"
flags="-std=c99 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -DCJSON_NESTING_LIMIT=32 -I$base"
sources="router.c spotify.c cover.c cJSON.c sha256.c $base/cover_codec.c $base/cover_radio.c"
gcc $flags -O2 -DTEST_LOCAL_HA $sources -o router-host -pthread -lm -lz
gcc $flags -O2 -shared -fPIC native_peer.c sha256.c -o native_peer-host.so
make -C "$base" integration
python -m unittest -v test_router.py
"$mips" $flags -Os -static -s $sources -o spotify-hub-router -I"$src/vendor/zlib-1.3.1" "$src/vendor/zlib-1.3.1/libz.a" -pthread -lm
"$mips" $flags -Os -c native_peer.c -o native_peer-mips.o
