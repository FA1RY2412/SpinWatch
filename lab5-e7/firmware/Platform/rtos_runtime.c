#include "runtime.h"
#include "spinwatch_states.h"
#include "transaction.h"
#include "spinwatch_ao.h"
#include "board.h"
#include "watch.h"
#include "main.h"
#include "episode_log.h"
#include "perf.h"
#include "text_output.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "rtos_support.h"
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
static uint32_t writer_cursor, storage_errors, last_button;
static unsigned stats_line, journal_at, journal_origin;
static uint32_t journal_sequence;
static bool stats_output;
static bool led_state, first_imu;
/* Keep unaccepted episodes in Control's existing history. The release token
 * ensures Writer acknowledges its immutable copy before the next offer. */
static unsigned pending_max;
static uint32_t episode_total(void) {
    return watch.history.episode_count + watch.history.episodes_overwritten;
}
static uint32_t pending_count(void) {
    return episode_total() - writer_cursor;
}
static TaskHandle_t control_handle, console_handle, writer_handle;
static bool scheduler_running;
enum ReportKind { REPORT_NONE, REPORT_TASKS, REPORT_STACK, REPORT_QSTAT };
static enum ReportKind report_kind;
static unsigned report_row;
static void begin_report(enum ReportKind kind) {
    if (report_kind != REPORT_NONE) { out("error report busy\r\n"); return; }
    report_kind=kind;
    report_row=0;
}
/* Control owns the cached reply and the request generation. */
static StoreState store_view;
static Transaction transaction;
static unsigned next_command,discarded_on_retry;
static uint32_t store_queue_lost,late_responses,first_adc_ms;
static bool boot_report=true;
/* Only Writer uses these after the single-thread board initialization. */
static EpisodeLog sd_journal;
static bool initializing_sd;
static unsigned retry_lost;
static uint32_t writer_id,writer_faults;
static uint32_t run_us[4], switched_at, switches;
static unsigned running_index;
static uint32_t irq_us[4], irq_started, event_irq_began;
static unsigned irq_depth, irq_index;
static PerfStat tick_cost, notify_cost, isr_cost;
static uint32_t tick_began;
static volatile uint32_t notify_began, isr_began;
static uint32_t task_begin(PerfTask task) { (void)task; return board_micros(); }
static void task_end(PerfTask task, uint32_t began) { perf_add(task,board_micros()-began); }
static void store_status(void) {
    unsigned phase=store_view.phase,pending=store_view.pending;
    uint32_t seq=store_view.next,recovered=store_view.recovered,durable=store_view.durable;
    uint32_t corrupt=store_view.corrupt,rejected=store_view.rejected,errors=store_view.errors,overwritten=store_view.overwritten;
    out("STORE t_us=%lu phase=%u next=%lu recovered=%lu durable=%lu pending=%u corrupt=%lu rejected=%lu errors=%lu overwritten=%lu\r\n",
        (unsigned long)board_micros(),phase,(unsigned long)seq,(unsigned long)recovered,
        (unsigned long)durable,pending,(unsigned long)corrupt,(unsigned long)rejected,
        (unsigned long)errors,(unsigned long)overwritten);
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
static bool imu_pending;
static uint32_t imu_release_us;

enum ConfigRequest { CFG_NONE, CFG_START, CFG_TEST, CFG_ADDRESS };
static enum ConfigRequest config_request;
static unsigned config_step;
static const uint8_t settings[][2]={{0x6b,1},{0x19,9},{0x1a,3},{0x1b,0}};

static void begin_config(enum ConfigRequest request) {
    board_gyro_cancel();
    imu_pending=false;
    config_request=request;
    config_step=0;
    board_imu_begin(gyro.address,0x75,0,1);
}

static void poll_config(uint32_t now) {
    int32_t id=0;
    BusResult result;
    if (!board_gyro_poll(&id,&result)) return;
    if (!config_step && result==BUS_OK && id!=0x68) result=BUS_ERROR;
    if (result==BUS_OK && config_step<sizeof(settings)/sizeof(settings[0])) {
        board_imu_begin(gyro.address,settings[config_step][0],settings[config_step][1],0);
        ++config_step;
        return;
    }
    gyro_ok=result==BUS_OK;
    enum ConfigRequest request=config_request;
    config_request=CFG_NONE;
    adc_ok=board_read_limit(&adc_raw);
    if(request==CFG_ADDRESS) {
        out("probe address=0x%02x bus=%u\r\n",gyro.address,result);
    } else if(request==CFG_TEST) {
        out("selftest gyro=%u address=0x%02x adc_ok=%u raw=%u button=%u\r\n",
            result,gyro.address,adc_ok,adc_raw,board_button());
        if(!adc_ok || !gyro_ok) watch_fail(&watch,END_SENSOR,now);
    } else if(!gyro_ok || !adc_ok || !store_view.ready) {
        watch_fail(&watch,END_SENSOR,now);
        out("error start device bus=%u adc_ok=%u\r\n",result,adc_ok);
    } else {
        (void)watch_start(&watch,adc_raw,now);
        /* Release the first sample immediately after sensor configuration. */
        last_sample=now-10u;
        out("zeroing ms=%lu limit_mdps=%ld\r\n",(unsigned long)now,(long)watch.limit_mdps);
    }
}

static void start(uint32_t now) {
    (void)now;
    if(config_request || watch.state==WATCH_ZEROING || watch.state==WATCH_OBSERVING) {
        out("error start state\r\n"); return;
    }
    if(!store_view.ready) { out("error start storage\r\n"); return; }
    begin_config(CFG_START);
}
static void stop(uint32_t now) {
    if(config_request==CFG_START) {
        board_gyro_cancel();
        config_request=CFG_NONE;
        out("ok stop\r\n");
        return;
    }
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
        else if (!transaction_begin(&transaction,now,5000u)) out("error store busy\r\n");
        else {
            next_command=2; store_view.ready=false;
            discarded_on_retry=pending_count(); writer_cursor=episode_total();
            spin_arm_timeout(5000u);
        }
    } else if (!strcmp(line,"journal")) {
        if(!store_view.ready || pending_count() || !transaction_begin(&transaction,now,5000u))
            out("error journal busy\r\n");
        else { next_command=1; spin_arm_timeout(5000u); }
    } else if (!strcmp(line, "selftest")) {
        if(config_request) out("error device busy\r\n");
        else begin_config(CFG_TEST);
    } else if (!strcmp(line, "imuaddr 0x68") || !strcmp(line, "imuaddr 0x69")) {
        if(config_request) { out("error device busy\r\n"); return; }
        watch_fail(&watch, END_SENSOR, now);
        gyro.address = line[11] == '9' ? 0x69 : 0x68;
        begin_config(CFG_ADDRESS);
    } else if (!strcmp(line,"tasks") || !strcmp(line,"TASKS")) { begin_report(REPORT_TASKS); }
    else if (!strcmp(line,"STACK") || !strcmp(line,"stack")) begin_report(REPORT_STACK);
    else if (!strcmp(line,"QSTAT") || !strcmp(line,"qstat")) begin_report(REPORT_QSTAT);
#ifdef SW_DIAG
    else if (!strcmp(line,"diag")) {
        extern void spin_diag_arm(void);
        spin_diag_arm();
        out("DIAG armed variant=%u\r\n",(unsigned)SW_DIAG);
    }
#endif
    else if (!strcmp(line,"cost")) {
        GPIOB->BSRR=GPIO_PIN_7;
        notify_began=rtos_clock_us(); /* Completed on next control event. */
    } else out("error command\r\n");
}
static void stats_step(void) {
    static const char *const names[]={"rx","button","imu","adc","store","export","house","loop","command"};
    if(!stats_output || board_tx_free()<512u) return;
    if(stats_line<PERF_COUNT) {
        uint32_t mask=__get_PRIMASK(); __disable_irq();
        PerfStat copy=perf_stats[stats_line];
        if(!mask) __enable_irq();
        const PerfStat *s=&copy;
        out("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n",names[stats_line],
            (unsigned long)s->n,(unsigned long)s->min,(unsigned long)(s->n?s->sum/s->n:0),(unsigned long)s->max);
    } else if(stats_line<PERF_COUNT+2) {
        const PerfPeriod *p=stats_line==PERF_COUNT?&perf_imu_period:&perf_adc_period;
        out("PERIOD name=%s jitter_min_us=%ld jitter_max_us=%ld missed=%lu disabled=%lu\r\n",
            stats_line==PERF_COUNT?"imu":"adc",(long)p->min,(long)p->max,(unsigned long)p->missed,(unsigned long)p->disabled);
    } else {
        out("LOAD t_us=%lu busy_unavailable=1 stack_used=%lu stack_reserved=768 heap_peak=%lu rx=%lu tx=%lu\r\n",
            (unsigned long)board_micros(),
            (unsigned long)board_stack_used(),(unsigned long)board_heap_peak(),
            (unsigned long)rx_losses,(unsigned long)tx_losses);
        store_status(); stats_output=false;
    }
    ++stats_line;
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
    writer_cursor=storage_errors=last_button=0; stats_output=false;
    led_state=false; first_imu=true;
    board_init(); board_clock_init(); gyro = (GyroZ){board_sensor_bus(), 0x68};
    gyro_ok = gyro_z_init(&gyro) == BUS_OK;
    adc_ok = board_read_limit(&adc_raw);
    first_adc_ms=HAL_GetTick();
    board_storage_begin();
    initializing_sd=true;
    episode_log_init(&sd_journal,board_storage());

    last_sample = last_adc = last_status = HAL_GetTick();
    board_led(false);
    perf_reset();

}

static void check_pending_history(void) {
    uint32_t count=pending_count();
    if (count>watch.history.episode_count) {
        watch_fail(&watch,END_STORE,HAL_GetTick());
        /* Closing an active session can itself append an episode. */
        count=pending_count();
        uint32_t lost=count-watch.history.episode_count;
        store_queue_lost+=lost;
        writer_cursor+=lost;
        count=watch.history.episode_count;
    }
    if (count>pending_max) pending_max=count;
}
static void control_step(void) {
    uint32_t now = HAL_GetTick(), t;
    if(config_request) poll_config(now);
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
        uint32_t releases = (now - last_sample) / 10u;
        last_sample += releases * 10u;
        if (gyro_ok && !imu_pending && !config_request) {
            imu_release_us = task_begin(PERF_IMU);
            perf_period(&perf_imu_period, imu_release_us, 10000);
            board_imu_begin(gyro.address,0x47,0,2);
            imu_pending = true;
        } else perf_imu_period.disabled += releases;
    }
    int32_t raw;
    BusResult result;
    if (imu_pending && board_gyro_poll(&raw, &result)) {
        imu_pending = false;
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
        task_end(PERF_IMU, imu_release_us);
    }
    if ((uint32_t)(now - last_adc) >= 50u) {
        last_adc += ((uint32_t)(now-last_adc)/50u)*50u;
        t=task_begin(PERF_ADC); perf_period(&perf_adc_period,t,50000);
        adc_ok = board_read_limit(&adc_raw);
        if (!adc_ok) watch_fail(&watch, END_SENSOR, HAL_GetTick());
        task_end(PERF_ADC,t);
    }

    if (store_view.max_session>watch.next_session) watch.next_session=store_view.max_session;
    if (store_view.faults!=storage_errors) {
        storage_errors=store_view.faults;
        watch_fail(&watch,END_STORE,HAL_GetTick());
        out("error storage ms=%lu phase=%u\r\n",(unsigned long)HAL_GetTick(),store_view.phase);
    }
    check_pending_history();
}
void spin_console_receive(InputEvent *input) {
    input->overflow=board_rx_overflow(); input->count=0; input->timestamp=0;
    while(input->count<sizeof input->bytes) {
        int c=board_get_char(); if(c<0) break;
        input->bytes[input->count++]=(uint8_t)c;
        if(c=='\n') { input->timestamp=board_command_time(); break; }
    }
}
static void console_step(InputEvent const *input) {
    uint32_t now=HAL_GetTick();
    uint32_t t;
    bool rx_work=input->overflow;
    t=board_micros();
    if (rx_work) {
        perf_busy_begin();
        ++rx_losses; line_length = 0; dropping = true;
        watch_fail(&watch, END_RX, now);
        out("error rx_overflow\r\n");
    }
    /* Bound RX work so a continuous sender cannot monopolize the loop. */
    for (unsigned i = 0; i < input->count; ++i) {
        int c = input->bytes[i];
        if(!rx_work) { rx_work=true; t=task_begin(PERF_RX); }
        if (c == '\r') continue;
        if (c == '\n') {
            if (!dropping && line_length) {
                line[line_length] = 0;
                uint32_t received=input->timestamp, handled=board_micros();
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
    check_pending_history();
}
void spin_control_dispatch(InputEvent const *input) {
    uint32_t now = rtos_clock_us();
    if (notify_began) {
        uint32_t elapsed = now - notify_began;
        if (!notify_cost.n || elapsed < notify_cost.min) notify_cost.min = elapsed;
        if (elapsed > notify_cost.max) notify_cost.max = elapsed;
        ++notify_cost.n; notify_cost.sum += elapsed;
        notify_began = 0;
    }
#if SW_DIAG == 3
    extern bool spin_diag_take(void);
    if(spin_diag_take()) { uint32_t t=HAL_GetTick(); while((uint32_t)(HAL_GetTick()-t)<30u) {} }
#endif
    control_step();
    console_step(input);
    if (report_kind != REPORT_NONE && board_tx_free()>=512u) {
        extern void rtos_report(void);
        rtos_report();
    }
}

bool spin_control_faulted(void) { return watch.state == WATCH_FAULT; }

void spin_make_request(StoreEvent *event) {
    event->id=transaction.active?transaction.generation:0;
    event->command=(uint8_t)next_command; next_command=0;
    uint32_t count=pending_count();
    event->offer=count!=0;
    if(event->offer) event->episode=*history_episode(&watch.history,watch.history.episode_count-count);
    event->can_print=board_tx_free()>384u;
}

void spin_timeout(void) {
    if(transaction_expire(&transaction,HAL_GetTick())) {
        out("error store timeout id=%lu\r\n",(unsigned long)transaction.generation);
    }
}

void spin_receive_reply(ReplyEvent const *reply) {
    spin_timeout();
    /* The episode offer is independent of the journal transaction. */
    if(reply->accepted && pending_count()) ++writer_cursor;
    bool final = (reply->flags & (END | BUSY | RETRIED)) != 0;
    if (reply->id && !transaction_accept(&transaction, reply->id, final)) {
        ++late_responses;
        return;
    }
    store_view=reply->state;
    if(boot_report && (store_view.ready || store_view.phase == LOG_FAILED)) {
        boot_report=false;
        watch.next_session=store_view.max_session;
    out("SpinWatch build=%s ready ms=%lu timer=HAL_ms_quantized raw_sd=1\r\n", BUILD_REV,(unsigned long)HAL_GetTick());
    out("selftest gyro_ok=%u adc_ok=%u raw=%u button=%u\r\n", gyro_ok, adc_ok, adc_raw, board_button());
    out("BOOT first_adc_ms=%lu valid=%u\r\n",(unsigned long)first_adc_ms,adc_ok);
    store_status();
    }
    if(reply->flags & FAILED)
        out("STORE_FAIL phase=%u spi_diag=%lu\r\n",reply->lost,(unsigned long)reply->detail);
    if(!reply->id) return;
#ifdef SW_JOURNAL_PROGRESS_TIMEOUT
    if (!final && (reply->flags & (BEGIN | ROW))) {
        transaction.started = HAL_GetTick();
        spin_arm_timeout(transaction.limit);
    }
#endif
    if(reply->flags & BUSY) out("error journal busy\r\n");
    if(reply->flags & RETRIED)
        out("store retry ok=%u discarded_pending=%u\r\n",reply->state.phase!=LOG_FAILED,reply->lost+discarded_on_retry);
    if(reply->flags & BEGIN) out("journal begin next=%lu\r\n",(unsigned long)reply->state.next);
    if(reply->flags & ROW) {
        Episode const *r=&reply->row;
        out("persist seq=%lu session=%lu start=%lu duration=%lu peak_mdps=%ld reason=%u\r\n",
            (unsigned long)reply->seq,(unsigned long)r->session,(unsigned long)r->start_ms,
            (unsigned long)r->duration_ms,(long)r->peak_mdps,r->reason);
    }
    if(reply->flags & END) out("journal end\r\n");
}

bool spin_writer_dispatch(StoreEvent const *request, ReplyEvent *reply, bool journal_output) {
    static uint32_t seen_errors;
    reply->id=0; reply->flags=0; reply->accepted=false; reply->lost=0;
#if SW_DIAG == 2
    extern bool spin_diag_take(void);
    if(spin_diag_take()) vTaskDelay(pdMS_TO_TICKS(5));
#endif
    board_storage_service();
    if(journal_output && sd_journal.phase==LOG_IDLE && !sd_journal.count && (request->offer || request->id!=writer_id || request->command)) {
        sd_journal.io.cancel(sd_journal.io.context);
        sd_journal.reading_commit=false;
    }
    if(request->offer && sd_journal.count<LOG_QUEUE) {
        reply->accepted=episode_log_enqueue(&sd_journal,&request->episode);
        if(!reply->accepted) ++writer_faults;
    }
    if(request->id!=writer_id) journal_output=false;
    if(request->command) {
        writer_id=request->id; reply->id=writer_id;
        if(request->command==2) {
            retry_lost=sd_journal.count;
            board_storage_begin();
            episode_log_init(&sd_journal,board_storage());
            initializing_sd=true;
            seen_errors=0;
        } else if(sd_journal.count || sd_journal.phase!=LOG_IDLE) reply->flags|=BUSY;
        else {
            journal_output=true; journal_at=0; journal_origin=sd_journal.slot;
            journal_sequence=sd_journal.sequence; reply->flags|=BEGIN;
        }
    }
    if(initializing_sd) {
        int result=board_storage_poll();
        if(result>=0) {
            initializing_sd=false;
            if(!result) sd_journal.phase=LOG_FAILED;
            if(writer_id) {
                reply->id=writer_id;
                reply->lost=retry_lost;
                reply->flags|=RETRIED;
            }
        }
    } else if(sd_journal.count || sd_journal.phase!=LOG_IDLE || journal_output) {
        uint32_t began=board_micros(); board_probe(9,true);
        if(journal_output && sd_journal.phase==LOG_IDLE && !sd_journal.count && request->can_print) {
            reply->id=writer_id;
            int row=episode_log_read(&sd_journal,(journal_origin+journal_at)%LOG_SLOTS,&reply->row,&reply->seq);
            if(row>0 && reply->seq<journal_sequence) reply->flags|=ROW;
            if(row>=0 && ++journal_at==LOG_SLOTS) { journal_output=false; reply->flags|=END; }
        } else {
            unsigned before=sd_journal.phase;
            episode_log_step(&sd_journal,HAL_GetTick());
#if SW_DIAG == 8
            while(sd_journal.phase==LOG_DATA_WAIT || sd_journal.phase==LOG_COMMIT_WAIT) {
                vTaskDelay(1); episode_log_step(&sd_journal,HAL_GetTick());
            }
#endif
            if(sd_journal.phase==LOG_FAILED && before!=LOG_FAILED) {
                extern uint32_t board_storage_diagnostic(void);
                reply->flags|=FAILED; reply->lost=before; reply->detail=board_storage_diagnostic();
            }
        }
        board_probe(9,false); perf_add(PERF_STORE,board_micros()-began);
    }
    if(sd_journal.errors>seen_errors) writer_faults+=sd_journal.errors-seen_errors;
    seen_errors=sd_journal.errors;
    reply->state=(StoreState){
        .next=sd_journal.sequence,.recovered=sd_journal.recovered_count,.durable=sd_journal.committed,
        .corrupt=sd_journal.corrupt,.rejected=sd_journal.rejected,.errors=sd_journal.errors,
        .overwritten=sd_journal.overwritten,.max_session=sd_journal.max_session,.faults=writer_faults,
        .pending=sd_journal.count,.phase=sd_journal.phase,.ready=episode_log_ready(&sd_journal)
    };
    return journal_output;
}
void runtime_poll(void) {} /* The RTOS build enters runtime_start instead. */
void rtos_output_lock(const char *format) {
    /* A single event traverses the three owners, serializing formatting. */
    bool bulk=!strncmp(format,"episode ",8) || !strncmp(format,"session ",8) ||
              !strncmp(format,"persist ",8) || !strncmp(format,"export ",7);
    board_output_class(bulk);
}
void rtos_output_unlock(void) {  }
static void add_cost(PerfStat *s,uint32_t dt) {
    if(!s->n || dt<s->min) s->min=dt;
    if(dt>s->max) s->max=dt;
    ++s->n; s->sum+=dt;
}
void rtos_tick_begin(void) { GPIOB->BSRR=GPIO_PIN_6; tick_began=rtos_clock_us(); }
void rtos_tick_end(void) {
    add_cost(&tick_cost,rtos_clock_us()-tick_began);
    GPIOB->BSRR=(uint32_t)GPIO_PIN_6<<16;
}
void rtos_button_wake(void) {
    if (!scheduler_running) return;
    /* Button edges are sampled by the next 1 ms release. */
}
void rtos_uart_wake(void) {
    /* RX retains the original SPSC ring and timestamp queue. The periodic console
       owner consumes it; no FreeRTOS API is called from the TX IRQ. */
}
void rtos_irq_enter(void) {
    if(!scheduler_running || !switched_at) return;
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    if(irq_depth++==0) {
        GPIOB->BSRR=GPIO_PIN_2;
        irq_started=rtos_clock_us();
        /* HAL's epoch advances inside its own ISR; do not interpret that
           increment as 1 ms of execution. PB2 still measures this ISR. */
        irq_index=__get_IPSR()==(unsigned)TIM3_IRQn+16u?4u:running_index;
    }
    if(__get_IPSR()==(unsigned)EXTI0_1_IRQn+16u) {
        GPIOB->BSRR=GPIO_PIN_7;
        event_irq_began=rtos_clock_us();
    }
    if(!mask) __enable_irq();
}
void rtos_irq_leave(void) {
    if(!scheduler_running || !switched_at) return;
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    if(--irq_depth==0) {
        if(irq_index<4) irq_us[irq_index]+=rtos_clock_us()-irq_started;
        if(running_index==3) GPIOB->BSRR=(uint32_t)GPIO_PIN_2<<16;
    }
    if(!mask) __enable_irq();
}
void rtos_trace_switch(void *handle) {
    uint32_t now=rtos_clock_us();
    if (switched_at) run_us[running_index]+=now-switched_at;
    running_index=handle==control_handle?0:handle==console_handle?1:handle==writer_handle?2:3;
    switched_at=now; ++switches;
    /* Two task-id pins: 00 control, 01 console, 10 writer, 11 idle. */
    /* Do not set and reset the same bit in one BSRR write: the native model
       emitted zero-width set/reset pairs, so the analyzer only saw 00. */
    uint32_t bits=running_index&3u;
    GPIOB->BSRR=((3u^bits)<<16)|bits;
    GPIOB->BSRR=running_index==3 && !irq_depth?(uint32_t)GPIO_PIN_2<<16:GPIO_PIN_2;
}
static void cost_report(const char *name,const PerfStat *s) {
    uint32_t mask=__get_PRIMASK(); __disable_irq();
    PerfStat copy=*s;
    if(!mask) __enable_irq();
    s=&copy;
    out("OS_COST name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n",name,
        (unsigned long)s->n,(unsigned long)s->min,(unsigned long)(s->n?s->sum/s->n:0),(unsigned long)s->max);
}
void rtos_report(void) {
    static const char *const names[]={"AO_Control","AO_Console","AO_Writer","idle"};
    TaskHandle_t handles[]={control_handle,console_handle,writer_handle,xTaskGetIdleTaskHandle()};
    #ifndef SW_CONSOLE_WORDS
#define SW_CONSOLE_WORDS 96
#endif
    const unsigned reserved[]={896,SW_CONSOLE_WORDS*sizeof(StackType_t),576,256};
    static uint32_t runtime[4], interrupts[4];
    unsigned i=report_row++;
    if(report_kind==REPORT_QSTAT) {
        if(i<3) {
            extern unsigned spin_queue_peak(unsigned index);
            out("QUEUE %s max_used=%u/2\r\n",names[i],spin_queue_peak(i));
        } else {
            extern void spin_diag_stats(void);
            out("PENDING max_used=%u/%u LOST logs=%lu rx=%lu tx=%lu late=%lu DEFER none\r\n",
                pending_max,EPISODE_CAPACITY,(unsigned long)store_queue_lost,(unsigned long)rx_losses,(unsigned long)tx_losses,(unsigned long)late_responses);
            spin_diag_stats();
            report_kind=REPORT_NONE;
        }
        return;
    }
    if(report_kind==REPORT_STACK) {
        if(i<4) out("STACK %s reserved=%u free_min=%u\r\n",names[i],reserved[i],
            (unsigned)uxTaskGetStackHighWaterMark(handles[i])*sizeof(StackType_t));
        else { out("MSP reserved=768 used=%u\r\n",(unsigned)board_stack_used()); report_kind=REPORT_NONE; }
        return;
    }
    if(i==0) {
        taskENTER_CRITICAL();
        memcpy(runtime,run_us,sizeof(runtime)); memcpy(interrupts,irq_us,sizeof(interrupts));
        runtime[running_index]+=rtos_clock_us()-switched_at;
        taskEXIT_CRITICAL();
    }
    if(i<4) out("TASK name=%s runtime_us=%lu irq_us=%lu pure_us=%lu stack_reserved=%u stack_free_min=%u\r\n",
        names[i],(unsigned long)runtime[i],(unsigned long)interrupts[i],
        (unsigned long)(runtime[i]>=interrupts[i]?runtime[i]-interrupts[i]:0),reserved[i],
        (unsigned)uxTaskGetStackHighWaterMark(handles[i])*sizeof(StackType_t));
    else if(i==4) {
        uint32_t wall=runtime[0]+runtime[1]+runtime[2]+runtime[3];
        uint32_t idle=runtime[3]>=interrupts[3]?runtime[3]-interrupts[3]:0;
        out("OS_HEAP total=0 free=0 min_free=0 queue_lost=%lu switches=%lu tick_hz=%u msp_reserved=768 wall_us=%lu active_permille=%lu\r\n",
            (unsigned long)store_queue_lost,(unsigned long)switches,(unsigned)configTICK_RATE_HZ,
            (unsigned long)wall,(unsigned long)(wall?1000u-(uint32_t)((uint64_t)idle*1000u/wall):0));
    } else if(i==5) cost_report("tick",&tick_cost);
    else if(i==6) cost_report("notify",&notify_cost);
    else { cost_report("isr_task",&isr_cost); report_kind=REPORT_NONE; }
}
static void fatal(const char *reason) {
    __disable_irq();
    const char *p=reason;
    while(*p) { while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=(uint8_t)*p++; }
    while(!(USART2->ISR&USART_ISR_TC)) {}
    for(;;) {}
}
void rtos_assert(const char *file,unsigned line_number) {
    (void)file; (void)line_number; fatal("FATAL assert\r\n");
}
void vApplicationMallocFailedHook(void) { fatal("FATAL malloc_failed\r\n"); }
void rtos_hardfault(void) { fatal("FATAL hardfault\r\n"); }
void vApplicationStackOverflowHook(TaskHandle_t task,char *name) {
    (void)task; (void)name; fatal("FATAL stack_overflow\r\n");
}
void runtime_start(void) {
#ifdef RTOS_EXPERIMENT
    extern void rtos_experiment_start(void);
    rtos_experiment_start();
#else
    GPIO_InitTypeDef g={0}; g.Pin=GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_6|GPIO_PIN_7; g.Mode=GPIO_MODE_OUTPUT_PP;
    g.Pin|=GPIO_PIN_2;
    g.Speed=GPIO_SPEED_FREQ_HIGH; HAL_GPIO_Init(GPIOB,&g);

    spin_start(&console_handle, &control_handle, &writer_handle);
    fatal("FATAL scheduler_return\r\n");
#endif
}

void spin_startup(void) { scheduler_running=true; }
