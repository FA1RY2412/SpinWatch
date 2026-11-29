#ifndef SPINWATCH_WATCH_H
#define SPINWATCH_WATCH_H
#include <stdbool.h>
#include <stdint.h>
#define EPISODE_CAPACITY 64u
#define SESSION_CAPACITY 8u
typedef enum { WATCH_IDLE, WATCH_ZEROING, WATCH_OBSERVING, WATCH_FAULT } WatchState;
typedef enum { END_RETURN, END_STOP, END_SENSOR, END_STALE, END_RX, END_TX, END_ZERO, END_STORE } EndReason;
typedef struct {
    uint32_t session, start_ms, duration_ms;
    int32_t peak_mdps;
    EndReason reason;
} Episode;
typedef struct {
    uint32_t id, start_ms, duration_ms;
    int32_t peak_mdps;
    uint32_t gaps, episodes;
    EndReason reason;
} Session;
typedef struct {
    Episode episodes[EPISODE_CAPACITY];
    Session sessions[SESSION_CAPACITY];
    unsigned episode_head, episode_count, session_head, session_count;
    uint32_t episodes_overwritten, sessions_overwritten;
} History;
typedef struct {
    WatchState state;
    EndReason last_reason;
    int32_t limit_mdps, zero_mdps, speed_mdps, zero_min, zero_max;
    int64_t zero_sum;
    uint32_t last_ms, next_session;
    unsigned zero_count, above, below;
    bool episode_active;
    Episode current_episode;
    Session current_session;
    History history;
} Watch;
typedef struct { bool candidate, stable; uint32_t changed_ms; } Button;
void watch_init(Watch *);
int32_t watch_limit(uint16_t adc);
bool watch_start(Watch *, uint16_t adc, uint32_t now);
bool watch_stop(Watch *, uint32_t now);
void watch_fail(Watch *, EndReason, uint32_t now);
void watch_tick(Watch *, uint32_t now);
void watch_sample(Watch *, int32_t raw_mdps, uint32_t now);
bool button_step(Button *, bool pressed, uint32_t now);
const Episode *history_episode(const History *, unsigned oldest_index);
const Session *history_session(const History *, unsigned oldest_index);
#endif
