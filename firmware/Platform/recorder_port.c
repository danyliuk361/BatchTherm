#include "recorder.h"
#include "main.h"
#include "lab3_io.h"
#include <string.h>

static StackType_t journal_stack[216], air_stack[176], console_stack[144],
                   control_stack[244], contact_stack[112], idle_stack[64];
static StaticTask_t idle_tcb;
static StackType_t *const stacks[]={NULL,journal_stack,air_stack,console_stack,control_stack,contact_stack};
static unsigned const stack_bytes[]={sizeof(idle_stack),sizeof(journal_stack),sizeof(air_stack),
  sizeof(console_stack),sizeof(control_stack),sizeof(contact_stack)};
static char const *const names[]={"IDLE","Journal","Ambient","Console","Batch","Lid"};
static QEvtPtr journal_q[12],air_q[6],console_q[16],batch_q[16],lid_q[4];
static QEvtPtr *const queues[]={NULL,journal_q,air_q,console_q,batch_q,lid_q};
static unsigned const capacities[]={0,12,6,16,16,4};
static uint8_t peak[ACTOR_COUNT];
static uint32_t window_ms,cpu_us[ACTOR_COUNT],last_us,irq_start,irq_us,switches,depth,running_id;
static bool running;
volatile uint32_t input_lost,input_errors,output_lost;
static char const *volatile tx_data;
static volatile unsigned tx_left;

void bsp_start_actor(enum Actor id,QActive *a) {
  QActive_setAttr(a,TASK_NAME_ATTR,names[id]);
  QActive_start(a,id,queues[id],capacities[id],stacks[id],stack_bytes[id],NULL);
}
void bt_trace_in(void *task) {
  uint32_t now=perf_us(),id=0;
  if (!depth) cpu_us[running_id]+=now-last_us;
  for (unsigned n=1;n<ACTOR_COUNT;++n) if (actor(n)->thread==task) { id=n; break; }
  running_id=id; last_us=now; ++switches;
  uint32_t pins=GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_6;
  uint32_t mark=(id&1?GPIO_PIN_1:0)|(id&2?GPIO_PIN_4:0)|(id&4?GPIO_PIN_6:0);
  GPIOA->BSRR=((pins&~mark)<<16)|mark;
}
void bt_trace_out(void *task) { (void)task; }
void bt_irq_enter(void) {
  uint32_t mask=__get_PRIMASK(); __disable_irq();
  if (!depth++) { irq_start=perf_us(); cpu_us[running_id]+=irq_start-last_us; GPIOA->BSRR=GPIO_PIN_11; }
  __set_PRIMASK(mask);
}
void bt_irq_exit(void) {
  uint32_t mask=__get_PRIMASK(); __disable_irq();
  if (!--depth) { last_us=perf_us(); irq_us+=last_us-irq_start; GPIOA->BSRR=(uint32_t)GPIO_PIN_11<<16; }
  __set_PRIMASK(mask);
}
bool bt_kernel_running(void) { return running; }
void vPortSetupTimerInterrupt(void) {
  running=true; SysTick->CTRL=0; SysTick->LOAD=SystemCoreClock/1000U-1U; SysTick->VAL=0;
  SysTick->CTRL=SysTick_CTRL_CLKSOURCE_Msk|SysTick_CTRL_TICKINT_Msk|SysTick_CTRL_ENABLE_Msk;
}
void bt_systick(void) {
  extern void xPortSysTickHandler(void);
  static unsigned divider;
  if (++divider<1000U/configTICK_RATE_HZ) return;
  divider=0; GPIOA->BSRR=GPIO_PIN_7; xPortSysTickHandler(); GPIOA->BSRR=(uint32_t)GPIO_PIN_7<<16;
}
void vApplicationTickHook(void) {
  BaseType_t wake=pdFALSE;
  QTIMEEVT_TICK_FROM_ISR(0,&wake,NULL);
  for (unsigned i=1;i<ACTOR_COUNT;++i) {
    unsigned used=uxQueueMessagesWaitingFromISR(actor(i)->eQueue);
    if (used>peak[i]) peak[i]=used;
  }
  portYIELD_FROM_ISR(wake);
}
void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n) {
  *t=&idle_tcb; *s=idle_stack; *n=Q_DIM(idle_stack);
}
void bsp_window(void) {
  taskENTER_CRITICAL();
  memset(cpu_us,0,sizeof(cpu_us)); memset(peak,0,sizeof(peak)); irq_us=switches=0;
  window_ms=mcu_ms(); last_us=perf_us();
  taskEXIT_CRITICAL();
}
void bsp_diagnostics(unsigned row) {
  if (row<=6) {
    unsigned i=row-1;
    TaskHandle_t task=i?actor(i)->thread:(TaskHandle_t)&idle_tcb;
    bt_log("TASK name=%s id=%u runtime_us=%u cpu_us=%u stack_free=%u stack_reserved=%u priority=%u",
      names[i],i,cpu_us[i],cpu_us[i],(unsigned)uxTaskGetStackHighWaterMark(task)*sizeof(StackType_t),stack_bytes[i],i);
  } else if (row<=11) {
    unsigned i=row-6;
    bt_log("QSTAT name=%s total=%u tick_peak=%u now=%u",names[i],capacities[i],peak[i],(unsigned)uxQueueMessagesWaiting(actor(i)->eQueue));
  } else if (row==12) bt_log("QSTAT pool_min=%u/%u/%u tx_lost=%u",QF_getPoolMin(1),QF_getPoolMin(2),QF_getPoolMin(3),output_lost);
  else if (row==13) bt_log("OS elapsed_us=%u irq_us=%u switches=%u tick_hz=%u msp=%u",(mcu_ms()-window_ms)*1000U,irq_us,switches,configTICK_RATE_HZ,perf_stack());
  else if (row==14) bt_log("HEAP total=0 free=0 min_free=0");
  else bt_log("OS_END t=%u",mcu_ms());
}
bool bt_rtos_tx(char const *bytes,unsigned n) {
  if (!running) return false;
  TextEvt *evt=Q_NEW_X(TextEvt,0,TEXT);
  if (!evt) { ++output_lost; return true; }
  evt->len=n; memcpy(evt->bytes,bytes,n);
  if (!QACTIVE_POST_X(actor(CONSOLE),&evt->super,1,NULL)) ++output_lost;
  return true;
}
void bsp_transmit(char const *bytes,unsigned n) {
  tx_data=bytes; tx_left=n; __DMB();
  SET_BIT(USART2->CR1,USART_CR1_TXEIE_TXFNFIE);
}
void recorder_uart_irq(void) {
  static char line[80];
  static unsigned count;
  static bool discard;
  static QEvt const completed=QEVT_INITIALIZER(TX_READY);
  BaseType_t wake=pdFALSE;
  uint32_t status=USART2->ISR;
  if (status & (USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE)) {
    USART2->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF;
    ++input_errors; discard=true;
  }
  if (status & USART_ISR_RXNE_RXFNE) {
    char c=(char)USART2->RDR;
    if (c=='\n') {
      if (!discard && count) {
        CommandEvt *cmd;
        Q_NEW_X_FROM_ISR(cmd,CommandEvt,0,COMMAND);
        if (cmd) {
          cmd->lf=perf_us(); memcpy(cmd->line,line,count); cmd->line[count]=0;
          if (!QACTIVE_POST_X_FROM_ISR(actor(CONTROL),&cmd->super,2,&wake,NULL)) ++input_lost;
        } else ++input_lost;
      }
      discard=false; count=0;
    } else if (!discard && c!='\r') {
      if (count<sizeof(line)-1) line[count++]=c;
      else { discard=true; ++input_lost; }
    }
  }
  if ((USART2->CR1 & USART_CR1_TXEIE_TXFNFIE) && (status & USART_ISR_TXE_TXFNF)) {
    USART2->TDR=(uint8_t)*tx_data++;
    if (!--tx_left) {
      CLEAR_BIT(USART2->CR1,USART_CR1_TXEIE_TXFNFIE);
      QACTIVE_POST_FROM_ISR(actor(CONSOLE),&completed,&wake,NULL);
    }
  }
  portYIELD_FROM_ISR(wake);
}
void QF_onStartup(void) {
  HAL_NVIC_SetPriority(USART2_IRQn,1,0); HAL_NVIC_EnableIRQ(USART2_IRQn);
  USART2->CR1|=USART_CR1_RXNEIE_RXFNEIE;
}
void QF_onCleanup(void) {}
void sensor_poll(void) { recorder_start(); (void)QF_run(); }
static void fail(char const *module,unsigned id) {
  __disable_irq();
  static char const intro[]="\r\nFATAL ";
  for (const char *s=intro;*s;++s) { while (!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=*s; }
  while (*module) { while (!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=*module++; }
  for (int i=28;i>=0;i-=4) { while (!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR="0123456789abcdef"[(id>>i)&15U]; }
  for (;;) {}
}
Q_NORETURN Q_onError(char const * const module,int_t const id) { fail(module,id); for (;;) {} }
void bt_assert(char const *file,unsigned line) { Q_onError(file,line); }
void vApplicationStackOverflowHook(TaskHandle_t task,char *name) { (void)task; Q_onError(name,0); }
__attribute__((used,externally_visible,noreturn)) void bt_fault_regs(uint32_t *sp) {
  Q_onError("hardfault",(uintptr_t)sp>=0x20000000 && (uintptr_t)sp<=0x20002fe0 ? sp[6] : 0);
}
