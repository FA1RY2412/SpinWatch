#include "i2c_session.h"
#include <assert.h>
#include <stdio.h>
typedef struct { int step, fail, ended; BusResult result; unsigned char bytes[8]; } Fake;
static BusResult next(Fake *f) { return ++f->step == f->fail ? BUS_NACK : BUS_OK; }
static BusResult start(void *p,uint8_t a,size_t n,bool read) { Fake *f=p; assert(a==0x68 && n && n<4); (void)read; return next(f); }
static BusResult send(void *p,uint8_t b) { Fake *f=p;f->bytes[f->step]=b;return next(f); }
static BusResult recv(void *p,uint8_t *b) { Fake *f=p;*b=0x42;return next(f); }
static BusResult stop(void *p) {return next(p);}
static void finish(void *p,BusResult r) {Fake *f=p;f->ended++;f->result=r;}
int main(void) {
 for(int fail=0;fail<=7;fail++) { Fake f={.fail=fail};I2cOperations o={&f,start,send,recv,stop,finish};uint8_t b[2];BusResult r=i2c_register_read(&o,0x68,0x47,b,2);assert(f.ended==1 && f.result==r);assert(r==(fail?BUS_NACK:BUS_OK));if(!fail) assert(b[0]==0x42 && b[1]==0x42); }
 Fake f={0};I2cOperations o={&f,start,send,recv,stop,finish};uint8_t b=3;assert(i2c_register_write(&o,0x68,0x1a,&b,1)==BUS_OK && f.ended==1);assert(i2c_register_write(&o,0x68,0,&b,0)==BUS_ERROR && f.ended==1);puts("i2c session sequencing and failure cleanup passed");
}
