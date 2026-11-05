#ifndef SPINWATCH_LIMIT_INPUT_H
#define SPINWATCH_LIMIT_INPUT_H
#include <stdbool.h>
#include <stdint.h>
/* One foreground owner. A failed conversion never publishes a new sample. */
typedef struct {
    void *context;
    bool (*prepare)(void *);
    bool (*begin)(void *);
    bool (*sample)(void *, uint16_t *);
    bool (*end)(void *);
    void (*invalidate)(void *);
} LimitInput;
bool limit_input_read(const LimitInput *input, uint16_t *sample);
#endif
