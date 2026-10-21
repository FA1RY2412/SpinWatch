#include "watch.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
static uint32_t clock_ms;
static void sample(Watch *w, int32_t speed) { clock_ms += 10; watch_sample(w, speed, clock_ms); }
static void calibrated(Watch *w, int32_t zero) {
    assert(watch_start(w, 0, clock_ms));
    for (unsigned i = 0; i < 99; ++i) { sample(w, zero); assert(w->state == WATCH_ZEROING); }
    sample(w, zero); assert(w->state == WATCH_OBSERVING); assert(w->zero_mdps == zero);
}
static void episode(Watch *w, int32_t speed) {
    for (unsigned i = 0; i < 3; ++i) sample(w, speed);
    assert(w->episode_active);
    for (unsigned i = 0; i < 5; ++i) sample(w, w->zero_mdps);
    assert(!w->episode_active);
}
int main(void) {
    Watch w; watch_init(&w); clock_ms = 0;
    assert(watch_limit(0) == 30000 && watch_limit(4095) == 180000);
    assert(watch_limit(65535) == 180000 && watch_limit(1365) == 80000);
    assert(!watch_stop(&w, 0)); watch_sample(&w, 123, 1);
    calibrated(&w, 1000); assert(!watch_start(&w,4095,clock_ms));
    assert(w.limit_mdps == 30000);
    for(unsigned i=0;i<5;i++) sample(&w,31000);
    assert(!w.episode_active);
    sample(&w,31001); sample(&w,31001); sample(&w,31000);
    assert(w.above==0); sample(&w,31001); sample(&w,31001); assert(!w.episode_active);
    sample(&w,31001); uint32_t began=clock_ms; assert(w.episode_active);
    sample(&w,-59000); sample(&w,61000); assert(w.current_episode.peak_mdps==-60000);
    for(unsigned i=0;i<6;i++) sample(&w,28000);
    assert(w.episode_active);
    for(unsigned i=0;i<4;i++) sample(&w,27999);
    assert(w.episode_active);
    sample(&w,28000);
    assert(w.below==0);
    for(unsigned i=0;i<5;i++) sample(&w,27999);
    const Episode *e=history_episode(&w.history,0);
    assert(e && e->start_ms==began && e->duration_ms==clock_ms-began);
    assert(e->peak_mdps==-60000 && e->reason==END_RETURN);
    assert(!history_episode(&w.history,1) && !history_session(&w.history,0));
    episode(&w,41000); assert(watch_stop(&w,clock_ms));
    const Session *s=history_session(&w.history,0);
    assert(s->episodes==2 && s->peak_mdps==-60000 && s->reason==END_STOP);
    /* One sample cannot bridge a missing interval; equality 20 remains valid. */
    calibrated(&w,0); sample(&w,40000); sample(&w,40000);
    clock_ms+=21; watch_sample(&w,40000,clock_ms); assert(w.above==1 && w.current_session.gaps==1);
    clock_ms+=20; watch_sample(&w,40000,clock_ms); assert(!w.episode_active);
    sample(&w,40000); assert(w.episode_active);
    watch_tick(&w,clock_ms+50); assert(w.state==WATCH_OBSERVING);
    clock_ms+=51;watch_tick(&w,clock_ms);assert(w.state==WATCH_FAULT && !w.episode_active);
    e=history_episode(&w.history,w.history.episode_count-1);assert(e->reason==END_STALE);
    assert(!watch_stop(&w,clock_ms));
    /* Reject zero noise beyond 5 dps, accept its exact boundary. */
    assert(watch_start(&w,0,clock_ms));sample(&w,-2500);sample(&w,2501);assert(w.state==WATCH_FAULT);
    assert(watch_start(&w,0,clock_ms));
    for(unsigned i=0;i<100;i++)sample(&w,i%2 ? 2500:-2500);
    assert(w.state==WATCH_OBSERVING && w.zero_mdps==0);assert(watch_stop(&w,clock_ms));
    assert(watch_start(&w,0,clock_ms));clock_ms+=21;watch_sample(&w,0,clock_ms);assert(w.state==WATCH_FAULT);
    assert(watch_start(&w,0,clock_ms)); assert(watch_stop(&w,clock_ms));
    assert(watch_start(&w,0,clock_ms)); clock_ms+=51;watch_sample(&w,0,clock_ms);assert(w.state==WATCH_FAULT);
    /* Wrap and bounded rings, snapshot remains unchanged after further writes. */
    watch_init(&w);clock_ms=UINT32_MAX-500; calibrated(&w,0);
    for(unsigned i=0;i<65;i++)episode(&w,i%2 ? -50000:50000);
    assert(w.history.episode_count==64 && w.history.episodes_overwritten==1);
    assert(history_episode(&w.history,0)->peak_mdps==-50000);
    History snapshot=w.history;episode(&w,90000);
    assert(snapshot.episodes_overwritten==1 && w.history.episodes_overwritten==2);
    assert(watch_stop(&w,clock_ms));
    for(unsigned i=0;i<8;i++){calibrated(&w,0);assert(watch_stop(&w,clock_ms));}
    assert(w.history.session_count==8 && w.history.sessions_overwritten==1);
    assert(history_session(&w.history,0)->id==2);
    /* Fault closes active session and handles hostile numeric inputs safely. */
    calibrated(&w,0);for(unsigned i=0;i<3;i++)sample(&w,INT32_MIN);
    sample(&w,INT32_MAX);watch_fail(&w,END_SENSOR,clock_ms);
    assert(!w.episode_active && w.state==WATCH_FAULT);
    assert(history_episode(&w.history,63)->reason==END_SENSOR);
    calibrated(&w,INT32_MIN);sample(&w,INT32_MAX);assert(w.speed_mdps==INT32_MAX);
    watch_fail(&w,END_RX,clock_ms);calibrated(&w,INT32_MAX);sample(&w,INT32_MIN);assert(w.speed_mdps==INT32_MIN);
    Button b={0};assert(!button_step(&b,true,UINT32_MAX-10));
    assert(!button_step(&b,true,18));assert(button_step(&b,true,19));
    assert(!button_step(&b,true,100));assert(!button_step(&b,false,101));
    assert(!button_step(&b,true,105));assert(!button_step(&b,false,110));
    assert(!button_step(&b,false,140));assert(!button_step(&b,true,150));assert(button_step(&b,true,180));
    printf("watch: strict boundaries, zero, sign, gaps, stale, wrap, rings, snapshot, debounce passed; Watch=%zu History=%zu\n",sizeof(Watch),sizeof(History));
    return 0;
}
