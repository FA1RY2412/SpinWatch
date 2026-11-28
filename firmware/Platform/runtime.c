#include "runtime.h"
#include "board.h"
#include "watch.h"
#include "main.h"
#include <stdio.h>
#include <string.h>
#ifndef BUILD_REV
#define BUILD_REV "working"
#endif
#ifdef RUNTIME_TEST_PRINTF
int runtime_test_printf(const char *, ...);
#define out runtime_test_printf
#else
#define out printf
#endif
static Watch watch;
static History snapshot;
static GyroZ gyro;
static Button button;
static uint16_t adc_raw;
static bool adc_ok, gyro_ok, dropping, exporting;
static uint32_t last_sample, last_adc, last_status, rx_losses, tx_losses;
static unsigned export_episode, export_session, line_length;
static char line[64];
static const char *state_name(void) {
    static const char *const names[] = {"idle", "zeroing", "observing", "fault"};
    return names[watch.state];
}
static void status(uint32_t now) {
    out("status ms=%lu state=%s adc=%u adc_ok=%u gyro_ok=%u limit=%ld zero=%ld speed=%ld active=%u episodes=%u sessions=%u overwritten=%lu,%lu rx=%lu tx=%lu reason=%u\r\n",
        (unsigned long)now, state_name(), adc_raw, adc_ok, gyro_ok,
        (long)watch.limit_mdps, (long)watch.zero_mdps, (long)watch.speed_mdps,
        watch.episode_active, watch.history.episode_count, watch.history.session_count,
        (unsigned long)watch.history.episodes_overwritten, (unsigned long)watch.history.sessions_overwritten,
        (unsigned long)rx_losses, (unsigned long)tx_losses, watch.last_reason);
}
static void start(uint32_t now) {
    if (watch.state == WATCH_ZEROING || watch.state == WATCH_OBSERVING) {
        out("error start state\r\n"); return;
    }
    adc_ok = board_read_limit(&adc_raw);
    BusResult result = gyro_z_init(&gyro); gyro_ok = result == BUS_OK;
    if (!adc_ok || !gyro_ok) {
        watch_fail(&watch, END_SENSOR, now);
        out("error start device bus=%u adc_ok=%u\r\n", result, adc_ok); return;
    }
    now = HAL_GetTick();
    (void)watch_start(&watch, adc_raw, now);
    last_sample = now;
    out("zeroing ms=%lu limit_mdps=%ld\r\n", (unsigned long)now, (long)watch.limit_mdps);
}
static void stop(uint32_t now) {
    out(watch_stop(&watch, now) ? "ok stop\r\n" : "error stop state\r\n");
}
static void command(uint32_t now) {
    if (!strcmp(line, "start")) start(now);
    else if (!strcmp(line, "stop")) stop(now);
    else if (!strcmp(line, "status")) status(now);
    else if (!strcmp(line, "export")) {
        if (exporting) out("error export busy\r\n");
        else {
            snapshot = watch.history;
            exporting = true; export_episode = export_session = 0;
            out("export begin episodes=%u sessions=%u overwritten=%lu,%lu volatile=1\r\n",
                snapshot.episode_count, snapshot.session_count,
                (unsigned long)snapshot.episodes_overwritten, (unsigned long)snapshot.sessions_overwritten);
        }
    } else if (!strcmp(line, "selftest")) {
        BusResult result = gyro_z_init(&gyro); gyro_ok = result == BUS_OK;
        adc_ok = board_read_limit(&adc_raw);
        out("selftest gyro=%u address=0x%02x adc_ok=%u raw=%u button=%u\r\n",
            result, gyro.address, adc_ok, adc_raw, board_button());
        if (!gyro_ok || !adc_ok) watch_fail(&watch, END_SENSOR, HAL_GetTick());
    } else if (!strcmp(line, "imuaddr 0x68") || !strcmp(line, "imuaddr 0x69")) {
        watch_fail(&watch, END_SENSOR, now);
        gyro.address = line[11] == '9' ? 0x69 : 0x68;
        BusResult result = gyro_z_init(&gyro); gyro_ok = result == BUS_OK;
        out("probe address=0x%02x bus=%u\r\n", gyro.address, result);
    } else out("error command\r\n");
}
static void export_step(void) {
    if (!exporting || board_tx_free() < 384u) return;
    if (export_episode < snapshot.episode_count) {
        const Episode *e = history_episode(&snapshot, export_episode++);
        out("episode session=%lu start=%lu duration=%lu peak_mdps=%ld reason=%u\r\n",
            (unsigned long)e->session, (unsigned long)e->start_ms,
            (unsigned long)e->duration_ms, (long)e->peak_mdps, e->reason);
    } else if (export_session < snapshot.session_count) {
        const Session *s = history_session(&snapshot, export_session++);
        out("session id=%lu start=%lu duration=%lu peak_mdps=%ld gaps=%lu episodes=%lu reason=%u\r\n",
            (unsigned long)s->id, (unsigned long)s->start_ms, (unsigned long)s->duration_ms,
            (long)s->peak_mdps, (unsigned long)s->gaps, (unsigned long)s->episodes, s->reason);
    } else { out("export end\r\n"); exporting = false; }
}
void runtime_init(void) {
    watch_init(&watch); button = (Button){0};
    line_length = export_episode = export_session = 0;
    dropping = exporting = false; rx_losses = tx_losses = 0;
    board_init(); gyro = (GyroZ){board_sensor_bus(), 0x68};
    gyro_ok = gyro_z_init(&gyro) == BUS_OK;
    adc_ok = board_read_limit(&adc_raw);
    last_sample = last_adc = last_status = HAL_GetTick();
    board_led(false);
    out("SpinWatch build=%s ready volatile_history=1\r\n", BUILD_REV);
    out("selftest gyro_ok=%u adc_ok=%u raw=%u button=%u\r\n", gyro_ok, adc_ok, adc_raw, board_button());
}
void runtime_poll(void) {
    uint32_t now = HAL_GetTick();
    if (board_rx_overflow()) {
        ++rx_losses; line_length = 0; dropping = true;
        watch_fail(&watch, END_RX, now);
        out("error rx_overflow\r\n");
    }
    /* Bound RX work so a continuous sender cannot monopolize the loop. */
    for (unsigned i = 0; i < 32u; ++i) {
        int c = board_get_char(); if (c < 0) break;
        if (c == '\r') continue;
        if (c == '\n') {
            if (!dropping && line_length) { line[line_length] = 0; command(HAL_GetTick()); }
            dropping = false; line_length = 0;
        } else if (!dropping) {
            if (line_length + 1u >= sizeof(line)) {
                dropping = true; line_length = 0; ++rx_losses;
                watch_fail(&watch, END_RX, HAL_GetTick()); out("error line_overflow\r\n");
            } else line[line_length++] = (char)c;
        }
    }
    now = HAL_GetTick();
    if (button_step(&button, board_button(), now)) {
        if (watch.state == WATCH_OBSERVING || watch.state == WATCH_ZEROING) stop(now);
        else start(now);
    }
    now = HAL_GetTick(); watch_tick(&watch, now);
    if ((uint32_t)(now - last_sample) >= 10u && gyro_ok) {
        last_sample = now; int32_t raw = 0;
        BusResult result = gyro_z_read(&gyro, &raw);
        now = HAL_GetTick();
        if (result != BUS_OK) {
            gyro_ok = false; watch_fail(&watch, END_SENSOR, now);
            out("error gyro bus=%u ms=%lu\r\n", result, (unsigned long)now);
        } else {
            WatchState before = watch.state;
            bool active = watch.episode_active;
            watch_sample(&watch, raw, now);
            if (before != watch.state) out("state ms=%lu value=%s zero=%ld reason=%u\r\n",
                (unsigned long)now, state_name(), (long)watch.zero_mdps, watch.last_reason);
            if (active != watch.episode_active) out("episode_edge ms=%lu active=%u speed=%ld\r\n",
                (unsigned long)now, watch.episode_active, (long)watch.speed_mdps);
        }
    }
    if ((uint32_t)(now - last_adc) >= 50u) {
        last_adc = now; adc_ok = board_read_limit(&adc_raw);
        if (!adc_ok) watch_fail(&watch, END_SENSOR, HAL_GetTick());
    }
    if (board_tx_overflow()) { ++tx_losses; watch_fail(&watch, END_TX, HAL_GetTick()); }
    if ((uint32_t)(now - last_status) >= 1000u && board_tx_free() > 512u) {
        last_status = now; status(now);
    }
    export_step();
    board_led(watch.episode_active);
}
