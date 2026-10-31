#include "episode_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t disk[288][512], baseline[288][512];
static int bytes_left=-1, busy, fail_read, fail_ready;
static unsigned writes;
static bool rd(void *ctx,uint32_t lba,uint8_t *b) {
    (void)ctx;assert(lba>=LOG_FIRST_LBA && lba<LOG_FIRST_LBA+2*LOG_SLOTS);
    if(fail_read)return false;
    memcpy(b,disk[lba],512);return true;
}
static bool wr(void *ctx,uint32_t lba,const uint8_t *b) {
    (void)ctx;assert(lba>=LOG_FIRST_LBA && lba<LOG_FIRST_LBA+2*LOG_SLOTS);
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
    for(unsigned n=0;n<300 && !episode_log_ready(l) && l->phase!=LOG_FAILED;n++) episode_log_step(l,n);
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
    assert(episode_log_read(&l,0,&recovered,&seq) && seq==1 && recovered.peak_mdps==-180000);
    assert(recovered.session==7 && recovered.duration_ms==456 && recovered.reason==END_RETURN);
    memcpy(baseline,disk,sizeof(disk));
    /* A power cut after every possible prefix of the two 512-byte writes.
     * Reboot the actual journal parser; this is a byte-array host fault model. */
    for(int cut=0;cut<=1024;cut++) {
        memcpy(disk,baseline,sizeof(disk));bytes_left=-1;boot(&l);
        bytes_left=cut;e=record(8);assert(episode_log_enqueue(&l,&e));drain(&l);
        bytes_left=-1;boot(&l);
        assert(l.recovered_count==(cut==1024?2u:1u));
        assert(l.sequence==(cut==1024?3u:2u));
        assert(episode_log_read(&l,0,&recovered,&seq) && recovered.session==7);
    }
    memcpy(disk,baseline,sizeof(disk));boot(&l);
    /* Every single-bit corruption of a data or commit block must be rejected. */
    for(unsigned offset=0;offset<1024;offset++) {
        unsigned sector=LOG_FIRST_LBA+offset/512,byte=offset%512;
        for(unsigned bit=0;bit<8;bit++) {
            disk[sector][byte]^=(uint8_t)(1u<<bit);boot(&l);assert(l.recovered_count==0);
            disk[sector][byte]^=(uint8_t)(1u<<bit);
        }
    }
    boot(&l);for(unsigned n=0;n<LOG_QUEUE;n++)assert(episode_log_enqueue(&l,&e));
    assert(!episode_log_enqueue(&l,&e) && l.rejected==1);drain(&l);
    memset(disk,255,sizeof(disk));boot(&l);
    for(unsigned n=1;n<=LOG_SLOTS+5;n++) {e=record(n);assert(episode_log_enqueue(&l,&e));drain(&l);}
    assert(l.overwritten==5);boot(&l);
    assert(l.recovered_count==LOG_SLOTS && l.sequence==LOG_SLOTS+6 && l.max_session==LOG_SLOTS+5);
    /* Reuse a full slot; its old commit must not authenticate new data. */
    memcpy(baseline,disk,sizeof(disk));
    for(int cut=0;cut<1024;cut+=7) {
        memcpy(disk,baseline,sizeof(disk));boot(&l);bytes_left=cut;e=record(999);
        assert(episode_log_enqueue(&l,&e));drain(&l);bytes_left=-1;boot(&l);
        assert(l.max_session==LOG_SLOTS+5 && l.sequence==LOG_SLOTS+6);
    }
    fail_read=1;boot(&l);assert(l.phase==LOG_FAILED && l.errors==1);fail_read=0;boot(&l);
    e=record(1000);assert(episode_log_enqueue(&l,&e));fail_ready=1;drain(&l);
    assert(l.phase==LOG_FAILED && l.errors==1 && !l.committed);fail_ready=0;
    boot(&l);assert(l.phase==LOG_IDLE);
    assert(episode_log_enqueue(&l,&e));episode_log_step(&l,0);episode_log_step(&l,0);
    busy=10000;episode_log_step(&l,501);assert(l.phase==LOG_FAILED);
    puts("episode_log: CRC vector, 1025 torn-write prefixes, 8192 single-bit corruptions, full-slot reuse, queue rejection, read/program/busy failures and reboot passed (HOST MODEL)");
    return 0;
}
