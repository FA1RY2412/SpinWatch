#ifndef PROJECT_BOARD_H
#define PROJECT_BOARD_H
#include "gyro_z.h"
#include <stdbool.h>
#include <stdint.h>
void board_init(void);
SensorBus board_sensor_bus(void);
bool board_read_limit(uint16_t *value);
bool board_button(void);
void board_led(bool on);
int board_get_char(void);
bool board_rx_overflow(void);
int board_put_char(int value);
bool board_tx_overflow(void);
unsigned board_tx_free(void);
#endif
