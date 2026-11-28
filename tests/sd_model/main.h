#include <stdint.h>
typedef struct { unsigned Pin,Mode,Speed,Pull; } GPIO_InitTypeDef;
typedef struct { uint32_t BSRR; } FakePort;
extern FakePort gpio_a,gpio_b;
#define GPIOA (&gpio_a)
#define GPIOB (&gpio_b)
#define GPIO_PIN_1 (1u<<1)
#define GPIO_PIN_3 (1u<<3)
#define GPIO_PIN_4 (1u<<4)
#define GPIO_PIN_5 (1u<<5)
#define GPIO_PIN_10 (1u<<10)
#define GPIO_PIN_RESET 0
#define GPIO_PIN_SET 1
#define GPIO_MODE_OUTPUT_PP 1
#define GPIO_MODE_INPUT 0
#define GPIO_SPEED_FREQ_HIGH 1
#define GPIO_PULLUP 1
#define __NOP() ((void)0)
void HAL_GPIO_Init(FakePort *,GPIO_InitTypeDef *);
void HAL_GPIO_WritePin(FakePort *,unsigned,unsigned);
unsigned HAL_GPIO_ReadPin(FakePort *,unsigned);
uint32_t HAL_GetTick(void);
