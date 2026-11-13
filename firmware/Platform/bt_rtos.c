#include "bt_rtos.h"
#include "lab3_io.h"
#include "main.h"
#include <string.h>
extern UART_HandleTypeDef huart2;
TaskHandle_t bt_control_handle;
static StaticTask_t tcbs[5], idle_tcb;
#if BT_DIAG==2 || BT_DIAG==3
static struct { StackType_t guard[256]; StackType_t stack[32]; } short_stack;
#define lid_stack short_stack.stack
#define LID_WORDS 32
unsigned bt_stack_guard_changed(void) {
  unsigned n=0;for(unsigned i=0;i<256;++i) if(short_stack.guard[i]!=0x7193ac4eu) ++n;return n;
}
#else
static StackType_t lid_stack[96];
#define LID_WORDS 96
#endif
/* SD nested scan/log/queue path reached only 32 B spare in the native run.
 * Transfer measured spare from control/BMP; keep the total reservation fixed. */
static StackType_t control_stack[288], bmp_stack[176], sd_stack[240], tx_stack[128], idle_stack[64];
static TaskHandle_t handles[6];
static const uint16_t stack_bytes[]={LID_WORDS*4,1152,704,960,512,256};
typedef struct { uint16_t n; char bytes[192]; } tx_row;
static StaticQueue_t tx_queue_control;
static uint8_t tx_bytes[4*sizeof(tx_row)];
static QueueHandle_t tx_queue;
static uint32_t tx_fail, switches, irq_us, irq_begin, irq_depth;
static uint32_t cpu[7], accounted_at, current_id=6, window_at;
static uint32_t tick_n,tick_sum,tick_min,tick_max;
typedef struct { uint32_t us; uint8_t id; } trace_row;
static trace_row trace_rows[64];
static unsigned trace_used;
static bool trace_armed;
static bool kernel_running;
bool bt_kernel_running(void) { return kernel_running; }
static unsigned identify(void *handle) {
  for (unsigned i=0;i<6;++i) if (handles[i] && handles[i]==handle) return i;
  return 6;
}
void bt_trace_out(void *handle) { (void)handle; }
void bt_trace_in(void *handle) {
  uint32_t now=perf_us();
  if (!irq_depth) cpu[current_id]+=now-accounted_at;
  current_id=identify(handle); accounted_at=now; ++switches;
  /* Three independent bits identify the running task in native VCD. */
  uint32_t pins=GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_6;
  uint32_t value=(current_id&1?GPIO_PIN_1:0)|(current_id&2?GPIO_PIN_4:0)|(current_id&4?GPIO_PIN_6:0);
  GPIOA->BSRR=((pins&~value)<<16)|value;
  if (trace_armed && trace_used<64) trace_rows[trace_used++]=(trace_row){now,(uint8_t)current_id};
}
void bt_irq_enter(void) {
  uint32_t mask=__get_PRIMASK();__disable_irq();
  uint32_t now=perf_us();
  if (!irq_depth++) { cpu[current_id]+=now-accounted_at; irq_begin=now; }
#if !BT_DIAG
  GPIOA->BSRR=GPIO_PIN_11;
#endif
  __set_PRIMASK(mask);
}
void bt_irq_exit(void) {
  uint32_t mask=__get_PRIMASK();__disable_irq();
  uint32_t now=perf_us();
  if (!--irq_depth) { irq_us+=now-irq_begin; accounted_at=now; }
#if !BT_DIAG
  if(!irq_depth) GPIOA->BSRR=(uint32_t)GPIO_PIN_11<<16;
#endif
  __set_PRIMASK(mask);
}
void bt_systick(void) {
  extern void xPortSysTickHandler(void);
  static unsigned divider;
  if (++divider < 1000u/configTICK_RATE_HZ) return;
  divider=0;
  uint32_t begin=perf_us();
  GPIOA->BSRR=GPIO_PIN_7;
  xPortSysTickHandler();
  GPIOA->BSRR=(uint32_t)GPIO_PIN_7<<16;
  uint32_t elapsed=perf_us()-begin;
  if (!tick_n || elapsed<tick_min) tick_min=elapsed;
  if (elapsed>tick_max) tick_max=elapsed;
  tick_sum+=elapsed; ++tick_n;
}
/* Keep HAL's independently consumed millisecond clock at its baseline rate.
 * The kernel receives every Nth interrupt. No ARMv7-M-only BASEPRI or DWT. */
void vPortSetupTimerInterrupt(void) {
  kernel_running=true;
  SysTick->CTRL=0; SysTick->LOAD=SystemCoreClock/1000u-1u; SysTick->VAL=0;
  SysTick->CTRL=SysTick_CTRL_CLKSOURCE_Msk|SysTick_CTRL_TICKINT_Msk|SysTick_CTRL_ENABLE_Msk;
}
static void transmit(void *arg) {
  (void)arg; tx_row row;
  for (;;) {
    if (xQueueReceive(tx_queue,&row,portMAX_DELAY)==pdTRUE) {
      if (HAL_UART_Transmit(&huart2,(uint8_t *)row.bytes,row.n,50)!=HAL_OK) ++tx_fail;
    }
  }
}
bool bt_rtos_tx(const char *bytes,unsigned n) {
  if (xTaskGetSchedulerState()!=taskSCHEDULER_RUNNING) return false;
  tx_row row={.n=(uint16_t)n}; memcpy(row.bytes,bytes,n);
  if (xQueueSend(tx_queue,&row,bt_ticks(50))!=pdTRUE) ++tx_fail;
  return true;
}
void bt_rtos_rx_notify(void) {
  if (!bt_control_handle) return;
  BaseType_t woken=pdFALSE;
  vTaskNotifyGiveFromISR(bt_control_handle,&woken);
  portYIELD_FROM_ISR(woken);
}
void bt_rtos_prepare(void) {
  GPIO_InitTypeDef p={0};p.Pin=GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_11|GPIO_PIN_12;
  p.Mode=GPIO_MODE_OUTPUT_PP;p.Speed=GPIO_SPEED_FREQ_HIGH;HAL_GPIO_Init(GPIOA,&p);
  GPIOA->BSRR=(uint32_t)p.Pin<<16;
  tx_queue=xQueueCreateStatic(4,sizeof(tx_row),tx_bytes,&tx_queue_control);
  configASSERT(tx_queue);
  /* heap_4 is lazy: a zero returned before its first allocation is not free
   * space. Initialise it once and retain the real startup peak in min-free. */
  void *heap_probe=pvPortMalloc(1);configASSERT(heap_probe);vPortFree(heap_probe);
}
void bt_rtos_launch(TaskFunction_t lid,TaskFunction_t control,TaskFunction_t bmp,TaskFunction_t sd) {
#if BT_DIAG==2 || BT_DIAG==3
  for(unsigned i=0;i<256;++i) short_stack.guard[i]=0x7193ac4eu;
#endif
  handles[0]=xTaskCreateStatic(lid,"lid",LID_WORDS,NULL,4,lid_stack,&tcbs[0]);
  handles[1]=bt_control_handle=xTaskCreateStatic(control,"control",288,NULL,3,control_stack,&tcbs[1]);
  handles[2]=xTaskCreateStatic(bmp,"bmp",176,NULL,1,bmp_stack,&tcbs[2]);
  handles[3]=xTaskCreateStatic(sd,"sd",240,NULL,BT_DIAG?2:1,sd_stack,&tcbs[3]);
  handles[4]=xTaskCreateStatic(transmit,"tx",128,NULL,2,tx_stack,&tcbs[4]);
  for(unsigned i=0;i<5;++i) configASSERT(handles[i]);
  window_at=accounted_at=perf_us();
  vTaskStartScheduler();bt_assert("scheduler returned",0);
}
void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n) {
  *t=&idle_tcb;*s=idle_stack;*n=64;handles[5]=(TaskHandle_t)&idle_tcb;
}
void bt_rtos_window(void) {
  taskENTER_CRITICAL();
  memset(cpu,0,sizeof(cpu));irq_us=switches=tick_n=tick_sum=tick_min=tick_max=0;
  window_at=accounted_at=perf_us();trace_used=0;trace_armed=true;
  taskEXIT_CRITICAL();
}
void bt_rtos_heap(void) {
  bt_log("HEAP total=%u free=%u min_free=%u",(unsigned)configTOTAL_HEAP_SIZE,
    (unsigned)xPortGetFreeHeapSize(),(unsigned)xPortGetMinimumEverFreeHeapSize());
}
void bt_rtos_stats(void) {
  bt_log("CLOCK method=HAL_ms resolution_us=1000 fine_method=native_VCD tim3_extension=0");
  static TaskStatus_t state[8];
  uint32_t total=0,values[7],irq,n_sw,dt,tn,ts,tmin,tmax;
  taskENTER_CRITICAL();
  uint32_t now=perf_us();cpu[current_id]+=now-accounted_at;accounted_at=now;
  memcpy(values,cpu,sizeof(values));irq=irq_us;n_sw=switches;dt=now-window_at;
  tn=tick_n;ts=tick_sum;tmin=tick_min;tmax=tick_max;trace_armed=false;
  taskEXIT_CRITICAL();
  UBaseType_t n=uxTaskGetSystemState(state,8,&total);
  for(UBaseType_t i=0;i<n;++i) {
    unsigned id=identify(state[i].xHandle);
    bt_log("TASK name=%s id=%u runtime_us=%u cpu_us=%u stack_free=%u stack_reserved=%u priority=%u",
      state[i].pcTaskName,id,(unsigned)state[i].ulRunTimeCounter,(unsigned)values[id],
      (unsigned)state[i].usStackHighWaterMark*4u,id<6?stack_bytes[id]:0,(unsigned)state[i].uxCurrentPriority);
  }
  bt_log("OS elapsed_us=%u irq_us=%u switches=%u unknown_cpu_us=%u tx_fail=%u tick_hz=%u tick_n=%u tick_sum=%u tick_min=%u tick_max=%u msp=%u",
    (unsigned)dt,(unsigned)irq,(unsigned)n_sw,(unsigned)values[6],(unsigned)tx_fail,
    (unsigned)configTICK_RATE_HZ,(unsigned)tn,(unsigned)ts,(unsigned)tmin,(unsigned)tmax,perf_stack());
  bt_rtos_heap();
  for(unsigned i=0;i<trace_used;++i) bt_log("TRACE us=%u id=%u",(unsigned)trace_rows[i].us,trace_rows[i].id);
  bt_log("OS_END t=%u",(unsigned)HAL_GetTick());
}
/* Fatal paths use a direct, allocation-free UART transfer: the TX task cannot
 * be relied upon after stack corruption or before scheduler startup. */
static const char *fatal_task_name;
static void fatal(const char *why) {
  __disable_irq();
  const char prefix[]="FATAL ";
  huart2.gState=HAL_UART_STATE_READY;huart2.Lock=HAL_UNLOCKED;
  (void)HAL_UART_Transmit(&huart2,(uint8_t *)prefix,sizeof(prefix)-1,0xffffffffu);
  (void)HAL_UART_Transmit(&huart2,(uint8_t *)why,(uint16_t)strlen(why),0xffffffffu);
  if(fatal_task_name) {
    (void)HAL_UART_Transmit(&huart2,(uint8_t *)" task=",6,0xffffffffu);
    (void)HAL_UART_Transmit(&huart2,(uint8_t *)fatal_task_name,(uint16_t)strlen(fatal_task_name),0xffffffffu);
  }
  (void)HAL_UART_Transmit(&huart2,(uint8_t *)"\r\n",2,0xffffffffu);
  for(;;) __NOP();
}
void bt_assert(const char *file,unsigned line) { (void)file;(void)line;fatal("assert"); }
void vApplicationStackOverflowHook(TaskHandle_t task,char *name) { (void)task;fatal_task_name=name;fatal("stack_overflow"); }
void vApplicationMallocFailedHook(void) { fatal("malloc_failed"); }
/* Direct UART needs neither scheduler, HAL handle ownership nor tick progress.
 * This is diagnostic evidence for an exception, not fault recovery. */
static void fault_text(const char *s) {
  while(*s) { while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=(uint8_t)*s++; }
}
static void fault_hex(uint32_t x) {
  for(int i=28;i>=0;i-=4) {
    while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {}
    USART2->TDR=(uint8_t)"0123456789abcdef"[(x>>i)&15];
  }
}
__attribute__((used,externally_visible,noreturn)) void bt_fault_regs(uint32_t *frame) {
  __disable_irq();
  fault_text("\r\nFATAL hardfault sp=");fault_hex((uint32_t)frame);
  fault_text(" pc=");fault_hex((uintptr_t)frame>=0x20000000u && (uintptr_t)frame<=0x20002fe0u ? frame[6]:0xdeaddeadu);
  fault_text(" task_id=");fault_hex(current_id);fault_text("\r\n");
  for(;;) __NOP();
}
