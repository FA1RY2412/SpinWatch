#include "clock16.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    Clock16 clock={0};
    assert(clock16_sample(&clock,65530)==65530);
    assert(clock16_sample(&clock,3)==65539);
    assert(clock16_sample(&clock,3)==65539);
    /* Sample a full uint32 wrap at changing intervals below one timer wrap. */
    clock=(Clock16){0};
    uint64_t actual=0;
    for(unsigned i=0;i<5000000u;++i) {
        actual+=1u+(i*17u)%2000u;
        assert(clock16_sample(&clock,(uint16_t)actual)==(uint32_t)actual);
    }
    assert(actual>UINT32_MAX);
    clock=(Clock16){UINT32_MAX-5u,65530};
    assert(clock16_sample(&clock,10)==10);
    puts("clock16: 16-bit boundaries, repeated reads and uint32 wrap passed (HOST COUNTER)");
    return 0;
}
