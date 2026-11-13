/* Isolated diagnostic images. They use the official scheduler, queues,
 * semaphores and hooks; none substitutes for a product FR experiment. */
#include "bt_rtos.h"
#include "lab3_io.h"
#include "main.h"
#if BT_DIAG
enum { SWITCH_TEST=1,ISR_TEST,INVERSION,STARVE,QUEUE_TEST,STACK_TEST };
static volatile unsigned mode;
static volatile bool go,high_done,mid_done,producer_done,consumer_done;
static volatile uint32_t event_us,irq_stamp,answer_us,received;
static TaskHandle_t high_handle,low_handle,mid_handle;
static SemaphoreHandle_t resource;
static QueueHandle_t events;
static void burn(uint32_t us) {
  uint32_t begin=perf_us();while((uint32_t)(perf_us()-begin)<us) __NOP();
}
void TIM14_IRQHandler(void) {
  bt_irq_enter();irq_stamp=perf_us();GPIOA->BSRR=GPIO_PIN_12;
  BaseType_t woken=pdFALSE;vTaskNotifyGiveFromISR(high_handle,&woken);
  GPIOA->BSRR=(uint32_t)GPIO_PIN_12<<16;bt_irq_exit();portYIELD_FROM_ISR(woken);
}
__attribute__((noinline,optimize("O0"))) static unsigned deep_stack(unsigned depth) {
  volatile uint8_t space[64];
  for(unsigned i=0;i<64;++i) space[i]=(uint8_t)(depth+i);
  unsigned value=depth?deep_stack(depth-1):0;
  if (!depth) taskYIELD();
  return value+space[depth];
}
static void high(void *arg) {
  (void)arg;high_handle=xTaskGetCurrentTaskHandle();
  for (;;) {
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    if (mode==SWITCH_TEST || mode==ISR_TEST) {
      uint32_t now=perf_us();GPIOA->BSRR=GPIO_PIN_11;
      answer_us=now-(mode==ISR_TEST?irq_stamp:event_us);
    } else if(mode==INVERSION) {
      uint32_t begin=perf_us();
      configASSERT(xSemaphoreTake(resource,bt_ticks(1000))==pdTRUE);
      answer_us=perf_us()-begin;xSemaphoreGive(resource);
    } else if(mode==STARVE) burn(200000);
    else if(mode==STACK_TEST) { answer_us=deep_stack(3); }
    high_done=true;xTaskNotifyGive(bt_control_handle);
  }
}
static void low(void *arg) {
  (void)arg;low_handle=xTaskGetCurrentTaskHandle();
  for (;;) {
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    if(mode==INVERSION) {
      configASSERT(xSemaphoreTake(resource,bt_ticks(100))==pdTRUE);
      xTaskNotifyGive(bt_control_handle);
      while(!go) __NOP();
      burn(3000);xSemaphoreGive(resource);
    } else if(mode==QUEUE_TEST) {
      uint32_t item;
      while(!producer_done || uxQueueMessagesWaiting(events)) {
        if(xQueueReceive(events,&item,bt_ticks(50))==pdTRUE) { ++received;vTaskDelay(bt_ticks(20)); }
      }
      consumer_done=true;xTaskNotifyGive(bt_control_handle);
    }
  }
}
static void medium(void *arg) {
  (void)arg;mid_handle=xTaskGetCurrentTaskHandle();
  for (;;) {
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    burn(10000);mid_done=true;xTaskNotifyGive(bt_control_handle);
  }
}
static void wait_high(void) {
  while(!high_done) ulTaskNotifyTake(pdTRUE,bt_ticks(1000));
}
static void coordinator(void *arg) {
  (void)arg;
  /* Let the two lower-priority workers publish their own handles. */
  vTaskDelay(bt_ticks(20));
  bt_log("BENCH begin=%u tick_hz=%u",BT_DIAG,(unsigned)configTICK_RATE_HZ);
#if BT_DIAG==2 || BT_DIAG==3
  mode=STACK_TEST;high_done=false;xTaskNotifyGive(high_handle);wait_high();
#if BT_DIAG==3
  extern unsigned bt_stack_guard_changed(void);
  bt_log("STACK_NOHOOK returned=%u changed_guard_words=%u reserved_bytes=128",(unsigned)answer_us,bt_stack_guard_changed());
#endif
#else
  for(unsigned kind=SWITCH_TEST;kind<=ISR_TEST;++kind) {
    mode=kind;
    for(unsigned i=0;i<32;++i) {
      ulTaskNotifyTake(pdTRUE,0);
      high_done=false;GPIOA->BSRR=(uint32_t)(GPIO_PIN_11|GPIO_PIN_12)<<16;
      if(kind==ISR_TEST) NVIC_SetPendingIRQ(TIM14_IRQn);
      else { event_us=perf_us();GPIOA->BSRR=GPIO_PIN_12;xTaskNotifyGive(high_handle); }
      wait_high();GPIOA->BSRR=(uint32_t)GPIO_PIN_12<<16;
      bt_log("BENCH kind=%u i=%u latency_us=%u",kind,i,(unsigned)answer_us);vTaskDelay(bt_ticks(2));
    }
  }
  for(unsigned inherit=0;inherit<2;++inherit) {
    resource=inherit?xSemaphoreCreateMutex():xSemaphoreCreateBinary();configASSERT(resource);
    if(!inherit) xSemaphoreGive(resource);
    mode=INVERSION;
    for(unsigned i=0;i<32;++i) {
      ulTaskNotifyTake(pdTRUE,0);
      high_done=mid_done=go=false;
      xTaskNotifyGive(low_handle);ulTaskNotifyTake(pdTRUE,bt_ticks(1000));
      xTaskNotifyGive(mid_handle);go=true;xTaskNotifyGive(high_handle);
      while(!high_done || !mid_done) ulTaskNotifyTake(pdTRUE,bt_ticks(1000));
      bt_log("INVERSION mutex=%u i=%u wait_us=%u",inherit,i,(unsigned)answer_us);vTaskDelay(bt_ticks(2));
    }
    vSemaphoreDelete(resource);
  }
  bt_rtos_window();mode=STARVE;high_done=false;xTaskNotifyGive(high_handle);wait_high();
  bt_log("STARVE duration_us=200000");bt_rtos_stats();
  events=xQueueCreate(4,sizeof(uint32_t));configASSERT(events);
  mode=QUEUE_TEST;producer_done=consumer_done=false;received=0;
  xTaskNotifyGive(low_handle);
  unsigned accepted=0,lost=0,blocked=0,max_depth=0;
  for(uint32_t i=0;i<64;++i) {
    uint32_t begin=perf_us();
    if(xQueueSend(events,&i,bt_ticks(1))==pdTRUE) ++accepted;else ++lost;
    if(perf_us()-begin>=500) ++blocked;
    unsigned depth=uxQueueMessagesWaiting(events);if(depth>max_depth) max_depth=depth;
  }
  producer_done=true;
  while(!consumer_done) ulTaskNotifyTake(pdTRUE,bt_ticks(1000));
  bt_log("QUEUE attempted=64 accepted=%u timeout_lost=%u blocked=%u received=%u max_depth=%u",accepted,lost,blocked,(unsigned)received,max_depth);
  vQueueDelete(events);bt_rtos_stats();
#endif
  bt_log("BENCH complete=%u",BT_DIAG);
  for(;;) vTaskDelay(bt_ticks(1000));
}
void bt_bench_start(void) {
#if BT_DIAG==4
  bt_log("HEAP_PROBE total=%u request_bytes=1024",(unsigned)configTOTAL_HEAP_SIZE);
  QueueHandle_t impossible=xQueueCreate(64,16);configASSERT(impossible);
#endif
  HAL_NVIC_SetPriority(TIM14_IRQn,1,0);HAL_NVIC_EnableIRQ(TIM14_IRQn);
  bt_rtos_launch(high,coordinator,low,medium);
}
#else
void bt_bench_start(void) { }
#endif
