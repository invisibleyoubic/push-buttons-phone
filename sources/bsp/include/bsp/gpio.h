#ifndef CP_GPIO_H
#define CP_GPIO_H

#include "core/errors.h"

ErrorCode gpio_init(void);
ErrorCode gpio_a_init(void);
ErrorCode gpio_b_init(void);
ErrorCode gpio_c_init(void);

void gpio_led_toggle(void);

#endif /* CP_GPIO_H */