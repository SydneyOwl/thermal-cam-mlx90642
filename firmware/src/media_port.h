#pragma once
#include "archive.h"

enum { MEDIA_FRAME_QUEUE_DEPTH=16 };

// A job transfers the scratch buffers to the storage worker until the result is collected.
typedef struct {
    int cmd;
    bool video, seek, reverse, save_thm, while_playing;
    unsigned index, length;
    uint32_t target, delay, duration, start;
    unsigned id, free_mb, recovered;
    album_t album;
    trend_t trend;
    trend_source_t trend_source;
    point_comparison_t comparison;
    bool mounted, ok, preview;
    const char *message;
} media_job_t;

// service_frames returns whether an open recording needs periodic service.
bool media_port_start(void (*work)(media_job_t *),bool (*service_frames)(void));
bool media_port_submit(const media_job_t *job);
bool media_port_collect(media_job_t *job,uint32_t now);
uint32_t media_port_now(void);

bool media_port_mount(void);
bool media_port_format(void);
bool media_port_unmount(void);
bool media_port_mounted(void);
bool media_port_card_ready(void);
bool media_port_free_bytes(uint64_t *available);
void *media_port_realloc(void *ptr,size_t size);

// The caller owns the storage until the producer has stopped and the queue is closed.
bool media_port_open_frames(sample_t *storage);
unsigned media_port_frame_count(void);
void media_port_close_frames(void);
bool media_port_put_frame(const sample_t *frame);
bool media_port_get_frame(sample_t *frame);
void media_port_lock_capture(void);
void media_port_unlock_capture(void);
void media_port_wait_capture(void);

void media_port_log_recovery(unsigned id);
void media_port_log_recording(unsigned written,unsigned dropped,unsigned failures);
