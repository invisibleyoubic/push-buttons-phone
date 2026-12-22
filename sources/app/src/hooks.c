#include "FreeRTOS.h"
#include "task.h"

#include "app/hooks.h"
#include "bsp/board.h"

void panic(void) {
    taskDISABLE_INTERRUPTS();

    for (;;) {
        board_led_toggle();
        board_delay_ms(100);
    }
}

void assert_failed(const char *file, int line) {
    (void)file;
    (void)line;
    panic();
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name) {
    (void)task;
    (void)name;
    panic();
}

void vApplicationMallocFailedHook(void) {
    panic();
}
