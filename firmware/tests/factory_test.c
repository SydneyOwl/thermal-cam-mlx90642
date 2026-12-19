#include "preferences.h"
#include "nvs_flash.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { THERMAL=1, NETWORK, OTHER };
typedef struct {
    int area;
    char key[16];
    size_t size;
    uint8_t data[32];
} record_t;
static record_t records[25];
static unsigned record_count;
static bool fail_erase,fail_init,fail_open,fail_network;

static record_t *find_record(nvs_handle_t area,const char *key)
{
    for (unsigned i=0;i<record_count;++i)
        if (records[i].area==area && !strcmp(records[i].key,key)) return &records[i];
    return NULL;
}

esp_err_t nvs_flash_init(void) { return fail_init ? MOCK_NVS_ERROR : ESP_OK; }
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle)
{
    if (fail_open || (fail_network && !strcmp(name,"network"))) return MOCK_NVS_ERROR;
    assert(mode==NVS_READWRITE);
    *handle=!strcmp(name,"thermal") ? THERMAL : !strcmp(name,"network") ? NETWORK : OTHER;
    return ESP_OK;
}
void nvs_close(nvs_handle_t handle) { assert(handle==NETWORK || handle==THERMAL); }
esp_err_t nvs_get_blob(nvs_handle_t area,const char *key,void *data,size_t *size)
{
    const record_t *r=find_record(area,key);
    if (!r || !r->size) return ESP_ERR_NVS_NOT_FOUND;
    if (*size<r->size) return MOCK_NVS_ERROR;
    memcpy(data,r->data,r->size);
    *size=r->size;
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t area,const char *key,const void *data,size_t size)
{
    record_t *r=find_record(area,key);
    if (!r) {
        assert(record_count<sizeof records/sizeof *records);
        r=&records[record_count++];
        r->area=area;
        assert(strlen(key)<sizeof r->key);
        strcpy(r->key,key);
    }
    assert(size<=sizeof r->data);
    memcpy(r->data,data,size);
    r->size=size;
    return ESP_OK;
}
esp_err_t nvs_get_u8(nvs_handle_t area,const char *key,uint8_t *value)
{
    size_t size=sizeof *value;
    return nvs_get_blob(area,key,value,&size);
}
esp_err_t nvs_set_u8(nvs_handle_t area,const char *key,uint8_t value)
{
    return nvs_set_blob(area,key,&value,sizeof value);
}
esp_err_t nvs_get_u16(nvs_handle_t area,const char *key,uint16_t *value)
{
    size_t size=sizeof *value;
    return nvs_get_blob(area,key,value,&size);
}
esp_err_t nvs_set_u16(nvs_handle_t area,const char *key,uint16_t value)
{
    return nvs_set_blob(area,key,&value,sizeof value);
}
esp_err_t nvs_erase_key(nvs_handle_t area,const char *key)
{
    if (fail_erase && area==THERMAL && !strcmp(key,"view2")) return MOCK_NVS_ERROR;
    record_t *r=find_record(area,key);
    if (!r || !r->size) return ESP_ERR_NVS_NOT_FOUND;
    r->size=0;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t area)
{
    assert(area==THERMAL || area==NETWORK);
    return ESP_OK;
}

void test_factory(void)
{
    app_t a;
    app_init(&a);
    fail_init=true;
    assert(prefs_load(&a)==PREFS_STORAGE_ERROR && !record_count);
    fail_init=false;
    fail_open=true;
    assert(prefs_load(&a)==PREFS_STORAGE_ERROR && !record_count);
    fail_open=false;
    fail_network=true;
    assert(prefs_load(&a)==PREFS_STORAGE_ERROR && !record_count);
    prefs_close();
    fail_network=false;
    assert(prefs_load(&a)==PREFS_NORMAL && !record_count);
    prefs_close();
    assert(!prefs_request_factory_reset());
    prefs_t display=defaults();
    display.light=75;
    display.rotate=1;
    touch_map_t map={7,-5,-4,8};
    idle_prefs_t timers={30,300};
    assert(nvs_set_blob(THERMAL,"view1",&display,8*sizeof(int16_t))==ESP_OK);
    assert(nvs_set_blob(THERMAL,"view2",&display,sizeof display)==ESP_OK);
    assert(nvs_set_blob(THERMAL,"touch1",&map,sizeof map)==ESP_OK);
    assert(nvs_set_blob(THERMAL,"idle1",&timers,sizeof timers)==ESP_OK);
    assert(nvs_set_u8(THERMAL,"save_thm",0)==ESP_OK);
    assert(nvs_set_u16(THERMAL,"rate01234567",5)==ESP_OK);
    assert(nvs_set_u8(NETWORK,"wifi1",1)==ESP_OK);
    assert(nvs_set_u8(NETWORK,"debugnet1",1)==ESP_OK);
    assert(nvs_set_u8(NETWORK,"debugaddr2",1)==ESP_OK);
    assert(nvs_set_u8(NETWORK,"ota1",1)==ESP_OK);
    assert(nvs_set_u8(OTHER,"other",1)==ESP_OK);

    assert(prefs_load(&a)==PREFS_NORMAL);
    assert(a.mapping.left==7 && a.prefs.light==75 && a.prefs.rotate && a.timers.dim_s==30 && !a.save_thm);
    assert(!a.debug_mode && !a.draft_debug && !a.partial_refresh && !a.draft_partial_refresh);
    assert(a.watch_threshold==WATCH_DEFAULT_C);
    for (int16_t old=-40;old<=-39;++old) {
        assert(nvs_set_blob(THERMAL,"watch_limit1",&old,sizeof old)==ESP_OK);
        assert(prefs_load(&a)==PREFS_NORMAL && a.watch_threshold==-38 && a.draft_watch_threshold==-38);
        assert(!watch_threshold_save(old));
    }
    assert(watch_threshold_save(-16) && !watch_threshold_save(THERMAL_MAX_C+1));
    assert(prefs_load(&a)==PREFS_NORMAL && a.watch_threshold==-16 && a.draft_watch_threshold==-16);
    assert(nvs_set_u8(THERMAL,"watch_limit1",7)==ESP_OK);
    assert(prefs_load(&a)==PREFS_NORMAL && a.watch_threshold==WATCH_DEFAULT_C);
    assert(watch_threshold_save(73));
    a.page=MAINTENANCE;
    app_action(&a,EDIT_BASE+DEBUG_MODE,0,0);
    a.draft_debug=a.draft_partial_refresh=true;
    assert(prefs_save(&a));
    app_init(&a);
    assert(prefs_load(&a)==PREFS_NORMAL && a.debug_mode && a.draft_debug && a.partial_refresh && a.draft_partial_refresh);
    a.page=DISPLAY;
    app_action(&a,EDIT_BASE+REFRESH_MODE,0,0);
    a.draft_partial_refresh=false;
    assert(prefs_save(&a));
    assert(prefs_load(&a)==PREFS_NORMAL && a.debug_mode && !a.partial_refresh && !a.draft_partial_refresh);
    a.draft_debug=false;
    assert(prefs_save(&a));
    assert(prefs_load(&a)==PREFS_NORMAL && !a.debug_mode && !a.draft_debug);
    a.draft_debug=a.draft_partial_refresh=true;
    assert(prefs_save(&a));
    // Confirm once, save through the real NVS adapter, then simulate a reboot.
    a.draft.color=3;
    a.draft.mirror=1;
    assert(prefs_save(&a));
    app_init(&a);
    assert(prefs_load(&a)==PREFS_NORMAL && a.prefs.color==3 && a.prefs.mirror &&
           !a.save_thm && a.partial_refresh && a.debug_mode);
    a.touch=true;
    a.hz=4;
    app_action(&a,PAGE_BASE+HOME,0,0);
    app_action(&a,OPEN,0,0);
    app_action(&a,RESET_OPEN,0,0);
    assert(a.page==RESET_CHECK && !a.apply);
    app_action(&a,RESET_PREFS,0,0);
    assert(a.apply && a.resetting && a.target_hz==8 && prefs_save(&a));
    app_applied(&a,true);
    app_init(&a);
    assert(prefs_load(&a)==PREFS_NORMAL && a.page==LAUNCHER);
    assert(!a.prefs.color && !a.prefs.mirror && a.save_thm && !a.partial_refresh);
    assert(a.prefs.light==75 && a.prefs.rotate && a.debug_mode &&
           !memcmp(&map,&a.mapping,sizeof map) && !memcmp(&timers,&a.timers,sizeof timers));
    assert(find_record(NETWORK,"wifi1")->size==1);
    puts("PASS: thermal reset persists across reboot and preserves device preferences");

    a.touch=a.mounted=true;
    a.album.total=6;
    a.page=MAINTENANCE;
    app_action(&a,FACTORY_CONFIRM,0,0);
    assert(!factory_busy(&a));
    app_action(&a,FACTORY_OPEN,0,0);
    assert(a.page==FACTORY_SETTINGS);
    app_action(&a,BACK,0,0);
    assert(a.page==MAINTENANCE && a.mapping.left==7);
    app_action(&a,FACTORY_OPEN,0,0);
    a.busy=true;
    app_action(&a,FACTORY_CONFIRM,0,0);
    assert(!factory_busy(&a));
    a.busy=false;
    app_action(&a,FACTORY_CONFIRM,0,0);
    assert(a.factory==FACTORY_REQUESTED);
    app_action(&a,BACK,0,0);
    assert(a.page==FACTORY_SETTINGS);
    assert(prefs_request_factory_reset() && find_record(THERMAL,"touch1")->size==sizeof map);

    fail_erase=true;
    app_init(&a);
    assert(prefs_load(&a)==PREFS_FACTORY_ERROR);
    assert(find_record(THERMAL,"factory1")->size==1 && find_record(THERMAL,"view2")->size==sizeof display);
    fail_erase=false;
    app_init(&a);
    assert(prefs_load(&a)==PREFS_FACTORY_READY && prefs_finish_factory_reset());
    assert(prefs_load(&a)==PREFS_NORMAL);
    assert(!memcmp(&a.mapping,&(touch_map_t){0},sizeof map) && a.prefs.light==100 && !a.prefs.rotate &&
           a.timers.dim_s==180 && a.save_thm && !a.debug_mode && !a.partial_refresh);
    assert(a.watch_threshold==WATCH_DEFAULT_C && find_record(THERMAL,"watch_limit1")->size==0);
    assert(find_record(THERMAL,"view1")->size==0 && find_record(THERMAL,"view2")->size==0 &&
           find_record(THERMAL,"idle1")->size==0 && find_record(THERMAL,"save_thm")->size==0 &&
           find_record(THERMAL,"touch1")->size==0 && find_record(THERMAL,"debug1")->size==0 &&
           find_record(THERMAL,"partial1")->size==0 && find_record(NETWORK,"wifi1")->size==0 &&
           find_record(NETWORK,"debugnet1")->size==0 && find_record(NETWORK,"debugaddr2")->size==0);
    assert(find_record(THERMAL,"factory1")->size==0 && find_record(NETWORK,"ota1")->size==1 &&
           find_record(OTHER,"other")->size==1 && find_record(THERMAL,"rate01234567")->size==2);

    a.touch=a.mounted=true;
    a.album.total=6;
    app_factory_finished(&a,true);
    assert(a.page==LAUNCHER && a.mounted && a.album.total==6);
    puts("PASS: offsets, hot threshold and device settings persistence, interrupted reset and scoped NVS clear");
}
