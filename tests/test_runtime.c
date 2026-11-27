#include "board.h"
#include "runtime.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static uint32_t now;static char output[65536];static unsigned used;
static char input[1024];static unsigned input_at;static bool pressed,led,rx_loss,tx_loss,adc_valid=true;
static unsigned tx_free=2047;
static uint16_t raw_adc;static int16_t raw_speed;static uint8_t address=0x68;
uint32_t HAL_GetTick(void){return now;}
int runtime_test_printf(const char *format,...){
    va_list args;va_start(args,format);int n=vsnprintf(output+used,sizeof(output)-used,format,args);va_end(args);
    assert(n>=0 && used+(unsigned)n<sizeof(output));used+=(unsigned)n;return n;
}
static BusResult rd(void *ctx,uint8_t addr,uint8_t reg,uint8_t *data,size_t size){
    (void)ctx;if(addr!=address)return BUS_NACK;
    if(reg==0x75){assert(size==1);*data=0x68;}
    else {assert(reg==0x47&&size==2);data[0]=(uint16_t)raw_speed>>8;data[1]=(uint8_t)raw_speed;}
    return BUS_OK;
}
static BusResult wr(void *ctx,uint8_t addr,uint8_t reg,const uint8_t *data,size_t size){
    (void)ctx;(void)reg;(void)data;assert(size==1);return addr==address?BUS_OK:BUS_NACK;
}
void board_init(void){}
SensorBus board_sensor_bus(void){return (SensorBus){0,rd,wr};}
bool board_read_limit(uint16_t *p){*p=raw_adc;return adc_valid;}
bool board_button(void){return pressed;}
void board_led(bool v){led=v;}
int board_get_char(void){return input[input_at] ? input[input_at++]:-1;}
bool board_rx_overflow(void){bool v=rx_loss;rx_loss=false;return v;}
bool board_tx_overflow(void){bool v=tx_loss;tx_loss=false;return v;}
unsigned board_tx_free(void){return tx_free;}
int board_put_char(int c){return c;}
static void run(unsigned ms){for(unsigned i=0;i<ms;i++){++now;runtime_poll();}}
static void send(const char *s){strcpy(input,s);input_at=0;run((unsigned)strlen(s)/32+1);}
int main(void){
    runtime_init();assert(strstr(output,"SpinWatch build="));assert(!led);
    send("start\nstart\n");run(1010);assert(strstr(output,"value=observing"));assert(strstr(output,"error start state"));
    raw_adc=4095;raw_speed=13100;run(40);assert(led);
    raw_speed=-19650;run(10);send("status\n");send("stop\nexport\n");run(10);
    assert(!led && strstr(output,"peak_mdps=-150000"));
    assert(strstr(output,"session id=1")&&strstr(output,"export end"));
    assert(strstr(output,"adc=4095 adc_ok=1 gyro_ok=1 limit=30000"));
    tx_free=0;send("export\nexport\n");assert(strstr(output,"error export busy"));
    send("start\n");raw_speed=0;run(1010);send("stop\n");
    unsigned snapshot_output=used;tx_free=2047;run(10);
    assert(strstr(output+snapshot_output,"session id=1"));
    assert(!strstr(output+snapshot_output,"session id=2"));
    send("status\nunknown\nselftest\nimuaddr 0x69\nstart\n");
    assert(strstr(output,"probe address=0x69 bus=1")&&strstr(output,"error start device"));
    send("imuaddr 0x68\nstart\nstop\nstop\n");assert(strstr(output,"error stop state"));
    raw_speed=0;pressed=true;run(32);pressed=false;run(32);run(1001);
    assert(strstr(output,"limit_mdps=180000"));
    rx_loss=true;run(1);send("ignored\nstatus\n");assert(strstr(output,"error rx_overflow"));
    char long_line[100];memset(long_line,'x',98);long_line[98]='\n';long_line[99]=0;
    send(long_line);send("status\n");assert(strstr(output,"error line_overflow"));
    tx_loss=true;run(1);send("status\n");assert(strstr(output,"tx=1"));
    adc_valid=false;send("start\nselftest\n");run(60);adc_valid=true;
    puts("runtime: command parsing, start/stop, GPIO debounce, frozen ADC, signed history export, NACK recovery, RX/TX errors passed");
    return 0;
}
