#ifndef SPINWATCH_FREERTOS_CONFIG_H
#define SPINWATCH_FREERTOS_CONFIG_H
#include <stdint.h>
extern uint32_t SystemCoreClock;
void rtos_assert(const char *, unsigned);
void rtos_trace_switch(void *);
uint32_t rtos_clock_us(void);
#define configENABLE_MPU 0
#define configCPU_CLOCK_HZ SystemCoreClock
#ifndef RTOS_TICK_HZ
#define RTOS_TICK_HZ 1000
#endif
#define configTICK_RATE_HZ RTOS_TICK_HZ
#define configTICK_TYPE_WIDTH_IN_BITS TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION 1
#define configUSE_TIME_SLICING 1
#define configMAX_PRIORITIES 5
#define configMINIMAL_STACK_SIZE 64
#define configMAX_TASK_NAME_LEN 12
#define configIDLE_SHOULD_YIELD 1
#define configUSE_TICKLESS_IDLE 0
#define configSUPPORT_STATIC_ALLOCATION 1
#define configKERNEL_PROVIDED_STATIC_MEMORY 1
#define configSUPPORT_DYNAMIC_ALLOCATION 0
#ifndef RTOS_HEAP_BYTES
#define RTOS_HEAP_BYTES 3456
#endif
#define configTOTAL_HEAP_SIZE RTOS_HEAP_BYTES
#define configUSE_MUTEXES 1
#define configUSE_RECURSIVE_MUTEXES 0
#define configUSE_COUNTING_SEMAPHORES 0
#define configUSE_TASK_NOTIFICATIONS 1
#define configUSE_TIMERS 0
#define configTIMER_TASK_STACK_DEPTH configMINIMAL_STACK_SIZE
#define configQUEUE_REGISTRY_SIZE 0
#define configUSE_NEWLIB_REENTRANT 0
#define configUSE_MALLOC_FAILED_HOOK 1
#ifndef RTOS_STACK_CHECK
#define RTOS_STACK_CHECK 2
#endif
#define configCHECK_FOR_STACK_OVERFLOW RTOS_STACK_CHECK
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 1
#define configUSE_TRACE_FACILITY 1
void spin_trace_receive(void const *queue, unsigned waiting);
#define traceQUEUE_RECEIVE(q) spin_trace_receive((q),(unsigned)(q)->uxMessagesWaiting)
#define configGENERATE_RUN_TIME_STATS 1
#define configUSE_STATS_FORMATTING_FUNCTIONS 0
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ((void)0)
#define portGET_RUN_TIME_COUNTER_VALUE() rtos_clock_us()
#define traceTASK_SWITCHED_IN() rtos_trace_switch((void *)pxCurrentTCB)
#define configASSERT(x) do { if (!(x)) rtos_assert(__FILE__, __LINE__); } while (0)
#define INCLUDE_vTaskDelay 1
#define INCLUDE_xTaskDelayUntil 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetSchedulerState 1
#define INCLUDE_xTaskGetIdleTaskHandle 1
#define INCLUDE_uxTaskPriorityGet 1
#define INCLUDE_vTaskPrioritySet 1
#endif

