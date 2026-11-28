#ifndef BT_RECORDER_H
#define BT_RECORDER_H
#include "qp_port.h"
#include "batch.h"
#include "devices.h"
enum Actor { JOURNAL=1, AMBIENT, CONSOLE, CONTROL, CONTACT, ACTOR_COUNT };
enum Signal { PERIOD=Q_USER_SIG, FINISH, LID_LEVEL, BMP_FRAME, COMMAND, APPEND,
              DURABLE, MEDIA, EXPORT_REQ, BAD_ADDR, GOOD_ADDR, TEXT, TX_READY, SERVICE, TELEMETRY };
typedef struct { QEvt super; uint32_t time; int16_t value; uint16_t detail; } Reading;
typedef struct { QEvt super; journal_record record; } RecordEvt;
typedef struct { QEvt super; uint32_t lf; char line[80]; } CommandEvt;
typedef struct { QEvt super; uint16_t len; char bytes[192]; } TextEvt;
QActive *actor(enum Actor id);
void recorder_start(void);
void bsp_start_actor(enum Actor id, QActive *a);
uint32_t mcu_ms(void);
bool contact_closed(void);
void adc_begin(void);
bt_result adc_finish(int16_t *dc);
bt_result bmp_begin(bmp180 *sensor);
bt_result bmp_finish(bmp180 *sensor,int16_t *dc);
void bmp_setup(bmp180 *sensor);
void phase_pins(phase state);
void bsp_transmit(char const *data, unsigned len);
void bsp_diagnostics(unsigned row);
void bsp_window(void);
extern volatile uint32_t input_lost, input_errors, output_lost;
#endif
