#ifndef CP_ERRORS_H
#define CP_ERRORS_H

typedef enum {
    ERROR_OK = 0,
    ERROR_TIMEOUT,
    ERROR_INIT_GPIO,
    ERROR_INIT_UART,
    ERROR_INIT_I2C,
} ErrorCode;

#endif /* CP_ERRORS_H */
