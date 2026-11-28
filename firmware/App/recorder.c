#include "recorder.h"
#include "quality.h"
#include "measure.h"
#include "lab3_io.h"
#include <string.h>
#ifndef BT_TICK_HZ
#define BT_TICK_HZ 1000
#endif
#define TICKS(ms) (((ms)*BT_TICK_HZ+999U)/1000U)
#define STATE(name) static QState name(Actor * const me, QEvt const * const e)
typedef struct { QActive super; QTimeEvt period, finish; } Actor;
static Actor contact, air, journal, controller, console;
static QActive *const actors[]={NULL,&journal.super,&air.super,&console.super,&controller.super,&contact.super};
QActive *actor(enum Actor id) { return actors[id]; }
static QEvt const service=QEVT_INITIALIZER(SERVICE), export_req=QEVT_INITIALIZER(EXPORT_REQ),
  bad_addr=QEVT_INITIALIZER(BAD_ADDR), good_addr=QEVT_INITIALIZER(GOOD_ADDR);
static void observation(enum Signal sig, uint32_t time, int16_t value, uint16_t detail) {
  Reading *msg=Q_NEW(Reading,sig);
  msg->time=time; msg->value=value; msg->detail=detail;
  QACTIVE_POST(actor(CONTROL),&msg->super,NULL);
}

/* Contact is the only owner of the debouncer. */
static lid_filter lid;
STATE(contact_watch) {
  if (e->sig==PERIOD) {
    uint32_t begin=perf_us(); met_period(M_LPER,5);
    bool known=lid.known, closed=lid.closed;
    lid_observe(&lid,contact_closed(),mcu_ms());
    if (lid.known && (!known || closed!=lid.closed))
      observation(LID_LEVEL,lid.changed,lid.closed,0);
    met_value(M_LID,perf_us()-begin);
    return Q_HANDLED();
  }
  return Q_SUPER(&QHsm_top);
}
STATE(contact_init) {
  (void)e; QTimeEvt_armX(&me->period,1,TICKS(5));
  return Q_TRAN(&contact_watch);
}

/* Ambient owns the software I2C bus. Conversion time is a separate event. */
static bmp180 bmp;
static uint32_t conversion_start;
STATE(air_idle); STATE(air_converting); STATE(air_fault);
STATE(air_online) {
  if (e->sig==BAD_ADDR || e->sig==GOOD_ADDR) {
    (void)QTimeEvt_disarm(&me->finish);
    bmp.address=e->sig==BAD_ADDR?0x76:0x77; bmp.ready=false;
    return Q_TRAN(&air_idle);
  }
  if (e->sig==PERIOD) {
    uint32_t begin=perf_us(); met_period(M_BPER,200);
    bt_result rc=bmp_begin(&bmp); met_value(M_BMP,perf_us()-begin);
    if (rc!=BT_OK) {
      bmp.ready=false; observation(BMP_FRAME,mcu_ms(),0,rc); return Q_TRAN(&air_fault);
    }
    conversion_start=mcu_ms();
    QTimeEvt_armX(&me->finish,TICKS(6),0);
    return Q_TRAN(&air_converting);
  }
  return Q_SUPER(&QHsm_top);
}
STATE(air_idle) { (void)e; return Q_SUPER(&air_online); }
STATE(air_fault) { (void)e; return Q_SUPER(&air_online); }
STATE(air_converting) {
  if (e->sig==PERIOD) return Q_HANDLED();
  if (e->sig==FINISH) {
    if (mcu_ms()-conversion_start<5) return Q_HANDLED();
    int16_t value=0; bt_result rc=bmp_finish(&bmp,&value);
    observation(BMP_FRAME,mcu_ms(),value,rc);
    if (rc!=BT_OK) { bmp.ready=false; return Q_TRAN(&air_fault); }
    return Q_TRAN(&air_idle);
  }
  return Q_SUPER(&air_online);
}
STATE(air_init) {
  (void)e; bmp_setup(&bmp); QTimeEvt_armX(&me->period,1,TICKS(200));
  return Q_TRAN(&air_idle);
}

/* Journal is the sole owner of SPI, its sector and its pending writes. */
STATE(media_idle); STATE(media_busy); STATE(media_failed);
static bool was_ready;
static void report_media(void) {
  observation(MEDIA,mcu_ms(),(int16_t)storage_count(),storage_ready());
}
void storage_durable(journal_record const *r) {
  RecordEvt *reply=Q_NEW(RecordEvt,DURABLE);
  reply->record=*r; QACTIVE_POST(actor(CONTROL),&reply->super,NULL);
}
STATE(media_common) {
  if (e->sig==APPEND || e->sig==EXPORT_REQ) {
    if (e->sig==APPEND && !storage_push(((RecordEvt const *)e)->record)) {
      observation(MEDIA,mcu_ms(),(int16_t)storage_count(),0); return Q_TRAN(&media_failed);
    }
    if (e->sig==EXPORT_REQ && !storage_export()) bt_log("ERR cmd=export why=BUSY_OR_SD t=%u",mcu_ms());
    return Q_TRAN(&media_busy);
  }
  return Q_SUPER(&QHsm_top);
}
STATE(media_idle) { (void)e; return Q_SUPER(&media_common); }
STATE(media_busy) {
  if (e->sig==Q_ENTRY_SIG) {
    QACTIVE_POST(&me->super,&service,NULL); return Q_HANDLED();
  }
  if (e->sig==APPEND || e->sig==EXPORT_REQ) {
    if (e->sig==EXPORT_REQ) {
      if (!storage_export()) bt_log("ERR cmd=export why=BUSY_OR_SD t=%u",mcu_ms());
    } else if (!storage_push(((RecordEvt const *)e)->record)) {
      observation(MEDIA,mcu_ms(),(int16_t)storage_count(),0); return Q_TRAN(&media_failed);
    }
    return Q_HANDLED();
  }
  if (e->sig==SERVICE) {
    uint32_t begin=perf_us(); bool work=storage_poll(); met_value(M_SD,perf_us()-begin);
    if (storage_fault()) { report_media(); return Q_TRAN(&media_failed); }
    if (storage_ready()!=was_ready) { was_ready=storage_ready(); report_media(); }
    if (!work) return Q_TRAN(&media_idle);
    QACTIVE_POST(&me->super,&service,NULL); return Q_HANDLED();
  }
  return Q_SUPER(&media_common);
}
STATE(media_failed) {
  if (e->sig==EXPORT_REQ) { bt_log("ERR cmd=export why=BUSY_OR_SD t=%u",mcu_ms()); return Q_HANDLED(); }
  return Q_SUPER(&QHsm_top);
}
STATE(media_init) { (void)e; return Q_TRAN(&media_busy); }

/* Console retains each event through the UART completion interrupt. */
static QEQueue tx_wait;
static QEvtPtr tx_slots[5];
static TextEvt const *sending;
static void transmit(QEvt const *e) {
  Q_NEW_REF(sending,TextEvt);
  bsp_transmit(sending->bytes,sending->len);
}
STATE(tx_idle); STATE(tx_busy);
STATE(tx_idle) {
  if (e->sig==TEXT) { transmit(e); return Q_TRAN(&tx_busy); }
  return Q_SUPER(&QHsm_top);
}
STATE(tx_busy) {
  if (e->sig==TEXT) {
    if (!QActive_defer(&me->super,&tx_wait,e)) ++output_lost;
    return Q_HANDLED();
  }
  if (e->sig==TX_READY) {
    Q_DELETE_REF(sending);
    (void)QActive_recall(&me->super,&tx_wait);
    return Q_TRAN(&tx_idle);
  }
  return Q_SUPER(&QHsm_top);
}
STATE(console_init) {
  (void)e; QEQueue_init(&tx_wait,tx_slots,Q_DIM(tx_slots)); return Q_TRAN(&tx_idle);
}

/* Controller owns the batch, ADC filter, profile and its journal reservations. */
static batch current;
static thermal_profile profile={600,20,350,30};
static sample_filter sample;
static bt_result ambient_result=BT_CAL;
static int16_t ambient_dc;
static uint32_t ambient_time,abort_lf,lid_since,beats,next_beat;
static unsigned committed,reserved,commands,rejected,adc_count,bmp_count,error_count;
static bool lid_known,lid_closed,media_ready,first_frame;
static uint32_t window_begin,adc_begin_us;
static unsigned stats_row;
static bool ambient_valid(uint32_t now) { return ambient_result==BT_OK && now-ambient_time<=600U; }
static void transition(void) {
  uint32_t now=mcu_ms();
  if (batch_active(&current) && committed+reserved>=JOURNAL_CAPACITY-1U)
    batch_interrupt(&current,JOURNAL_FULL,now);
  phase_pins(current.state);
  if (!media_ready || committed+reserved>=JOURNAL_CAPACITY) {
    current.state=INTERRUPTED; current.why=STORAGE_BAD; phase_pins(current.state); return;
  }
  RecordEvt *msg=Q_NEW(RecordEvt,APPEND);
  msg->record=(journal_record){.id=current.id,.time=now,.held=current.held,.profile=current.profile,
    .sample=sample.filtered,.ambient=ambient_dc,.minimum=current.minimum,.maximum=current.maximum,
    .state=current.state,.why=current.why,.ack_lf=abort_lf};
  ++reserved; QACTIVE_POST(actor(JOURNAL),&msg->super,NULL);
  bt_log("EV t=%u us=%u id=%u phase=%u why=%u hold=%u queued=1",now,perf_us(),current.id,current.state,current.why,current.held);
}
static void interrupt_batch(reason why) {
  if (batch_interrupt(&current,why,mcu_ms())) {
    if (why==LID_OPEN) {
      phase_pins(current.state); met_value(M_LLAT,(mcu_ms()-lid_since)*1000U); bt_log("REACT id=%u t=%u latency_us=%u",current.id,mcu_ms(),(mcu_ms()-lid_since)*1000U);
    }
    transition();
  }
}
static void durable_apply(journal_record const *record) {
  committed=record->sequence;
  if (reserved) --reserved;
  if (record->why==POWER_LOSS) {
    current.state=INTERRUPTED; current.why=POWER_LOSS; current.id=record->id;
    current.profile=record->profile; current.held=record->held;
    bt_log("RECOVERY id=%u phase=%u why=%u",current.id,current.state,current.why);
  } else if (record->state==RAMP && record->why==NORMAL) {
    bt_log("ACK cmd=start id=%u seq=%u",record->id,record->sequence);
  } else if (record->why==ABORTED) {
    met_value(M_ALAT,perf_us()-record->ack_lf);
    bt_log("ACK cmd=abort id=%u lat_us=%u seq=%u",record->id,perf_us()-record->ack_lf,record->sequence);
  }
}
static void deny(const char *cmd,const char *why) {
  ++rejected; bt_log("ERR cmd=%s why=%s t=%u",cmd,why,mcu_ms());
}
static bool read_profile(const char *p,thermal_profile *out) {
  unsigned fields[4];
  for (unsigned i=0;i<4;++i) {
    if (*p++!=' ' || *p<'0' || *p>'9') return false;
    unsigned value=0;
    do { value=value*10U+(unsigned)(*p++-'0'); if (value>1000) return false; } while (*p>='0' && *p<='9');
    fields[i]=value;
  }
  thermal_profile next={(int16_t)fields[0],(int16_t)fields[1],(int16_t)fields[3],(uint16_t)fields[2]};
  if (*p || !profile_valid(next)) return false;
  *out=next; return true;
}
static void command(const char *line,uint32_t lf) {
  uint32_t now=mcu_ms();
  ++commands;
  if (!strcmp(line,"status")) {
    uint32_t latency=perf_us()-lf; met_value(M_SLAT,latency);
    bt_log("ACK cmd=status t=%u lat_us=%u id=%u phase=%u why=%u j=%u sd=%u l=%u nv=%u av=%u",
      (unsigned)now,(unsigned)latency,(unsigned)current.id,current.state,current.why,committed,
      media_ready,lid_known&&lid_closed,sample.valid,ambient_valid(now));
  } else if (!strcmp(line,"start")) {
    if (batch_active(&current)) deny("start","ACTIVE");
    else if (!lid_known || !lid_closed) deny("start","LID");
    else if (!sample.valid) deny("start","NTC");
    else if (!ambient_valid(now)) deny("start","BMP");
    else if (!media_ready) deny("start","SD");
    else if ((JOURNAL_CAPACITY-committed-reserved)<2) deny("start","FULL");
    else {
      batch_begin(&current,JOURNAL_CAPACITY-(JOURNAL_CAPACITY-committed-reserved)+1u,profile,now,sample.filtered);
      transition();
    }
  } else if (!strcmp(line,"abort")) {
    if (!batch_active(&current)) deny("abort","IDLE");
    else { abort_lf=lf; interrupt_batch(ABORTED); }
  } else if (!strcmp(line,"profile")) {
    thermal_profile p=batch_active(&current)?current.profile:profile;
    bt_log("PROFILE target=%d band=%d hold_s=%u cool=%d",p.target,p.band,p.hold_s,p.cool);
  } else if (!strncmp(line,"profile ",8)) {
    if (batch_active(&current)) deny("profile","ACTIVE");
    else if (!read_profile(line+7,&profile)) deny("profile","RANGE");
    else bt_log("ACK cmd=profile target=%d band=%d hold_s=%u cool=%d",profile.target,profile.band,profile.hold_s,profile.cool);
  } else if (!strcmp(line,"export")) QACTIVE_POST(actor(JOURNAL),&export_req,NULL);
  else if (!strcmp(line,"nack") || !strcmp(line,"recover")) {
    ambient_result=BT_CAL;
    QACTIVE_POST(actor(AMBIENT),line[0]=='n'?&bad_addr:&good_addr,NULL);
    bt_log("FAULT addr=%x t=%u",line[0]=='n'?0x76:0x77,now);
  } else if (!strcmp(line,"measure")) {
    bsp_window(); window_begin=perf_us(); met_reset();
    bt_log("WINDOW t=%u us=%u stack=%u alloc_attempts=0",now,window_begin,perf_stack());
  } else if (!strcmp(line,"stats") || !strcmp(line,"TASKS") || !strcmp(line,"QSTAT") || !strcmp(line,"STACK")) {
    if (!stats_row) { stats_row=1; QTimeEvt_armX(&controller.finish,TICKS(20),TICKS(20)); }
  } else deny("unknown","SYNTAX");
}
static void take_sample(void) {
  int16_t dc=0; bt_result rc=adc_finish(&dc);
  sample_observe(&sample,rc,dc); ++adc_count;
  uint32_t now=mcu_ms();
  if (rc!=BT_OK) { ++error_count; interrupt_batch(SAMPLE_BAD); }
  if (!ambient_valid(now)) interrupt_batch(AMBIENT_BAD);
  if (sample.valid && batch_frame(&current,now,sample.filtered)) transition();
  if (batch_deadline(&current,now)) transition();
  if (!first_frame && lid_known && sample.valid && ambient_valid(now)) {
    first_frame=true; bt_log("FIRST t=%u us=%u n=%d a=%d",now,perf_us(),sample.filtered,ambient_dc);
  }
  if ((int32_t)(now-next_beat)>=0) {
    uint32_t begin=perf_us(); next_beat+=1000;
    bt_log("HEART t=%u us=%u hb=%u phase=%u why=%u n=%d nv=%u a=%d av=%u l=%u j=%u rx=%u err=%u rearm=0 w=0",
      now,perf_us(),++beats,current.state,current.why,sample.filtered,sample.valid,ambient_dc,ambient_valid(now),
      lid_closed,committed,input_lost,input_errors);
    met_value(M_HEART,perf_us()-begin);
    if (beats%60U==0) bt_log("HEAP total=0 free=0 min_free=0");
  }
}
static QTimeEvt adc_done;
STATE(control_run) {
  switch (e->sig) {
    case PERIOD: {
      met_period(M_LOOP,0); met_period(M_NPER,100);
      adc_begin_us=perf_us(); adc_begin(); QTimeEvt_armX(&adc_done,TICKS(2),0); return Q_HANDLED();
    }
    case FINISH: { uint32_t begin=perf_us(); met_value(M_GATE,begin-adc_begin_us); take_sample(); met_value(M_NTC,perf_us()-begin); return Q_HANDLED(); }
    case LID_LEVEL: {
      Reading const *r=(Reading const *)e; lid_known=true; lid_closed=r->value; lid_since=r->time;
      if (!lid_closed) interrupt_batch(LID_OPEN);
      bt_log("LID t=%u us=%u closed=%u",mcu_ms(),perf_us(),lid_closed); return Q_HANDLED();
    }
    case BMP_FRAME: {
      Reading const *r=(Reading const *)e; ++bmp_count;
      if (r->detail!=BT_OK) { ++error_count; interrupt_batch(AMBIENT_BAD); }
      if (ambient_result!=r->detail) bt_log("BMP t=%u result=%u temp=%d",r->time,r->detail,r->value);
      ambient_result=(bt_result)r->detail; ambient_time=r->time; ambient_dc=r->value;
      return Q_HANDLED();
    }
    case MEDIA: {
      Reading const *r=(Reading const *)e; media_ready=r->detail; committed=(unsigned)r->value;
      if (!media_ready) interrupt_batch(STORAGE_BAD);
      return Q_HANDLED();
    }
    case COMMAND: { CommandEvt const *cmd=(CommandEvt const *)e; uint32_t begin=perf_us(); command(cmd->line,cmd->lf); met_value(M_RX,perf_us()-begin); return Q_HANDLED(); }
    case DURABLE: durable_apply(&((RecordEvt const *)e)->record); return Q_HANDLED();
    case TELEMETRY:
      if (!stats_row) return Q_HANDLED();
      if (stats_row<=M_COUNT) met_emit(stats_row-1);
      else if (stats_row==M_COUNT+1) met_totals();
      else if (stats_row==M_COUNT+2) bt_log("COUNTS adc=%u bmp=%u errors=%u cmd=%u rejected=%u rx_overflow=%u rx_errors=%u rx_rearm=0",
          adc_count,bmp_count,error_count,commands,rejected,input_lost,input_errors);
      else bsp_diagnostics(stats_row-M_COUNT-2);
      if (++stats_row>M_COUNT+17) { stats_row=0; (void)QTimeEvt_disarm(&me->finish); }
      return Q_HANDLED();
  }
  return Q_SUPER(&QHsm_top);
}
STATE(control_init) {
  (void)e; next_beat=mcu_ms()+1000; QTimeEvt_ctorX(&adc_done,&me->super,FINISH,0);
  QTimeEvt_armX(&me->period,1,TICKS(100)); return Q_TRAN(&control_run);
}
static QF_MPOOL_EL(RecordEvt) records[14];
static QF_MPOOL_EL(CommandEvt) lines[4];
static QF_MPOOL_EL(TextEvt) texts[8];
void recorder_start(void) {
  QF_init();
  QF_poolInit(records,sizeof(records),sizeof(records[0]));
  QF_poolInit(lines,sizeof(lines),sizeof(lines[0]));
  QF_poolInit(texts,sizeof(texts),sizeof(texts[0]));
  static QStateHandler const inits[]={NULL,Q_STATE_CAST(media_init),Q_STATE_CAST(air_init),
    Q_STATE_CAST(console_init),Q_STATE_CAST(control_init),Q_STATE_CAST(contact_init)};
  for (unsigned id=1;id<ACTOR_COUNT;++id) {
    Actor *a=(Actor *)actors[id];
    QActive_ctor(&a->super,inits[id]);
    QTimeEvt_ctorX(&a->period,&a->super,PERIOD,0);
    QTimeEvt_ctorX(&a->finish,&a->super,id==CONTROL?TELEMETRY:FINISH,0);
    bsp_start_actor((enum Actor)id,&a->super);
  }
}
