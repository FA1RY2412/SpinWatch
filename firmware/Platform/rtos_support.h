#ifndef SPINWATCH_RTOS_SUPPORT_H
#define SPINWATCH_RTOS_SUPPORT_H
#include <stdint.h>
void runtime_start(void);
void rtos_output_lock(const char *format);
void rtos_output_unlock(void);
void rtos_button_wake(void);
void rtos_uart_wake(void);
uint32_t rtos_clock_us(void);
void rtos_tick_begin(void);
void rtos_tick_end(void);
void rtos_irq_enter(void);
void rtos_irq_leave(void);
#endif
