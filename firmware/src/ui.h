#pragma once
#include "thermal.h"
#include "spectrum.h"
#include "screen.h"
#include "battery.h"
#include "touch.h"
#include "calibration.h"
#include "instrument.h"
#ifdef UI_NETWORK
#include "network_ui.h"
#include "card_share.h"
#endif

typedef enum { HOME, THERMAL_SETTINGS, MEASURE, DISPLAY, LAUNCHER, ALBUM, STORAGE, SETTINGS, PICK, EDIT, INFO, REVIEW, REVIEW_TOOLS, PREVIEW, PLAYER, CALIBRATE, SPECTRUM, SCREEN_SETTINGS, BATTERY_DIAG
#ifdef UI_NETWORK
               , NETWORK_SETTINGS, WIFI_SETTINGS, WIFI_SCAN, WIFI_PASSWORD, WIFI_FORGET,
                 OTA_UPDATE, OTA_NOTES, OTA_CONFIRM, REMOTE_DEBUG, REMOTE_ADDRESS, REMOTE_PAIR
#endif
               , FACTORY_SETTINGS, TEMP_TREND, HOT_MONITOR=TEMP_TREND+2, WATCH_SETTINGS, COMPARE,
                 MAINTENANCE, RESET_CHECK, CARD_SHARE, FORMAT_CHECK, FORMAT_FINAL, FORMAT_BUSY
#ifdef UI_NETWORK
               , BACKUP_STATUS
#endif
} page_t;
static inline bool settings_page(page_t page)
{
    return page==SETTINGS || page==SCREEN_SETTINGS || page==MAINTENANCE ||
           page==THERMAL_SETTINGS || page==DISPLAY;
}
static inline bool hot_monitor_page(page_t page) { return page==HOT_MONITOR || page==WATCH_SETTINGS; }
#ifdef UI_NETWORK
static inline bool network_page(page_t page) { return (page>=NETWORK_SETTINGS && page<=REMOTE_PAIR) || page==BACKUP_STATUS; }
#endif
typedef enum { NONE, BACK, TOGGLE, OPEN, FULL, FREEZE, PHOTO, RECORD, CENTER, SPOT,
               SELECT, OK, CANCEL_PICK, REGION, RESELECT, RESET_PREFS, SHOW_INFO, APPLY, LESS, MORE,
               LOW_DOWN, LOW_UP, HIGH_DOWN, HIGH_UP, REMOUNT, EJECT, LIST, NEXT_PAGE, PREV_PAGE, EXPORT, TOOLS,
               TREND_OPEN, TREND_SOURCE, TREND_RESET,
               ALBUM_FILTER_ALL, ALBUM_FILTER_PHOTOS, ALBUM_FILTER_VIDEOS, TREND_EXPORT, PLAY_SEEK,
               EDIT_BASE=40, COMPARE_OPEN=54, COMPARE_A, COMPARE_B, COMPARE_SWAP, COMPARE_EXPORT,
               ITEM_BASE=60, CHOICE_BASE=70, PAGE_BASE=100, STOP_VIDEO=130, PLAY, STEP_BACK, STEP_NEXT,
               JUMP_BACK, JUMP_NEXT, FRAME_LOAD, RECHECK, CHECK_CARD, RECOVER_RATE,
               CAL_START, CAL_POINT, CAL_RESET, CAL_SAVE, SOUND_OPEN, SOUND_PICK, SOUND_VIEW,
               SOUND_MARK, SOUND_PAUSE, SOUND_CURSOR, SOUND_RETRY, SOUND_RANGE,
               DIAG_OPEN=SOUND_RANGE+5, DIAG_RESET, FACTORY_OPEN, FACTORY_CONFIRM, PLAY_SPEED,
               WATCH_OPEN, WATCH_EDIT, WATCH_RESET, WATCH_SAVE, WATCH_MINUS_FIVE, WATCH_PLUS_FIVE,
               SHUTDOWN=174, CHARGE_CONTINUE, CHARGE_SLEEP,
               MAINTENANCE_OPEN=1080, RESET_OPEN, SHARE_OPEN, SHARE_START, SHARE_ALLOW, SHARE_CLOSE, SHARE_JOB, SHARE_WIFI,
               FORMAT_OPEN, FORMAT_NEXT, FORMAT_CONFIRM, FORMAT_JOB } action_t;
typedef enum { PALETTE, RANGE, SMOOTH, LIGHT, MIRROR, ROTATE, RATE, MARKERS, ISO, SAVE_THM, DIM_DELAY, STANDBY_DELAY,
               DEBUG_MODE, REFRESH_MODE, OPT_COUNT } option_t;
_Static_assert(EDIT_BASE+OPT_COUNT<=COMPARE_OPEN && COMPARE_EXPORT<ITEM_BASE,"Overlapping touch actions");
enum { MAX_CHOICES=5, DIM_PERCENT=20, DEFAULT_REFRESH_HZ=8 };
enum { PLAYER_FOOTER_H=36, PLAYER_FOOTER_Y=HEIGHT-PLAYER_FOOTER_H,
       PLAYER_SCALE=COMPACT_HEATMAP_SCALE, PLAYER_TOP=PLAYER_FOOTER_Y-ROWS*PLAYER_SCALE, PLAYER_RIGHT=COLS*PLAYER_SCALE,
       PLAYER_SKIP_W=75, PLAYER_TRACK_X=84, PLAYER_TRACK_W=WIDTH-2*PLAYER_TRACK_X };
enum { COMPARE_TOP=36, COMPARE_RIGHT=COLS*COMPACT_HEATMAP_SCALE,
       COMPARE_BOTTOM=COMPARE_TOP+ROWS*COMPACT_HEATMAP_SCALE };
typedef enum { PLAYBACK_NORMAL, PLAYBACK_FAST, PLAYBACK_SLOW, PLAYBACK_SPEED_COUNT } playback_speed_t;
typedef struct { uint16_t dim_s, standby_s; } idle_prefs_t;
typedef enum { SCREEN_AWAKE, SCREEN_DIMMED, SCREEN_STANDBY } idle_state_t;
typedef enum { FACTORY_IDLE, FACTORY_REQUESTED, FACTORY_BOOT, FACTORY_FAILED } factory_state_t;
typedef struct {
    uint32_t since;
    bool handled, after_sleep, prompt;
} charge_prompt_t;
typedef struct {
    const char *label, *note;
    int value;
} choice_t;
typedef struct {
    const char *title;
    choice_t choices[MAX_CHOICES];
} setting_t;
extern const setting_t settings[OPT_COUNT];
typedef struct {
    int16_t color, range, low, high, smooth, light, mirror, rotate, markers, iso;
} prefs_t;
typedef struct { int x,y,w,h,action; } hit_t;
typedef struct { unsigned id; bool video, temporary; } entry_t;
typedef enum { ALBUM_ALL, ALBUM_PHOTOS, ALBUM_VIDEOS } album_filter_t;
// Allow room for the on-screen Wi-Fi keyboard and its control row.
enum { PAGE_SIZE=3, MAX_HITS=64 };
typedef struct {
    album_filter_t filter;
    unsigned page, total;
    entry_t files[PAGE_SIZE];
} album_t;
static inline unsigned album_pages(const album_t *album)
{
    return (album->total+PAGE_SIZE-1)/PAGE_SIZE;
}
typedef struct app_t {
    page_t page, parent;
    prefs_t prefs, draft;
    // Device policy only. prefs_t is part of the fixed TH42 frame layout.
    bool save_thm, draft_thm, debug_mode, draft_debug;
    bool partial_refresh, draft_partial_refresh;
    idle_prefs_t timers, draft_timers;
    idle_state_t idle;
    uint32_t last_activity;
    bool wake_contact;
    option_t option;
    int low, high, target_hz, original_hz, recover_hz;
    touch_map_t mapping;
    calibration_t cal;
    sound_t sound;
    bool cal_save;
    bool apply, resetting, waiting;
    factory_state_t factory;
    uint32_t now, until;
    const char *notice, *version;
    screen_rect_t notice_rect;
    touch_point_t contact;
    bool notice_contact;
    bool full, bar, frozen, touch, held, dirty;
    int pressed, count, flip, spot, selected;
    int hz, fps10, address;
    bool selecting_region;
    int corner, second;
    int16_t compare_points[2];
    bool compare_target_b;
    unsigned errors, skipped;
    bool mounted, busy, reviewing, card_check;
    bool photo_staged, check_drawn;
    bool recording, playing, video, stop_pending, starting, seek;
    playback_speed_t playback_speed;
    unsigned written, dropped, index, length, wanted;
    uint32_t started, play_ms, duration, delay_ms, due, target_ms, tick, checked;
    unsigned free_mb, current_id;
    album_t album;
    entry_t chosen;
    int storage_cmd, saved_spot, saved_corner;
    prefs_t saved_prefs;
    const uint16_t *preview;
    battery_t battery;
    charge_prompt_t charge;
    battery_diag_t *diag;
    trend_t trend;
    uint32_t trend_seq;
    bool trend_peak, live_missing;
    hot_monitor_t watch;
    int16_t watch_threshold, draft_watch_threshold;
    bool watch_save;
#ifdef UI_NETWORK
    network_ui_t network;
    page_t share_parent;
    share_ui_t share;
    page_t network_parent;
#endif
    hit_t hits[MAX_HITS];
} app_t;

static inline bool notice_covers_contact(const app_t *a)
{
    screen_rect_t r=a->notice_rect;
    return a->contact.x>=r.x0 && a->contact.x<r.x1 && a->contact.y>=r.y0 && a->contact.y<r.y1;
}

static inline bool choice_editor(const app_t *a)
{
    return a->page==EDIT && settings[a->option].title!=NULL;
}
static inline bool factory_busy(const app_t *a) {
    return a->factory==FACTORY_REQUESTED || a->factory==FACTORY_BOOT;
}
static inline bool app_pick_ready(const app_t *a)
{
    return a->reviewing || a->frozen || !a->live_missing;
}
// A probe never touches the foreground photo buffers. Only capture and
// album browsing may reserve the next card command while it is in flight.
static inline bool app_card_slot_free(const app_t *a)
{
    return !a->storage_cmd && (!a->busy || a->card_check);
}
static inline bool app_comparison_ready(const app_t *a)
{
    return a->compare_points[0]>=0 && a->compare_points[1]>=0;
}
static inline bool app_comparison_export_ready(const app_t *a)
{
    return app_comparison_ready(a) && app_pick_ready(a) && a->mounted && !a->busy && !a->storage_cmd;
}
static inline bool app_playback_ready(const app_t *a)
{
    return a->page==PLAYER && a->mounted && !a->busy && !a->storage_cmd && a->length;
}
static inline bool app_playback_due(const app_t *a)
{
    return a->playing && app_playback_ready(a) && (int32_t)(a->now-a->due)>=0;
}
static inline trend_source_t app_trend_source(const app_t *a)
{
    if (a->trend_peak) return TREND_PEAK;
    if (a->corner>=0) return TREND_REGION;
    return a->spot>=0 ? TREND_POINT : TREND_CENTER;
}
bool app_factory_ready(const app_t *a);
void app_factory_finished(app_t *a,bool ok);
void app_init(app_t *a);
idle_prefs_t idle_defaults(void);
bool idle_valid(idle_prefs_t p);
void app_activity(app_t *a);
void app_idle_tick(app_t *a);
void app_playback_frame(app_t *a,uint32_t delay,bool opening);
void app_battery(app_t *a,battery_t battery);
void app_probe_ready(app_t *a,bool ready);
void app_trend_tick(app_t *a,const thermal_t *frame,uint32_t seq);
void app_watch_tick(app_t *a,const thermal_t *frame,uint32_t seq,uint32_t captured_at);
void app_watch_saved(app_t *a,bool ok);
int app_backlight(const app_t *a);
instrument_mode_t app_instrument_mode(const app_t *a);
void app_touch(app_t *a, touch_t event);
void app_action(app_t *a, int action, int x, int y);
int pixel_at(int x, int y, int flip);
void ui_init(uint16_t *canvas);
// Observers receive the label of each registered touch region before the next region is drawn.
void ui_observe_hit_labels(void (*observer)(int index,const char *label));
void ui_status(const char *reason, bool retry, battery_t battery);
void ui_fault(app_t *a, const char *reason, int recover_hz);
void app_cal_saved(app_t *a, bool ok);
void ui_draw(app_t *a, const thermal_t *f);
prefs_t defaults(void);
bool prefs_valid(const prefs_t *p);
void app_notice(app_t *a,const char *msg);
void app_applied(app_t *a,bool success);
int setting_index(const app_t *a,option_t key,bool draft);
const char *setting_summary(const app_t *a,int action);
void ui_palette(uint16_t *out,int color);
void review_leave(app_t *a);
void ui_snapshot(const app_t *a,const thermal_t *f,uint16_t *out);
#ifdef UI_NETWORK
bool network_action(app_t *a,int action);
const char *network_page_name(page_t page);
#endif
