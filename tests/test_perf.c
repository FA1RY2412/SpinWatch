#include "perf.h"
#include <assert.h>
#include <stdio.h>
static uint32_t clock_us;
uint32_t board_micros(void) {return clock_us;}
int main(void) {
    perf_reset();
    clock_us=10;perf_busy_begin();clock_us=15;perf_irq_enter();
    clock_us=16;perf_irq_enter();clock_us=18;perf_irq_leave();
    clock_us=19;perf_irq_leave();clock_us=30;perf_busy_end();
    clock_us=40;perf_irq_enter();clock_us=43;perf_irq_leave();
    clock_us=100;assert(perf_load_permille()==230);
    perf_add(PERF_IMU,30);perf_add(PERF_IMU,10);perf_add(PERF_IMU,20);
    assert(perf_stats[PERF_IMU].n==3 && perf_stats[PERF_IMU].min==10 &&
           perf_stats[PERF_IMU].max==30 && perf_stats[PERF_IMU].sum==60);
    perf_period(&perf_imu_period,UINT32_MAX-5000u,10000);
    perf_period(&perf_imu_period,4999,10000);
    assert(perf_imu_period.min==0 && perf_imu_period.max==0 && !perf_imu_period.missed);
    perf_period(&perf_imu_period,25000,10000);
    assert(perf_imu_period.max==10001 && perf_imu_period.missed==1);
    clock_us=200;perf_busy_begin();clock_us=220;perf_reset();
    clock_us=225;perf_busy_end();clock_us=230;assert(perf_load_permille()==500);
    puts("perf: nested IRQ accounting, foreground overlap, statistics, timer wrap, skipped intervals and reset window passed (HOST CLOCK)");
    return 0;
}
