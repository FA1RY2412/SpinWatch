#ifndef SPINWATCH_CLOCK16_H
#define SPINWATCH_CLOCK16_H
#include <stdint.h>
typedef struct { uint32_t elapsed; uint16_t previous; } Clock16;
/* Call at least once per 65536 timer ticks, with callers serialized. */
static inline uint32_t clock16_sample(Clock16 *clock, uint16_t counter) {
    clock->elapsed += (uint16_t)(counter-clock->previous);
    clock->previous=counter;
    return clock->elapsed;
}
#endif
