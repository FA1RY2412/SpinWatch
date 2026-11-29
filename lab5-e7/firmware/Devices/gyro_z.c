#include "gyro_z.h"

int32_t gyro_z_decode(const uint8_t bytes[2]) {
    int32_t raw = (int32_t)((uint16_t)bytes[0] * 256u + bytes[1]);
    if (raw >= 32768) raw -= 65536;
    return raw * 1000 / 131;
}

BusResult gyro_z_init(GyroZ *sensor) {
    uint8_t id = 0;
    BusResult result = sensor->bus.read(sensor->bus.context, sensor->address, 0x75, &id, 1);
    if (result != BUS_OK) return result;
    if (id != 0x68) return BUS_ERROR;
    const uint8_t settings[][2] = {{0x6b, 1}, {0x19, 9}, {0x1a, 3}, {0x1b, 0}};
    for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i) {
        result = sensor->bus.write(sensor->bus.context, sensor->address,
                                   settings[i][0], &settings[i][1], 1);
        if (result != BUS_OK) return result;
    }
    return BUS_OK;
}

BusResult gyro_z_read(GyroZ *sensor, int32_t *mdps) {
    uint8_t bytes[2];
    BusResult result = sensor->bus.read(sensor->bus.context, sensor->address, 0x47, bytes, 2);
    if (result == BUS_OK) *mdps = gyro_z_decode(bytes);
    return result;
}
