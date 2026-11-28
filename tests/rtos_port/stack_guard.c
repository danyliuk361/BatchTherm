/* Exercise the kernel's CM0 downward-stack guard with a bounded model.
   The saved layout contains sixteen words of simulated task stack. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define configCHECK_FOR_STACK_OVERFLOW 2
#define portSTACK_GROWTH (-1)
typedef struct { uint32_t *pxStack; char pcTaskName[12]; } StackProbe;
typedef StackProbe *TaskHandle_t;
static unsigned hooks;

static void vApplicationStackOverflowHook(TaskHandle_t task, char *name) {
    assert(task && strcmp(name, "Journal") == 0);
    ++hooks;
}
#include "stack_macros.h"

int main(void) {
    uint32_t memory[16];
    StackProbe task = { memory, "Journal" };
    StackProbe *pxCurrentTCB = &task;
    memset(memory, 0xa5, sizeof memory);
    taskCHECK_FOR_STACK_OVERFLOW();
    assert(hooks == 0);
    for (size_t i = 0; i < 4; ++i) {
        memory[i] = 0;
        taskCHECK_FOR_STACK_OVERFLOW();
        memory[i] = UINT32_C(0xa5a5a5a5);
    }
    assert(hooks == 4);
    puts("FreeRTOS 11.1.0 mode 2, Journal: intact guard 0 hooks; each of four guard words detected (4/4). Host guard model only.");
    return 0;
}
