#include "priority_tx.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(PriorityTx *q,bool bulk,const char *text) {
    priority_tx_select(q,bulk);
    while(*text) assert(priority_tx_enqueue(q,(uint8_t)*text++));
}
static size_t consume(PriorityTx *q,char *out) {
    const uint8_t *span;
    size_t count=priority_tx_begin(q,&span);
    if(count) { memcpy(out,span,count); priority_tx_complete(q); }
    return count;
}
int main(void) {
    PriorityTx q={0}; char output[4096]={0}; size_t length=0;
    put(&q,true,"bulk-one\nbulk-two\n");
    length+=consume(&q,output+length); /* in the middle of bulk-one */
    put(&q,false,"status\n");
    while(priority_tx_free(&q)<1023u) {
        size_t n=consume(&q,output+length); assert(n); length+=n;
    }
    assert(!strcmp(output,"bulk-one\nstatus\nbulk-two\n"));
    /* Empty active queue must not let another producer split a partial line. */
    memset(output,0,sizeof(output)); length=0;
    put(&q,true,"partial"); length+=consume(&q,output);
    put(&q,false,"urgent\n"); assert(consume(&q,output+length)==0);
    put(&q,true,"-done\n");
    for(size_t n;(n=consume(&q,output+length))!=0;) length+=n;
    assert(!strcmp(output,"partial-done\nurgent\n"));
    /* Wrap both lanes repeatedly while checking staging ownership and no drop. */
    for(unsigned round=0;round<1000;round++) {
        char line[64]; snprintf(line,sizeof(line),"record-%u\n",round);
        put(&q,round&1u,line);
        const uint8_t *span; size_t n=priority_tx_begin(&q,&span);
        assert(n && n<=8 && priority_tx_begin(&q,&span)==0);
        char actual[64]={0}; memcpy(actual,span,n); priority_tx_complete(&q);
        size_t at=n;
        while((n=consume(&q,actual+at))!=0) at+=n;
        assert(!strcmp(actual,line));
    }
    priority_tx_select(&q,false);
    for(unsigned i=0;i<1023;i++) assert(priority_tx_enqueue(&q,'x'));
    assert(!priority_tx_enqueue(&q,'y') && q.overflow);
    assert(!priority_tx_enqueue(&q,'\n'));
    memset(output,0,sizeof(output)); length=0;
    for(size_t n;(n=consume(&q,output+length))!=0;) length+=n;
    assert(length==1024 && output[1023]=='\n' && q.active==0);
    put(&q,false,"recovered\n");
    memset(output,0,sizeof(output)); length=0;
    for(size_t n;(n=consume(&q,output+length))!=0;) length+=n;
    assert(!strcmp(output,"recovered\n"));
    /* Losing the newline itself also recovers at the next drained slot. */
    for(unsigned i=0;i<1023;i++) assert(priority_tx_enqueue(&q,'z'));
    assert(!priority_tx_enqueue(&q,'\n'));
    length=0;
    for(size_t n;(n=consume(&q,output+length))!=0;) length+=n;
    assert(length==1024 && q.active==0);
    puts("priority TX: line-boundary priority, partial lines, 1000 wraps, staged ownership and overflow/delimiter recovery passed");
}
