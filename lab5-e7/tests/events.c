#include "spinwatch_states.h"
#include "transaction.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static QActive *target;
static QEvt const *posted;
static unsigned completed,timeout_count;
static bool fault, overflow, streaming;
static unsigned expected_count = 7;
static char const *chunk = "status\n";
static Transaction tx;
QEvt *QF_newX_(uint_fast16_t size,uint_fast16_t margin,enum_t sig) {
    (void)margin; QEvt *e=calloc(1,size); assert(e);e->sig=sig;return e;
}
bool QActive_post_(QActive * const me,QEvt const * const e,uint_fast16_t margin,void const * const sender) {
    (void)margin;(void)sender;assert(!target);target=me;posted=e;return true;
}
void QActive_ctor(QActive * const me,QStateHandler const init){QHsm_ctor((QHsm *)me,init);}
void QF_enterCriticalSection_(void){}
void QF_leaveCriticalSection_(void){}
Q_NORETURN Q_onError(char const * const m,int_t id){fprintf(stderr,"%s %d",m,id);abort();}
void spin_console_receive(InputEvent *e){e->count=strlen(chunk);memcpy(e->bytes,chunk,e->count);e->timestamp=113;e->overflow=overflow;}
void spin_control_dispatch(InputEvent const *e){
    assert(e->timestamp==113 && e->count==expected_count);
    if (expected_count==1) assert(e->bytes[0]=='\n');
    if (expected_count==7) assert(!memcmp(e->bytes,"status\n",7));
}
bool spin_control_faulted(void){return fault;}
void spin_make_request(StoreEvent *e){e->id=tx.generation;e->command=1;e->offer=true;e->episode.peak_mdps=-92000;}
bool spin_writer_dispatch(StoreEvent const *in,ReplyEvent *r,bool was_streaming){
    assert(was_streaming==streaming);streaming=!streaming;
    assert(in->offer && in->episode.peak_mdps==-92000);
    r->id=in->id;r->flags=END;r->state.next=175;return streaming;
}
void spin_receive_reply(ReplyEvent const *e){assert(e->state.next==175);if(transaction_accept(&tx,e->id,true))++completed;}
void spin_schedule_release(void){}
void spin_timeout(void){assert(transaction_expire(&tx,8));++timeout_count;}
static void deliver(QActive *expected) {
    assert(target==expected);QEvt const *e=posted;target=NULL;
    QASM_DISPATCH(expected,e,0);
}
int main(void) {
    spin_construct();QASM_INIT(&console,0,0);QASM_INIT(&control,0,0);QASM_INIT(&writer,0,0);
    QEvt const release=QEVT_INITIALIZER(RELEASE_SIG),deadline=QEVT_INITIALIZER(DEADLINE_SIG);
    assert(transaction_begin(&tx,UINT32_MAX-10,18)==1);
    QASM_DISPATCH(&console,&release,0);deliver(&control);deliver(&writer);
    assert(!transaction_expire(&tx,6));QASM_DISPATCH(&control,&deadline,0);
    assert(transaction_begin(&tx,9,18)==2);
    deliver(&control);assert(completed==0 && tx.active);
    fault=true;QASM_DISPATCH(&console,&release,0);deliver(&control);deliver(&writer);deliver(&control);
    assert(completed==1 && !tx.active && timeout_count==1);
    assert(!transaction_accept(&tx,2,true));
    QStateHandler initial_console=QHsm_state((QHsm *)&console);
    QStateHandler initial_writer=QHsm_state((QHsm *)&writer);
    QStateHandler failed_control=QHsm_state((QHsm *)&control);
    chunk="bad";overflow=true;expected_count=0;fault=false;
    QASM_DISPATCH(&console,&release,0);deliver(&control);deliver(&writer);deliver(&control);
    assert(QHsm_state((QHsm *)&console)!=initial_console);
    assert(QHsm_state((QHsm *)&writer)!=initial_writer);
    assert(QHsm_state((QHsm *)&control)!=failed_control);
    chunk="rest\n";overflow=false;expected_count=1;
    QASM_DISPATCH(&console,&release,0);deliver(&control);deliver(&writer);deliver(&control);
    assert(QHsm_state((QHsm *)&console)==initial_console);
    assert(QHsm_state((QHsm *)&writer)==initial_writer);
    puts("PASS three interacting QP machines; discard/resync, journal entry/exit, fault recovery; stale and duplicate DONE");
}
