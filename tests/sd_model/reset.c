#include "main.h"
#include "lab3_io.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
FakePort gpio_a,gpio_b;
static FILE *image;
static uint32_t now_ms,lba;
static unsigned mosi,miso,bit,in_byte,cmd_bytes,used,front,back,stage,cut,commits;
static bool selected;
static uint8_t command[6],reply[520],payload[512];
static journal_record confirmed;
uint32_t HAL_GetTick(void) { return now_ms; }
uint32_t perf_us(void) { return 1000*now_ms; }
void bt_log(char const *fmt,...) {
  va_list ap;va_start(ap,fmt);vprintf(fmt,ap);va_end(ap);putchar('\n');
}
void storage_durable(journal_record const *r) { confirmed=*r; ++commits; }
static void push(unsigned b) { assert(back<sizeof(reply)); reply[back++]=(uint8_t)b; }
static void byte_received(unsigned b) {
  if (front<back) { ++front; return; }
  front=back=0;
  if (stage==1) { if (b==0xfe) {stage=2;used=0;} return; }
  if (stage==2) {
    payload[used++]=(uint8_t)b;
    if (cut && used==cut) {
      assert(fseek(image,lba*512L,SEEK_SET)==0);
      assert(fwrite(payload,1,used,image)==used); fclose(image);
      printf("CUT sector=%u bytes=%u\n",lba,used); exit(32);
    }
    if (used==512) { assert(fseek(image,lba*512L,SEEK_SET)==0); assert(fwrite(payload,1,512,image)==512); fflush(image);stage=3; }
    return;
  }
  if (stage==3) { stage=4; return; }
  if (stage==4) { stage=0;push(5);return; }
  if (cmd_bytes==0 && (b&0xc0)!=0x40) return;
  command[cmd_bytes++]=(uint8_t)b;
  if (cmd_bytes!=6) return;
  cmd_bytes=0;
  lba=((uint32_t)command[1]<<24)|((uint32_t)command[2]<<16)|((uint32_t)command[3]<<8)|command[4];
  switch (command[0]&63) {
    case 0:push(1);break;
    case 8:push(1);push(0);push(0);push(1);push(0xaa);break;
    case 55:push(1);break;
    case 41:push(0);break;
    case 58:push(0);push(0xc0);push(0xff);push(0x80);push(0);break;
    case 17:
      push(0);push(0xfe);assert(fseek(image,lba*512L,SEEK_SET)==0);
      assert(fread(reply+back,1,512,image)==512);back+=512;push(0xff);push(0xff);break;
    case 24:push(0);stage=1;break;
    default:assert(0);
  }
}
void HAL_GPIO_Init(FakePort *port,GPIO_InitTypeDef *pin) {(void)port;(void)pin;}
void HAL_GPIO_WritePin(FakePort *port,unsigned mask,unsigned value) {
  (void)port;
  if (mask & GPIO_PIN_1) {selected=!value; if (!selected) {stage=cmd_bytes=front=back=bit=in_byte=0;}}
  if (mask & GPIO_PIN_5) mosi=value;
  if (selected && (mask & GPIO_PIN_3) && value) {
    unsigned out=front<back?reply[front]:255;
    miso=(out>>(7-bit))&1; in_byte=(in_byte<<1)|mosi;
    if (++bit==8) {byte_received(in_byte);bit=in_byte=0;}
  }
}
unsigned HAL_GPIO_ReadPin(FakePort *port,unsigned mask) {(void)port;(void)mask;return selected?miso:1;}
static void settle(void) { for (unsigned i=0;i<25000;++i) { ++now_ms;if (!storage_poll()) return; } assert(0); }
int main(int argc,char **argv) {
  assert(argc==3); image=fopen(argv[2],"r+b");assert(image);
  storage_init(); settle(); assert(storage_ready());
  if (!strcmp(argv[1],"seed")) {
    journal_record start={.id=9,.state=RAMP,.profile={600,20,350,30}};
    assert(storage_push(start));settle(); assert(confirmed.state==RAMP && commits==1);
    journal_record soak=start;soak.state=SOAK;cut=27;assert(storage_push(soak));settle();assert(0);
  }
  assert(storage_count()==2 && confirmed.id==9 && confirmed.state==INTERRUPTED && confirmed.why==POWER_LOSS);
  assert(storage_export());settle();fclose(image);puts("PASS recovery from persisted file; valid RAMP + INTERRUPTED/POWER_LOSS, no DONE");
}
