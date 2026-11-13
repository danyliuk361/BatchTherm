#ifndef BATCHTHERM_FREERTOS_CONFIG_H
#define BATCHTHERM_FREERTOS_CONFIG_H
#include <stdint.h>
extern uint32_t SystemCoreClock;
void bt_assert(const char *, unsigned);
void bt_trace_in(void *);
void bt_trace_out(void *);
uint32_t perf_us(void);
#ifndef BT_TICK_HZ
#define BT_TICK_HZ 1000
#endif
#ifndef BT_HEAP_BYTES
#define BT_HEAP_BYTES 512
#endif
#ifndef BT_STACK_CHECK
#define BT_STACK_CHECK 2
#endif
#define configENABLE_MPU 0
#define configUSE_PREEMPTION 1
#define configUSE_TIME_SLICING 1
#define configCPU_CLOCK_HZ SystemCoreClock
#define configTICK_RATE_HZ BT_TICK_HZ
#define configTICK_TYPE_WIDTH_IN_BITS TICK_TYPE_WIDTH_32_BITS
#define configMAX_PRIORITIES 6
#define configMINIMAL_STACK_SIZE 64
#define configMAX_TASK_NAME_LEN 12
#define configSUPPORT_STATIC_ALLOCATION 1
#define configSUPPORT_DYNAMIC_ALLOCATION 1
#define configTOTAL_HEAP_SIZE BT_HEAP_BYTES
#define configUSE_MUTEXES 1
#define configUSE_RECURSIVE_MUTEXES 0
#define configUSE_COUNTING_SEMAPHORES 0
#define configUSE_TASK_NOTIFICATIONS 1
#define configUSE_TIMERS 0
#define configUSE_EVENT_GROUPS 0
#define configUSE_STREAM_BUFFERS 0
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 0
#define configUSE_TICKLESS_IDLE 0
#define configCHECK_FOR_STACK_OVERFLOW BT_STACK_CHECK
#define configUSE_MALLOC_FAILED_HOOK 1
#define configUSE_TRACE_FACILITY 1
#define configGENERATE_RUN_TIME_STATS 1
#define configUSE_STATS_FORMATTING_FUNCTIONS 0
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ((void)0)
#define portGET_RUN_TIME_COUNTER_VALUE() perf_us()
#define configQUEUE_REGISTRY_SIZE 0
#define configUSE_NEWLIB_REENTRANT 0
#define configASSERT(x) do { if (!(x)) bt_assert(__FILE__, __LINE__); } while (0)
#define traceTASK_SWITCHED_IN() bt_trace_in((void *)pxCurrentTCB)
#define traceTASK_SWITCHED_OUT() bt_trace_out((void *)pxCurrentTCB)
#define INCLUDE_vTaskDelay 1
#define INCLUDE_xTaskDelayUntil 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetCurrentTaskHandle 1
#define INCLUDE_xTaskGetSchedulerState 1
#define INCLUDE_vTaskDelete 0
#define vPortSVCHandler SVC_Handler
#define xPortPendSVHandler PendSV_Handler
#endif
