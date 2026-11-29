#include <stddef.h>
#include "sd_spi.h"
enum { PENDING=-1, ERROR=0, DONE=1 };
static void cancel(void *ctx) {
    SDCard *s=ctx;
    s->abort_transfer();
    s->phase=s->cmd_phase=0;
    if(s->idle()) s->select(false);
}
static int failed(SDCard *s) { cancel(s); return ERROR; }

/* Each command starts with CS high and eight clocks. All CS changes follow
   an idle bus or a transfer confirmed complete on the wire. */
static int command(SDCard *s,uint8_t cmd,uint32_t arg) {
    int r;
    switch(s->cmd_phase) {
    case 0:
        if(!s->idle()) return PENDING;
        s->select(false);
        s->cmd_phase=1;
        /* fall through */
    case 1:
        r=s->transfer(NULL,NULL,1);
        if(r!=DONE) return r;
        s->select(true);
        s->cmd_phase=2;
        /* fall through */
    case 2:
        r=s->transfer(NULL,NULL,1);
        if(r!=DONE) return r;
        s->packet[0]=0x40|cmd;
        for(unsigned i=0;i<4;++i) s->packet[i+1]=(uint8_t)(arg>>(24-8*i));
        s->packet[5]=cmd==0?0x95:cmd==8?0x87:1;
        s->cmd_phase=3;
        /* fall through */
    case 3:
        r=s->transfer(s->packet,NULL,6);
        if(r!=DONE) return r;
        s->attempts=0;
        s->cmd_phase=4;
        /* fall through */
    default:
        r=s->transfer(NULL,&s->response,1);
        if(r!=DONE) return r;
        if(s->response&128) return ++s->attempts<16?PENDING:ERROR;
        s->cmd_phase=0;
        return DONE;
    }
}
static int finish(SDCard *s) {
    int r=s->transfer(NULL,NULL,1);
    if(r==PENDING) return r;
    s->phase=s->cmd_phase=0;
    return r==DONE && s->good;
}
static int release(SDCard *s,bool good) {
    s->good=good;
    s->phase=255;
    s->select(false);
    return finish(s);
}
int sd_spi_init_step(SDCard *s) {
    int r;
    switch(s->phase) {
    case 0:
        if(!s->idle()) return PENDING;
        s->initialized=s->high_capacity=false;
        s->select(false); s->fast(false); s->phase=1;
        /* fall through */
    case 1:
        r=s->transfer(NULL,NULL,10);
        break;
    case 2: case 3: case 5: case 6: case 7: case 9: {
        uint8_t cmd=s->phase==2?0:s->phase==3?8:s->phase==5?55:s->phase==6?41:s->phase==7?58:16;
        uint32_t arg=cmd==8?0x1aa:cmd==41?0x40000000:cmd==16?512:0;
        r=command(s,cmd,arg);
        if(r==DONE) {
            if(cmd==41 && s->response==1 && s->millis()-s->began<=1000u) {
                s->phase=5; return PENDING;
            }
            if(cmd==55 ? s->response>1 : s->response!=(cmd==0 || cmd==8)) return failed(s);
        }
        break;
    }
    case 4: case 8:
        r=s->transfer(NULL,s->packet,4);
        if(r==DONE) {
            if(s->phase==4) {
                if(s->packet[0] || s->packet[1] || s->packet[2]!=1 || s->packet[3]!=0xaa) return failed(s);
                s->began=s->millis();
            } else {
                if(!(s->packet[0]&128)) return failed(s);
                s->high_capacity=(s->packet[0]&64)!=0;
                if(s->high_capacity) ++s->phase;
            }
        }
        break;
    default:
        if(s->phase!=255) { s->select(false);s->phase=255;s->good=true; }
        r=finish(s);
        if(r==DONE) { s->fast(true);s->initialized=true; }
        return r;
    }
    if(r==ERROR) return failed(s);
    if(r==DONE) ++s->phase;
    return PENDING;
}
static int sector(SDCard *s,uint32_t lba,const uint8_t *tx,uint8_t *rx) {
    if(!s->initialized) return ERROR;
    int r;
    switch(s->phase) {
    case 0:
        r=command(s,tx?24:17,s->high_capacity?lba:lba*512u);
        if(r==DONE) {
            if(s->response) return failed(s);
            s->token_ms=s->millis();
            s->packet[0]=255;s->packet[1]=0xfe;
        }
        break;
    case 1:
        r=tx?s->transfer(s->packet,NULL,2):s->transfer(NULL,&s->response,1);
        if(!tx && r==DONE && s->response!=0xfe) {
            if(s->response==255 && s->millis()-s->token_ms<=100u) return PENDING;
            return failed(s);
        }
        break;
    case 2:
        /* IRQ advances the existing sector buffer, one byte per completion. */
        r=s->transfer(tx,rx,512);
        break;
    case 3:
        r=s->transfer(NULL,NULL,2);
        if(!tx && r==DONE) return release(s,true);
        break;
    case 4:
        r=s->transfer(NULL,&s->response,1);
        if(r==DONE) return release(s,(s->response&31)==5);
        break;
    default: return finish(s);
    }
    if(r==ERROR) return failed(s);
    if(r==DONE) ++s->phase;
    return PENDING;
}
static int read_sector(void *ctx,uint32_t lba,uint8_t *b) { return sector(ctx,lba,NULL,b); }
static int write_sector(void *ctx,uint32_t lba,const uint8_t *b) { return sector(ctx,lba,b,NULL); }
static int ready(void *ctx) {
    SDCard *s=ctx;
    int r;
    if(!s->initialized) return -1;
    switch(s->phase) {
    case 0:
        if(!s->idle()) return 0;
        s->select(true); s->phase=1;
        /* fall through */
    case 1:
        r=s->transfer(NULL,&s->response,1);
        if(r==DONE && !s->response) { s->select(false);s->phase=4;return 0; }
        break;
    case 2:
        r=command(s,13,0);
        if(r==DONE && s->response) r=ERROR;
        break;
    case 3:
        r=s->transfer(NULL,&s->response,1);
        if(r==DONE) {r=release(s,s->response==0);return r==PENDING?0:r==DONE?1:-1;}
        break;
    case 4:
        r=s->transfer(NULL,NULL,1);
        if(r==DONE) s->phase=0;
        if(r==ERROR) { cancel(s);return -1; }
        return 0;
    default: r=finish(s);return r==PENDING?0:r==DONE?1:-1;
    }
    if(r==ERROR) { cancel(s);return -1; }
    if(r==DONE) ++s->phase;
    return 0;
}
SectorIO sd_spi_sectors(SDCard *s) { return (SectorIO){s,read_sector,write_sector,ready,cancel}; }

