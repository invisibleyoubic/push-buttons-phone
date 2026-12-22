#include "stm32f4xx_ll_utils.h"

#include "core/core.h"
#include "core/errors.h"
#include "bsp/board.h"
#include "bsp/i2c.h"
#include "bsp/uart.h"
#include "blackpill_f411/clock.h"
#include "blackpill_f411/gpio.h"

ErrorCode board_init(void) {
    CHECK(gpio_init());

    CHECK(clock_init());
    CHECK(clock_peripheral_init());

    CHECKR(uart_init(), ERROR_INIT_UART);
    CHECKR(i2c_init(), ERROR_INIT_I2C);

    return ERROR_OK;
}

void board_led_toggle(void) {
    gpio_led_toggle();
}

void board_delay_ms(uint32_t ms) {
    LL_mDelay(ms);
}
