#include "media_port.h"
#include "card.h"
#include <stdlib.h>

static void (*run_job)(media_job_t *);
static bool (*service_frames)(void);
static media_job_t queued_job;
static bool job_pending, card_mounted;
static uint32_t now_ms;
static uint32_t check_delay, check_started;
static bool remove_during_check;
static sample_t *frames;
static unsigned frame_head, frame_count;

// Optional one-shot timing fault for the virtual card only.
__attribute__((export_name("next_card_check")))
void next_card_check(unsigned delay,bool remove_card)
{
    check_delay=delay;
    remove_during_check=remove_card;
}

bool media_port_start(void (*work)(media_job_t *),bool (*service)(void))
{
    run_job=work;
    service_frames=service;
    return true;
}

bool media_port_submit(const media_job_t *job)
{
    if (job_pending) return false;
    queued_job=*job;
    if (job->cmd==CHECK_CARD) check_started=now_ms;
    job_pending=true;
    return true;
}

// The simulator services the same worker once per poll using its own clock.
bool media_port_collect(media_job_t *job,uint32_t now)
{
    now_ms=now;
    service_frames();
    if (!job_pending) return false;
    if (queued_job.cmd==CHECK_CARD) {
        if (now-check_started<check_delay) return false;
        if (remove_during_check) card_mounted=false;
        check_delay=0;
        remove_during_check=false;
    }
    *job=queued_job;
    job_pending=false;
    run_job(job);
    return true;
}

uint32_t media_port_now(void) { return now_ms; }

bool media_port_format(void)
{
    if (!card_mounted) return false;
    preview_card_format();
    return true;
}

bool media_port_mount(void) { card_mounted=true; return true; }
bool media_port_unmount(void) { card_mounted=false; return true; }
bool media_port_mounted(void) { return card_mounted; }
bool media_port_card_ready(void) { return card_mounted; }

bool media_port_free_bytes(uint64_t *available)
{
    *available=preview_card_available();
    return true;
}

void *media_port_realloc(void *ptr,size_t size) { return realloc(ptr,size); }
bool media_port_open_frames(sample_t *storage)
{
    if (frames) return false;
    frames=storage;
    frame_head=frame_count=0;
    return true;
}
unsigned media_port_frame_count(void) { return frame_count; }
void media_port_close_frames(void) { frames=NULL; frame_head=frame_count=0; }

bool media_port_put_frame(const sample_t *frame)
{
    if (frame_count==MEDIA_FRAME_QUEUE_DEPTH) return false;
    frames[(frame_head+frame_count)%MEDIA_FRAME_QUEUE_DEPTH]=*frame;
    ++frame_count;
    return true;
}

bool media_port_get_frame(sample_t *frame)
{
    if (!frame_count) return false;
    *frame=frames[frame_head];
    frame_head=(frame_head+1)%MEDIA_FRAME_QUEUE_DEPTH;
    --frame_count;
    return true;
}

// Capture and storage run on the same thread.
void media_port_lock_capture(void) {}
void media_port_unlock_capture(void) {}
void media_port_wait_capture(void) {}
void media_port_log_recovery(unsigned id) { (void)id; }

void media_port_log_recording(unsigned written,unsigned dropped,unsigned failures)
{
    (void)written;
    (void)dropped;
    (void)failures;
}
