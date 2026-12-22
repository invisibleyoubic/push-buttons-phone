#ifndef CP_BOARD_H
#define CP_BOARD_H

#include <stdint.h>

#include "core/errors.h"

ErrorCode board_init(void);
void board_led_toggle(void);

void board_delay_ms(uint32_t ms);

#endif /* CP_BOARD_H */
