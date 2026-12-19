#include "preferences.h"
#include "MLX90642.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>

static nvs_handle_t handle;
static char key[16];
static prefs_t saved;
static bool saved_thm, saved_debug, saved_partial_refresh;
static idle_prefs_t saved_timers;
static const char *const factory_key="factory1";
static const char *const refresh_key="partial1";
static const char *const watch_threshold_key="watch_limit1";

static bool erase_if_present(nvs_handle_t area,const char *name)
{
    esp_err_t error=nvs_erase_key(area,name);
    return error==ESP_OK || error==ESP_ERR_NVS_NOT_FOUND;
}

bool prefs_request_factory_reset(void)
{
    return handle && nvs_set_u8(handle,factory_key,1)==ESP_OK && nvs_commit(handle)==ESP_OK;
}

bool prefs_finish_factory_reset(void)
{
    return handle && erase_if_present(handle,factory_key) && nvs_commit(handle)==ESP_OK;
}

static bool clear_factory_preferences(void)
{
    // This runs at boot, before the Wi-Fi worker opens its own handle.
    nvs_handle_t network;
    if (nvs_open("network",NVS_READWRITE,&network)!=ESP_OK) return false;
    bool cleared=erase_if_present(network,"wifi1") && erase_if_present(network,"debugnet1") &&
        erase_if_present(network,"debugaddr2") &&
        nvs_commit(network)==ESP_OK;
    nvs_close(network);
    if (!cleared) return false;
    // Retain the probe's original-rate references and OTA boot history.
    const char *const keys[]={"touch1","view1","view2","save_thm","idle1","debug1",refresh_key,watch_threshold_key};
    for (size_t i=0;i<sizeof keys/sizeof *keys;++i)
        if (!erase_if_present(handle,keys[i])) return false;
    return nvs_commit(handle)==ESP_OK;
}

static bool load_watch_threshold(int16_t *threshold)
{
    size_t size=sizeof *threshold;
    if (nvs_get_blob(handle,watch_threshold_key,threshold,&size)!=ESP_OK || size!=sizeof *threshold)
        return false;
    // Older thresholds could put the clear point below the sensor range.
    if (*threshold>=THERMAL_MIN_C && *threshold<WATCH_MIN_C) *threshold=WATCH_MIN_C;
    return watch_threshold_valid(*threshold);
}

void prefs_close(void)
{
    if (handle) nvs_close(handle);
    handle=0;
}

prefs_boot_t prefs_load(app_t *a)
{
    saved=defaults();
    saved_thm=true;
    saved_debug=a->debug_mode=a->draft_debug=false;
    saved_partial_refresh=a->partial_refresh=a->draft_partial_refresh=false;
    saved_timers=idle_defaults();
    a->watch_threshold=a->draft_watch_threshold=WATCH_DEFAULT_C;
    if (nvs_flash_init()!=ESP_OK || nvs_open("thermal",NVS_READWRITE,&handle)!=ESP_OK)
        return PREFS_STORAGE_ERROR;
    uint8_t flag;
    esp_err_t status=nvs_get_u8(handle,factory_key,&flag);
    if (status!=ESP_OK && status!=ESP_ERR_NVS_NOT_FOUND) return PREFS_STORAGE_ERROR;
    if (status==ESP_OK && flag==1)
        return clear_factory_preferences() ? PREFS_FACTORY_READY : PREFS_FACTORY_ERROR;
    // Check both namespaces before starting any workers. Otherwise a failed
    // network namespace would look like an ordinary unconfigured station.
    nvs_handle_t network;
    if (nvs_open("network",NVS_READWRITE,&network)!=ESP_OK) return PREFS_STORAGE_ERROR;
    nvs_close(network);
    if (nvs_get_u8(handle,"save_thm",&flag)==ESP_OK && flag<=1) saved_thm=flag!=0;
    a->save_thm=a->draft_thm=saved_thm;
    if (nvs_get_u8(handle,"debug1",&flag)==ESP_OK && flag==1) saved_debug=true;
    a->debug_mode=a->draft_debug=saved_debug;
    if (nvs_get_u8(handle,refresh_key,&flag)==ESP_OK && flag==1) saved_partial_refresh=true;
    a->partial_refresh=a->draft_partial_refresh=saved_partial_refresh;
    idle_prefs_t timers;
    size_t size=sizeof timers;
    if (nvs_get_blob(handle,"idle1",&timers,&size)==ESP_OK && size==sizeof timers && idle_valid(timers))
        saved_timers=timers;
    a->timers=a->draft_timers=saved_timers;
    touch_map_t map;
    size_t len=sizeof map;
    if (nvs_get_blob(handle,"touch1",&map,&len)==ESP_OK && len==sizeof map && touch_map_valid(&map))
        a->mapping=map;
    int16_t threshold;
    if (load_watch_threshold(&threshold)) a->watch_threshold=a->draft_watch_threshold=threshold;
    prefs_t p;
    size_t n=sizeof p;
    if (nvs_get_blob(handle,"view2",&p,&n)==ESP_OK && n==sizeof p && prefs_valid(&p))
        saved=p;
    else {
        // Upgrade the shorter Alpha 3 preferences without rewriting flash on boot.
        p=defaults();
        n=sizeof p;
        if (nvs_get_blob(handle,"view1",&p,&n)==ESP_OK && n==8*sizeof(int16_t) && prefs_valid(&p))
            saved=p;
    }
    a->prefs=saved;
    a->flip=saved.mirror;
    return PREFS_NORMAL;
}

bool prefs_save(const app_t *a)
{
    const prefs_t *p=&a->draft;
    idle_prefs_t timers=a->draft_timers;
    if (!prefs_valid(p) || !idle_valid(timers)) return false;
    bool view_changed=memcmp(&saved,p,sizeof saved)!=0;
    bool thm_changed=a->draft_thm!=saved_thm;
    bool timers_changed=timers.dim_s!=saved_timers.dim_s || timers.standby_s!=saved_timers.standby_s;
    bool debug_changed=a->draft_debug!=saved_debug;
    bool refresh_changed=a->draft_partial_refresh!=saved_partial_refresh;
    if (!view_changed && !thm_changed && !timers_changed && !debug_changed && !refresh_changed) return true;
    if (!handle || (view_changed && nvs_set_blob(handle,"view2",p,sizeof *p)!=ESP_OK) ||
        (thm_changed && nvs_set_u8(handle,"save_thm",a->draft_thm)!=ESP_OK) ||
        (timers_changed && nvs_set_blob(handle,"idle1",&timers,sizeof timers)!=ESP_OK) ||
        (debug_changed && nvs_set_u8(handle,"debug1",a->draft_debug)!=ESP_OK) ||
        (refresh_changed && nvs_set_u8(handle,refresh_key,a->draft_partial_refresh)!=ESP_OK) ||
        nvs_commit(handle)!=ESP_OK) return false;
    saved=*p;
    saved_thm=a->draft_thm;
    saved_timers=timers;
    saved_debug=a->draft_debug;
    saved_partial_refresh=a->draft_partial_refresh;
    return true;
}

// Keep touch calibration local to the panel, outside archived display settings.
bool calibration_save(const touch_map_t *map)
{
    if (!handle || !touch_map_valid(map)) return false;
    touch_map_t check;
    size_t len=sizeof check;
    return nvs_set_blob(handle,"touch1",map,sizeof *map)==ESP_OK &&
           nvs_commit(handle)==ESP_OK &&
           nvs_get_blob(handle,"touch1",&check,&len)==ESP_OK && len==sizeof check &&
           !memcmp(map,&check,len);
}

bool watch_threshold_save(int16_t threshold)
{
    int16_t check;
    return handle && watch_threshold_valid(threshold) &&
           nvs_set_blob(handle,watch_threshold_key,&threshold,sizeof threshold)==ESP_OK &&
           nvs_commit(handle)==ESP_OK && load_watch_threshold(&check) && check==threshold;
}

// The acquisition task alone selects this key and backs up the original word.
int original_rate(uint8_t address)
{
    uint16_t id[4], word;
    key[0]=0;
    if (!handle || MLX90642_GetID(address,id)<0) return 0;
    uint32_t hash=2166136261u;
    for (int i=0;i<4;++i) hash=(hash^id[i])*16777619u;
    snprintf(key,sizeof key,"rate%08x",(unsigned)hash);
    if (nvs_get_u16(handle,key,&word)!=ESP_OK) return 0;
    unsigned r=word&7;
    return r>=2 && r<=5 ? 1<<(r-1) : 0;
}

bool save_rate(uint16_t word)
{
    if (!handle || !key[0]) return false;
    uint16_t check;
    esp_err_t e=nvs_get_u16(handle,key,&check);
    if (e==ESP_OK) return true;
    return e==ESP_ERR_NVS_NOT_FOUND && nvs_set_u16(handle,key,word)==ESP_OK &&
           nvs_commit(handle)==ESP_OK && nvs_get_u16(handle,key,&check)==ESP_OK && check==word;
}
