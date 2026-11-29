#include "sd_spi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t media[512],reply[520],packet[6];
static unsigned available,pos,packet_n,write_n;
static bool selected,fast_mode,hc=true,writing;
static int fail_command=-1;static bool bad_echo,wait_init,bad_token,bad_write,bad_status;
static uint32_t ticks,last_lba;static unsigned commands[64];
static void respond(unsigned cmd,uint32_t arg) {
    ++commands[cmd];pos=0;available=1;reply[0]=0;
    if((int)cmd==fail_command) {reply[0]=4;return;}
    switch(cmd) {
    case 0:reply[0]=1;break;
    case 8:reply[0]=1;reply[1]=reply[2]=0;reply[3]=1;reply[4]=bad_echo?0:0xaa;available=5;break;
    case 55:reply[0]=1;break;
    case 41:assert(arg==0x40000000);reply[0]=wait_init?1:0;break;
    case 58:reply[1]=hc?0xc0:0x80;reply[2]=reply[3]=reply[4]=0;available=5;break;
    case 16:assert(arg==512);break;
    case 17:
        last_lba=arg;reply[1]=bad_token?0x0b:0xfe;memcpy(reply+2,media,512);
        reply[514]=reply[515]=255;available=516;break;
    case 24:last_lba=arg;writing=true;write_n=0;break;
    case 13:reply[1]=bad_status?1:0;available=2;break;
    default:assert(!"unexpected SD command");
    }
}
static uint8_t exchange(uint8_t tx) {
    ++ticks;
    if(!selected)return 255;
    if(pos<available)return reply[pos++];
    if(writing) {
        if(!write_n) {if(tx==0xfe)++write_n;return 255;}
        if(write_n<=512)media[write_n-1]=tx;
        if(++write_n==515) {writing=false;pos=0;available=1;reply[0]=bad_write?0x0b:5;}
        return 255;
    }
    if(!packet_n && (tx&0xc0)!=0x40)return 255;
    packet[packet_n++]=tx;
    if(packet_n==6) {
        uint32_t arg=(uint32_t)packet[1]<<24|(uint32_t)packet[2]<<16|(uint32_t)packet[3]<<8|packet[4];
        unsigned cmd=packet[0]&63;
        if(cmd==0)assert(packet[5]==0x95);
        if(cmd==8)assert(packet[5]==0x87);
        packet_n=0;respond(cmd,arg);
    }
    return 255;
}
static void select_card(bool v) {selected=v;if(!v){pos=available=packet_n=0;writing=false;}}
static void fast(bool v) {fast_mode=v;}
static uint32_t millis(void) {return ticks;}
static bool wire_busy, aborted;
static unsigned delay_count;
static int transfer(const uint8_t *tx,uint8_t *rx,unsigned count) {
    if(!wire_busy) { wire_busy=true; delay_count=2; return -1; }
    if(--delay_count) return -1;
    for(unsigned i=0;i<count;++i) {
        uint8_t v=exchange(tx?tx[i]:255);
        if(rx) rx[i]=v;
    }
    wire_busy=false;
    return 1;
}
static void abort_transfer(void) { aborted=true; }
static bool idle(void) {
    if(aborted && wire_busy) { wire_busy=false; return false; }
    aborted=false; return !wire_busy;
}
static void checked_select(bool active) { assert(!wire_busy); select_card(active); }
static SDCard card(void) {return (SDCard){.transfer=transfer,.abort_transfer=abort_transfer,
    .idle=idle,.select=checked_select,.fast=fast,.millis=millis};}
static int check_ready(SectorIO *io) {
    int result;unsigned n=0;
    do {result=io->ready(io->context);assert(++n<80);}while(!result);
    return result;
}
static bool initialize(SDCard *s) {
    int result;
    unsigned attempts=0;
    do {
        assert(++attempts<2048);
        result=sd_spi_init_step(s);
    } while(result<0);
    return result==1;
}
static int sector(SectorIO *io, uint32_t lba, uint8_t *data, bool write) {
    int result;
    unsigned calls=0;
    do {
        uint32_t before=ticks;
        result=write ? io->write(io->context,lba,data) : io->read(io->context,lba,data);
        assert(ticks-before<=512);
        assert(++calls<120);
    } while(result<0);
    if(result==1) assert(calls>=8);
    return result;
}
int main(void) {
    SDCard s=card();memset(media,0xa5,sizeof(media));assert(initialize(&s));
    assert(s.high_capacity && fast_mode && commands[0]==1 && commands[8]==1);
    SectorIO io=sd_spi_sectors(&s);uint8_t b[512];
    assert(sector(&io,42,b,false) && b[0]==0xa5 && last_lba==42);
    memset(b,0x3c,sizeof(b));assert(sector(&io,43,b,true));assert(check_ready(&io)==1);
    assert(last_lba==43 && !memcmp(media,b,512));
    assert(io.read(io.context,42,b)==-1);
    io.cancel(io.context);
    assert(sector(&io,43,b,false)==1);
    bad_token=true;assert(!sector(&io,42,b,false));bad_token=false;
    bad_write=true;assert(!sector(&io,42,b,true));bad_write=false;
    bad_status=true;assert(check_ready(&io)<0);bad_status=false;
    hc=false;s=card();assert(initialize(&s) && !s.high_capacity && commands[16]);
    io=sd_spi_sectors(&s);assert(sector(&io,42,b,false) && last_lba==42*512);
    for(unsigned n=0;n<6;n++) {
        static const int failures[]={0,8,55,41,58,16};fail_command=failures[n];s=card();
        assert(!initialize(&s) && !s.initialized && !selected);
    }
    fail_command=-1;bad_echo=true;s=card();assert(!initialize(&s));bad_echo=false;
    wait_init=true;s=card();assert(!initialize(&s));wait_init=false;
    io=sd_spi_sectors(&s);assert(!sector(&io,42,b,false));
    puts("sd_spi: byte protocol SDHC/SDSC, address units, read/write, CMD13, rejected commands/tokens and init timeout passed (HOST EMULATOR)");
    return 0;
}

