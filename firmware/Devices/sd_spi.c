#include "sd_spi.h"
static uint8_t x(SDCard *s, uint8_t v) { return s->exchange(v); }
static void release(SDCard *s) { s->select(false); (void)x(s,255); }
static uint8_t command(SDCard *s, uint8_t cmd, uint32_t arg) {
    release(s); s->select(true); (void)x(s,255);
    (void)x(s,0x40u|cmd);
    for(int n=24;n>=0;n-=8) (void)x(s,(uint8_t)(arg>>n));
    (void)x(s,cmd==0?0x95:cmd==8?0x87:1);
    for(unsigned n=0;n<16;n++) { uint8_t r=x(s,255); if(!(r&128)) return r; }
    return 255;
}
bool sd_spi_init(SDCard *s) {
    s->initialized=false; s->high_capacity=false; s->fast(false);
    release(s); for(unsigned n=0;n<10;n++) (void)x(s,255);
    if(command(s,0,0)!=1) { release(s); return false; }
    if(command(s,8,0x1aa)!=1) { release(s); return false; }
    uint32_t echo=0;
    for(unsigned n=0;n<4;n++) echo=(echo<<8)|x(s,255);
    if(echo!=0x1aa) { release(s); return false; }
    uint32_t began=s->millis(); uint8_t response;
    do {
        response=command(s,55,0);
        if(response>1) { release(s); return false; }
        response=command(s,41,0x40000000);
        if(response>1) { release(s); return false; }
        if((uint32_t)(s->millis()-began)>1000u) { release(s); return false; }
    } while(response);
    if(command(s,58,0)!=0) { release(s); return false; }
    uint8_t ocr=x(s,255); s->high_capacity=(ocr&64)!=0;
    for(unsigned n=0;n<3;n++) (void)x(s,255);
    if(!(ocr&128)) { release(s); return false; }
    if(!s->high_capacity && command(s,16,512)!=0) { release(s); return false; }
    release(s); s->fast(true); s->initialized=true; return true;
}
static bool read_sector(void *ctx, uint32_t lba, uint8_t b[512]) {
    SDCard *s=ctx; if(!s->initialized) return false;
    if(command(s,17,s->high_capacity?lba:lba*512u)!=0) { release(s); return false; }
    uint32_t began=s->millis(); uint8_t token;
    do {
        token=x(s,255);
        if(token!=255 && token!=0xfe) { release(s); return false; }
        if((uint32_t)(s->millis()-began)>100u) { release(s); return false; }
    } while(token!=0xfe);
    for(unsigned n=0;n<512;n++) b[n]=x(s,255);
    (void)x(s,255); (void)x(s,255); release(s); return true;
}
static bool write_sector(void *ctx, uint32_t lba, const uint8_t b[512]) {
    SDCard *s=ctx; if(!s->initialized) return false;
    if(command(s,24,s->high_capacity?lba:lba*512u)!=0) { release(s); return false; }
    (void)x(s,255); (void)x(s,0xfe);
    for(unsigned n=0;n<512;n++) (void)x(s,b[n]);
    (void)x(s,255); (void)x(s,255);
    uint8_t result=x(s,255); release(s);
    return (result&31u)==5u;
}
static int ready(void *ctx) {
    SDCard *s=ctx; if(!s->initialized) return -1;
    s->select(true); uint8_t r=x(s,255); release(s);
    if(!r) return 0;
    /* CMD13 checks post-program errors, not just the data-accepted token. */
    if(command(s,13,0)!=0) { release(s); return -1; }
    r=x(s,255); release(s); return r? -1:1;
}
SectorIO sd_spi_sectors(SDCard *s) { return (SectorIO){s,read_sector,write_sector,ready}; }
