#ifndef SPINWATCH_I2C_SESSION_H
#define SPINWATCH_I2C_SESSION_H
#include "gyro_z.h"
#include <stdbool.h>
typedef enum { I2C_ADDRESS, I2C_TRANSMIT, I2C_RECEIVE, I2C_STOP } I2cStage;
typedef struct {
    void *context;
    BusResult (*start)(void *, uint8_t, size_t, bool);
    BusResult (*send)(void *, uint8_t);
    BusResult (*receive)(void *, uint8_t *);
    BusResult (*stop)(void *);
    void (*finish)(void *, BusResult);
} I2cOperations;
BusResult i2c_register_read(I2cOperations *, uint8_t, uint8_t, uint8_t *, size_t);
BusResult i2c_register_write(I2cOperations *, uint8_t, uint8_t, const uint8_t *, size_t);
#endif
