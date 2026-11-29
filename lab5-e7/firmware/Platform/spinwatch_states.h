#ifndef SPINWATCH_STATES_H
#define SPINWATCH_STATES_H
#include "qp_port.h"
#include "watch.h"
enum { RELEASE_SIG=Q_USER_SIG, INPUT_READY_SIG, STORE_SIG, RESPONSE_SIG, DEADLINE_SIG };
typedef struct { QEvt super; uint32_t timestamp; uint8_t count,bytes[32]; bool overflow; } InputEvent;
typedef struct { QEvt super; uint32_t id; Episode episode; uint8_t command; bool offer, can_print; } StoreEvent;
typedef struct {
    uint32_t next,recovered,durable,corrupt,rejected,errors,overwritten,max_session,faults;
    uint8_t pending,phase;
    bool ready;
} StoreState;
enum { BEGIN=1, ROW=2, END=4, BUSY=8, RETRIED=16, FAILED=32 };
typedef struct {
    QEvt super;
    StoreState state;
    Episode row;
    uint32_t id,seq,detail;
    unsigned flags,lost;
    bool accepted;
} ReplyEvent;
extern QActive console,control,writer;
void spin_console_receive(InputEvent *);
void spin_control_dispatch(InputEvent const *);
bool spin_control_faulted(void);
void spin_make_request(StoreEvent *);
bool spin_writer_dispatch(StoreEvent const *, ReplyEvent *, bool streaming);
void spin_receive_reply(ReplyEvent const *);
void spin_timeout(void);
void spin_arm_timeout(unsigned);
void spin_schedule_release(void);
void spin_construct(void);
void spin_begin(void);
#endif
