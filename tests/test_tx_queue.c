#include "tx_queue.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    TxQueue q = {0}; const uint8_t *p = 0;
    for (unsigned i = 0; i < TX_CAPACITY - 1u; ++i) assert(tx_enqueue(&q, (uint8_t)i));
    assert(!tx_enqueue(&q, 0) && q.overflow);
    assert(tx_begin(&q, &p) == TX_BURST_BYTES && p[TX_BURST_BYTES-1u] == TX_BURST_BYTES-1u);
    assert(tx_begin(&q, &p) == 0); tx_complete(&q);
    while (tx_begin(&q, &p)) tx_complete(&q);
    for (unsigned i = 0; i < 5; ++i) assert(tx_enqueue(&q, (uint8_t)(100+i)));
    assert(tx_begin(&q, &p) == 5 && p[0] == 100 && p[4] == 104); tx_cancel(&q);
    assert(tx_begin(&q, &p) == 5 && p[0] == 100); tx_complete(&q);
    assert(tx_free(&q) == TX_CAPACITY - 1u);
    puts("tx queue wrap, ownership and retry passed");
}
