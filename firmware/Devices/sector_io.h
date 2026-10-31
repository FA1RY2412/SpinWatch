#ifndef SPINWATCH_SECTOR_IO_H
#define SPINWATCH_SECTOR_IO_H
#include <stdbool.h>
#include <stdint.h>
/* A successful write accepts 512 bytes; ready() must subsequently finish.
 * Only this journal owns the dedicated raw medium, never a mounted FAT card. */
typedef struct {
    void *context;
    bool (*read)(void *, uint32_t lba, uint8_t block[512]);
    bool (*write)(void *, uint32_t lba, const uint8_t block[512]);
    int (*ready)(void *); /* 1 ready, 0 busy, -1 device error */
} SectorIO;
#endif
