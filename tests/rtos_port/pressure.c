#define _GNU_SOURCE
#include "qp_port.h"
#include "semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
enum { OFFER=Q_USER_SIG, REQUEST, FINISHED, INTERRUPT, WORK, BEGIN };
enum { CLIENT, LOGGER, LOAD, OWNER, NACT };
enum Mode { OWNER_ONLY, MUTEX, OWNER_INV, MUTEX_INV, BLOCK_SD, BLOCK_BUS, RTC_LONG, RTC_SHORT,
    QUEUE_SOFT, QUEUE_HARD, POOL_SOFT, POOL_HARD, STARVE, CONTROL_LONG, CONTROL_SPLIT, POOL_THREAD } mode;
static char const *labels[]={"owner","mutex","owner-inv","mutex-inv","block-sd","block-bus","long","short",
   "queue-soft","queue-hard","pool-soft","pool-hard","starve","control-long","control-split","pool-thread"};
typedef struct { QActive super; } Worker;
static Worker workers[NACT];
static QEvtPtr q[NACT][8];
static StackType_t stacks[NACT][2048],idle_stack[2048];
static StaticTask_t idle_tcb;
static StaticSemaphore_t mutex_store;
static SemaphoreHandle_t mutex;
static QF_MPOOL_EL(QEvt) pool[1];
static QEvt const request=QEVT_INITIALIZER(REQUEST),finished=QEVT_INITIALIZER(FINISHED),
  work=QEVT_INITIALIZER(WORK),alert=QEVT_INITIALIZER(INTERRUPT),begin=QEVT_INITIALIZER(BEGIN);
static volatile unsigned ticks,offers,drops,done,replies,lag_max,alarm_max,load_count,peak,missed;
static unsigned sent_at,alarm_at,writing_left;
static unsigned ms(unsigned n) { return (n*BT_TICK_HZ+999U)/1000U; }
static void spin(unsigned n) { unsigned t=ticks; while (ticks-t<n) {} }
static int who(Worker *me) { return (int)(me-workers); }
static QState online(Worker *me,QEvt const *e) {
  int id=who(me);
  if (e->sig==INTERRUPT) {
    unsigned lag=ticks-alarm_at; if (lag>alarm_max) alarm_max=lag; ++done; return Q_HANDLED();
  }
  if (e->sig==WORK && id==CLIENT && mode==POOL_THREAD) {
    QEvt *first=Q_NEW(QEvt,REQUEST);
    QEvt *second=Q_NEW(QEvt,REQUEST);
    QF_gc(second); QF_gc(first);
    return Q_HANDLED();
  }
  if (e->sig==WORK && id==CLIENT && (mode==CONTROL_LONG || mode==CONTROL_SPLIT)) {
    if (mode==CONTROL_LONG) spin(ms(30));
    else {
      if (!writing_left) writing_left=ms(30);
      spin(1);
      if (--writing_left) QACTIVE_POST(&me->super,&work,NULL);
    }
    return Q_HANDLED();
  }
  if (e->sig==REQUEST && id==OWNER) {
    if (mode==BLOCK_BUS) vTaskDelay(ms(5));
    QACTIVE_POST(&workers[CLIENT].super,&finished,NULL); return Q_HANDLED();
  }
  if (e->sig==FINISHED && id==CLIENT) {
    unsigned lag=ticks-sent_at; if (lag>lag_max) lag_max=lag; ++replies; return Q_HANDLED();
  }
  if (e->sig==BEGIN && id==CLIENT) {
    if (mode==MUTEX || mode==MUTEX_INV) {
      if (xSemaphoreTake(mutex,portMAX_DELAY)==pdTRUE) xSemaphoreGive(mutex);
      QACTIVE_POST(&me->super,&finished,NULL);
    } else QACTIVE_POST(&workers[OWNER].super,&request,NULL);
    return Q_HANDLED();
  }
  if (e->sig==WORK && id==LOGGER) {
    if (mode==MUTEX || mode==MUTEX_INV) {
      xSemaphoreTake(mutex,portMAX_DELAY); spin(ms(8)); xSemaphoreGive(mutex);
    } else if (mode==OWNER_ONLY || mode==OWNER_INV) {
      QACTIVE_POST(&workers[OWNER].super,&work,NULL);
    } else if (mode==BLOCK_SD) vTaskDelay(ms(12));
    else if (mode==RTC_LONG) spin(ms(30));
    else if (mode==RTC_SHORT) {
      if (!writing_left) writing_left=ms(30);
      spin(ms(1)); if (--writing_left) QACTIVE_POST(&me->super,&work,NULL);
    } else spin(ms(1));
    return Q_HANDLED();
  }
  if (e->sig==WORK && id==OWNER) {
    if (!writing_left) writing_left=ms(8);
    spin(1);
    if (--writing_left) QACTIVE_POST(&me->super,&work,NULL);
    return Q_HANDLED();
  }
  if (e->sig==WORK && id==LOAD) {
    ++load_count;
    if (mode==STARVE) QACTIVE_POST(&me->super,&work,NULL);
    else spin(ms(12));
    return Q_HANDLED();
  }
  return Q_SUPER(&QHsm_top);
}
static QState initial(Worker *me,QEvt const *e) { (void)e; return Q_TRAN(&online); }
static void post(int id,QEvt const *e,BaseType_t *w) { QACTIVE_POST_FROM_ISR(&workers[id].super,e,w,NULL); }
void vApplicationTickHook(void) {
  BaseType_t wake=pdFALSE; ++ticks;
  unsigned step=ticks%ms(80);
  if (mode==POOL_THREAD && ticks==ms(20)) post(CLIENT,&work,&wake);
  else if (ticks==ms(20) && (mode==QUEUE_SOFT || mode==QUEUE_HARD)) {
    for (unsigned j=0;j<50;++j) {
      ++offers;
      if (mode==QUEUE_HARD) post(CLIENT,&alert,&wake);
      else if (!QACTIVE_POST_X_FROM_ISR(&workers[CLIENT].super,&alert,1,&wake,NULL)) ++drops;
    }
  } else if (ticks==ms(20) && (mode==POOL_SOFT || mode==POOL_HARD)) {
    QEvt *one=Q_NEW_FROM_ISR(QEvt,OFFER),*two=NULL;
    if (mode==POOL_HARD) two=Q_NEW_FROM_ISR(QEvt,OFFER);
    else Q_NEW_X_FROM_ISR(two,QEvt,0,OFFER);
    if (!two) ++drops;
    QF_gcFromISR(one);
  } else if (mode==CONTROL_LONG || mode==CONTROL_SPLIT) {
    if (step==ms(5)) post(CLIENT,&work,&wake);
    if (step==ms(10)) { ++offers; alarm_at=ticks; post(CLIENT,&alert,&wake); }
  } else if (mode<=RTC_SHORT || mode==STARVE) {
    if (step==ms(5)) { post(LOGGER,&work,&wake); if (mode==STARVE && !load_count) post(LOAD,&work,&wake); }
    if (step==ms(10)) {
      if (mode==OWNER_INV || mode==MUTEX_INV) post(LOAD,&work,&wake);
      if (offers!=replies) ++missed;
      else { ++offers; sent_at=ticks; post(CLIENT,&begin,&wake); }
      alarm_at=ticks;
      if (mode!=STARVE) post(LOGGER,&alert,&wake);
    }
  }
  unsigned use=uxQueueMessagesWaitingFromISR(workers[LOGGER].super.eQueue);
  if (use>peak) peak=use;
  if (ticks>=ms(mode==STARVE?180: (mode>=QUEUE_SOFT && mode<=POOL_HARD?100:2560))) {
    char msg[256];
    int n=snprintf(msg,sizeof(msg),"mode=%s hz=%u ticks=%u offers=%u replies=%u drops=%u wait_max_ticks=%u alarm_max_ticks=%u alarm_rx=%u load=%u logger_q_peak=%u missed=%u\n",
      labels[mode],BT_TICK_HZ,ticks,offers,replies,drops,lag_max,alarm_max,done,load_count,peak,missed);
    write(STDOUT_FILENO,msg,n); _Exit(0);
  }
  /* POSIX simulator schedules when tick processing returns. */
}
void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n) { *t=&idle_tcb;*s=idle_stack;*n=2048; }
void QF_onStartup(void) {}
void QF_onCleanup(void) {}
Q_NORETURN Q_onError(char const * const m,int_t const i) {
  char b[160]; int n=snprintf(b,sizeof(b),"mode=%s Q_onError=%s:%d ticks=%u offers=%u\n",labels[mode],m,i,ticks,offers);
  write(STDOUT_FILENO,b,n); _Exit(42);
}
void host_assert(char const *m,unsigned i) { Q_onError(m,i); }
int main(int argc,char **argv) {
  if (argc!=2) return 1;
  while ((unsigned)mode<Q_DIM(labels) && strcmp(labels[mode],argv[1])) ++mode;
  if ((unsigned)mode==Q_DIM(labels)) return 1;
  QF_init();QF_poolInit(pool,sizeof(pool),sizeof(pool[0]));
  mutex=xSemaphoreCreateMutexStatic(&mutex_store);
  static unsigned const priorities[]={3,1,2,4};
  for (unsigned i=0;i<NACT;++i) {
    QActive_ctor(&workers[i].super,Q_STATE_CAST(initial));
    QActive_start(&workers[i].super,priorities[i],q[i],8,stacks[i],sizeof(stacks[i]),NULL);
  }
  return QF_run();
}
