#ifndef SPINWATCH_EPISODE_LOG_H
#define SPINWATCH_EPISODE_LOG_H
#include "watch.h"
#include "sector_io.h"
#define LOG_SLOTS 128u
#define LOG_QUEUE 4u
#define LOG_FIRST_LBA 32u
typedef enum { LOG_SCAN_DATA, LOG_SCAN_COMMIT, LOG_IDLE, LOG_DATA,
               LOG_DATA_WAIT, LOG_DATA_CHECK, LOG_COMMIT, LOG_COMMIT_WAIT,
               LOG_COMMIT_CHECK, LOG_FAILED } LogPhase;
typedef struct {
    SectorIO io;
    uint8_t block[512];
    Episode queue[LOG_QUEUE];
    Episode recovered;
    uint32_t sequence, data_sequence, data_crc, max_session;
    uint32_t committed, corrupt, rejected, errors, wait_ms;
    uint32_t recovered_count, overwritten;
    unsigned scan, slot, head, count;
    LogPhase phase;
    bool reading_commit;
} EpisodeLog;
uint32_t episode_crc(const uint8_t *, unsigned);
void episode_log_init(EpisodeLog *, SectorIO);
bool episode_log_enqueue(EpisodeLog *, const Episode *);
/* One sector transaction or busy query per call. Recovery precedes writes. */
void episode_log_step(EpisodeLog *, uint32_t now_ms);
bool episode_log_ready(const EpisodeLog *);
int episode_log_read(EpisodeLog *, unsigned slot, Episode *, uint32_t *sequence);
#endif
