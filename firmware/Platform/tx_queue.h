#ifndef SPINWATCH_TX_QUEUE_H
#define SPINWATCH_TX_QUEUE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define TX_CAPACITY 2048u
#define TX_BURST_BYTES 8u
/* All mutations are serialized by the caller against the UART IRQ. A private bounded
 * staging buffer belongs to the peripheral until tx_complete. */
typedef struct { uint8_t bytes[TX_CAPACITY], staged[TX_BURST_BYTES]; uint16_t head, tail, in_flight; bool overflow; } TxQueue;
bool tx_enqueue(TxQueue *q, uint8_t byte);
size_t tx_begin(TxQueue *q, const uint8_t **bytes);
void tx_complete(TxQueue *q);
void tx_cancel(TxQueue *q);
size_t tx_free(const TxQueue *q);
#endif
