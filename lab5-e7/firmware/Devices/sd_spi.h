#ifndef SPINWATCH_SD_SPI_H
#define SPINWATCH_SD_SPI_H
#include "sector_io.h"
typedef struct {
    /* Transfer is polled with the same buffers until it completes on the wire.
       NULL TX clocks FF; NULL RX discards. -1 pending, 0 error, 1 complete. */
    int (*transfer)(const uint8_t *, uint8_t *, unsigned);
    void (*abort_transfer)(void);
    bool (*idle)(void);
    void (*select)(bool);
    void (*fast)(bool);
    uint32_t (*millis)(void);
    uint32_t began, token_ms;
    uint8_t phase, cmd_phase, attempts, packet[6], response;
    bool initialized, high_capacity, good;
} SDCard;
int sd_spi_init_step(SDCard *);
SectorIO sd_spi_sectors(SDCard *);
#endif
