#!/bin/sh
set -eu
q=firmware/Middlewares/qpc
mkdir -p tests/build
cc -std=gnu11 -O1 -g -pthread -I"$q/ports/posix-qv" -I"$q/include" -I"$q/src" \
  -Ifirmware/App -Ifirmware/Platform -Ifirmware/Devices tests/test_recorder.c \
  firmware/Platform/measure.c firmware/App/recorder.c firmware/App/batch.c firmware/App/quality.c "$q"/src/qf/*.c "$q/ports/posix-qv/qf_port.c" -o tests/build/recorder
for scenario in nominal full media late stale; do
  case "$scenario" in nominal) tests/build/recorder ;; *) tests/build/recorder "$scenario" ;; esac
done
