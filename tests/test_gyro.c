#include "gyro_z.h"
#include <assert.h>
#include <stdio.h>
static unsigned calls, fail_at;static BusResult failure;static uint8_t id=0x68;
static BusResult read_bus(void *ctx,uint8_t addr,uint8_t reg,uint8_t *buf,size_t n) {
    (void)ctx;assert(addr==0x68);++calls;
    if(calls==fail_at)return failure;
    if(reg==0x75){assert(n==1);*buf=id;}
    else {assert(reg==0x47&&n==2);buf[0]=0xcc;buf[1]=0xd4;}
    return BUS_OK;
}
static BusResult write_bus(void *ctx,uint8_t addr,uint8_t reg,const uint8_t *data,size_t n) {
    (void)ctx;assert(addr==0x68&&n==1);
    const uint8_t regs[]={0,0,0x6b,0x19,0x1a,0x1b};
    const uint8_t values[]={0,0,1,9,3,0};++calls;
    assert(calls<=5 && reg==regs[calls] && *data==values[calls]);
    return calls==fail_at ? failure:BUS_OK;
}
int main(void){
    GyroZ g={{0,read_bus,write_bus},0x68};int32_t value=42;
    assert(gyro_z_decode((uint8_t[]){0,0})==0);
    assert(gyro_z_decode((uint8_t[]){0x33,0x2c})==100000);
    assert(gyro_z_decode((uint8_t[]){0xcc,0xd4})==-100000);
    assert(gyro_z_decode((uint8_t[]){0x80,0})==-250137);
    assert(gyro_z_decode((uint8_t[]){0x7f,0xff})==250129);
    calls=0;assert(gyro_z_init(&g)==BUS_OK&&calls==5);
    for(unsigned f=1;f<=5;f++)for(unsigned error=BUS_NACK;error<=BUS_ERROR;error++){
        calls=0;fail_at=f;failure=(BusResult)error;assert(gyro_z_init(&g)==failure&&calls==f);
    }
    calls=0;fail_at=0;id=0;assert(gyro_z_init(&g)==BUS_ERROR&&calls==1);id=0x68;
    calls=0;assert(gyro_z_read(&g,&value)==BUS_OK&&value==-100000);
    for(unsigned error=BUS_NACK;error<=BUS_ERROR;error++){
        calls=0;fail_at=1;failure=(BusResult)error;value=42;
        assert(gyro_z_read(&g,&value)==failure&&value==42);
    }
    puts("gyro: signed conversion, register order, all bus failures and bad ID passed");return 0;
}
