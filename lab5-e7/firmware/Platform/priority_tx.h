#ifndef SPINWATCH_PRIORITY_TX_H
#define SPINWATCH_PRIORITY_TX_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define PRIORITY_TX_CAPACITY 1024u
typedef struct {
    uint8_t bytes[2][PRIORITY_TX_CAPACITY], staged[8];
    uint16_t head[2], tail[2], in_flight;
    uint8_t active, flight_class, producer;
    uint8_t discard_mask, delimiter_mask;
    bool line_done, overflow;
} PriorityTx;
/* One formatter owns producer selection. Caller excludes the UART IRQ around
   mutations. An in-flight line stays on the wire until its newline; only then
   may a response overtake bulk export. */
void priority_tx_select(PriorityTx *, bool bulk);
bool priority_tx_enqueue(PriorityTx *, uint8_t);
size_t priority_tx_begin(PriorityTx *, const uint8_t **);
void priority_tx_complete(PriorityTx *);
void priority_tx_cancel(PriorityTx *);
size_t priority_tx_free(const PriorityTx *);
#endif
