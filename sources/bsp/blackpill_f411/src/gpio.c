#include <stddef.h>

#include "stm32f4xx_ll_bus.h"
#include "stm32f4xx_ll_gpio.h"

#include "core/core.h"
#include "core/errors.h"
#include "blackpill_f411/gpio.h"

#define LED_PORT    GPIOC
#define LED_PIN     LL_GPIO_PIN_13

typedef struct {
    GPIO_TypeDef *port;
    LL_GPIO_InitTypeDef init;
} PinConfig;

static const PinConfig pins[] = {
    // port       pin             mode                    speed                    output                    pull             af

    // USART1 TX, RX
    { GPIOA,    { LL_GPIO_PIN_9,  LL_GPIO_MODE_ALTERNATE, LL_GPIO_SPEED_FREQ_LOW,  LL_GPIO_OUTPUT_PUSHPULL,  LL_GPIO_PULL_UP, LL_GPIO_AF_7 } },
    { GPIOA,    { LL_GPIO_PIN_10, LL_GPIO_MODE_ALTERNATE, LL_GPIO_SPEED_FREQ_LOW,  LL_GPIO_OUTPUT_PUSHPULL,  LL_GPIO_PULL_UP, LL_GPIO_AF_7 } },

    // I2C1 SCL, SDA
    { GPIOB,    { LL_GPIO_PIN_6,  LL_GPIO_MODE_ALTERNATE, LL_GPIO_SPEED_FREQ_HIGH, LL_GPIO_OUTPUT_OPENDRAIN, LL_GPIO_PULL_NO, LL_GPIO_AF_4 } },
    { GPIOB,    { LL_GPIO_PIN_7,  LL_GPIO_MODE_ALTERNATE, LL_GPIO_SPEED_FREQ_HIGH, LL_GPIO_OUTPUT_OPENDRAIN, LL_GPIO_PULL_NO, LL_GPIO_AF_4 } },

    // LED
    { LED_PORT, { LED_PIN,        LL_GPIO_MODE_OUTPUT,    LL_GPIO_SPEED_FREQ_LOW,  LL_GPIO_OUTPUT_PUSHPULL,  LL_GPIO_PULL_NO, LL_GPIO_AF_0 } },
};

ErrorCode gpio_init(void) {
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_GPIOA);
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_GPIOB);
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_GPIOC);

    // active low for LED
    LL_GPIO_SetOutputPin(LED_PORT, LED_PIN);

    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i) {
        LL_GPIO_InitTypeDef init = pins[i].init;
        CHECKR(LL_GPIO_Init(pins[i].port, &init), ERROR_INIT_GPIO);
    }

    return ERROR_OK;
}

void gpio_led_toggle(void) {
    LL_GPIO_TogglePin(LED_PORT, LED_PIN);
}
