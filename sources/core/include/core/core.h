#ifndef CP_CORE_H
#define CP_CORE_H

#include "core/errors.h"

#define CHECK(stmt)                     \
do {                                    \
    const ErrorCode check_rc_ = (stmt); \
    if (ERROR_OK != check_rc_)          \
        return check_rc_;               \
} while(0)

#define CHECKR(stmt, rc)    \
do {                        \
    if (0 != (stmt))        \
        return (rc);        \
} while(0)

#endif /* CP_CORE_H */
