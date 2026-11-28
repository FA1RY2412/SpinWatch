#include "watch.h"
#include <string.h>
#include <limits.h>

/* Inputs originate from the ±250 dps device; int64 arithmetic also makes
 * malformed host inputs safe rather than overflowing signed subtraction. */
static int32_t magnitude(int32_t value) {
    return value == INT32_MIN ? INT32_MAX : value < 0 ? -value : value;
}
static void peak(int32_t *stored, int32_t value) {
    if (magnitude(value) > magnitude(*stored)) *stored = value;
}
void watch_init(Watch *w) { memset(w, 0, sizeof(*w)); }
int32_t watch_limit(uint16_t adc) {
    if (adc > 4095) adc = 4095;
    return 30000 + (int32_t)adc * 150000 / 4095;
}
const Episode *history_episode(const History *h, unsigned i) {
    if (i >= h->episode_count) return 0;
    return &h->episodes[(h->episode_head + EPISODE_CAPACITY - h->episode_count + i) % EPISODE_CAPACITY];
}
const Session *history_session(const History *h, unsigned i) {
    if (i >= h->session_count) return 0;
    return &h->sessions[(h->session_head + SESSION_CAPACITY - h->session_count + i) % SESSION_CAPACITY];
}
static void close_episode(Watch *w, EndReason why, uint32_t now) {
    History *h = &w->history;
    w->current_episode.duration_ms = now - w->current_episode.start_ms;
    w->current_episode.reason = why;
    h->episodes[h->episode_head] = w->current_episode;
    h->episode_head = (h->episode_head + 1u) % EPISODE_CAPACITY;
    if (h->episode_count == EPISODE_CAPACITY) ++h->episodes_overwritten;
    else ++h->episode_count;
    ++w->current_session.episodes;
    w->episode_active = false;
    w->above = w->below = 0;
}
static void close_session(Watch *w, EndReason why, uint32_t now) {
    if (w->episode_active) close_episode(w, why, now);
    History *h = &w->history;
    w->current_session.duration_ms = now - w->current_session.start_ms;
    w->current_session.reason = why;
    h->sessions[h->session_head] = w->current_session;
    h->session_head = (h->session_head + 1u) % SESSION_CAPACITY;
    if (h->session_count == SESSION_CAPACITY) ++h->sessions_overwritten;
    else ++h->session_count;
}
bool watch_start(Watch *w, uint16_t adc, uint32_t now) {
    if (w->state == WATCH_ZEROING || w->state == WATCH_OBSERVING) return false;
    w->limit_mdps = watch_limit(adc);
    w->zero_sum = 0; w->zero_count = 0;
    w->zero_min = INT32_MAX; w->zero_max = INT32_MIN;
    w->last_ms = now; w->above = w->below = 0;
    w->episode_active = false;
    w->state = WATCH_ZEROING;
    return true;
}
bool watch_stop(Watch *w, uint32_t now) {
    if (w->state != WATCH_ZEROING && w->state != WATCH_OBSERVING) return false;
    if (w->state == WATCH_OBSERVING) close_session(w, END_STOP, now);
    w->state = WATCH_IDLE; w->last_reason = END_STOP;
    return true;
}
void watch_fail(Watch *w, EndReason why, uint32_t now) {
    if (w->state == WATCH_OBSERVING) close_session(w, why, now);
    w->state = WATCH_FAULT; w->last_reason = why;
    w->episode_active = false; w->above = w->below = 0;
}
void watch_tick(Watch *w, uint32_t now) {
    if ((w->state == WATCH_ZEROING || w->state == WATCH_OBSERVING) &&
        (uint32_t)(now - w->last_ms) > 50u) watch_fail(w, END_STALE, now);
}
void watch_sample(Watch *w, int32_t raw, uint32_t now) {
    watch_tick(w, now);
    if (w->state != WATCH_ZEROING && w->state != WATCH_OBSERVING) return;
    if ((uint32_t)(now - w->last_ms) > 20u) {
        if (w->state == WATCH_ZEROING) { watch_fail(w, END_ZERO, now); return; }
        ++w->current_session.gaps;
        w->above = w->below = 0;
    }
    w->last_ms = now;
    if (w->state == WATCH_ZEROING) {
        if (raw < w->zero_min) w->zero_min = raw;
        if (raw > w->zero_max) w->zero_max = raw;
        if ((int64_t)w->zero_max - w->zero_min > 5000) {
            watch_fail(w, END_ZERO, now); return;
        }
        w->zero_sum += raw;
        if (++w->zero_count == 100u) {
            w->zero_mdps = (int32_t)(w->zero_sum / 100);
            w->current_session = (Session){.id = ++w->next_session, .start_ms = now};
            w->state = WATCH_OBSERVING;
        }
        return;
    }
    int64_t corrected = (int64_t)raw - w->zero_mdps;
    w->speed_mdps = corrected > INT32_MAX ? INT32_MAX :
                    corrected < INT32_MIN ? INT32_MIN : (int32_t)corrected;
    peak(&w->current_session.peak_mdps, w->speed_mdps);
    int32_t absolute = magnitude(w->speed_mdps);
    if (!w->episode_active) {
        w->above = absolute > w->limit_mdps ? w->above + 1u : 0u;
        if (w->above == 3u) {
            w->episode_active = true; w->below = 0;
            w->current_episode = (Episode){.session = w->current_session.id,
                .start_ms = now, .peak_mdps = w->speed_mdps};
        }
    } else {
        peak(&w->current_episode.peak_mdps, w->speed_mdps);
        w->below = absolute < w->limit_mdps * 9 / 10 ? w->below + 1u : 0u;
        if (w->below == 5u) close_episode(w, END_RETURN, now);
    }
}
bool button_step(Button *b, bool pressed, uint32_t now) {
    if (pressed != b->candidate) { b->candidate = pressed; b->changed_ms = now; }
    if (b->candidate != b->stable && (uint32_t)(now - b->changed_ms) >= 30u) {
        b->stable = b->candidate;
        return b->stable;
    }
    return false;
}
