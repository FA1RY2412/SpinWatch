#include "gyro_z.h"
#include "watch.h"
#include <assert.h>
#include <stdio.h>

static const struct { uint64_t ns; uint8_t high, low; } samples[] = {
#include "fixtures/session1.inc"
};
static size_t next_sample;
static BusResult captured_read(void *context, uint8_t address, uint8_t reg,
                               uint8_t *bytes, size_t length) {
    (void)context;
    assert(address == 0x68 && reg == 0x47 && length == 2);
    assert(next_sample < sizeof(samples) / sizeof(samples[0]));
    bytes[0] = samples[next_sample].high;
    bytes[1] = samples[next_sample++].low;
    return BUS_OK;
}
int main(void) {
    Watch watch;
    GyroZ gyro = {{NULL, captured_read, NULL}, 0x68};
    watch_init(&watch);
    assert(watch_start(&watch, 0, 0));
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        int32_t speed;
        if (i) assert(samples[i].ns > samples[i-1].ns);
        assert(gyro_z_read(&gyro, &speed) == BUS_OK);
        watch_sample(&watch, speed, (uint32_t)(i + 1) * 10u);
        if (i == 99) assert(watch.state == WATCH_OBSERVING && watch.zero_mdps == 0);
        if (i == 320) assert(watch.episode_active && watch.current_episode.peak_mdps == 100000);
        if (i == 321) assert(watch.episode_active && watch.current_episode.peak_mdps == -150000);
    }
    assert(!watch.episode_active && watch.history.episode_count == 1);
    const Episode *episode = history_episode(&watch.history, 0);
    assert(episode->start_ms == 1520 && episode->duration_ms == 3410);
    assert(episode->peak_mdps == -150000 && episode->reason == END_RETURN);
    assert(watch_stop(&watch, 9500));
    assert(watch.history.session_count == 1);
    const Session *session = history_session(&watch.history, 0);
    assert(session->episodes == 1 && session->peak_mdps == -150000 && session->gaps == 0);
    puts("capture: 949 observed I2C samples, one sign-reversing episode, -150000 mdps / 3410 ms passed");
    return 0;
}
