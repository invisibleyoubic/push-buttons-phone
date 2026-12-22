#include "stm32f4xx_ll_gpio.h"

#include "core/core.h"
#include "core/errors.h"
#include "bsp/gpio.h"

ErrorCode gpio_init(void) {
    CHECK(gpio_a_init());
    CHECK(gpio_b_init());
    CHECK(gpio_c_init());

    return ERROR_OK;
}

ErrorCode gpio_a_init(void) {
    LL_GPIO_InitTypeDef gpio_a_init_struct;
    // A9
    {
        gpio_a_init_struct.Pin = LL_GPIO_PIN_9;
        gpio_a_init_struct.Mode = LL_GPIO_MODE_ALTERNATE;
        gpio_a_init_struct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
        gpio_a_init_struct.Alternate = LL_GPIO_AF_7; // UART TX
        gpio_a_init_struct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
        gpio_a_init_struct.Pull = LL_GPIO_PULL_UP;

        CHECKR(LL_GPIO_Init(GPIOA, &gpio_a_init_struct), ERROR_INIT_GPIO);
    }

    // A10
    {
        gpio_a_init_struct.Pin = LL_GPIO_PIN_10;
        gpio_a_init_struct.Mode = LL_GPIO_MODE_ALTERNATE;
        gpio_a_init_struct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
        gpio_a_init_struct.Alternate = LL_GPIO_AF_7; // UART RX
        gpio_a_init_struct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
        gpio_a_init_struct.Pull = LL_GPIO_PULL_UP;

        CHECKR(LL_GPIO_Init(GPIOA, &gpio_a_init_struct), ERROR_INIT_GPIO);
    }

    return ERROR_OK;
}

ErrorCode gpio_b_init(void) {
    LL_GPIO_InitTypeDef gpio_b_init_struct;

    // B6
    {
        gpio_b_init_struct.Pin = LL_GPIO_PIN_6;
        gpio_b_init_struct.Mode = LL_GPIO_MODE_ALTERNATE;
        gpio_b_init_struct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
        gpio_b_init_struct.Alternate = LL_GPIO_AF_4; // I2C SCL
        gpio_b_init_struct.OutputType = LL_GPIO_OUTPUT_OPENDRAIN;
        gpio_b_init_struct.Pull = LL_GPIO_PULL_NO;

        CHECKR(LL_GPIO_Init(GPIOB, &gpio_b_init_struct), ERROR_INIT_GPIO);
    }

    // B7
    {
        gpio_b_init_struct.Pin = LL_GPIO_PIN_7;
        gpio_b_init_struct.Mode = LL_GPIO_MODE_ALTERNATE;
        gpio_b_init_struct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
        gpio_b_init_struct.Alternate = LL_GPIO_AF_4; // I2C SDA
        gpio_b_init_struct.OutputType = LL_GPIO_OUTPUT_OPENDRAIN;
        gpio_b_init_struct.Pull = LL_GPIO_PULL_NO;

        CHECKR(LL_GPIO_Init(GPIOB, &gpio_b_init_struct), ERROR_INIT_GPIO);
    }

    return ERROR_OK;
}

ErrorCode gpio_c_init(void) {
    LL_GPIO_InitTypeDef gpio_c_init_struct;

    // C13
    {
        gpio_c_init_struct.Pin = LL_GPIO_PIN_13;
        gpio_c_init_struct.Mode = LL_GPIO_MODE_OUTPUT;
        gpio_c_init_struct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
        gpio_c_init_struct.Alternate = LL_GPIO_AF_0;
        gpio_c_init_struct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
        gpio_c_init_struct.Pull = LL_GPIO_PULL_NO;

        LL_GPIO_SetOutputPin(GPIOC, LL_GPIO_PIN_13);
        CHECKR(LL_GPIO_Init(GPIOC, &gpio_c_init_struct), ERROR_INIT_GPIO);
    }

    return ERROR_OK;
}

void gpio_led_toggle(void) {
    LL_GPIO_TogglePin(GPIOC, LL_GPIO_PIN_13);
}
