#include <stdio.h>

#include "core/core.h"
#include "core/errors.h"

static int failed;

#define EXPECT_EQ(expected, actual)                             \
do {                                                            \
    const int expected_ = (int)(expected);                      \
    const int actual_ = (int)(actual);                          \
    if (expected_ != actual_) {                                 \
        printf("%s:%d: %s: expected %d, got %d\n",              \
            __FILE__, __LINE__, #actual, expected_, actual_);   \
        failed = 1;                                             \
    }                                                           \
} while(0)

static int calls;

static ErrorCode fake_init(ErrorCode rc) {
    calls++;
    return rc;
}

static ErrorCode use_check(ErrorCode rc) {
    CHECK(fake_init(rc));
    return ERROR_OK;
}

static ErrorCode use_checkr(int vendor_rc) {
    CHECKR(vendor_rc, ERROR_INIT_GPIO);
    return ERROR_OK;
}

static void check_passes_ok(void) {
    calls = 0;
    EXPECT_EQ(ERROR_OK, use_check(ERROR_OK));
    EXPECT_EQ(1, calls);
}

static void check_returns_error_and_calls_once(void) {
    calls = 0;
    EXPECT_EQ(ERROR_INIT_TIMEOUT, use_check(ERROR_INIT_TIMEOUT));
    EXPECT_EQ(1, calls);
}

static void checkr_replaces_error_code(void) {
    EXPECT_EQ(ERROR_OK, use_checkr(0));
    EXPECT_EQ(ERROR_INIT_GPIO, use_checkr(1));
}

int main(void) {
    check_passes_ok();
    check_returns_error_and_calls_once();
    checkr_replaces_error_code();

    return failed;
}
