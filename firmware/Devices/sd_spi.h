#ifndef SPINWATCH_SD_SPI_H
#define SPINWATCH_SD_SPI_H
#include "sector_io.h"
/* Bus implementation supplies a bounded full-duplex byte and monotonic ms. */
typedef struct {
    uint8_t (*exchange)(uint8_t);
    void (*select)(bool active);
    void (*fast)(bool);
    uint32_t (*millis)(void);
    bool high_capacity, initialized;
} SDCard;
bool sd_spi_init(SDCard *);
SectorIO sd_spi_sectors(SDCard *);
#endif
