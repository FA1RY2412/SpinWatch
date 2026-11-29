#include "episode_log.h"
#include <string.h>
#define DATA_TAG 0x335a5753u
#define COMMIT_TAG 0x43455753u
static uint32_t get(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void put(uint8_t *p, uint32_t v) {
    for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i));
}
uint32_t episode_crc(const uint8_t *p, unsigned n) {
    uint32_t crc=~0u;
    while(n--) {
        crc^=*p++;
        for(unsigned i=0;i<8;i++) crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);
    }
    return ~crc;
}
static void encode(EpisodeLog *l) {
    const Episode *e=&l->queue[l->head];
    memset(l->block,0xff,sizeof(l->block));
    put(l->block,DATA_TAG); put(l->block+4,1); put(l->block+8,l->sequence);
    put(l->block+12,e->session); put(l->block+16,e->start_ms);
    put(l->block+20,e->duration_ms); put(l->block+24,(uint32_t)e->peak_mdps);
    put(l->block+28,e->reason);
    l->data_crc=episode_crc(l->block,508); put(l->block+508,l->data_crc);
}
static bool data_valid(const uint8_t *b) {
    return get(b)==DATA_TAG && get(b+4)==1 && get(b+8)!=0 &&
           get(b+28)<=END_STORE && get(b+508)==episode_crc(b,508);
}
static bool commit_valid(const EpisodeLog *l) {
    const uint8_t *b=l->block;
    return get(b)==COMMIT_TAG && get(b+4)==l->data_sequence &&
           get(b+8)==l->data_crc && get(b+12)==~l->data_sequence &&
           get(b+508)==episode_crc(b,508);
}
static void decode(EpisodeLog *l) {
    const uint8_t *b=l->block;
    l->recovered=(Episode){get(b+12),get(b+16),get(b+20),(int32_t)get(b+24),(EndReason)get(b+28)};
}
static void fail(EpisodeLog *l) { ++l->errors; l->phase=LOG_FAILED; }
int episode_log_read(EpisodeLog *l, unsigned slot, Episode *e, uint32_t *sequence) {
    if(l->phase!=LOG_IDLE || l->count || slot>=LOG_SLOTS) return 0;
    uint32_t lba=LOG_FIRST_LBA+2*slot;
    int result=l->io.read(l->io.context,lba+l->reading_commit,l->block);
    if(result<0) return -1;
    if(!l->reading_commit) {
        if(!result || !data_valid(l->block)) return 0;
        l->data_sequence=get(l->block+8); l->data_crc=get(l->block+508); decode(l);
        l->reading_commit=true;
        return -1;
    }
    l->reading_commit=false;
    if(!result || !commit_valid(l)) return 0;
    *e=l->recovered; *sequence=l->data_sequence; return 1;
}
void episode_log_init(EpisodeLog *l, SectorIO io) {
    memset(l,0,sizeof(*l)); l->io=io; l->sequence=1; l->phase=LOG_SCAN_DATA;
}
bool episode_log_ready(const EpisodeLog *l) {
    return l->phase>=LOG_IDLE && l->phase<LOG_FAILED;
}
bool episode_log_enqueue(EpisodeLog *l, const Episode *e) {
    if(l->phase==LOG_FAILED || l->count==LOG_QUEUE) { ++l->rejected; return false; }
    l->queue[(l->head+l->count)%LOG_QUEUE]=*e; ++l->count; return true;
}
static void next_scan(EpisodeLog *l) {
    if(++l->scan==LOG_SLOTS) l->phase=LOG_IDLE;
    else l->phase=LOG_SCAN_DATA;
}
void episode_log_step(EpisodeLog *l, uint32_t now) {
    uint32_t lba=LOG_FIRST_LBA+2*l->slot;
    int result;
    switch(l->phase) {
    case LOG_SCAN_DATA:
        result=l->io.read(l->io.context,LOG_FIRST_LBA+2*l->scan,l->block);
        if(result<0) break;
        if(!result) { fail(l); break; }
        if(data_valid(l->block)) {
            l->data_sequence=get(l->block+8); l->data_crc=get(l->block+508); decode(l);
            l->phase=LOG_SCAN_COMMIT;
        } else {
            /* Erased or all-zero image is empty; a recognizable broken header is corrupt. */
            if(get(l->block)==DATA_TAG) ++l->corrupt;
            next_scan(l);
        }
        break;
    case LOG_SCAN_COMMIT:
        result=l->io.read(l->io.context,LOG_FIRST_LBA+2*l->scan+1,l->block);
        if(result<0) break;
        if(!result) { fail(l); break; }
        if(commit_valid(l)) {
            ++l->recovered_count;
            if(l->recovered.session>l->max_session) l->max_session=l->recovered.session;
            if(l->data_sequence>=l->sequence) {
                if(l->data_sequence==UINT32_MAX) { fail(l); break; }
                l->sequence=l->data_sequence+1; l->slot=(l->scan+1)%LOG_SLOTS;
            }
        } else ++l->corrupt;
        next_scan(l); break;
    case LOG_IDLE:
        if(l->count) { encode(l); l->phase=LOG_DATA; }
        break;
    case LOG_DATA:
    case LOG_COMMIT: {
        bool commit=l->phase==LOG_COMMIT;
        result=l->io.write(l->io.context,lba+(commit?1u:0u),l->block);
        if(result<0) break;
        if(!result) { fail(l); break; }
        l->wait_ms=now; l->phase=commit?LOG_COMMIT_WAIT:LOG_DATA_WAIT; break;
    }
    case LOG_DATA_WAIT:
    case LOG_COMMIT_WAIT: {
        int ready=l->io.ready(l->io.context);
        if(ready<0 || (uint32_t)(now-l->wait_ms)>500u) fail(l);
        else if(ready) l->phase=l->phase==LOG_DATA_WAIT?LOG_DATA_CHECK:LOG_COMMIT_CHECK;
        break;
    }
    case LOG_DATA_CHECK:
        result=l->io.read(l->io.context,lba,l->block);
        if(result<0) break;
        if(!result || !data_valid(l->block) ||
           get(l->block+8)!=l->sequence || get(l->block+508)!=l->data_crc) { fail(l); break; }
        memset(l->block,0xff,sizeof(l->block));
        put(l->block,COMMIT_TAG); put(l->block+4,l->sequence);
        put(l->block+8,l->data_crc); put(l->block+12,~l->sequence);
        put(l->block+508,episode_crc(l->block,508)); l->phase=LOG_COMMIT; break;
    case LOG_COMMIT_CHECK:
        l->data_sequence=l->sequence;
        result=l->io.read(l->io.context,lba+1,l->block);
        if(result<0) break;
        if(!result || !commit_valid(l)) { fail(l); break; }
        ++l->committed;
        if(l->recovered_count==LOG_SLOTS) ++l->overwritten;
        else ++l->recovered_count;
        l->head=(l->head+1)%LOG_QUEUE; --l->count;
        l->slot=(l->slot+1)%LOG_SLOTS;
        if(l->sequence==UINT32_MAX) { fail(l); break; }
        ++l->sequence; l->phase=LOG_IDLE; break;
    case LOG_FAILED: break;
    }
}
