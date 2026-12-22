#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "board_config.h"

/******************************************************************************/
/* Hardware *******************************************************************/
/******************************************************************************/

#define configCPU_CLOCK_HZ                              BOARD_CPU_CLOCK_HZ

#define configPRIO_BITS                                 4U
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5U
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    \
    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << ( 8U - configPRIO_BITS ) )

#define vPortSVCHandler       SVC_Handler
#define xPortPendSVHandler    PendSV_Handler
#define xPortSysTickHandler   SysTick_Handler

/******************************************************************************/
/* Scheduler ******************************************************************/
/******************************************************************************/

#define configTICK_RATE_HZ                         1000U
#define configTICK_TYPE_WIDTH_IN_BITS              TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                       1
#define configUSE_TIME_SLICING                     1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION    1
#define configUSE_TICKLESS_IDLE                    0

#define configMAX_PRIORITIES                       7U
#define configMINIMAL_STACK_SIZE                   128U
#define configMAX_TASK_NAME_LEN                    16U

/******************************************************************************/
/* Software timers ************************************************************/
/******************************************************************************/

#define configUSE_TIMERS                1
#define configTIMER_TASK_PRIORITY       ( configMAX_PRIORITIES - 1U )
#define configTIMER_TASK_STACK_DEPTH    256U
#define configTIMER_QUEUE_LENGTH        10U

/******************************************************************************/
/* Memory *********************************************************************/
/******************************************************************************/

#define configSUPPORT_STATIC_ALLOCATION        1
#define configKERNEL_PROVIDED_STATIC_MEMORY    1
#define configSUPPORT_DYNAMIC_ALLOCATION       1
#define configTOTAL_HEAP_SIZE                  ( 32U * 1024U )

/******************************************************************************/
/* Hooks and checks ***********************************************************/
/******************************************************************************/

#define configUSE_IDLE_HOOK               0
#define configUSE_TICK_HOOK               0
#define configUSE_MALLOC_FAILED_HOOK      1
#define configCHECK_FOR_STACK_OVERFLOW    2

void assert_failed(const char *file, int line);

#define configASSERT(x)                             \
    do {                                            \
        if (!(x))                                   \
            assert_failed(__FILE__, __LINE__);      \
    } while (0)

/******************************************************************************/
/* Debugging ******************************************************************/
/******************************************************************************/

#define configUSE_TRACE_FACILITY     1
#define configQUEUE_REGISTRY_SIZE    8U

/******************************************************************************/
/* Features *******************************************************************/
/******************************************************************************/

#define configUSE_MUTEXES                      1
#define configENABLE_BACKWARD_COMPATIBILITY    0

#define INCLUDE_vTaskDelay                     1
#define INCLUDE_xTaskDelayUntil                1
#define INCLUDE_vTaskSuspend                   1
#define INCLUDE_xTaskGetSchedulerState         1
#define INCLUDE_uxTaskGetStackHighWaterMark    1

#endif /* FREERTOS_CONFIG_H */
