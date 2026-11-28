#ifndef BT_MEASURE_H
#define BT_MEASURE_H
#include <stdint.h>
enum met_id { M_LOOP,M_LID,M_NTC,M_BMP,M_RX,M_SD,M_HEART,M_GATE,M_LPER,M_NPER,M_BPER,M_LLAT,M_SLAT,M_ALAT,M_COUNT };
void met_value(enum met_id id,uint32_t value);
void met_period(enum met_id id,unsigned period_ms);
void met_reset(void);
void met_emit(unsigned row);
void met_totals(void);
#endif
