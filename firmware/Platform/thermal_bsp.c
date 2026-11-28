#include "recorder.h"
#include "main.h"
#include "lab3_io.h"
extern UART_HandleTypeDef huart2;
static ADC_HandleTypeDef adc;
static bool adc_started;
static void half_bit(void) {
  for (volatile unsigned i = 0; i < 25; ++i)
    __NOP();
}
static void line_level(uint16_t number, int high) {
  GPIO_InitTypeDef pin = {0};
  pin.Pin = number;
  pin.Mode = high ? GPIO_MODE_INPUT : GPIO_MODE_OUTPUT_OD;
  pin.Pull = GPIO_PULLUP;
  pin.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_WritePin(GPIOB, number, GPIO_PIN_RESET);
  HAL_GPIO_Init(GPIOB, &pin);
  half_bit();
}
static void scl(int high) { line_level(GPIO_PIN_8, high); }
static void sda(int high) { line_level(GPIO_PIN_9, high); }
static bt_result clock_high(void) {
  scl(1);
  if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_8) == GPIO_PIN_RESET)
    return BT_TIMEOUT;
  return BT_OK;
}
static void stop_bus(void) {
  scl(0);
  sda(0);
  scl(1);
  sda(1);
}
static bt_result start_bus(void) {
  sda(1);
  bt_result r = clock_high();
  if (r != BT_OK)
    return r;
  if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_RESET)
    return BT_TIMEOUT;
  sda(0);
  scl(0);
  return BT_OK;
}
static bt_result send_byte(uint8_t value) {
  for (unsigned i = 0; i < 8; ++i) {
    sda(value & 0x80);
    value <<= 1;
    if (clock_high() != BT_OK)
      return BT_TIMEOUT;
    scl(0);
  }
  sda(1);
  if (clock_high() != BT_OK)
    return BT_TIMEOUT;
  bool ack = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_RESET;
  scl(0);
  return ack ? BT_OK : BT_NACK;
}
static bt_result get_byte(uint8_t *value, bool last) {
  *value = 0;
  sda(1);
  for (unsigned i = 0; i < 8; ++i) {
    if (clock_high() != BT_OK)
      return BT_TIMEOUT;
    *value = (uint8_t)((*value << 1) |
                       (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_SET));
    scl(0);
  }
  sda(last);
  if (clock_high() != BT_OK)
    return BT_TIMEOUT;
  scl(0);
  sda(1);
  return BT_OK;
}
static bt_result read_reg(void *ctx, uint8_t addr, uint8_t reg, uint8_t *data,
                          size_t n) {
  (void)ctx;
  bt_result r = start_bus();
  if (r == BT_OK)
    r = send_byte((uint8_t)(addr << 1));
  if (r == BT_OK)
    r = send_byte(reg);
  if (r == BT_OK)
    r = start_bus();
  if (r == BT_OK)
    r = send_byte((uint8_t)((addr << 1) | 1));
  for (size_t i = 0; i < n && r == BT_OK; ++i)
    r = get_byte(data + i, i + 1 == n);
  stop_bus();
  return r;
}
static bt_result write_reg(void *ctx, uint8_t addr, uint8_t reg,
                           const uint8_t *data, size_t n) {
  (void)ctx;
  bt_result r = start_bus();
  if (r == BT_OK)
    r = send_byte((uint8_t)(addr << 1));
  if (r == BT_OK)
    r = send_byte(reg);
  for (size_t i = 0; i < n && r == BT_OK; ++i)
    r = send_byte(data[i]);
  stop_bus();
  return r;
}
static void adc_init(void) {
  __HAL_RCC_ADC_CLK_ENABLE();
  GPIO_InitTypeDef pin = {0};
  pin.Pin = GPIO_PIN_0;
  pin.Mode = GPIO_MODE_ANALOG;
  pin.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &pin);
  adc.Instance = ADC1;
  adc.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
  adc.Init.Resolution = ADC_RESOLUTION_12B;
  adc.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  adc.Init.ScanConvMode = ADC_SCAN_DISABLE;
  adc.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  adc.Init.NbrOfConversion = 1;
  adc.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  adc.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  adc.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
  adc.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_79CYCLES_5;
  adc.Init.SamplingTimeCommon2 = ADC_SAMPLETIME_79CYCLES_5;
  adc.Init.TriggerFrequencyMode = ADC_TRIGGER_FREQ_HIGH;
  if (HAL_ADC_Init(&adc) != HAL_OK ||
      HAL_ADCEx_Calibration_Start(&adc) != HAL_OK)
    Error_Handler();
  ADC_ChannelConfTypeDef channel = {0};
  channel.Channel = ADC_CHANNEL_0;
  channel.Rank = ADC_REGULAR_RANK_1;
  channel.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
  if (HAL_ADC_ConfigChannel(&adc, &channel) != HAL_OK)
    Error_Handler();
}
uint32_t mcu_ms(void) { return HAL_GetTick(); }
bool contact_closed(void) { return (GPIOB->IDR & GPIO_PIN_0)==0; }
void adc_begin(void) {
  GPIOA->BSRR=GPIO_PIN_8;
  adc_started=(ADC1->CR & (ADC_CR_ADEN|ADC_CR_ADSTART))==ADC_CR_ADEN;
  if (adc_started) {
    ADC1->ISR=ADC_ISR_EOC|ADC_ISR_EOS|ADC_ISR_OVR;
    ADC1->CR|=ADC_CR_ADSTART;
  }
}
bt_result adc_finish(int16_t *dc) {
  bt_result result=BT_TIMEOUT;
  if (adc_started && (ADC1->ISR & ADC_ISR_EOC))
    result=ntc_temperature((uint16_t)ADC1->DR,dc);
  GPIOA->BSRR=(uint32_t)GPIO_PIN_8<<16;
  return result;
}
void bmp_setup(bmp180 *sensor) {
  sensor->bus=(bt_bus){.read=read_reg,.write=write_reg};
  sensor->address=0x77;
}
bt_result bmp_begin(bmp180 *sensor) {
  bt_result rc=sensor->ready ? BT_OK : bmp180_open(sensor);
  uint8_t command=0x2e;
  return rc==BT_OK ? write_reg(NULL,sensor->address,0xf4,&command,1) : rc;
}
bt_result bmp_finish(bmp180 *sensor,int16_t *dc) {
  uint8_t data[2];
  bt_result rc=read_reg(NULL,sensor->address,0xf6,data,2);
  return rc==BT_OK ? bmp180_compensate(sensor,((uint16_t)data[0]<<8)|data[1],dc) : rc;
}
void phase_pins(phase s) {
  GPIOA->BSRR=(s==RAMP || s==SOAK || s==COOL)?GPIO_PIN_9:((uint32_t)GPIO_PIN_9<<16);
  GPIOA->BSRR=s==SOAK?GPIO_PIN_5:((uint32_t)GPIO_PIN_5<<16);
}
void sensor_bringup(void) {
  GPIO_InitTypeDef pin={.Pin=GPIO_PIN_0,.Mode=GPIO_MODE_INPUT,.Pull=GPIO_PULLUP};
  HAL_GPIO_Init(GPIOB,&pin);
  pin.Pin=GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_11;
  pin.Mode=GPIO_MODE_OUTPUT_PP; pin.Pull=GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA,&pin);
  GPIOA->BSRR=(uint32_t)pin.Pin<<16;
  adc_init();
  ADC1->ISR=ADC_ISR_ADRDY;
  ADC1->CR|=ADC_CR_ADEN;
  uint32_t started=mcu_ms();
  while (!(ADC1->ISR & ADC_ISR_ADRDY))
    if (mcu_ms()-started>10) Error_Handler();
  scl(1); sda(1);
  bt_log("BOOT product=BatchTherm lab=5 build=%s core=%u units=dC",BT_BUILD,(unsigned)SystemCoreClock);
  storage_init();
}
