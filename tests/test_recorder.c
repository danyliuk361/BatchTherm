#include "recorder.h"
#include "lab3_io.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t elapsed;
static unsigned bmp_finishes;
static uint32_t last_conversion;
static bool suppress_readings;
static int16_t sample_dc=250;
static bool closed=true, ntc_ok=true, bus_ok=true, media_ok=true;
static phase output_phase;
static unsigned writes,start_acks,abort_acks,rejections,export_requests,pending,profile_acks;
static journal_record records[512], next;
static QEvtPtr queues[5][16];
volatile uint32_t input_lost,input_errors,output_lost;
uint32_t mcu_ms(void) { return elapsed; }
uint32_t perf_us(void) { return elapsed*1000U; }
unsigned perf_stack(void) { return 0; }
bool contact_closed(void) { return closed; }
void adc_begin(void) {}
bt_result adc_finish(int16_t *out) { *out=sample_dc; return ntc_ok?BT_OK:BT_RANGE; }
void bmp_setup(bmp180 *b) { b->address=0x77; }
bt_result bmp_begin(bmp180 *b) { return !bus_ok?BT_TIMEOUT:b->address==0x77?BT_OK:BT_NACK; }
bt_result bmp_finish(bmp180 *b,int16_t *v) { (void)b; ++bmp_finishes; last_conversion=elapsed; *v=240; return bus_ok?BT_OK:BT_TIMEOUT; }
void phase_pins(phase s) { output_phase=s; }
void bsp_diagnostics(unsigned n) { (void)n; }
void bsp_window(void) {}
void bsp_start_actor(enum Actor id,QActive *a) { QActive_start(a,id,queues[id-1],16,NULL,0,NULL); }
void bsp_transmit(char const *str,unsigned n) {
  static QEvt const done=QEVT_INITIALIZER(TX_READY);
  printf("tx %.*s\n",(int)n,str);
  if (!strncmp(str,"ACK cmd=start",13)) { assert(writes>0); ++start_acks; }
  if (!strncmp(str,"ACK cmd=abort",13)) { assert(records[writes-1].why==ABORTED); ++abort_acks; }
  if (!strncmp(str,"ACK cmd=profile",15)) ++profile_acks;
  if (!strncmp(str,"ERR cmd=",8)) ++rejections;
  QACTIVE_POST(actor(CONSOLE),&done,NULL);
}
void bt_log(char const *fmt,...) {
  va_list ap; va_start(ap,fmt); TextEvt *e=Q_NEW(TextEvt,TEXT);
  int n=vsnprintf(e->bytes,sizeof(e->bytes),fmt,ap); va_end(ap);
  assert(n>=0 && n<(int)sizeof(e->bytes)); e->len=(unsigned)n;
  QACTIVE_POST(actor(CONSOLE),&e->super,NULL);
}
unsigned storage_count(void) { return writes; }
bool storage_ready(void) { return media_ok; }
bool storage_fault(void) { return !media_ok; }
bool storage_export(void) { ++export_requests; return media_ok; }
bool storage_push(journal_record r) { assert(!pending); next=r; pending=1; return media_ok; }
bool storage_poll(void) {
  if (!pending) return false;
  uint8_t sector[512];
  next.sequence=writes+1; journal_encode(sector,&next);
  assert(journal_decode(&records[writes],sector,next.sequence));
  ++writes; pending=0; storage_durable(&next); return true;
}
void QF_onStartup(void) {}
void QF_onCleanup(void) {}
void QF_onClockTick(void) {}
Q_NORETURN Q_onError(char const * const module,int_t const id) {
  fprintf(stderr,"QP assertion %s %d at %u\n",module,id,elapsed); exit(2);
}
static void drain(void) {
  unsigned events=0;
  for (;;) {
    int id=CONTACT;
    while (id>0 && actor(id)->eQueue.frontEvt.e==NULL) --id;
    if (!id) return;
    assert(++events<200);
    QActive *a=actor(id);
    QEvt const *e=QActive_get_(a);
    if (!(suppress_readings && id==CONTROL && e->sig==BMP_FRAME))
      QASM_DISPATCH(a,e,id);
    QF_gc(e);
  }
}
static void advance(unsigned ticks) {
  for (unsigned i=0;i<ticks;++i) { ++elapsed; QTIMEEVT_TICK_X(0,NULL); drain(); }
}
static void command(const char *s) {
  CommandEvt *msg=Q_NEW(CommandEvt,COMMAND);
  msg->lf=perf_us(); snprintf(msg->line,sizeof(msg->line),"%s",s);
  QACTIVE_POST(actor(CONTROL),&msg->super,NULL); drain();
}
int main(int argc,char **argv) {
  setvbuf(stdout,NULL,_IOLBF,0);
  if (argc>1 && !strcmp(argv[1],"full")) writes=512;
  if (argc>1 && !strcmp(argv[1],"media")) media_ok=false;
  recorder_start(); drain();
  command("start"); assert(rejections==1); advance(330);
  if (argc>1 && !strcmp(argv[1],"stale")) {
    command("start"); assert(start_acks==1);
    uint32_t last_delivered=last_conversion;
    suppress_readings=true;
    while (elapsed-last_delivered<600) advance(1);
    assert(output_phase==RAMP);
    while (output_phase==RAMP && elapsed-last_delivered<=700) advance(1);
    assert(records[writes-1].why==AMBIENT_BAD);
    uint32_t fault=elapsed;
    command("start"); assert(start_acks==1);
    suppress_readings=false;
    unsigned prior=bmp_finishes;
    while (bmp_finishes==prior) advance(1);
    command("start"); assert(start_acks==2 && output_phase==RAMP);
    printf("PASS age limit 600 ms: last delivered=%u, fault age=%u, next valid data after=%u ms; START gated while stale\n",
           last_delivered,fault-last_delivered,elapsed-fault);
    return 0;
  }
  if (argc>1 && !strcmp(argv[1],"late")) {
    static QEvt const late=QEVT_INITIALIZER(FINISH);
    unsigned prior=bmp_finishes;
    QACTIVE_POST(actor(AMBIENT),&late,NULL); drain();
    assert(prior==bmp_finishes);
    advance(71);
    QACTIVE_POST(actor(AMBIENT),&late,NULL); drain();
    assert(prior==bmp_finishes);
    advance(7); assert(bmp_finishes==prior+1);
    puts("PASS late FINISH ignored in idle and before 5 ms in next conversion; one actual read");
    return 0;
  }
  if (argc>1) { command("start"); assert(rejections==2 && !start_acks); puts("PASS start guarded"); return 0; }
  command("profile 600 20 5 350"); command("profile 600 500 5 350"); assert(profile_acks==1 && rejections==2);
  command("start"); assert(start_acks==1 && output_phase==RAMP);
  command("profile 600 20 7 350"); assert(rejections==3);
  sample_dc=600; advance(400); assert(output_phase==SOAK);
  sample_dc=550; advance(400); assert(output_phase==RAMP);
  sample_dc=600; advance(5500); assert(output_phase==COOL);
  sample_dc=310; advance(300); assert(output_phase==DONE);
  command("export"); assert(export_requests==1);
  command("start"); closed=false; advance(40); assert(output_phase==INTERRUPTED && records[writes-1].why==LID_OPEN);
  command("start"); closed=true; advance(40); assert(output_phase==INTERRUPTED);
  command("start"); command("nack"); advance(220); assert(records[writes-1].why==AMBIENT_BAD);
  command("start"); command("recover"); advance(220); command("start"); assert(output_phase==RAMP);
  ntc_ok=false; advance(120); assert(records[writes-1].why==SAMPLE_BAD);
  command("start"); ntc_ok=true; advance(350); command("start"); command("abort"); assert(abort_acks==1);
  command("start"); bus_ok=false; advance(220); assert(records[writes-1].why==AMBIENT_BAD);
  bus_ok=true; advance(220); command("start"); assert(output_phase==RAMP);
  advance(180200); assert(records[writes-1].why==RAMP_TIMEOUT);
  command("start"); sample_dc=600; advance(5500); assert(output_phase==COOL);
  advance(180200); assert(records[writes-1].why==COOL_TIMEOUT);
  printf("PASS recorder AO events, timeout, 5 s soak, median, lid, NACK, stuck bus, abort after commit; ticks=%u records=%u\n",elapsed,writes);
  return 0;
}
