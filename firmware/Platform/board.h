#ifndef PROJECT_BOARD_H
#define PROJECT_BOARD_H
#include "gyro_z.h"
#include "sector_io.h"
#include <stdbool.h>
#include <stdint.h>
void board_init(void);
void board_uart_rx_irq(void);
SensorBus board_sensor_bus(void);
bool board_read_limit(uint16_t *value);
bool board_button(void);
void board_led(bool on);
int board_get_char(void);
bool board_rx_overflow(void);
int board_put_char(int value);
bool board_tx_overflow(void);
unsigned board_tx_free(void);
void board_output_class(bool bulk);
void board_clock_init(void);
uint32_t board_micros(void);
void board_button_irq(void);
uint32_t board_button_time(void);
uint32_t board_command_time(void);
void board_probe(unsigned pin, bool high);
bool board_storage_init(void);
SectorIO board_storage(void);
void board_stack_paint(void);
uint32_t board_stack_used(void);
uint32_t board_heap_peak(void);
#endif
