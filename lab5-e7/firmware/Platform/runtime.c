#include "runtime.h"
#include "board.h"
#include "watch.h"
#include "main.h"
#include "episode_log.h"
#include "perf.h"
#include "text_output.h"
#include <string.h>
#ifndef BUILD_REV
#define BUILD_REV "working"
#endif
#define out text_output
static Watch watch;
static History snapshot;
static GyroZ gyro;
static Button button;
static uint16_t adc_raw;
static bool adc_ok, gyro_ok, dropping, exporting;
static uint32_t last_sample, last_adc, last_status, rx_losses, tx_losses;
static unsigned export_episode, export_session, line_length;
static char line[64];
static EpisodeLog journal;
static uint32_t submitted, storage_errors, last_button;
static unsigned stats_line, journal_at, journal_origin;
static uint32_t journal_sequence;
static bool stats_output, journal_output;
static bool led_state, first_imu;
static uint32_t loop_previous;
static bool loop_valid;
static uint32_t task_begin(PerfTask task) {
    (void)task; perf_busy_begin(); return board_micros();
}
static void task_end(PerfTask task, uint32_t began) {
    perf_add(task,board_micros()-began); perf_busy_end();
}
static void store_status(void) {
    out("STORE t_us=%lu phase=%u next=%lu recovered=%lu durable=%lu pending=%u corrupt=%lu rejected=%lu errors=%lu overwritten=%lu\r\n",
        (unsigned long)board_micros(),journal.phase,(unsigned long)journal.sequence,
        (unsigned long)journal.recovered_count,(unsigned long)journal.committed,journal.count,
        (unsigned long)journal.corrupt,(unsigned long)journal.rejected,
        (unsigned long)journal.errors,(unsigned long)journal.overwritten);
}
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
    if(!episode_log_ready(&journal)) { out("error start storage\r\n"); return; }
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
    } else if (!strcmp(line,"stats")) {
        if(stats_output) out("error stats busy\r\n");
        else { stats_output=true; stats_line=0; }
    } else if (!strcmp(line,"stats reset")) {
        perf_reset(); out("ok stats reset t_us=%lu\r\n",(unsigned long)board_micros());
    } else if (!strcmp(line,"store")) store_status();
    else if (!strcmp(line,"store retry")) {
        if(watch.state==WATCH_OBSERVING || watch.state==WATCH_ZEROING) out("error retry state\r\n");
        else {
            unsigned lost=journal.count;
            bool ok=board_storage_init(); episode_log_init(&journal,board_storage());
            if(!ok) journal.phase=LOG_FAILED;
            journal_output=false;
            out("store retry ok=%u discarded_pending=%u\r\n",ok,lost);
        }
    } else if (!strcmp(line,"journal")) {
        if(journal_output || journal.count || journal.phase!=LOG_IDLE) out("error journal busy\r\n");
        else {
            journal_output=true; journal_at=0; journal_origin=journal.slot; journal_sequence=journal.sequence;
            out("journal begin next=%lu\r\n",(unsigned long)journal.sequence);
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
static void stats_step(void) {
    static const char *const names[]={"rx","button","imu","adc","store","export","house","loop","command"};
    if(!stats_output || board_tx_free()<512u) return;
    if(stats_line<PERF_COUNT) {
        const PerfStat *s=&perf_stats[stats_line];
        out("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n",names[stats_line],
            (unsigned long)s->n,(unsigned long)s->min,(unsigned long)(s->n?s->sum/s->n:0),(unsigned long)s->max);
    } else if(stats_line<PERF_COUNT+2) {
        const PerfPeriod *p=stats_line==PERF_COUNT?&perf_imu_period:&perf_adc_period;
        out("PERIOD name=%s jitter_min_us=%ld jitter_max_us=%ld missed=%lu disabled=%lu\r\n",
            stats_line==PERF_COUNT?"imu":"adc",(long)p->min,(long)p->max,(unsigned long)p->missed,(unsigned long)p->disabled);
    } else {
        out("LOAD t_us=%lu busy_unavailable=1 stack_used=%lu stack_reserved=2048 heap_peak=%lu rx=%lu tx=%lu\r\n",
            (unsigned long)board_micros(),
            (unsigned long)board_stack_used(),(unsigned long)board_heap_peak(),
            (unsigned long)rx_losses,(unsigned long)tx_losses);
        store_status(); stats_output=false;
    }
    ++stats_line;
}
static void storage_step(uint32_t now) {
    uint32_t produced=watch.history.episode_count+watch.history.episodes_overwritten;
    if(produced!=submitted) {
        const Episode *e=history_episode(&watch.history,watch.history.episode_count-1);
        if(!episode_log_enqueue(&journal,e)) watch_fail(&watch,END_STORE,now);
        submitted=produced;
    }
    if(journal_output && journal.phase==LOG_IDLE && !journal.count && board_tx_free()>384u) {
        Episode e; uint32_t seq;
        if(episode_log_read(&journal,(journal_origin+journal_at)%LOG_SLOTS,&e,&seq) && seq<journal_sequence)
            out("persist seq=%lu session=%lu start=%lu duration=%lu peak_mdps=%ld reason=%u\r\n",
                (unsigned long)seq,(unsigned long)e.session,(unsigned long)e.start_ms,
                (unsigned long)e.duration_ms,(long)e.peak_mdps,e.reason);
        if(++journal_at==LOG_SLOTS) { journal_output=false; out("journal end\r\n"); }
    } else episode_log_step(&journal,now);
    if(episode_log_ready(&journal) && journal.max_session>watch.next_session) watch.next_session=journal.max_session;
    if(journal.errors!=storage_errors) {
        storage_errors=journal.errors; watch_fail(&watch,END_STORE,HAL_GetTick());
        out("error storage ms=%lu phase=%u\r\n",(unsigned long)HAL_GetTick(),journal.phase);
    }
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
    submitted=storage_errors=last_button=0; stats_output=journal_output=false;
    led_state=false; first_imu=true; loop_valid=false;
    board_init(); board_clock_init(); gyro = (GyroZ){board_sensor_bus(), 0x68};
    gyro_ok = gyro_z_init(&gyro) == BUS_OK;
    adc_ok = board_read_limit(&adc_raw);
    uint32_t first_adc_ms=HAL_GetTick();
    bool storage_ok=board_storage_init();
    episode_log_init(&journal,board_storage());
    if(!storage_ok) journal.phase=LOG_FAILED;
    while(journal.phase<LOG_IDLE) episode_log_step(&journal,HAL_GetTick());
    watch.next_session=journal.max_session;
    last_sample = last_adc = last_status = HAL_GetTick();
    board_led(false);
    perf_reset();
    out("SpinWatch build=%s ready ms=%lu timer=HAL_ms_quantized raw_sd=1\r\n", BUILD_REV,(unsigned long)HAL_GetTick());
    out("selftest gyro_ok=%u adc_ok=%u raw=%u button=%u\r\n", gyro_ok, adc_ok, adc_raw, board_button());
    out("BOOT first_adc_ms=%lu valid=%u\r\n",(unsigned long)first_adc_ms,adc_ok);
    store_status();
}
void runtime_poll(void) {
    uint32_t loop_begin=board_micros(), t;
    if(loop_valid) perf_add(PERF_LOOP,loop_begin-loop_previous);
    loop_previous=loop_begin; loop_valid=true;
    uint32_t now = HAL_GetTick();
    bool rx_work=board_rx_overflow();
    t=board_micros();
    if (rx_work) {
        perf_busy_begin();
        ++rx_losses; line_length = 0; dropping = true;
        watch_fail(&watch, END_RX, now);
        out("error rx_overflow\r\n");
    }
    /* Bound RX work so a continuous sender cannot monopolize the loop. */
    for (unsigned i = 0; i < 32u; ++i) {
        int c = board_get_char(); if (c < 0) break;
        if(!rx_work) { rx_work=true; t=task_begin(PERF_RX); }
        if (c == '\r') continue;
        if (c == '\n') {
            if (!dropping && line_length) {
                line[line_length] = 0;
                uint32_t received=board_command_time(), handled=board_micros();
                command(HAL_GetTick());
                uint32_t done=board_micros();
                perf_add(PERF_COMMAND,done-received);
                if(board_tx_free()>384u) out("CMD name=%s rx_us=%lu handled_us=%lu done_us=%lu\r\n",
                    line,(unsigned long)received,(unsigned long)handled,(unsigned long)done);
            }
            dropping = false; line_length = 0;
        } else if (!dropping) {
            if (line_length + 1u >= sizeof(line)) {
                dropping = true; line_length = 0; ++rx_losses;
                watch_fail(&watch, END_RX, HAL_GetTick()); out("error line_overflow\r\n");
            } else line[line_length++] = (char)c;
        }
    }
    if(rx_work) task_end(PERF_RX,t);
    now = HAL_GetTick();
    if((uint32_t)(now-last_button)>=1u) {
        last_button=now; t=task_begin(PERF_BUTTON);
        if (button_step(&button, board_button(), now)) {
            uint32_t ack=board_micros();
            board_probe(7,true);
            if (watch.state == WATCH_OBSERVING || watch.state == WATCH_ZEROING) stop(now);
            else start(now);
            uint32_t done=board_micros(); board_probe(7,false);
            out("BTN raw_us=%lu ack_us=%lu done_us=%lu post_ms=%lu\r\n",
                (unsigned long)board_button_time(),(unsigned long)ack,(unsigned long)done,
                (unsigned long)(now-button.changed_ms-30u));
        }
        task_end(PERF_BUTTON,t);
    }
    now = HAL_GetTick(); watch_tick(&watch, now);
    if ((uint32_t)(now - last_sample) >= 10u) {
        uint32_t releases=(uint32_t)(now-last_sample)/10u;
        last_sample += releases*10u;
        if(gyro_ok) {
        int32_t raw = 0;
        t=task_begin(PERF_IMU); perf_period(&perf_imu_period,t,10000);
        board_probe(6,true);
        BusResult result = gyro_z_read(&gyro, &raw);
        now = HAL_GetTick();
        if (result != BUS_OK) {
            gyro_ok = false; watch_fail(&watch, END_SENSOR, now);
            out("error gyro bus=%u ms=%lu\r\n", result, (unsigned long)now);
        } else {
            if(first_imu) {
                first_imu=false;
                out("BOOT first_imu_ms=%lu t_us=%lu\r\n",(unsigned long)now,(unsigned long)board_micros());
            }
            WatchState before = watch.state;
            bool active = watch.episode_active;
            watch_sample(&watch, raw, now);
            if (before != watch.state) out("state ms=%lu value=%s zero=%ld reason=%u\r\n",
                (unsigned long)now, state_name(), (long)watch.zero_mdps, watch.last_reason);
            if (active != watch.episode_active) out("episode_edge ms=%lu active=%u speed=%ld\r\n",
                (unsigned long)now, watch.episode_active, (long)watch.speed_mdps);
        }
        board_probe(6,false); task_end(PERF_IMU,t);
        } else perf_imu_period.disabled+=releases;
    }
    if ((uint32_t)(now - last_adc) >= 50u) {
        last_adc += ((uint32_t)(now-last_adc)/50u)*50u;
        t=task_begin(PERF_ADC); perf_period(&perf_adc_period,t,50000);
        adc_ok = board_read_limit(&adc_raw);
        if (!adc_ok) watch_fail(&watch, END_SENSOR, HAL_GetTick());
        task_end(PERF_ADC,t);
    }
    if(journal.count || journal.phase!=LOG_IDLE || journal_output ||
       submitted!=watch.history.episode_count+watch.history.episodes_overwritten) {
        t=task_begin(PERF_STORE); board_probe(9,true);
        storage_step(HAL_GetTick());
        board_probe(9,false); task_end(PERF_STORE,t);
    }
    bool tx_loss=board_tx_overflow();
    bool house_work=tx_loss || stats_output || watch.episode_active!=led_state ||
        ((uint32_t)(now-last_status)>=1000u && board_tx_free()>512u);
    if(house_work) t=task_begin(PERF_HOUSE);
    if (tx_loss) { ++tx_losses; watch_fail(&watch, END_TX, HAL_GetTick()); }
    if ((uint32_t)(now - last_status) >= 1000u && board_tx_free() > 512u) {
        last_status = now; status(now);
    }
    stats_step();
    if(watch.episode_active!=led_state) { led_state=watch.episode_active; board_led(led_state); }
    if(house_work) task_end(PERF_HOUSE,t);
    if(exporting && board_tx_free()>=384u) {
        t=task_begin(PERF_EXPORT); board_probe(10,true); export_step();
        board_probe(10,false); task_end(PERF_EXPORT,t);
    }
}
