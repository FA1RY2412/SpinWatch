#include "runtime.h"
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
static uint32_t submitted, storage_errors, last_button;
static unsigned stats_line, journal_at, journal_origin;
static uint32_t journal_sequence;
static bool stats_output, journal_output;
static bool led_state, first_imu;
typedef struct { unsigned kind; Episode episode; } StoreMessage;
static QueueHandle_t store_queue;
static SemaphoreHandle_t state_mutex, output_mutex;
static TaskHandle_t control_handle, console_handle, writer_handle;
static bool scheduler_running;
static bool tasks_output;
static volatile bool store_ready;
static volatile uint32_t store_faults, store_max_session, store_queue_lost;
static EpisodeLog sd_journal;
static volatile unsigned store_request;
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
    taskENTER_CRITICAL();
    unsigned phase=sd_journal.phase, pending=sd_journal.count;
    uint32_t seq=sd_journal.sequence, recovered=sd_journal.recovered_count;
    uint32_t durable=sd_journal.committed, corrupt=sd_journal.corrupt;
    uint32_t rejected=sd_journal.rejected, errors=sd_journal.errors, overwritten=sd_journal.overwritten;
    taskEXIT_CRITICAL();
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
static void start(uint32_t now) {
    if (watch.state == WATCH_ZEROING || watch.state == WATCH_OBSERVING) {
        out("error start state\r\n"); return;
    }
    if(!store_ready) { out("error start storage\r\n"); return; }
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
        else { store_ready=false; store_request=2; }
    } else if (!strcmp(line,"journal")) {
        if(store_request || !store_ready || uxQueueMessagesWaiting(store_queue)) out("error journal busy\r\n");
        else store_request=1;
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
    } else if (!strcmp(line,"tasks")) { tasks_output=true; }
    else if (!strcmp(line,"cost")) {
        GPIOB->BSRR=GPIO_PIN_7;
        notify_began=rtos_clock_us(); xTaskNotifyGive(control_handle);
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
    submitted=storage_errors=last_button=0; stats_output=journal_output=false;
    led_state=false; first_imu=true;
    board_init(); board_clock_init(); gyro = (GyroZ){board_sensor_bus(), 0x68};
    gyro_ok = gyro_z_init(&gyro) == BUS_OK;
    adc_ok = board_read_limit(&adc_raw);
    uint32_t first_adc_ms=HAL_GetTick();
    bool storage_ok=board_storage_init();
    episode_log_init(&sd_journal,board_storage());
    if(!storage_ok) sd_journal.phase=LOG_FAILED;
    while(sd_journal.phase<LOG_IDLE) episode_log_step(&sd_journal,HAL_GetTick());
    watch.next_session=sd_journal.max_session;
    store_ready=episode_log_ready(&sd_journal);
    store_max_session=sd_journal.max_session;
    last_sample = last_adc = last_status = HAL_GetTick();
    board_led(false);
    perf_reset();
    out("SpinWatch build=%s ready ms=%lu timer=HAL_ms_quantized raw_sd=1\r\n", BUILD_REV,(unsigned long)HAL_GetTick());
    out("selftest gyro_ok=%u adc_ok=%u raw=%u button=%u\r\n", gyro_ok, adc_ok, adc_raw, board_button());
    out("BOOT first_adc_ms=%lu valid=%u\r\n",(unsigned long)first_adc_ms,adc_ok);
    store_status();
}

static void submit_episode(void) {
    uint32_t produced=watch.history.episode_count+watch.history.episodes_overwritten;
    if (produced!=submitted) {
        StoreMessage message={.kind=0,.episode=*history_episode(&watch.history,watch.history.episode_count-1)};
        if (xQueueSend(store_queue,&message,0)!=pdTRUE) {
            ++store_queue_lost;
            watch_fail(&watch,END_STORE,HAL_GetTick());
        }
        submitted=produced;
    }
}
static void control_step(void) {
    uint32_t now = HAL_GetTick(), t;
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

    if (store_max_session>watch.next_session) watch.next_session=store_max_session;
    if (store_faults!=storage_errors) {
        storage_errors=store_faults;
        watch_fail(&watch,END_STORE,HAL_GetTick());
        out("error storage ms=%lu phase=%u\r\n",(unsigned long)HAL_GetTick(),sd_journal.phase);
    }
    submit_episode();
}
static void console_step(void) {
    uint32_t now=HAL_GetTick();
    uint32_t t;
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
    submit_episode();
}
static void control_task(void *unused) {
    (void)unused;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE,1);
        uint32_t now=rtos_clock_us();
        GPIOB->BSRR=(uint32_t)GPIO_PIN_7<<16;
        if (notify_began) {
            uint32_t dt=now-notify_began; notify_began=0;
            if (!notify_cost.n || dt<notify_cost.min) notify_cost.min=dt;
            if (dt>notify_cost.max) notify_cost.max=dt;
            ++notify_cost.n; notify_cost.sum+=dt;
        }
        if (isr_began) { uint32_t dt=now-isr_began; isr_began=0;
            if (!isr_cost.n || dt<isr_cost.min) isr_cost.min=dt;
            if (dt>isr_cost.max) isr_cost.max=dt;
            ++isr_cost.n; isr_cost.sum+=dt; }
        xSemaphoreTake(state_mutex,portMAX_DELAY);
        control_step();
        xSemaphoreGive(state_mutex);
    }
}
static void console_task(void *unused) {
    (void)unused;
    TickType_t last=xTaskGetTickCount();
    for (;;) {
        xSemaphoreTake(state_mutex,portMAX_DELAY);
        console_step();
        xSemaphoreGive(state_mutex);
        if (tasks_output) {
            extern void rtos_report(void);
            tasks_output=false;
            rtos_report();
        }
        xTaskDelayUntil(&last,1);
    }
}
static void writer_task(void *unused) {
    (void)unused;
    uint32_t seen_errors=sd_journal.errors;
    for (;;) {
        StoreMessage message;
        if (sd_journal.count<LOG_QUEUE && xQueueReceive(store_queue,&message,0)==pdTRUE) {
            if (!episode_log_enqueue(&sd_journal,&message.episode)) ++store_faults;
        }
        unsigned request=store_request;
        if (request==2) {
            unsigned lost=sd_journal.count+(unsigned)uxQueueMessagesWaiting(store_queue);
            while(xQueueReceive(store_queue,&message,0)==pdTRUE) {}
            bool ok=board_storage_init(); episode_log_init(&sd_journal,board_storage());
            seen_errors=0;
            if(!ok) sd_journal.phase=LOG_FAILED;
            journal_output=false; store_request=0;
            out("store retry ok=%u discarded_pending=%u\r\n",ok,lost);
        } else if (request==1) {
            store_request=0;
            if(journal_output || sd_journal.count || sd_journal.phase!=LOG_IDLE) out("error journal busy\r\n");
            else {
                journal_output=true; journal_at=0; journal_origin=sd_journal.slot; journal_sequence=sd_journal.sequence;
                out("journal begin next=%lu\r\n",(unsigned long)sd_journal.sequence);
            }
        }
        if(sd_journal.count || sd_journal.phase!=LOG_IDLE || journal_output) {
            uint32_t began=board_micros(); board_probe(9,true);
            if(journal_output && sd_journal.phase==LOG_IDLE && !sd_journal.count && board_tx_free()>384u) {
                Episode e; uint32_t seq;
                if(episode_log_read(&sd_journal,(journal_origin+journal_at)%LOG_SLOTS,&e,&seq) && seq<journal_sequence)
                    out("persist seq=%lu session=%lu start=%lu duration=%lu peak_mdps=%ld reason=%u\r\n",
                        (unsigned long)seq,(unsigned long)e.session,(unsigned long)e.start_ms,
                        (unsigned long)e.duration_ms,(long)e.peak_mdps,e.reason);
                if(++journal_at==LOG_SLOTS) { journal_output=false; out("journal end\r\n"); }
            } else {
                unsigned before=sd_journal.phase;
                episode_log_step(&sd_journal,HAL_GetTick());
                if(sd_journal.phase==LOG_FAILED && before!=LOG_FAILED) {
                    extern uint32_t board_storage_diagnostic(void);
                    out("STORE_FAIL phase=%u spi_diag=%lu\r\n",before,
                        (unsigned long)board_storage_diagnostic());
                }
            }
            board_probe(9,false); perf_add(PERF_STORE,board_micros()-began);
        }
        if(sd_journal.errors>seen_errors) store_faults+=sd_journal.errors-seen_errors;
        seen_errors=sd_journal.errors;
        store_ready=episode_log_ready(&sd_journal);
        store_max_session=sd_journal.max_session;
        vTaskDelay(1);
    }
}
void runtime_poll(void) {} /* The RTOS build enters runtime_start instead. */
void rtos_output_lock(const char *format) {
    if (scheduler_running) xSemaphoreTake(output_mutex,portMAX_DELAY);
    bool bulk=!strncmp(format,"episode ",8) || !strncmp(format,"session ",8) ||
              !strncmp(format,"persist ",8) || !strncmp(format,"export ",7);
    board_output_class(bulk);
}
void rtos_output_unlock(void) { if (scheduler_running) xSemaphoreGive(output_mutex); }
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
    BaseType_t woken=pdFALSE;
    GPIOB->BSRR=GPIO_PIN_7;
    if (!isr_began) isr_began=event_irq_began;
    vTaskNotifyGiveFromISR(control_handle,&woken);
    portYIELD_FROM_ISR(woken);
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
    static const char *const names[]={"control","console","writer","idle"};
    TaskHandle_t handles[]={control_handle,console_handle,writer_handle,xTaskGetIdleTaskHandle()};
    const unsigned reserved[]={704,896,576,256};
    uint32_t runtime[4], interrupts[4];
    taskENTER_CRITICAL();
    memcpy(runtime,run_us,sizeof(runtime));
    memcpy(interrupts,irq_us,sizeof(interrupts));
    runtime[running_index]+=rtos_clock_us()-switched_at;
    taskEXIT_CRITICAL();
    for(unsigned i=0;i<4;i++) {
        while(board_tx_free()<384u) vTaskDelay(1);
        out("TASK name=%s runtime_us=%lu irq_us=%lu pure_us=%lu stack_reserved=%u stack_free_min=%u\r\n",names[i],
            (unsigned long)runtime[i],(unsigned long)interrupts[i],
            (unsigned long)(runtime[i]>=interrupts[i]?runtime[i]-interrupts[i]:0),
            reserved[i],(unsigned)uxTaskGetStackHighWaterMark(handles[i])*4u);
    }
    while(board_tx_free()<512u) vTaskDelay(1);
    uint32_t wall=runtime[0]+runtime[1]+runtime[2]+runtime[3];
    uint32_t idle=runtime[3]>=interrupts[3]?runtime[3]-interrupts[3]:0;
    out("OS_HEAP total=%u free=%u min_free=%u queue_lost=%lu switches=%lu tick_hz=%u msp_reserved=768 wall_us=%lu active_permille=%lu\r\n",
        (unsigned)configTOTAL_HEAP_SIZE,(unsigned)xPortGetFreeHeapSize(),(unsigned)xPortGetMinimumEverFreeHeapSize(),
        (unsigned long)store_queue_lost,(unsigned long)switches,(unsigned)configTICK_RATE_HZ,
        (unsigned long)wall,(unsigned long)(wall?1000u-(uint32_t)((uint64_t)idle*1000u/wall):0));
    cost_report("tick",&tick_cost); cost_report("notify",&notify_cost); cost_report("isr_task",&isr_cost);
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
    state_mutex=xSemaphoreCreateMutex(); output_mutex=xSemaphoreCreateMutex();
    store_queue=xQueueCreate(4,sizeof(StoreMessage));
    configASSERT(state_mutex && output_mutex && store_queue);
    configASSERT(xTaskCreate(control_task,"control",176,NULL,3,&control_handle)==pdPASS);
    configASSERT(xTaskCreate(console_task,"console",224,NULL,2,&console_handle)==pdPASS);
    configASSERT(xTaskCreate(writer_task,"writer",144,NULL,1,&writer_handle)==pdPASS);
    scheduler_running=true;
    vTaskStartScheduler();
    fatal("FATAL scheduler_return\r\n");
#endif
}
