#include "perf.h"
#include "board.h"
#include "main.h"
#include <string.h>
PerfStat perf_stats[PERF_COUNT];
PerfPeriod perf_imu_period, perf_adc_period;
static volatile uint64_t busy_us;
static uint32_t epoch,began,irq_start;
static volatile bool foreground;
static volatile unsigned depth;
void perf_reset(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    memset(perf_stats,0,sizeof(perf_stats));
    perf_imu_period=(PerfPeriod){0}; perf_adc_period=(PerfPeriod){0};
    busy_us=0; epoch=board_micros();
    if(foreground) began=epoch;
    if(!mask) __enable_irq();
}
void perf_add(PerfTask task, uint32_t us) {
#ifdef SPINWATCH_RTOS
    uint32_t mask=__get_PRIMASK(); __disable_irq();
#endif
    PerfStat *s=&perf_stats[task];
    if(!s->n || us<s->min) s->min=us;
    if(us>s->max) s->max=us;
    ++s->n; s->sum+=us;
#ifdef SPINWATCH_RTOS
    if(!mask) __enable_irq();
#endif
}
void perf_period(PerfPeriod *s, uint32_t now, uint32_t period) {
    if(s->valid) {
        uint32_t dt=now-s->previous; int32_t jitter=(int32_t)dt-(int32_t)period;
        if(!s->intervals || jitter<s->min) s->min=jitter;
        if(!s->intervals || jitter>s->max) s->max=jitter;
        ++s->intervals;
        if(dt>=2*period) s->missed+=dt/period-1;
    } else s->valid=true;
    s->previous=now;
}
void perf_busy_begin(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    began=board_micros(); foreground=true;
    if(!mask) __enable_irq();
}
void perf_busy_end(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    busy_us+=board_micros()-began; foreground=false;
    if(!mask) __enable_irq();
}
void perf_irq_enter(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    if(depth++==0) irq_start=board_micros();
    if(!mask) __enable_irq();
}
void perf_irq_leave(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    if(--depth==0 && !foreground) busy_us+=board_micros()-irq_start;
    if(!mask) __enable_irq();
}
uint32_t perf_load_permille(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    uint32_t dt=board_micros()-epoch;
    uint32_t load=dt?(uint32_t)(busy_us*1000u/dt):0;
    if(!mask) __enable_irq();
    return load;
}
