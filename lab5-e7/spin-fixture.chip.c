#include "wokwi-api.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    uint8_t reg[128], pointer;
    bool expecting;
    uint32_t profile;
    pin_t button, limit, clamp, cs_in, cs_out;
    uart_dev_t uart;
    uint8_t tx[2048], active[1024];
    unsigned head, tail, line_len, step, exports, statuses, costs, burst;
    bool transmitting, ready, started, fault_flood;
    uint32_t rtos;
    char line[256];
} SpinFixture;
static uint32_t ms_now(void) { return (uint32_t)(get_sim_nanos()/1000000u); }
static bool cs_failed(SpinFixture *s,uint32_t ms) {
    return s->profile==0 && ms>=239000u && ms<244000u;
}
static void cs_change(void *user,pin_t pin,uint32_t value) {
    SpinFixture *s=user; (void)pin;
    pin_write(s->cs_out,cs_failed(s,ms_now())?HIGH:value);
}
static bool connected(void *user,uint32_t address,bool read) {
    SpinFixture *s=user; (void)address;
    uint32_t ms=ms_now();
    if(s->profile==2 && ms<8000u) return false;
    if(s->profile==0 && ms>=225000u && ms<227000u) return false;
    s->expecting=!read; return true;
}
static bool write_byte(void *user,uint8_t byte) {
    SpinFixture *s=user;
    if(s->expecting) { s->pointer=byte&127u; s->expecting=false; }
    else { s->reg[s->pointer]=byte; s->pointer=(s->pointer+1u)&127u; }
    return true;
}
static int16_t gyro_value(SpinFixture *s,uint32_t ms) {
    if(s->profile==1 && ms>=15000u && (ms-15000u)%60000u<120u)
        return ((ms-15000u)/60000u)&1u?-19650:13100;
    if(s->profile==0) {
        if(ms>=75000u && ms<92500u && (ms-75000u)%250u<120u)
            return ((ms-75000u)/250u)&1u?-19650:13100;
        if(ms>=110000u && ms<190000u) {
            uint32_t phase=(ms-110000u)%5000u;
            if(phase>=2000u && phase<4000u && (phase-2000u)%250u<120u)
                return ((phase-2000u)/250u)&1u?-19650:13100;
        }
        if(ms>=196000u && ms<197000u) return ms<196500u?13100:-19650;
        if(ms>=203000u && ms<203500u) return 13100;
        if(ms>=215000u && ms<215500u) return 26200;
        if(ms>=240000u && ms<240500u) return 26200;
    }
    return 0;
}
static uint8_t read_byte(void *user) {
    SpinFixture *s=user;
    uint8_t value=s->reg[s->pointer];
    if(s->pointer==0x47 || s->pointer==0x48) {
        int16_t raw=gyro_value(s,ms_now());
        value=s->pointer==0x47?(uint8_t)((uint16_t)raw>>8):(uint8_t)raw;
    }
    s->pointer=(s->pointer+1u)&127u; return value;
}
static void queue_text(SpinFixture *s,const char *text) {
    while(*text && ((s->head+1u)&2047u)!=s->tail) {
        s->tx[s->head]=(uint8_t)*text++; s->head=(s->head+1u)&2047u;
    }
}
static void tx_done(void *user) { ((SpinFixture *)user)->transmitting=false; }
static void host_byte(void *user,uint8_t byte) {
    SpinFixture *s=user;
    unsigned next=(s->head+1u)&2047u;
    if(next!=s->tail) { s->tx[s->head]=byte; s->head=next; }
}
static void mcu_byte(void *user,uint8_t byte) {
    SpinFixture *s=user;
    if(byte=='\n') {
        s->line[s->line_len]=0;
        if(strstr(s->line,"SpinWatch build=") && strstr(s->line," ready ms=")) s->ready=true;
        s->line_len=0;
    } else if(s->line_len<sizeof(s->line)-1) s->line[s->line_len++]=(char)byte;
}
static void commands(SpinFixture *s,uint32_t ms) {
    if(!s->ready) return;
    if(s->profile==1 && !s->started) { s->started=true; queue_text(s,"start\n"); }
    if(s->profile==2 && ms>=10000u && !s->started) {
        s->started=true; queue_text(s,"selftest\nstart\n");
    }
    if(s->profile!=0) return;
    static const struct {uint32_t ms; const char *command;} actions[]={
        {5000,"stats reset\n"},{65000,"stats\n"},{70000,"start\n"},{95000,"stop\n"},{109000,"stats reset\n"},
        {191000,"stats\n"},{192000,"store\n"},{194000,"start\n"},{196700,"stop\n"},{198000,"start\n"},
        {201000,"status\n"},{205000,"stop\n"},{207000,"start\n"},
        {228000,"selftest\n"},{230000,"start\n"},{245000,"store retry\n"},
        {249000,"start\n"},{251000,"journal\n"},{258000,"selftest\n"},{260000,"start\n"},
        {265000,"stats\n"},{266000,"store\n"},
        {294000,"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"},
        {295000,"status\n"},{297000,"stats\n"}
    };
    while(s->step<sizeof(actions)/sizeof(actions[0]) && ms>=actions[s->step].ms)
        queue_text(s,actions[s->step++].command);
    while(s->exports<80 && ms>=110100u+s->exports*1000u) {
        queue_text(s,"export\n"); ++s->exports;
    }
    while(s->statuses<80 && ms>=110250u+s->statuses*1000u) { queue_text(s,"status\n"); ++s->statuses; }
    while(s->rtos && s->costs<30 && ms>=98000u+s->costs*300u) {
        queue_text(s,"cost\n"); ++s->costs;
    }
    while(s->burst<8 && ms>=270000u+s->burst*3000u) {
        for(unsigned i=0;i<(1u<<s->burst);i++) queue_text(s,"status\n");
        ++s->burst;
    }
    if(!s->fault_flood && ms>=255000u) {
        s->fault_flood=true;
        for(unsigned i=0;i<64;i++) queue_text(s,"status\n");
    }
}
static void update(void *user) {
    SpinFixture *s=user; uint32_t ms=ms_now();
    unsigned event=ms>=110000u?(ms-110000u)/1000u:0;
    uint32_t random=20261028u+event*1664525u+1013904223u;
    unsigned offset=120u+random%161u;
    unsigned phase=(ms-110000u)%1000u;
    bool button=s->profile==0 && ms>=110000u && ms<190000u &&
        (event%5u==0u || event%5u==4u) && phase>=offset && phase<offset+70u;
    pin_write(s->button,button?HIGH:LOW);
    pin_dac_write(s->limit,s->profile==0 && ms>=200000u?3.3f:0.f);
    bool clamp=s->profile==0 && ms>=255000u && ms<257000u;
    pin_mode(s->clamp,clamp?OUTPUT_LOW:INPUT);
    pin_write(s->cs_out,cs_failed(s,ms)?HIGH:pin_read(s->cs_in));
    commands(s,ms);
    if(!s->transmitting && s->head!=s->tail) {
        unsigned count=0;
        while(s->tail!=s->head && count<sizeof(s->active)) {
            s->active[count++]=s->tx[s->tail]; s->tail=(s->tail+1u)&2047u;
        }
        s->transmitting=true;
        if(!uart_write(s->uart,s->active,count)) s->transmitting=false;
    }
}
void chip_init(void) {
    SpinFixture *s=calloc(1,sizeof(*s));
    s->reg[0x75]=0x68;
    s->profile=attr_read(attr_init("profile",0));
    s->rtos=attr_read(attr_init("rtos",0));
    s->button=pin_init("BUTTON",OUTPUT_LOW);
    s->limit=pin_init("LIMIT",ANALOG);
    pin_dac_write(s->limit,0.f);
    s->clamp=pin_init("CLAMP",INPUT);
    s->cs_in=pin_init("CS_IN",INPUT_PULLUP);
    s->cs_out=pin_init("CS_OUT",OUTPUT_HIGH);
    pin_watch_config_t watch={.user_data=s,.edge=BOTH,.pin_change=cs_change};
    pin_watch(s->cs_in,&watch);
    i2c_config_t bus={.address=0x68,.sda=pin_init("SDA",INPUT_PULLUP),
        .scl=pin_init("SCL",INPUT_PULLUP),.connect=connected,.read=read_byte,.write=write_byte,.user_data=s};
    i2c_init(&bus);
    if(s->profile<3) {
        uart_config_t uart={.user_data=s,.rx=pin_init("UART_RX",INPUT),
            .tx=pin_init("UART_TX",OUTPUT_HIGH),.baud_rate=115200,
            .rx_data=mcu_byte,.write_done=tx_done};
        s->uart=uart_init(&uart);
        uart_config_t host={.user_data=s,.rx=pin_init("HOST_RX",INPUT),
            .tx=pin_init("HOST_UNUSED",OUTPUT_HIGH),.baud_rate=115200,.rx_data=host_byte};
        uart_init(&host);
    }
    timer_config_t config={.callback=update,.user_data=s};
    if(s->profile<3) timer_start(timer_init(&config),s->profile==0?1000:10000,true);
}
