#include "spinwatch_states.h"
QActive console, control, writer;
static QState receive(QActive * const me, QEvt const * const e);
static QState discard(QActive * const me, QEvt const * const e);

static QState input_release(QActive * const me, QEvt const * const e, bool discarding) {
    if (e->sig != RELEASE_SIG) return Q_SUPER(&QHsm_top);
    static InputEvent packet = {.super=QEVT_INITIALIZER(INPUT_READY_SIG)};
    spin_console_receive(&packet);
    bool resync = discarding || packet.overflow;
    bool newline = packet.count && packet.bytes[packet.count - 1] == '\n';
    if (resync) {
        /* Deliver the delimiter to reset Control's partial line. */
        packet.count = newline ? 1 : 0;
        if (newline) packet.bytes[0] = '\n';
    }
    QACTIVE_POST(&control, &packet.super, me);
    if (resync && !newline && !discarding) return Q_TRAN(&discard);
    if (discarding && newline) return Q_TRAN(&receive);
    return Q_HANDLED();
}
static QState receive(QActive * const me, QEvt const * const e) {
    return input_release(me, e, false);
}
static QState discard(QActive * const me, QEvt const * const e) {
    return input_release(me, e, true);
}

static QState healthy(QActive * const me, QEvt const * const e);
static QState faulted(QActive * const me, QEvt const * const e);
static QState supervising(QActive * const me, QEvt const * const e) {
    if(e->sig==RESPONSE_SIG) {
        spin_receive_reply((ReplyEvent const *)e);
        spin_schedule_release();
        return Q_HANDLED();
    }
    if(e->sig==DEADLINE_SIG) {
        spin_timeout();
        return Q_HANDLED();
    }
    if (e->sig == INPUT_READY_SIG) {
#if SW_DIAG == 9
        extern bool spin_diag_take(void);
        static bool hog;
        if(spin_diag_take()) hog=true;
        if(hog) {
            QACTIVE_POST(me,e,me);
            return Q_HANDLED();
        }
#endif
        spin_control_dispatch((InputEvent const *)e);
        /* Only Control writes this slot. Writer acknowledges consumption
         * with RESPONSE before another RX release can produce a request. */
        static StoreEvent packet={.super=QEVT_INITIALIZER(STORE_SIG)};
        StoreEvent *request=&packet;
        spin_make_request(request);
        QACTIVE_POST(&writer, &request->super, me);
        if (spin_control_faulted()) {
            if (QHsm_childState((QHsm *)me,Q_STATE_CAST(&supervising)) != Q_STATE_CAST(&faulted)) return Q_TRAN(&faulted);
        } else if (QHsm_childState((QHsm *)me,Q_STATE_CAST(&supervising)) != Q_STATE_CAST(&healthy)) return Q_TRAN(&healthy);
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}
static QState healthy(QActive * const me, QEvt const * const e) {
    (void)e; return Q_SUPER(&supervising);
}
static QState faulted(QActive * const me, QEvt const * const e) {
    (void)e; return Q_SUPER(&supervising);
}
static QState persist(QActive * const me, QEvt const * const e);
static QState journal(QActive * const me, QEvt const * const e);

static QState writer_step(QActive * const me, QEvt const * const e, bool streaming) {
    if (e->sig != STORE_SIG) return Q_SUPER(&QHsm_top);
    static ReplyEvent reply = {.super=QEVT_INITIALIZER(RESPONSE_SIG)};
    bool next = spin_writer_dispatch((StoreEvent const *)e, &reply, streaming);
    QACTIVE_POST(&control, &reply.super, me);
    if (next && !streaming) return Q_TRAN(&journal);
    if (!next && streaming) return Q_TRAN(&persist);
    return Q_HANDLED();
}
static QState persist(QActive * const me, QEvt const * const e) {
    return writer_step(me, e, false);
}
static QState journal(QActive * const me, QEvt const * const e) {
    return writer_step(me, e, true);
}
static QState console_init(QActive * const me, QEvt const * const e) {
    (void)e; return Q_TRAN(&receive);
}
static QState control_init(QActive * const me, QEvt const * const e) {
    (void)e; return Q_TRAN(&healthy);
}
static QState writer_init(QActive * const me, QEvt const * const e) {
    (void)e; return Q_TRAN(&persist);
}
void spin_construct(void) {
    QActive_ctor(&console,Q_STATE_CAST(&console_init));
    QActive_ctor(&control,Q_STATE_CAST(&control_init));
    QActive_ctor(&writer,Q_STATE_CAST(&writer_init));
}

void spin_begin(void) {
    static StoreEvent const initial={.super=QEVT_INITIALIZER(STORE_SIG)};
    QACTIVE_POST(&writer,&initial.super,0);
}
