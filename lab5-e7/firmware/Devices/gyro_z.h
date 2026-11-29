#ifndef SPINWATCH_GYRO_Z_H
#define SPINWATCH_GYRO_Z_H
#include <stdint.h>
#include <stddef.h>
typedef enum { BUS_OK, BUS_NACK, BUS_TIMEOUT, BUS_ERROR } BusResult;
typedef struct {
    void *context;
    BusResult (*read)(void *, uint8_t, uint8_t, uint8_t *, size_t);
    BusResult (*write)(void *, uint8_t, uint8_t, const uint8_t *, size_t);
} SensorBus;
typedef struct { SensorBus bus; uint8_t address; } GyroZ;
BusResult gyro_z_init(GyroZ *);
BusResult gyro_z_read(GyroZ *, int32_t *);
int32_t gyro_z_decode(const uint8_t bytes[2]);
#endif
