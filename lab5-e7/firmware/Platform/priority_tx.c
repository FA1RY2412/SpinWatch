#include "priority_tx.h"
#define MASK (PRIORITY_TX_CAPACITY-1u)
static size_t space(const PriorityTx *q,unsigned lane) {
    return (q->tail[lane]-q->head[lane]-1u)&MASK;
}
static void restore_delimiter(PriorityTx *q,unsigned lane) {
    uint8_t bit=(uint8_t)(1u<<lane);
    if((q->delimiter_mask&bit) && space(q,lane)) {
        q->bytes[lane][q->head[lane]]='\n';
        q->head[lane]=(q->head[lane]+1u)&MASK;
        q->delimiter_mask&=(uint8_t)~bit;
    }
}
void priority_tx_select(PriorityTx *q,bool bulk) { q->producer=bulk?1u:0u; }
bool priority_tx_enqueue(PriorityTx *q,uint8_t byte) {
    unsigned lane=q->producer;
    uint8_t bit=(uint8_t)(1u<<lane);
    if(q->discard_mask&bit) {
        if(byte=='\n') {
            q->discard_mask&=(uint8_t)~bit;
            q->delimiter_mask|=bit;
            restore_delimiter(q,lane);
        }
        return false;
    }
    restore_delimiter(q,lane);
    if(!space(q,lane)) {
        q->overflow=true;
        if(byte=='\n') q->delimiter_mask|=bit;
        else q->discard_mask|=bit;
        return false;
    }
    q->bytes[lane][q->head[lane]]=byte;
    q->head[lane]=(q->head[lane]+1u)&MASK;
    return true;
}
size_t priority_tx_begin(PriorityTx *q,const uint8_t **bytes) {
    if(q->in_flight) return 0;
    restore_delimiter(q,0); restore_delimiter(q,1);
    if(!q->active) {
        if(q->head[0]!=q->tail[0]) q->active=1;
        else if(q->head[1]!=q->tail[1]) q->active=2;
        else return 0;
    }
    unsigned lane=q->active-1u;
    size_t available=(q->head[lane]-q->tail[lane])&MASK;
    if(!available) return 0; /* formatter has not finished the active line */
    size_t count=available<sizeof(q->staged)?available:sizeof(q->staged);
    q->line_done=false;
    for(size_t i=0;i<count;i++) {
        q->staged[i]=q->bytes[lane][(q->tail[lane]+i)&MASK];
        if(q->staged[i]=='\n') { count=i+1u; q->line_done=true; break; }
    }
    q->flight_class=(uint8_t)lane;
    q->in_flight=(uint16_t)count;
    *bytes=q->staged;
    return count;
}
void priority_tx_complete(PriorityTx *q) {
    unsigned lane=q->flight_class;
    q->tail[lane]=(q->tail[lane]+q->in_flight)&MASK;
    q->in_flight=0;
    restore_delimiter(q,lane);
    if(q->line_done) q->active=0;
}
void priority_tx_cancel(PriorityTx *q) { q->in_flight=0; q->overflow=true; }
size_t priority_tx_free(const PriorityTx *q) {
    size_t high=space(q,0),bulk=space(q,1);
    return high<bulk?high:bulk; /* conservative reservation for either line */
}
