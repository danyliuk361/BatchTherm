#!/bin/sh
set -eu
mkdir -p tests/build
cc -std=c11 -O2 -Itests/sd_model -Ifirmware/Platform -Ifirmware/App -Ifirmware/Devices \
 tests/sd_model/reset.c firmware/Platform/storage_bringup.c firmware/Devices/sdcard.c firmware/Devices/sd_stream.c firmware/App/batch.c -o tests/build/reset
image=tests/build/reset.img
dd if=/dev/zero of="$image" bs=1024 count=2048 2>/dev/null
rc=0;tests/build/reset seed "$image" || rc=$?;test "$rc" -eq 32
dd if="$image" of=tests/build/confirmed-before.bin bs=512 skip=128 count=1 2>/dev/null
cp "$image" tests/build/cut.img
tests/build/reset recover "$image"
dd if="$image" of=tests/build/confirmed-after.bin bs=512 skip=128 count=1 2>/dev/null
cmp tests/build/confirmed-before.bin tests/build/confirmed-after.bin
sha256sum "$image" tests/build/cut.img tests/build/confirmed-*.bin
