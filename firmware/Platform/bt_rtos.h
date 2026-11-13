#ifndef BATCHTHERM_RTOS_H
#define BATCHTHERM_RTOS_H
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include <stdbool.h>
#include <stddef.h>
extern TaskHandle_t bt_control_handle;
void bt_rtos_prepare(void);
void bt_rtos_launch(TaskFunction_t lid, TaskFunction_t control, TaskFunction_t bmp, TaskFunction_t sd);
void bt_rtos_stats(void);
void bt_rtos_heap(void);
void bt_rtos_window(void);
bool bt_rtos_tx(const char *, unsigned);
void bt_rtos_rx_notify(void);
void bt_irq_enter(void);
void bt_irq_exit(void);
void bt_systick(void);
bool bt_kernel_running(void);
void bt_bench_start(void);
static inline TickType_t bt_ticks(uint32_t ms) {
  return (TickType_t)((ms*configTICK_RATE_HZ+999u)/1000u);
}
#endif
