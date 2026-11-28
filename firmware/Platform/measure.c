#include "measure.h"
#include "lab3_io.h"
#include <string.h>
#ifdef BT_RTOS
#include "FreeRTOS.h"
#include "task.h"
#define LOCK() taskENTER_CRITICAL()
#define UNLOCK() taskEXIT_CRITICAL()
#else
#define LOCK() ((void)0)
#define UNLOCK() ((void)0)
#endif
typedef struct { uint32_t n,min,max,sum; } Sample;
static Sample values[M_COUNT];
static uint32_t prev[4], missed[4],window;
static char const *const names[]={"loop","lid","ntc","bmp","rx","sd","heart","adc_gate","lid_period","ntc_period","bmp_period","lid_latency","status_latency","abort_latency"};
void met_value(enum met_id id,uint32_t value) {
  LOCK(); Sample *m=&values[id];
  if (!m->n || value<m->min) m->min=value;
  if (value>m->max) m->max=value;
  ++m->n; m->sum+=value; UNLOCK();
}
void met_period(enum met_id id,unsigned period_ms) {
  unsigned i=id==M_LOOP?3:(unsigned)(id-M_LPER);
  uint32_t t=perf_us();
  LOCK();
  uint32_t last=prev[i]; prev[i]=t;
  if (last) {
    uint32_t dt=t-last,period=period_ms*1000U;
    met_value(id,dt);
    if (period && dt>=2*period) missed[i]+=dt/period-1;
  }
  UNLOCK();
}
void met_reset(void) {
  LOCK(); memset(values,0,sizeof(values)); memset(prev,0,sizeof(prev)); memset(missed,0,sizeof(missed)); window=perf_us(); UNLOCK();
}
void met_emit(unsigned row) {
  LOCK(); Sample m=values[row]; UNLOCK();
  bt_log("MET name=%s n=%u min=%u max=%u sum=%u",names[row],m.n,m.min,m.max,m.sum);
}
void met_totals(void) {
  LOCK();
  uint32_t busy=0;
  for (unsigned i=M_LID;i<=M_HEART;++i) busy+=values[i].sum;
  uint32_t dt=perf_us()-window,ml=missed[0],mn=missed[1],mb=missed[2]; UNLOCK();
  bt_log("TOTAL t=%u us=%u elapsed_us=%u busy_us=%u stack=%u heap=0 alloc_attempts=0 miss_lid=%u miss_ntc=%u miss_bmp=%u",
     perf_us()/1000U,perf_us(),dt,busy,perf_stack(),ml,mn,mb);
}
