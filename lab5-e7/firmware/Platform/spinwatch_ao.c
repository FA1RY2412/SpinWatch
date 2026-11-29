#include "qp_port.h"
#include "spinwatch_ao.h"

#include "spinwatch_states.h"
#include "text_output.h"
#include "main.h"
static QEvtPtr queues[3][2];
#ifndef SW_CONSOLE_WORDS
#define SW_CONSOLE_WORDS 96
#endif
static StackType_t console_stack[SW_CONSOLE_WORDS], control_stack[224], writer_stack[144];
/* SysTick consumes this flag; only the final owner publishes it again. */
static QTimeEvt release_timer,deadline_timer;
#ifdef SW_DIAG
static volatile bool diag_pending;
void spin_diag_arm(void) { diag_pending=true; }
bool spin_diag_take(void) {
    bool pending=diag_pending;
    diag_pending=false;
    return pending;
}
#endif
#if SW_DIAG == 4 || SW_DIAG == 5
/* Unknown stimulus is ignored by Console and never touches product state. */
static QEvt const burst_event=QEVT_INITIALIZER(Q_USER_SIG+12);
volatile unsigned spin_diag_offered,spin_diag_lost;
#endif
#if SW_DIAG == 6 || SW_DIAG == 7
static QF_MPOOL_EL(QEvt) diagnostic_pool[1];
volatile unsigned spin_diag_alloc_failed;
#endif

static unsigned volatile queue_peak[3];
void spin_trace_receive(void const *q,unsigned waiting) {
    QActive const *const owners[]={&control,&console,&writer};
    for (unsigned i=0;i<3;++i)
        if (owners[i]->eQueue==q && queue_peak[i]<waiting) queue_peak[i]=waiting;
}
unsigned spin_queue_peak(unsigned i) { return queue_peak[i]; }

void spin_diag_stats(void) {
#if SW_DIAG == 6 || SW_DIAG == 7
    text_output("POOL 1 min_free=%u/1 alloc_lost=%u\r\n",(unsigned)QF_getPoolMin(1),spin_diag_alloc_failed);
#elif SW_DIAG == 4 || SW_DIAG == 5
    text_output("POOL none offered=%u lost=%u\r\n",spin_diag_offered,spin_diag_lost);
#else
    text_output("POOL none payload_slots=3\r\n");
#endif
}

void spin_schedule_release(void) { QTimeEvt_rearm(&release_timer,1); }
void spin_arm_timeout(unsigned ms) { QTimeEvt_rearm(&deadline_timer,pdMS_TO_TICKS(ms) ? pdMS_TO_TICKS(ms) : 1); }
void spin_start(TaskHandle_t *console_task, TaskHandle_t *control_task, TaskHandle_t *writer_task) {
    QF_init();
#if SW_DIAG == 6 || SW_DIAG == 7
    QF_poolInit(diagnostic_pool,sizeof diagnostic_pool,sizeof(QEvt));
#endif
    spin_construct();
    QTimeEvt_ctorX(&release_timer,&console,RELEASE_SIG,0);
    QTimeEvt_ctorX(&deadline_timer,&control,DEADLINE_SIG,0);
    QActive_setAttr(&console,TASK_NAME_ATTR,"AO_Console");
    QActive_setAttr(&control,TASK_NAME_ATTR,"AO_Control");
    QActive_setAttr(&writer,TASK_NAME_ATTR,"AO_Writer");
    QActive_start(&console,2,queues[0],2,console_stack,sizeof console_stack,0);
    QActive_start(&control,3,queues[1],2,control_stack,sizeof control_stack,0);
    QActive_start(&writer,1,queues[2],2,writer_stack,sizeof writer_stack,0);
    *console_task = console.thread;
    *control_task = control.thread;
    *writer_task = writer.thread;
    QF_run();
}
void QF_onStartup(void) { spin_startup(); spin_begin(); }
void QF_onCleanup(void) {}
void vApplicationTickHook(void) {
#if SW_DIAG == 4 || SW_DIAG == 5
    if(spin_diag_take()) {
        BaseType_t woken=pdFALSE;
        for(unsigned i=0;i<50;++i) {
            ++spin_diag_offered;
#if SW_DIAG == 4
            if(!QACTIVE_POST_X_FROM_ISR(&console,&burst_event,0,&woken,0)) ++spin_diag_lost;
#else
            QACTIVE_POST_FROM_ISR(&console,&burst_event,&woken,0);
#endif
        }
        portYIELD_FROM_ISR(woken);
        return; /* leave the product release pending until next tick */
    }
#elif SW_DIAG == 6 || SW_DIAG == 7
    if(spin_diag_take()) {
        BaseType_t woken=pdFALSE;
        for(unsigned i=0;i<2;++i) {
            QEvt *event;
#if SW_DIAG == 6
            Q_NEW_X_FROM_ISR(event,QEvt,0,Q_USER_SIG+12);
            if(!event) { ++spin_diag_alloc_failed; continue; }
#else
            event=Q_NEW_FROM_ISR(QEvt,Q_USER_SIG+12);
#endif
            QACTIVE_POST_FROM_ISR(&console,event,&woken,0);
        }
        portYIELD_FROM_ISR(woken);
        return;
    }
#endif
    BaseType_t woken=pdFALSE;
    QTIMEEVT_TICK_FROM_ISR(0,&woken,0);
    portYIELD_FROM_ISR(woken);
}
Q_NORETURN Q_onError(char const * const module, int_t const id) {
    /* The failed kernel cannot drain the normal buffered UART. */
    __disable_irq();
    char digits[12];
    unsigned count=0, number=(unsigned)id;
    do { digits[count++]=(char)('0'+number%10u); number/=10u; } while(number);
    const char *name=module; while(*name) { while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=(unsigned char)*name++; }
    while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=':';
    while(count) { while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR=(unsigned char)digits[--count]; }
    while(!(USART2->ISR&USART_ISR_TXE_TXFNF)) {} USART2->TDR='\n';
    while(!(USART2->ISR&USART_ISR_TC)) {}
    for (;;) {}
}



