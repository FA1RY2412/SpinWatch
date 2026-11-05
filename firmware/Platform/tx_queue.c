#include "tx_queue.h"
size_t tx_free(const TxQueue *q) { return (q->tail - q->head - 1u) & (TX_CAPACITY - 1u); }
bool tx_enqueue(TxQueue *q, uint8_t byte) {
    if (!tx_free(q)) { q->overflow = true; return false; }
    q->bytes[q->head] = byte;
    q->head = (q->head + 1u) & (TX_CAPACITY - 1u);
    return true;
}
size_t tx_begin(TxQueue *q, const uint8_t **bytes) {
    if (q->in_flight || q->head == q->tail) return 0;
    size_t available = (q->head - q->tail) & (TX_CAPACITY - 1u);
    size_t n = available < TX_BURST_BYTES ? available : TX_BURST_BYTES;
    for (size_t i = 0; i < n; ++i)
        q->staged[i] = q->bytes[(q->tail + i) & (TX_CAPACITY - 1u)];
    q->in_flight = (uint16_t)n;
    *bytes = q->staged;
    return n;
}
void tx_complete(TxQueue *q) {
    q->tail = (q->tail + q->in_flight) & (TX_CAPACITY - 1u);
    q->in_flight = 0;
}
void tx_cancel(TxQueue *q) { q->in_flight = 0; q->overflow = true; }
