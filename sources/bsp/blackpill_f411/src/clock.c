#include "stm32f4xx_ll_bus.h"
#include "stm32f4xx_ll_utils.h"
#include "stm32f4xx_ll_pwr.h"
#include "stm32f4xx_ll_rcc.h"
#include "stm32f4xx_ll_system.h"

#include "config/board_config.h"

#include "core/core.h"
#include "core/errors.h"
#include "blackpill_f411/clock.h"

#define HSE_TIMEOUT_MS      100u
#define READY_TIMEOUT_MS    5u

#define PLL_N               192u

_Static_assert(HSE_VALUE / 25u * PLL_N / 2u == BOARD_CPU_CLOCK_HZ,
    "PLL settings do not match BOARD_CPU_CLOCK_HZ");

static ErrorCode wait_for(uint32_t (*read)(void), uint32_t expected, uint32_t timeout_ms) {
    while (expected != read()) {
        if (0u == timeout_ms)
            return ERROR_TIMEOUT;
        LL_mDelay(1);
        --timeout_ms;
    }

    return ERROR_OK;
}

ErrorCode clock_init(void) {
    LL_Init1msTick(HSI_VALUE);

    LL_RCC_HSI_Enable();
    CHECK(wait_for(LL_RCC_HSI_IsReady, 1u, READY_TIMEOUT_MS));

    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_HSI);
    CHECK(wait_for(LL_RCC_GetSysClkSource, LL_RCC_SYS_CLKSOURCE_STATUS_HSI, READY_TIMEOUT_MS));

    LL_RCC_PLL_Disable();
    CHECK(wait_for(LL_RCC_PLL_IsReady, 0u, READY_TIMEOUT_MS));

    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_PWR);
    LL_PWR_SetRegulVoltageScaling(LL_PWR_REGU_VOLTAGE_SCALE1);

    LL_RCC_HSE_Enable();
    CHECK(wait_for(LL_RCC_HSE_IsReady, 1u, HSE_TIMEOUT_MS));

    LL_FLASH_SetLatency(LL_FLASH_LATENCY_3);
    CHECK(wait_for(LL_FLASH_GetLatency, LL_FLASH_LATENCY_3, READY_TIMEOUT_MS));
    LL_FLASH_EnablePrefetch();
    LL_FLASH_EnableInstCache();
    LL_FLASH_EnableDataCache();

    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_2);
    LL_RCC_SetAPB2Prescaler(LL_RCC_APB2_DIV_1);

    // VCO = HSE / PLLM * PLLN = 25 / 25 * 192 = 192 MHz
    // VCO / PLLP = 192 / 2 = 96 MHz
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_25, PLL_N, LL_RCC_PLLP_DIV_2);
    // VCO / PLLQ = 192 / 4 = 48 MHz
    LL_RCC_PLL_ConfigDomain_48M(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_25, PLL_N, LL_RCC_PLLQ_DIV_4);

    LL_RCC_PLL_Enable();
    CHECK(wait_for(LL_RCC_PLL_IsReady, 1u, READY_TIMEOUT_MS));
    CHECK(wait_for(LL_PWR_IsActiveFlag_VOS, 1u, READY_TIMEOUT_MS));

    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
    CHECK(wait_for(LL_RCC_GetSysClkSource, LL_RCC_SYS_CLKSOURCE_STATUS_PLL, READY_TIMEOUT_MS));

    LL_SetSystemCoreClock(BOARD_CPU_CLOCK_HZ);
    LL_Init1msTick(BOARD_CPU_CLOCK_HZ);

    LL_RCC_HSI_Disable();

    return ERROR_OK;
}

ErrorCode clock_peripheral_init(void) {
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_USART1);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_I2C1);

    return ERROR_OK;
}
