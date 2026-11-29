#ifndef SPINWATCH_PERF_H
#define SPINWATCH_PERF_H
#include <stdbool.h>
#include <stdint.h>
typedef enum { PERF_RX, PERF_BUTTON, PERF_IMU, PERF_ADC, PERF_STORE,
               PERF_EXPORT, PERF_HOUSE, PERF_LOOP, PERF_COMMAND, PERF_COUNT } PerfTask;
typedef struct { uint32_t n,min,max; uint64_t sum; } PerfStat;
typedef struct { uint32_t previous,missed,intervals,disabled; int32_t min,max; bool valid; } PerfPeriod;
extern PerfStat perf_stats[PERF_COUNT];
extern PerfPeriod perf_imu_period, perf_adc_period;
void perf_reset(void);
void perf_add(PerfTask, uint32_t elapsed_us);
void perf_period(PerfPeriod *, uint32_t now, uint32_t period_us);
void perf_busy_begin(void);
void perf_busy_end(void);
void perf_irq_enter(void);
void perf_irq_leave(void);
uint32_t perf_load_permille(void);
#endif
