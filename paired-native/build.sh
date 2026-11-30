#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 stage.py
w=$(realpath ..)
export PATH="$w/direct-touch/mips32--uclibc--stable/bin:$w/art-radio/armv5-eabi--uclibc--stable/bin:$PATH"
cd source
sh build/compile_all.sh rf > ../build-hub.log 2>&1 &
h=$!
# Build the application only; do not package a firmware image or run deploy commands.
rcline=$(sed -n '/"\$ARM_CC" -static -Os -s -Wall .*remote_ui" -lpthread/p' build/compile_all.sh)
ARM_CC=arm-buildroot-linux-uclibcgnueabi-gcc
REPO_ROOT=$(pwd)
echo "Compiling native handset application" > ../build-remote.log
sh -c 'ARM_CC=$1; REPO_ROOT=$2; eval "$3"' build-remote "$ARM_CC" "$REPO_ROOT" "$rcline" >> ../build-remote.log 2>&1 &
r=$!
a=0;b=0
wait "$h" || a=$?
wait "$r" || b=$?
if [ "$a$b" != 00 ]; then grep -n 'error:\|undefined reference' ../build-*.log; exit 1; fi
mkdir -p ../candidate
cp payload/bin/hub_rf ../candidate/hub_rf
cp remote/bin/remote_ui ../candidate/remote_ui
(cd ../candidate && sha256sum hub_rf remote_ui)
