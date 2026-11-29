#include "episode_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t disk[288][512], baseline[288][512];
static int bytes_left=-1, busy, fail_read, fail_ready;
static unsigned writes;
static int rd(void *ctx,uint32_t lba,uint8_t *b) {
    (void)ctx;assert(lba>=LOG_FIRST_LBA && lba<LOG_FIRST_LBA+2*LOG_SLOTS);
    static unsigned calls; if(++calls%3) return -1;
    if(fail_read)return false;
    memcpy(b,disk[lba],512);return true;
}
static int wr(void *ctx,uint32_t lba,const uint8_t *b) {
    (void)ctx;assert(lba>=LOG_FIRST_LBA && lba<LOG_FIRST_LBA+2*LOG_SLOTS);
    static unsigned calls; if(++calls%4) return -1;
    ++writes;
    if(bytes_left>=0) {
        unsigned n=bytes_left<512?(unsigned)bytes_left:512;
        memcpy(disk[lba],b,n);bytes_left-=(int)n;
        if(n<512)return false;
    } else memcpy(disk[lba],b,512);
    busy=2;return true;
}
static int ready(void *ctx) {(void)ctx;if(fail_ready)return -1;return busy-->0?0:1;}
static SectorIO io(void) {return (SectorIO){0,rd,wr,ready};}
static void boot(EpisodeLog *l) {
    episode_log_init(l,io());
    for(unsigned n=0;n<1600 && !episode_log_ready(l) && l->phase!=LOG_FAILED;n++) episode_log_step(l,n);
}
static void drain(EpisodeLog *l) {
    for(unsigned n=0;n<80 && l->phase!=LOG_FAILED && (l->count || l->phase!=LOG_IDLE);n++) episode_log_step(l,n);
    assert(l->phase==LOG_FAILED || (!l->count && l->phase==LOG_IDLE));
}
static Episode record(uint32_t id) {return (Episode){id,123,456,-180000,END_RETURN};}
int main(void) {
    assert(episode_crc((const uint8_t *)"123456789",9)==0xcbf43926u);
    memset(disk,255,sizeof(disk));EpisodeLog l;boot(&l);
    assert(l.phase==LOG_IDLE && l.sequence==1 && l.recovered_count==0);
    Episode e=record(7);assert(episode_log_enqueue(&l,&e));drain(&l);
    assert(l.committed==1 && l.sequence==2 && writes==2);
    boot(&l);assert(l.recovered_count==1 && l.max_session==7 && l.sequence==2);
    Episode recovered;uint32_t seq;
    int read;
    unsigned calls=0;
    do { read=episode_log_read(&l,0,&recovered,&seq); assert(++calls<=6); } while(read<0);
    assert(read==1 && seq==1 && recovered.peak_mdps==-180000);

    assert(recovered.session==7 && recovered.duration_ms==456 && recovered.reason==END_RETURN);
    puts("PASS journal pending read/write, reboot scan, dual-sector readback, signed peak and durable counter");
    return 0;
}
