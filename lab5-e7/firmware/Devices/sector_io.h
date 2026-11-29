#ifndef SPINWATCH_SECTOR_IO_H
#define SPINWATCH_SECTOR_IO_H
#include <stdbool.h>
#include <stdint.h>
/* A successful write accepts 512 bytes; ready() must subsequently finish.
 * Only this journal owns the dedicated raw medium, never a mounted FAT card. */
typedef struct {
    void *context; /* read/write: -1 pending, 0 failed, 1 complete */
    int (*read)(void *, uint32_t lba, uint8_t block[512]);
    int (*write)(void *, uint32_t lba, const uint8_t block[512]);
    int (*ready)(void *); /* 1 ready, 0 busy, -1 device error */
    void (*cancel)(void *);
} SectorIO;
#endif
