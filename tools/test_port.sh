#!/bin/sh
set -eu
q=firmware/Middlewares/qpc
k=firmware/Middlewares/FreeRTOS
t=tests/rtos_port
mkdir -p tests/build
for hz in 1000 200; do
 cc -std=gnu11 -D_GNU_SOURCE -Wno-unused-parameter -DBT_TICK_HZ=$hz -O2 -pthread -I"$t" -I"$t/FreeRTOS_POSIX" -I"$q/ports/freertos" \
    -I"$q/include" -I"$k/include" -Ifirmware/App "$t/pressure.c" "$t/FreeRTOS_POSIX/port.c" "$t/FreeRTOS_POSIX/utils/wait_for_event.c" \
    "$k/tasks.c" "$k/list.c" "$k/queue.c" "$q"/src/qf/qep_hsm.c "$q"/src/qf/qf_act.c "$q"/src/qf/qf_qact.c "$q"/src/qf/qf_time.c \
    "$q"/src/qf/qf_dyn.c "$q"/src/qf/qf_mem.c "$q"/src/qf/qf_ps.c "$q/ports/freertos/qf_port.c" -o tests/build/rtos-$hz
 for mode in ${BT_PORT_MODES:-owner mutex owner-inv mutex-inv block-sd block-bus short long queue-soft queue-hard pool-soft pool-hard starve control-long control-split pool-thread}; do
   rc=0; timeout 12 tests/build/rtos-$hz "$mode" || rc=$?
   case "$mode" in queue-hard|pool-hard|pool-thread) test "$rc" = 42 ;; *) test "$rc" = 0 ;; esac
 done
done
