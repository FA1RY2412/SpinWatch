#ifndef SPIN_TRANSACTION_H
#define SPIN_TRANSACTION_H
#include <stdbool.h>
#include <stdint.h>
typedef struct { uint32_t generation,started,limit; bool active; } Transaction;
static inline uint32_t transaction_begin(Transaction *t,uint32_t now,uint32_t limit) {
    if(t->active) return 0;
    if(++t->generation==0) ++t->generation;
    t->active=true; t->started=now; t->limit=limit;
    return t->generation;
}
static inline bool transaction_expire(Transaction *t,uint32_t now) {
    if(!t->active || (uint32_t)(now-t->started)<t->limit) return false;
    t->active=false; return true;
}
static inline bool transaction_accept(Transaction *t,uint32_t id,bool final) {
    if(!t->active || id!=t->generation) return false;
    if(final) t->active=false;
    return true;
}
#endif
