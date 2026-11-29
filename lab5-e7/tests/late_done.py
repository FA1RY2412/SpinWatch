"""Exercise the E6 production reply handler with a simulated clock and UART."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
platform=root/'lab5-e6/firmware/Platform'
source=(platform/'rtos_runtime.c').read_text()
functions=source[source.index('void spin_timeout(void) {'):source.index('bool spin_writer_dispatch(')]
harness=r"""
#include "spinwatch_states.h"
#include "transaction.h"
#include "episode_log.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define SW_JOURNAL_PROGRESS_TIMEOUT
#define BUILD_REV "test"
static uint32_t clock_ms;
static uint32_t HAL_GetTick(void) {return clock_ms;}
static Transaction transaction;
static StoreState store_view;
static Watch watch;
static bool boot_report,gyro_ok,adc_ok;
static unsigned pending_count,pending_head,late_responses,adc_raw,first_adc_ms,discarded_on_retry;
static unsigned end_count, timeout_count, arms;
static int board_button(void){return 0;}
static void store_status(void){}
static void spin_arm_timeout_stub(unsigned ms){assert(ms==5);++arms;}
#define spin_arm_timeout spin_arm_timeout_stub
static void out(const char *fmt,...){
    if(!strcmp(fmt,"journal end\r\n")) ++end_count;
    if(strstr(fmt,"error store timeout")) ++timeout_count;
}
"""
test=r"""
int main(void){
    store_view.next=174;
    clock_ms=UINT32_MAX-2;
    uint32_t old=transaction_begin(&transaction,clock_ms,5);
    ReplyEvent done={.flags=END,.id=old,.state={.next=999}};
    clock_ms=2;
    spin_receive_reply(&done);
    assert(!transaction.active && late_responses==1 && timeout_count==1);
    assert(store_view.next==174 && end_count==0);
    uint32_t current=transaction_begin(&transaction,clock_ms,5);
    spin_receive_reply(&done);
    assert(transaction.active && late_responses==2 && transaction.started==2);
    assert(store_view.next==174 && end_count==0);
    done.id=current;done.flags=ROW;done.state.next=175;clock_ms=6;
    spin_receive_reply(&done);
    assert(transaction.active && transaction.started==6 && arms==1 && store_view.next==175);
    clock_ms=9;done.flags=END;spin_receive_reply(&done);
    assert(!transaction.active && end_count==1 && late_responses==2);
    spin_receive_reply(&done);
    assert(end_count==1 && late_responses==3);
    puts("PASS production spin_receive_reply: late DONE in idle, stale DONE during next operation, wraparound, valid progress and completion, duplicate DONE");
}
"""
qpc=root/'local/lab5/qpc-8.1.6'
with tempfile.TemporaryDirectory() as tmp:
    c=Path(tmp)/'reply.c'; exe=c.with_suffix('.exe')
    c.write_text(harness+functions+test)
    subprocess.run(['gcc','-std=c11','-Werror',*['-I'+str(p) for p in (platform,platform.parent/'App',platform.parent/'Devices',qpc/'ports/win32',qpc/'include')],str(c),'-o',str(exe)],check=True)
    result=subprocess.check_output([str(exe)],text=True)
    (root/'docs/evidence/lab5-e6/late-done.log').write_text(result)
    print(result,end='')

