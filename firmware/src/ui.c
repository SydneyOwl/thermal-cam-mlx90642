#include "language.h"
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BG = 0x0862, WHITE = 0xffff, MUTE = 0xa597, CYAN = 0x5fbb, AMBER = 0xfe07,
       CHARGE_MINT = 0x7776 };
static uint16_t *fb;
static uint16_t palette[256];
static void (*hit_label_observer)(int,const char *);

// Five columns per character, bit zero on the top row.
static const uint8_t glyph[][5] = {
    [':']={0,0,36,0,0}, ['+']={8,8,62,8,8},
    ['%']={99,19,8,100,99}, ['~']={8,4,8,16,8},
    ['-']={8,8,8,8,8}, ['.']={0,96,96,0,0}, ['/']={64,32,16,8,4},
    ['0']={62,81,73,69,62}, ['1']={0,66,127,64,0}, ['2']={98,81,73,73,70},
    ['3']={34,65,73,73,54}, ['4']={24,20,18,127,16}, ['5']={39,69,69,69,57},
    ['6']={60,74,73,73,48}, ['7']={1,113,9,5,3}, ['8']={54,73,73,73,54},
    ['9']={6,73,73,41,30}, ['A']={126,9,9,9,126}, ['B']={127,73,73,73,54},
    ['C']={62,65,65,65,34}, ['D']={127,65,65,34,28}, ['E']={127,73,73,73,65},
    ['F']={127,9,9,9,1}, ['G']={62,65,73,73,122}, ['H']={127,8,8,8,127},
    ['I']={0,65,127,65,0}, ['J']={32,64,65,63,1}, ['K']={127,8,20,34,65},
    ['L']={127,64,64,64,64}, ['M']={127,2,12,2,127}, ['N']={127,4,8,16,127},
    ['O']={62,65,65,65,62}, ['P']={127,9,9,9,6}, ['Q']={62,65,81,33,94},
    ['R']={127,9,25,41,70}, ['S']={38,73,73,73,50}, ['T']={1,1,127,1,1},
    ['U']={63,64,64,64,63}, ['V']={31,32,64,32,31}, ['W']={63,64,56,64,63},
    ['X']={99,20,8,20,99}, ['Y']={3,4,120,4,3}, ['Z']={97,81,73,69,67},
};

static void rect(int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y+h; ++j) {
        if (j < 0 || j >= HEIGHT) continue;
        for (int i = x; i < x+w; ++i)
            if (i >= 0 && i < WIDTH) fb[j * WIDTH + i] = c;
    }
}

static void label(int x, int y, const char *s, int scale, uint16_t c)
{
    for (; *s; ++s, x += 6 * scale) {
        unsigned ch = (uint8_t)*s;
        if (ch >= sizeof(glyph)/sizeof(*glyph)) continue;
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 7; ++j)
                if (glyph[ch][i] & (1u << j))
                    rect(x+i*scale, y+j*scale, scale, scale, c);
    }
}

static void centered(int cx, int y, const char *s, int scale, uint16_t c)
{
    label(cx - ((int)strlen(s)*6-1)*scale/2, y, s, scale, c);
}

void ui_init(uint16_t *canvas)
{
    fb = canvas;
    ui_palette(palette,0);
}

void ui_observe_hit_labels(void (*observer)(int index,const char *label))
{
    hit_label_observer=observer;
}

void ui_palette(uint16_t *out,int color)
{
    static const uint32_t stops[][8]={
        {0x080b24,0x211c69,0x481977,0x922073,0xd6364e,0xf86b21,0xffb61a,0xfffdc4},
        {0x110846,0x1536d8,0x0dcaf3,0x0bdd8e,0xcfef14,0xfb7317,0xdb1739},
        {0x050505,0xffffff},{0xffffff,0x050505},
        {0x050415,0x3a132b,0x9c201b,0xee5316,0xffdc43,0xffffff}
    };
    static const int segments[]={7,6,1,1,5};
    if ((unsigned)color>=5) color=0;
    for (int i=0;i<256;++i) {
        int t=i*segments[color], k=i==255?segments[color]-1:t/255;
        int frac=t-k*255;
        unsigned rgb=0;
        for (int j=0;j<=16;j+=8) {
            unsigned a=(stops[color][k]>>j)&255, b=(stops[color][k+1]>>j)&255;
            rgb|=((a*(255-frac)+b*frac)/255)<<j;
        }
        out[i]=((rgb>>8)&0xf800)|((rgb>>5)&0x7e0)|((rgb>>3)&31);
    }
}

static void text_left(int x,int cy,const char *s,uint16_t color);

static void battery_label(int x, int y, battery_t battery)
{
    if (battery.charge==CHARGE_ACTIVE) {
        if (battery.usb_host) {
            label(x+2,y+5,"USB",1,CYAN);
        } else {
            rect(x+2,y+3,17,11,CHARGE_MINT);
            rect(x+19,y+6,2,5,CHARGE_MINT);
            rect(x+3,y+4,15,9,BG);
            rect(x+4,y+5,8,7,CHARGE_MINT);
        }
        text_left(x+25,y+9,TR("充电中","Charging"),CHARGE_MINT);
        return;
    }
    char buf[16];
    int pct = battery_percent(battery);
    uint16_t color = pct < 0 ? MUTE : pct <= 20 ? AMBER : 0x67b1;
    if (battery.usb_host) {
        label(x,y+2,"USB",2,CYAN);
        label(x+41,y,"BAT",1,MUTE);
    } else {
        rect(x+2,y+2,28,14,color);
        rect(x+30,y+6,3,6,color);
        rect(x+4,y+4,24,10,BG);
        if (pct < 0) {
            rect(x+12,y+8,8,2,MUTE);
            label(x+41,y,"--%",1,MUTE);
        } else {
            rect(x+5,y+5,(pct*22+50)/100,8,color);
            snprintf(buf,sizeof buf,"~%d%%",pct);
            label(x+41,y,buf,1,color);
        }
    }
    if (battery.mv > 0) {
        int cv = (battery.mv + 5) / 10;
        snprintf(buf,sizeof buf,"%d.%02dV",cv/100,cv%100);
    } else {
        snprintf(buf,sizeof buf,"-.--V");
    }
    label(x+41,y+10,buf,1,WHITE);
}

static void text(int cx,int cy,const char *s,uint16_t color);

void ui_status(const char *reason, bool retry, battery_t battery)
{
    rect(0,0,WIDTH,HEIGHT,BG);
    label(12,12,"MLX90642 / P4",2,CYAN);
    battery_label(236,10,battery);
    rect(12,40,296,1,MUTE);
    text(160,85,reason,retry ? AMBER : WHITE);
    centered(160,123,"SDA 16   SCL 15",2,WHITE);
    centered(160,165,"I2C   0X66 / 0X33",1,MUTE);
    text(160,210,retry ? TR("请检查接线 正在重试","Check wiring. Retrying") : TR("正在等待首帧","Waiting for first frame"),MUTE);
}

#include "font.inc"

static int glyph_index(const char **p)
{
    const unsigned char *s=(const unsigned char *)*p;
    unsigned c=*s++;
    if (c>=0xc0) {
        int n=c>=0xe0 ? 2 : 1;
        c &= n==2 ? 15 : 31;
        while (n-- && (*s&0xc0)==0x80) c=c*64+(*s++&63);
    }
    *p=(const char *)s;
    int l=0,r=sizeof font/sizeof *font;
    while (l<r) {
        int m=(l+r)/2;
        if (font[m].code==c) return m;
        if (font[m].code<c) l=m+1; else r=m;
    }
    return '?'-32;
}

static int text_width(const char *p)
{
    int w=0;
    while (*p) w+=font[glyph_index(&p)].width;
    return w;
}

static void text_left(int x, int cy, const char *s, uint16_t color)
{
    while (*s) {
        int i=glyph_index(&s), width=font[i].width;
        for (int y=0;y<16;++y) {
            int row=cy-8+y;
            if (row<0 || row>=HEIGHT) continue;
            uint16_t mask=font[i].rows[y];
            for (int j=0;j<width;++j)
                if ((unsigned)(x+j)<WIDTH && (mask & (1u<<(width-j-1))))
                    fb[row*WIDTH+x+j]=color;
        }
        x+=width;
    }
}

static void text(int cx, int cy, const char *s, uint16_t color)
{
    text_left(cx-text_width(s)/2,cy,s,color);
}

static void text_right(int x, int cy, const char *s, uint16_t color)
{
    text_left(x-text_width(s),cy,s,color);
}

static void area(app_t *a,int id,int x,int y,int w,int h)
{
    if (id && a->count<MAX_HITS) a->hits[a->count++]=(hit_t){x,y,w,h,id};
}

static void labeled_area(app_t *a,int id,int x,int y,int w,int h,const char *title)
{
    if (hit_label_observer && id && a->count<MAX_HITS) hit_label_observer(a->count,title);
    area(a,id,x,y,w,h);
}

static void button(app_t *a,int id,int x,int y,int w,int h,const char *title)
{
    labeled_area(a,id,x,y,w,h,title);
    bool primary=id==OK || id==OPEN;
    bool warning=id==FORMAT_CONFIRM || id==FACTORY_CONFIRM || id==RESET_PREFS;
#ifdef UI_NETWORK
    primary=primary || id==OTA_ASK || id==OTA_INSTALL || id==WIFI_CONNECT || id==BACKUP_CONFIRM;
    warning=warning || (id==BACKUP_CONFIRM && a->network.restoring);
#endif
    uint16_t c=!id ? 0x10e4 : a->pressed==id ? 0x04b5 : warning ? 0x9004 : primary ? 0x036e : 0x1927;
    uint16_t ink=id ? WHITE : MUTE;
    if (id==CHARGE_SLEEP && a->pressed!=id) {
        c=CHARGE_MINT;
        ink=BG;
    }
    rect(x+2,y+2,w-4,h-4,c);
    text(x+w/2,y+h/2,title,ink);
}

static void draw_charge_prompt(app_t *a,int header_h)
{
    if (!a->charge.prompt) return;
    for (int i=header_h*WIDTH;i<HEIGHT*WIDTH;i++) fb[i]=(fb[i]&0xf7de)>>1;
    rect(32,76,256,112,0x430e);
    rect(33,77,254,110,0x1105);
    text(160,97,TR("充电时休眠？","Sleep while charging?"),WHITE);
    text(160,118,TR("休眠后继续充电","Charging will continue"),MUTE);
    a->count=0;
    button(a,CHARGE_CONTINUE,43,132,114,44,TR("继续使用","Stay on"));
    button(a,CHARGE_SLEEP,163,132,114,44,TR("休眠充电","Sleep"));
}

static void top(app_t *a);

static void draw_fault(app_t *a, const char *reason, int recover_hz)
{
    a->count=0;
    a->recover_hz=0;
    rect(0,0,WIDTH,HEIGHT,BG);
    top(a);
    rect(12,40,296,1,MUTE);
    text(160,85,reason,AMBER);
    char buf[48];
    if (recover_hz) snprintf(buf,sizeof buf,TR("%d Hz 正在重试","%d Hz retrying"),a->hz);
    text(160,124,a->waiting ? TR("正在切档 请保持供电","Switching. Keep power on") :
         a->notice ? a->notice : recover_hz ? buf : TR("正在等待新热帧","Waiting for new frame"),MUTE);
    if (a->waiting || a->apply || a->recording || a->starting ||
        a->stop_pending || !a->touch) return;
    bool can_recover=recover_hz && recover_hz!=a->hz;
#ifdef UI_NETWORK
    button(a,NET_RECOVERY,can_recover ? 160 : 4,177,can_recover ? 156 : 312,54,TR("联网与更新","Network"));
#endif
    if (!can_recover) return;
    a->recover_hz=recover_hz;
    text(160,151,TR("切档会写入探头 请保持供电","Writing sensor. Keep power on"),AMBER);
    snprintf(buf,sizeof buf,TR("恢复 %d Hz","Restore %d Hz"),recover_hz);
    button(a,RECOVER_RATE,4,177,156,54,buf);
}

void ui_fault(app_t *a, const char *reason, int recover_hz)
{
    a->notice_rect=(screen_rect_t){0};
    draw_fault(a,reason,recover_hz);
    draw_charge_prompt(a,24);
}

static void calibration_screen(app_t *a)
{
    rect(0,0,WIDTH,HEIGHT,BG);
    int step=a->cal.step;
    if (step>=CAL_REVIEW) {
        bool clear=step==CAL_CLEAR;
        text(160,34,TR("触摸校准","Touch setup"),CYAN);
        text(160,87,clear ? TR("清除已保存的校准？","Clear saved calibration?") : TR("中心验证通过","Center test passed"),WHITE);
        text(160,124,a->notice ? a->notice :
             clear ? TR("保存后使用默认触摸坐标","Save to use default coordinates") : TR("保存后立即生效","Changes apply on save"),a->notice ? AMBER : MUTE);
        button(a,BACK,4,174,102,58,TR("取消","Cancel"));
        button(a,CAL_START,108,174,104,58,TR("重新校准","Redo"));
        button(a,CAL_SAVE,214,174,102,58,TR("保存","Save"));
        return;
    }
    char buf[40];
    snprintf(buf,sizeof buf,TR("触摸校准  %d / 5","Touch setup  %d / 5"),step+1);
    text(160,32,buf,CYAN);
    const char *hint=step==4 ? TR("轻点中心十字验证","Tap center cross to verify") : TR("请轻点十字中心","Tap center of cross");
    if (a->cal.retry) hint=step==4 ? TR("请重新轻点中心","Tap center again") : TR("请补点亮起的十字","Tap the lit cross");
    text(160,75,a->notice ? a->notice : hint,a->notice || a->cal.retry ? AMBER : WHITE);
    touch_point_t p=cal_targets[step];
    uint16_t color=a->pressed==CAL_POINT ? WHITE : CYAN;
    rect(p.x-15,p.y-1,31,3,color);
    rect(p.x-1,p.y-15,3,31,color);
    rect(p.x-3,p.y-3,7,7,BG);
    rect(p.x-1,p.y-1,3,3,AMBER);
    area(a,CAL_POINT,p.x-CAL_RADIUS,p.y-CAL_RADIUS,2*CAL_RADIUS+1,2*CAL_RADIUS+1);
    button(a,BACK,67,181,82,52,TR("取消","Cancel"));
    button(a,CAL_RESET,151,181,102,52,TR("清除校准","Clear"));
}

static void cell(app_t *a, int index, int action, const char *name)
{
    button(a,action,4+(index%2)*156,44+index/2*64,156,62,name);
}

static const char *titles[]={
    [THERMAL_SETTINGS]=TR("热像设置","Thermal"), [DISPLAY]=TR("热像显示","Display"), [STORAGE]=TR("存储管理","Storage"), [SETTINGS]=TR("系统设置","Settings"),
    [INFO]=TR("设备信息","Device info"), [REVIEW_TOOLS]=TR("复测","Review"), [MAINTENANCE]=TR("系统维护","Maintenance"), [SCREEN_SETTINGS]=TR("屏幕与待机","Screen")
};
static const char *options[OPT_COUNT]={[PALETTE]=TR("配色","Palette"),[RANGE]=TR("色标","Scale"),[SMOOTH]=TR("降噪","Denoise"),[MARKERS]=TR("冷热标记","Markers"),[ISO]=TR("等温高亮","Highlight")};
static const char *colors[]={TR("铁红","Iron"),TR("彩虹","Rainbow"),TR("白热","White"),TR("黑热","Black"),TR("熔岩","Lava")};

enum { HEADER=0x10c4, INK=0xf7bf, SUB=0xadf9, RULE=0x2187, MINT=0x5f5b,
       FOCUS=0x1145, DIM=0x7473, WARN=0xfe09, HEADER_H=36 };
enum { PLAYER_BUTTON_H=30, PLAYER_READOUT_Y=PLAYER_TOP+4*PLAYER_BUTTON_H };
_Static_assert((int)PLAYER_TOP==HEADER_H,"Player header must end at the heatmap");
_Static_assert((int)COMPARE_TOP==HEADER_H,"Comparison header must end at the heatmap");

static void describe(char *b,size_t n,option_t key,const prefs_t *p);

typedef struct {
    int action;
    const char *title, *hint;
} settings_row_t;

static const struct { page_t page; settings_row_t rows[6]; } menus[]={
    {THERMAL_SETTINGS,{
        {PAGE_BASE+MEASURE,TR("测温","Measure"),TR("选点、区域、趋势","Spot, area, trend")},
        {PAGE_BASE+DISPLAY,TR("热像显示","Display"),TR("配色、色标、镜像","Colors, scale, flip")},
        {.action=EDIT_BASE+RATE}, {.action=EDIT_BASE+SAVE_THM},
        {RESET_OPEN,TR("重置热像设置","Reset thermal"),TR("保留照片与录像","Keep files")}
    }},
    {DISPLAY,{
        {.action=EDIT_BASE+PALETTE}, {.action=EDIT_BASE+RANGE}, {.action=EDIT_BASE+SMOOTH},
        {.action=EDIT_BASE+ISO}, {.action=EDIT_BASE+MIRROR}, {.action=EDIT_BASE+REFRESH_MODE}
    }},
    {SETTINGS,{
        {PAGE_BASE+SCREEN_SETTINGS,TR("屏幕与待机","Screen"),TR("亮度、旋转、待机","Light, rotate, sleep")},
#ifdef UI_NETWORK
        {NET_OPEN,TR("联网与更新","Network"),TR("Wi-Fi、更新、备份","Wi-Fi, OTA, backup")},
#endif
        {PAGE_BASE+STORAGE,TR("存储管理","Storage"),TR("传输、弹出、格式化","FTP, eject, format")},
        {DIAG_OPEN,TR("电池诊断","Battery"),TR("电压与波动","Voltage, ripple")},
        {MAINTENANCE_OPEN,TR("系统维护","Maintenance"),TR("校准、调试、重置","Touch, debug, reset")}
    }},
    {SCREEN_SETTINGS,{
        {.action=EDIT_BASE+LIGHT}, {.action=EDIT_BASE+ROTATE}, {.action=EDIT_BASE+DIM_DELAY}, {.action=EDIT_BASE+STANDBY_DELAY}
    }},
    {MAINTENANCE,{
        {SHOW_INFO,TR("设备信息","Device info"),TR("固件、探头、存储卡","Version, sensor, SD")}, {CAL_START,TR("触摸校准","Touch setup"),NULL},
#ifdef UI_NETWORK
        {REMOTE_OPEN,TR("远程调试","Remote debug"),TR("地址、配对、连接","Host, pair, link")},
#endif
        {.action=EDIT_BASE+DEBUG_MODE}, {FACTORY_OPEN,TR("恢复出厂设置","Factory reset"),TR("保留存档","Keep files")}
    }}
};

static const settings_row_t *settings_rows(page_t page,int *count)
{
    for (unsigned i=0;i<sizeof menus/sizeof *menus;i++) {
        if (menus[i].page!=page) continue;
        const settings_row_t *rows=menus[i].rows;
        *count=sizeof menus[i].rows/sizeof *rows;
        while (*count && !rows[*count-1].action) --*count;
        return rows;
    }
    *count=0;
    return NULL;
}

const char *setting_summary(const app_t *a,int action)
{
    if (action==CAL_START) {
        const touch_map_t *m=&a->mapping;
        return m->left || m->right || m->top || m->bottom ? TR("已校准","Calibrated") : TR("默认","Default");
    }
    if (action<EDIT_BASE || action>=EDIT_BASE+OPT_COUNT) {
        int count;
        const settings_row_t *rows=settings_rows(a->page,&count);
        for (int i=0;i<count;i++)
            if (rows[i].action==action && rows[i].hint) return rows[i].hint;
        return "";
    }
    option_t key=(option_t)(action-EDIT_BASE);
    if (!settings[key].title) {
        static char value[32];
        describe(value,sizeof value,key,&a->prefs);
        return value;
    }
    int i=setting_index(a,key,false);
    if (i>=0) return settings[key].choices[i].label;
    return key==RATE && a->hz==2 ? "2 Hz" : "—";
}

static void chevron(int x,int y,int dir,uint16_t color)
{
    for (int i=-5;i<=5;++i) rect(x+dir*(5-abs(i)),y+i,2,1,color);
}

static void back_button(app_t *a,int width,int height)
{
    labeled_area(a,BACK,0,0,width,height,TR("返回","Back"));
    int cy=height/2-1;
    rect(0,0,width,height,a->pressed==BACK ? FOCUS : HEADER);
    if (height==HEADER_H) rect(0,height-1,width,1,RULE);
    chevron(14,cy,-1,MINT);
    text_left(22,cy,TR("返回","Back"),MINT);
}

static void page_header(app_t *a,const char *title)
{
    rect(0,0,WIDTH,HEADER_H-1,HEADER);
    rect(0,HEADER_H-1,WIDTH,1,RULE);
    back_button(a,80,HEADER_H);
    text(160,17,title,INK);
}

static void measurement_menu(app_t *a)
{
    static const int actions[]={CENTER,SPOT,REGION,COMPARE_OPEN};
    static const char *titles[]={TR("中心","Center"),TR("点测","Spot"),TR("区域","Area"),TR("两点温差","Delta")};
    static const char *notes[]={TR("2×2 均值","2×2 mean"),TR("原始测温点","Raw pixel"),TR("最低 平均 最高","Min avg max"),TR("B 点减 A 点","B minus A")};
    int active=a->corner>=0 ? REGION : a->spot>=0 ? SPOT : CENTER;
    page_header(a,TR("测温","Measure"));
    button(a,EDIT_BASE+MARKERS,226,0,94,HEADER_H,TR("冷热标记","Markers"));
    for (int i=0;i<4;++i) {
        int x=8+154*(i%2), y=44+66*(i/2);
        button(a,actions[i],x,y,150,60,titles[i]);
        if (actions[i]==active) rect(x+2,y+2,3,56,MINT);
        text(x+75,y+48,notes[i],actions[i]==active ? MINT : SUB);
    }
    button(a,TREND_OPEN,8,180,150,52,TR("温度趋势","Trend"));
    button(a,WATCH_OPEN,162,180,150,52,TR("高温监测","High alert"));
}

static void album_screen(app_t *a)
{
    const album_t *album=&a->album;
    bool available=a->mounted && app_card_slot_free(a);
    static const char *filters[]={TR("全部","All"),TR("照片","Photo"),TR("录像","Video")};
    static const char *empty[]={TR("暂无存档","No files"),TR("暂无照片","No photos"),TR("暂无录像","No videos")};
    page_header(a,TR("相册","Album"));
    for (unsigned i=0;i<sizeof filters/sizeof *filters;++i) {
        int x=6+103*i;
        button(a,available ? ALBUM_FILTER_ALL+i : NONE,x,40,102,38,filters[i]);
        if (album->filter==i) rect(x+2,74,98,2,MINT);
    }
    if (!a->mounted) {
        text(160,130,TR("未检测到存储卡","No SD card"),SUB);
        return;
    }
    if (!album->files[0].id) text(160,130,available ? empty[album->filter] : TR("读取中","Loading"),SUB);
    char title[36];
    for (int i=0;i<PAGE_SIZE && album->files[i].id;++i) {
        const entry_t *file=&album->files[i];
        int y=81+i*37;
        snprintf(title,sizeof title,"%s  %07u",file->video ? TR("录像","Video") : TR("照片","Photo"),file->id);
        button(a,available ? ITEM_BASE+i : NONE,6,y,308,37,title);
        chevron(293,y+18,1,DIM);
    }
    unsigned pages=album_pages(album);
    button(a,available && album->page ? PREV_PAGE : NONE,6,194,104,44,TR("上一页","Prev"));
    button(a,available && album->page+1<pages ? NEXT_PAGE : NONE,210,194,104,44,TR("下一页","Next"));
    if (pages) {
        snprintf(title,sizeof title,"%u / %u",album->page+1,pages);
        text(160,216,title,SUB);
    }
}

static void settings_list(app_t *a)
{
    int count;
    const settings_row_t *rows=settings_rows(a->page,&count);
    page_header(a,titles[a->page]);
    for (int i=0;i<count;++i) {
        int id=rows[i].action,y=HEADER_H+i*(HEIGHT-HEADER_H)/count;
        int h=HEADER_H+(i+1)*(HEIGHT-HEADER_H)/count-y,mid=y+h/2-1;
        const char *name=rows[i].title;
        if (!name) {
            option_t key=(option_t)(id-EDIT_BASE);
            name=settings[key].title ? settings[key].title : options[key];
        }
        labeled_area(a,id,0,y,WIDTH,h,name);
        if (a->pressed==id) rect(0,y,WIDTH,h-1,FOCUS);
        text_left(14,mid,name,id==RESET_OPEN || id==FACTORY_OPEN ? 0xfd94 : INK);
        const char *hint=rows[i].hint;
        text_right(284,mid,hint ? hint : setting_summary(a,id),hint ? SUB : MINT);
        chevron(300,mid,1,DIM);
        rect(14,y+h-1,WIDTH-28,1,RULE);
    }
}

static void reset_screen(app_t *a)
{
    rect(0,0,WIDTH,HEADER_H-1,HEADER);
    rect(0,HEADER_H-1,WIDTH,1,RULE);
    text(160,17,TR("重置热像设置？","Reset thermal settings?"),INK);
    text(160,60,TR("测温、显示、刷新档位和照片格式","Measure, display, rate and"),INK);
    text(160,85,TR("将恢复默认值。","photo type return to defaults."),INK);
    text(160,114,TR("保留系统设置、照片和录像","System settings and files stay"),MINT);
    // A repeated tap on the original row (y >= 199) must never confirm.
    button(a,BACK,14,139,142,52,TR("取消","Cancel"));
    button(a,RESET_PREFS,164,139,142,52,TR("确认重置","Reset"));
}

static void factory_screen(app_t *a)
{
    rect(0,0,WIDTH,HEADER_H-1,HEADER);
    rect(0,HEADER_H-1,WIDTH,1,RULE);
    text(160,17,TR("恢复出厂设置","Factory reset"),INK);
    if (factory_busy(a)) {
        text(160,104,TR("正在恢复","Restoring"),INK);
        text(160,143,TR("请保持供电","Keep power on"),WARN);
        return;
    }
    text(160,66,TR("清除触摸校准和设备设置","Clears touch and settings"),INK);
    text(160,97,TR("清除 Wi-Fi 和调试配对","Clears Wi-Fi and debug pairing"),INK);
    text(160,128,TR("保留 SD 卡存档","SD files stay"),MINT);
    text(160,161,a->factory==FACTORY_FAILED ? TR("恢复未完成 请重试","Reset failed. Retry") : TR("确认后设备会重启","Device will restart"),WARN);
    button(a,BACK,4,192,156,44,TR("取消","Cancel"));
    button(a,app_factory_ready(a)?FACTORY_CONFIRM:NONE,160,192,156,44,TR("确认恢复","Reset"));
}

static void settings_detail(app_t *a)
{
    const setting_t *s=&settings[a->option];
    bool photo=a->option==SAVE_THM;
    int h=photo ? 56 : 36, y=HEADER_H;
    int selected=setting_index(a,a->option,true);
    area(a,BACK,0,0,68,HEADER_H);
    area(a,APPLY,252,0,68,HEADER_H);
    text_left(13,17,TR("取消","Cancel"),SUB);
    text(160,17,s->title,INK);
    text_right(307,17,TR("保存","Save"),MINT);
    for (int i=0;i<MAX_CHOICES && s->choices[i].label;++i,y+=h) {
        const choice_t *c=&s->choices[i];
        int mid=y+h/2;
        labeled_area(a,CHOICE_BASE+i,0,y,WIDTH,h,c->label);
        if (selected==i || a->pressed==CHOICE_BASE+i) rect(0,y,WIDTH,h-1,FOCUS);
        if (selected==i) {
            rect(0,y,3,h-1,MINT);
            for (int t=0;t<5;++t) rect(WIDTH-30+t,mid+t,3,2,MINT);
            for (int t=0;t<11;++t) rect(WIDTH-25+t,mid+4-t,3,2,MINT);
        }
        text_left(14,photo ? y+15 : mid,c->label,selected==i ? MINT : INK);
        if (photo) text_left(14,y+39,c->note,SUB);
        else if (c->note) text_right(WIDTH-48,mid,c->note,c->value==16 ? WARN : SUB);
        rect(14,y+h-1,WIDTH-28,1,RULE);
    }
    if (photo) text(160,y+23,TR("仅影响新照片，录像不变","New photos only. Video unchanged"),SUB);
    if (a->option==RATE) text(160,y+23,TR("修改档位时请保持供电","Keep power on during changes"),SUB);
}

static void describe(char *b,size_t n,option_t key,const prefs_t *p)
{
    const char *s=NULL;
    switch (key) {
        case MARKERS: s=p->markers==0?TR("热点","Hot"):p->markers==1?TR("冷热","Both"):TR("关闭","Off"); break;
        case ISO:
            if (p->iso) { snprintf(b,n,TR("%d°C 以上","From %d°C"),p->iso); return; }
            s=TR("关闭","Off"); break;
        case PALETTE: s=colors[p->color]; break;
        case RANGE: s=p->range==1?TR("锁定","Lock"):p->range==2?TR("手动","Manual"):TR("自动","Auto"); break;
        case SMOOTH: s=p->smooth?TR("开启","On"):TR("关闭","Off"); break;
        default: s="—"; break;
    }
    snprintf(b,n,"%s",s);
}

static void editor(app_t *a)
{
    char old[30],newval[30],buf[64];
    option_t key=a->option;
    describe(old,sizeof old,key,&a->prefs);
    describe(newval,sizeof newval,key,&a->draft);
    snprintf(buf,sizeof buf,TR("当前 %s","Now %s"),old);
    text(160,52,buf,MUTE);
    text(160,91,newval,WHITE);
    button(a,LESS,12,67,64,48,"-");
    button(a,MORE,244,67,64,48,"+");
    if (key==RANGE && a->draft.range) {
        if (a->draft.range==2) {
            button(a,LOW_DOWN,2,124,40,46,"-"); button(a,LOW_UP,112,124,40,46,"+");
            button(a,HIGH_DOWN,168,124,40,46,"-"); button(a,HIGH_UP,278,124,40,46,"+");
        }
        snprintf(buf,sizeof buf,"%d°C",a->draft.low); text(77,147,buf,CYAN);
        snprintf(buf,sizeof buf,"%d°C",a->draft.high); text(243,147,buf,AMBER);
    } else if (key==PALETTE) {
        uint16_t preview[256];
        ui_palette(preview,a->draft.color);
        for (int i=0;i<256;++i) rect(32+i,132,1,22,preview[i]);
    } else if (key==SMOOTH) {
        text(160,136,TR("平滑热图，减少颗粒感","Smooth out grain"),SUB);
        text(160,159,TR("测温读数和等温高亮不变","Readings and highlights stay"),SUB);
    }
    button(a,BACK,4,183,154,54,TR("取消","Cancel"));
    button(a,APPLY,162,183,154,54,TR("确定","OK"));
}

static void disk(int cx,int cy,int radius,int inner,uint16_t color)
{
    for (int y=-radius;y<=radius;y++) for (int x=-radius;x<=radius;x++) {
        int d=x*x+y*y;
        if (d<=radius*radius+radius/2 && (inner<0 || d>inner*inner)) rect(cx+x,cy+y,1,1,color);
    }
}

#ifdef UI_NETWORK
static void network_header(app_t *a,bool back)
{
    rect(0,0,WIDTH,HEADER_H-1,HEADER);
    rect(0,HEADER_H-1,WIDTH,1,RULE);
    text(160,17,network_page_name(a->page),INK);
    if (back) back_button(a,72,HEADER_H);
}

static void network_row(app_t *a,int id,int y,int h,const char *title,const char *value,uint16_t color)
{
    labeled_area(a,id,0,y,WIDTH,h,title);
    if (a->pressed==id) rect(0,y,WIDTH,h-1,FOCUS);
    int mid=y+h/2;
    bool toggle=id==WIFI_POWER;
    text_left(14,mid,title,INK);
    text_right(toggle ? 306 : 282,mid,value,color);
    if (!toggle) chevron(300,mid,1,DIM);
    rect(14,y+h-1,WIDTH-28,1,RULE);
}

static void network_footer(app_t *a,int left,const char *left_label,int right,const char *right_label)
{
    if (right_label) {
        button(a,left,4,190,156,46,left_label);
        button(a,right,160,190,156,46,right_label);
    } else button(a,left,4,190,312,46,left_label);
}

// Copy a display line at a glyph boundary. Unifont substitutes ? for glyphs
// outside the firmware subset.
static const char *network_line(const char *start,int width,char line[120])
{
    const char *end=start;
    int used=0;
    while (*end && *end!='\n') {
        const char *next=end;
        int next_width=font[glyph_index(&next)].width;
        if (used+next_width>width || next-start>=120) break;
        used+=next_width;
        end=next;
    }
    memcpy(line,start,end-start);
    line[end-start]=0;
    return *end=='\n' ? end+1 : end;
}

static void wifi_password(app_t *a)
{
    network_ui_t *n=&a->network;
    bool connecting=n->link==WIFI_CONNECTING;
    network_header(a,!connecting);
    char ssid[120];
    network_line(n->aps[n->selected].ssid,220,ssid);
    text_left(14,51,ssid,MINT);
    if (connecting) {
        text(160,113,TR("正在连接 Wi-Fi","Connecting to Wi-Fi"),INK);
        return;
    }
    button(a,WIFI_SHOW,244,36,72,30,n->reveal ? TR("隐藏","Hide") : TR("显示","Show"));
    rect(4,66,312,28,FOCUS);
    char field[27],count[16];
    size_t len=strlen(n->password), shown=len>26 ? 26 : len;
    if (n->reveal) memcpy(field,n->password+len-shown,shown);
    else memset(field,'*',shown);
    field[shown]=0;
    text_left(13,80,len ? field : TR("网络密码","Password"),len ? INK : SUB);
    snprintf(count,sizeof count,"%u/%u",(unsigned)len,(unsigned)WIFI_PASS_MAX);
    text_right(306,80,count,SUB);
    if (n->wifi_error) text_left(10,102,wifi_issue(n->wifi_error),WARN);
    static const int columns[]={10,9,7};
    const char *keys=wifi_keys[n->symbols][n->alternate];
    size_t length=strlen(keys);
    unsigned key=0;
    for (int row=0;row<3;++row) {
        int left=(WIDTH-columns[row]*32)/2;
        for (int col=0;col<columns[row] && key<length;++col,++key) {
            char glyph[]={keys[key],0};
            button(a,WIFI_KEY_BASE+key,left+col*32,110+32*row,32,32,glyph);
        }
    }
    button(a,WIFI_MODE,4,206,78,32,n->symbols ? "ABC" : "123");
    button(a,WIFI_CASE,82,206,78,32,n->symbols ? (n->alternate ? TR("符号 1","Sym 1") : TR("符号 2","Sym 2")) :
        n->alternate ? TR("小写","abc") : TR("大写","ABC"));
    button(a,WIFI_SPACE,160,206,78,32,TR("空格","Space"));
    button(a,WIFI_DELETE,238,206,78,32,TR("删除","Del"));
    button(a,WIFI_CONNECT,236,0,84,36,TR("保存连接","Join"));
}

static void network_progress(unsigned progress)
{
    char percent[10];
    snprintf(percent,sizeof percent,"%u%%",progress);
    text(160,132,percent,INK);
    rect(20,151,280,8,RULE);
    rect(20,151,(int)(280*progress/100),8,MINT);
}

static void ota_screen(app_t *a)
{
    network_ui_t *n=&a->network;
    char version[24];
    snprintf(version,sizeof version,"v%s",a->version);
    text_left(14,56,TR("当前版本","Version"),SUB);
    text_right(306,56,version,INK);
    rect(14,74,292,1,RULE);
    bool error=n->update==OTA_FAILED || n->update==OTA_ROLLED_BACK;
    text(160,100,ota_status(n->update),error ? WARN : MINT);
    switch (n->update) {
        case OTA_AVAILABLE:
            snprintf(version,sizeof version,"v%s",n->candidate);
            text(160,142,version,INK);
            network_footer(a,OTA_DETAILS,TR("版本说明","Release notes"),OTA_ASK,TR("继续安装","Continue"));
            break;
        case OTA_CHECKING:
            text(160,146,TR("正在查询版本","Checking version"),SUB);
            break;
        case OTA_PREPARING:
            text(160,146,TR("正在暂停采集","Pausing capture"),SUB);
            break;
        case OTA_DOWNLOADING: case OTA_WRITING: {
            network_progress(n->progress);
            if (n->update==OTA_DOWNLOADING) network_footer(a,OTA_CANCEL,TR("取消下载","Cancel"),NONE,NULL);
            else text(160,180,TR("请保持供电","Keep power on"),SUB);
            break;
        }
        case OTA_VERIFYING: case OTA_RESTARTING: case OTA_SELF_TEST:
            text(160,134,TR("请保持供电","Keep power on"),INK);
            text(160,171,TR("此阶段不可取消","Cannot cancel now"),SUB);
            break;
        case OTA_ROLLED_BACK:
            text(160,133,TR("启动自检失败","Boot test failed"),WARN);
            text(160,160,TR("校准、设置和 SD 卡存档保留","Touch, settings and files kept"),INK);
            network_footer(a,BACK,TR("完成","Done"),NONE,NULL);
            break;
        case OTA_SUCCESS:
            text(160,131,TR("启动自检通过","Boot test passed"),INK);
            text(160,160,TR("校准、设置和 SD 卡存档保留","Touch, settings and files kept"),SUB);
            network_footer(a,BACK,TR("完成","Done"),NONE,NULL);
            break;
        case OTA_FAILED:
            text(160,140,ota_issue(n->ota_error),WARN);
            network_footer(a,OTA_CHECK,TR("重新检查","Recheck"),WIFI_OPEN,n->link!=WIFI_CONNECTED ? TR("设置 Wi-Fi","Wi-Fi") : NULL);
            break;
        case OTA_CANCELLED:
            text(160,140,TR("当前版本继续运行","Current version still active"),INK);
            network_footer(a,OTA_CHECK,TR("重新检查","Recheck"),NONE,NULL);
            break;
        default:
            network_footer(a,OTA_CHECK,TR("检查更新","Check updates"),NONE,NULL);
            break;
    }
}

static void ota_notes(app_t *a)
{
    network_ui_t *n=&a->network;
    char line[120];
    snprintf(line,sizeof line,"v%s",n->candidate);
    text_left(14,58,line,MINT);
    const char *notes=n->notes && *n->notes ? n->notes : TR("此版本未提供说明","No release notes");
    enum { LINES=5 };
    for (unsigned i=0;*notes && i<n->notes_page*LINES;++i) notes=network_line(notes,292,line);
    for (int i=0;*notes && i<LINES;++i) {
        notes=network_line(notes,292,line);
        text_left(14,84+i*20,line,INK);
    }
    if (n->notes_page || *notes) {
        button(a,n->notes_page ? OTA_NOTES_PREV : NONE,4,190,76,46,TR("上页","Prev"));
        button(a,*notes ? OTA_NOTES_NEXT : NONE,80,190,80,46,TR("下页","Next"));
        button(a,OTA_ASK,160,190,156,46,TR("继续安装","Continue"));
    } else network_footer(a,OTA_ASK,TR("继续安装","Continue"),NONE,NULL);
}

const char *backup_status(const network_ui_t *n)
{
    if (n->backup==BACKUP_ASK) return n->restoring ? TR("还原本机最新备份？","Restore latest backup?") : TR("确认备份到服务器？","Back up to server?");
    static const char *const labels[]={
        [BACKUP_IDLE]="",
        [BACKUP_WAIT]=TR("正在准备","Preparing"), [BACKUP_SAVING]=TR("正在读取并加密","Reading and encrypting"),
        [BACKUP_UPLOADING]=TR("正在上传备份","Uploading"), [BACKUP_REUPLOADING]=TR("正在重试上传","Retrying upload"),
        [BACKUP_RECEIPT]=TR("等待服务器确认","Waiting for server"),
        [BACKUP_LISTING]=TR("正在查找本机备份","Finding backup"), [BACKUP_DOWNLOADING]=TR("正在下载备份","Downloading backup"),
        [BACKUP_CHECKING]=TR("正在校验备份","Checking backup"), [BACKUP_WRITING]=TR("正在写入设置","Writing settings"),
        [BACKUP_READBACK]=TR("正在回读校验","Checking saved data"), [BACKUP_RESTARTING]=TR("还原成功，正在重启","Restored. Restarting"),
        [BACKUP_SAVED]=TR("备份成功","Backup complete"), [BACKUP_DUPLICATE]=TR("已是最新备份","Already backed up"),
        [BACKUP_OFFLINE]=TR("请先连接 Wi-Fi","Connect Wi-Fi first"), [BACKUP_BUSY]=TR("请等待设备空闲","Device busy. Wait"),
        [BACKUP_NO_CONFIG]=TR("未配置备份服务","No backup service"), [BACKUP_CLOCK]=TR("无法同步时间","Time sync failed"),
        [BACKUP_DENIED]=TR("设备密钥无效","Invalid device key"), [BACKUP_DISABLED]=TR("服务器未启用备份","Server backup disabled"),
        [BACKUP_MISSING]=TR("没有本机备份","No backup found"), [BACKUP_LIMIT]=TR("项目已归档或备份已满","Archived or quota full"),
        [BACKUP_SERVICE]=TR("备份服务暂不可用","Service unavailable"), [BACKUP_TRANSFER]=TR("传输失败 请重试","Transfer failed. Retry"),
        [BACKUP_TIMEOUT]=TR("网络请求超时","Network timeout"), [BACKUP_CERTIFICATE]=TR("证书校验失败","Certificate error"),
        [BACKUP_NO_MEMORY]=TR("可用内存不足","Low memory"), [BACKUP_INVALID]=TR("备份校验失败","Invalid backup"),
        [BACKUP_LAYOUT]=TR("备份格式或分区不兼容","Incompatible backup"), [BACKUP_READ_ERROR]=TR("设置读取失败 请重试","Read failed. Retry"),
        [BACKUP_NVS_ERROR]=TR("设置存储异常，请重置","Settings error. Reset"), [BACKUP_RESET_ASK]=TR("确认清空本机全部设置？","Clear all local settings?"),
        [BACKUP_RESETTING]=TR("正在重置","Resetting"), [BACKUP_RETRYING]=TR("正在重试","Retrying"),
        [BACKUP_RESET_FAILED]=TR("重置失败 请重试","Reset failed. Retry")
    };
    return labels[n->backup];
}

static void backup_screen(app_t *a)
{
    network_ui_t *n=&a->network;
    backup_state_t state=n->backup;
    int percent=backup_percent(n);
    bool fault=state>=BACKUP_NVS_ERROR;
    bool active=backup_locked(state);
    network_header(a,!active);
    if (state==BACKUP_ASK) {
        // Keep the confirmation target outside the menu row that opened it.
        if (n->restoring) {
            text(160,59,backup_status(n),AMBER);
            text(160,88,TR("覆盖设置和 Wi-Fi 配置","Replaces settings and Wi-Fi"),INK);
            text(160,114,TR("保留 SD 卡文件","SD files stay"),SUB);
            button(a,BACK,4,132,156,46,TR("取消","Cancel"));
            button(a,BACKUP_CONFIRM,160,132,156,46,TR("确认还原","Restore"));
            text(160,207,TR("还原后自动重启，请勿断电","Restarts. Keep power on"),AMBER);
        } else {
            text(160,70,backup_status(n),MINT);
            text(160,103,TR("加密上传全部设置","Encrypt and upload settings"),INK);
            text(160,130,TR("包含 Wi-Fi 密码和调试地址","Includes Wi-Fi key and debug IP"),INK);
            text(160,157,TR("不含 SD 卡文件","Excludes SD files"),SUB);
            network_footer(a,BACK,TR("取消","Cancel"),BACKUP_CONFIRM,TR("确认备份","Back up"));
        }
    } else if (state==BACKUP_RESET_ASK) {
        text(160,69,backup_status(n),WARN);
        text(160,101,TR("清除配网、校准和探头原档","Clears Wi-Fi, touch, sensor data"),INK);
        text(160,127,TR("升级历史也将清除","Update history will be lost"),INK);
        text(160,157,TR("保留 SD 卡和服务器备份","SD and cloud backups stay"),MINT);
        network_footer(a,NVS_CONFIRM,TR("确认重置","Reset"),BACK,TR("取消","Cancel"));
    } else if (state==BACKUP_NVS_ERROR || state==BACKUP_RESET_FAILED) {
        text(160,90,backup_status(n),WARN);
        text(160,129,TR("重置后可联网还原备份","Restore online after reset"),SUB);
        network_footer(a,NVS_RETRY,TR("重试","Retry"),NVS_RESET,TR("重置设置","Reset"));
    } else if (percent>=0) {
        text(160,62,n->restoring ? TR("还原","Restore") : TR("备份","Backup"),SUB);
        text(160,100,backup_status(n),percent==100 ? MINT : INK);
        network_progress(percent);
        if (active) text(160,193,n->restoring ? TR("请勿断电","Keep power on") : TR("请保持网络连接","Stay online"),AMBER);
        else network_footer(a,BACK,TR("完成","Done"),NONE,NULL);
    } else {
        text(160,76,fault ? TR("设置存储","Settings data") : n->restoring ? TR("还原","Restore") : TR("备份","Backup"),SUB);
        text(160,112,backup_status(n),active ? INK : WARN);
        if (active) text(160,150,TR("请勿断电","Keep power on"),AMBER);
        else {
            if (n->restoring) text(160,150,TR("本机设置未更改","Local settings unchanged"),SUB);
            network_footer(a,BACK,TR("完成","Done"),WIFI_OPEN,n->link!=WIFI_CONNECTED ? TR("设置 Wi-Fi","Wi-Fi") : NULL);
        }
    }
}

static void network_screen(app_t *a)
{
    network_ui_t *n=&a->network;
    if (a->page==BACKUP_STATUS) { backup_screen(a); return; }
    if (a->page==WIFI_PASSWORD) { wifi_password(a); return; }
    network_header(a,!ota_installing(n->update));
    switch (a->page) {
        case NETWORK_SETTINGS:
            network_row(a,WIFI_OPEN,36,50,TR("Wi-Fi 设置","Wi-Fi"),n->wifi_error==WIFI_SAVE_FAILED ?
                wifi_issue(n->wifi_error) : wifi_status(n->link),
                n->wifi_error==WIFI_SAVE_FAILED ? WARN : n->link==WIFI_CONNECTED ? MINT : SUB);
            network_row(a,OTA_OPEN,86,50,TR("检查更新","Check updates"),n->update==OTA_AVAILABLE ? TR("有新版本","Available") : "",MINT);
            network_row(a,BACKUP_START,136,50,TR("备份","Backup"),TR("全部设置和 Wi-Fi","Settings and Wi-Fi"),SUB);
            network_row(a,RESTORE_START,186,50,TR("还原","Restore"),TR("覆盖全部设置并重启","Overwrite and reboot"),AMBER);
            break;
        case REMOTE_DEBUG: {
            remote_ui_t *r=&n->remote;
            static const char *const states[]={
                TR("已关闭","Off"),TR("等待 Wi-Fi","Waiting for Wi-Fi"),TR("正在连接","Connecting"),TR("已连接 · 只读","Read only"),TR("连接失败 正在重试","Failed. Retrying"),
                TR("地址不在当前局域网","Host outside LAN"),TR("已暂停","Paused"),TR("无法保存设置","Cannot save settings"),TR("调试内存不足","Low debug memory"),TR("配对码已过期","Code expired")
            };
            if (!r->enabled) {
                network_row(a,REMOTE_EDIT,36,46,TR("电脑地址","PC address"),r->address[0] ? r->address : TR("未设置","Unset"),SUB);
                network_row(a,REMOTE_KEYS,82,46,TR("设备配对","Pair device"),r->code[0] ? TR("已生成配对码","Code ready") : TR("未设置","Unset"),SUB);
            } else text(160,64,r->address,INK);
            text(160,151,r->executing ? TR("已连接 · 可执行","Commands on") : states[r->state],r->state==REMOTE_ONLINE ? MINT : SUB);
            if (r->enabled || r->code[0]) {
                const char *permission=r->executing ? TR("撤销授权","Revoke") : TR("允许执行 5 分钟","Allow for 5 min");
                network_footer(a,REMOTE_TOGGLE,r->enabled ? TR("断开","Unlink") : TR("连接","Link"),
                               REMOTE_EXECUTE,r->state==REMOTE_ONLINE ? permission : NULL);
            }
            break;
        }
        case REMOTE_ADDRESS: {
            remote_ui_t *r=&n->remote;
            bool save_failed=r->state==REMOTE_SAVE_FAILED;
            text(160,52,r->invalid_address ? TR("请输入 IPv4 和可选端口","Enter IPv4 and optional port") : save_failed ? TR("无法保存设置","Cannot save settings") :
                 r->draft[0] ? r->draft : TR("IPv4 地址","IPv4"),r->invalid_address || save_failed ? WARN : INK);
            static const char *const keys[]={"1","2","3","4","5","6","7","8","9",".","0",":"};
            for (int i=0;i<12;++i)
                button(a,REMOTE_DIGIT+i,4+(i%3)*104,67+(i/3)*30,104,29,keys[i]);
            network_footer(a,REMOTE_DELETE,TR("删除","Del"),REMOTE_SAVE,TR("保存","Save"));
            break;
        }
        case REMOTE_PAIR: {
            remote_ui_t *r=&n->remote;
            if (r->code[0]) {
                text(160,64,TR("在电脑接收端输入配对码","Enter code on PC"),INK);
                text(160,104,r->code,MINT);
                text(160,151,TR("生成后 5 分钟内可连接","Connect within 5 minutes"),SUB);
            } else text(160,95,r->state==REMOTE_CODE_EXPIRED ? TR("配对码已过期","Code expired") : TR("联网后可生成配对码","Connect Wi-Fi to pair"),SUB);
            if (n->link==WIFI_CONNECTED && r->address[0])
                network_footer(a,REMOTE_PAIR_NEW,r->code[0] ? TR("重新生成配对码","New code") : TR("生成配对码","Get code"),NONE,NULL);
            break;
        }
        case WIFI_SETTINGS: {
            bool off=n->link==WIFI_OFF;
            network_row(a,WIFI_POWER,36,44,"Wi-Fi",off ? TR("开启","On") : TR("关闭","Off"),MINT);
            text_left(14,100,TR("连接状态","Status"),SUB);
            text_right(306,100,wifi_status(n->link),n->link==WIFI_CONNECTED ? MINT : INK);
            text_left(14,128,n->saved_ssid ? TR("已保存的网络","Saved Wi-Fi") : TR("尚未保存网络","No saved Wi-Fi"),SUB);
            if (n->saved_ssid) text_left(14,153,n->saved_ssid,INK);
            if (n->wifi_error) text_left(14,176,wifi_issue(n->wifi_error),WARN);
            network_footer(a,!off && n->link!=WIFI_CONNECTING ? WIFI_FIND : NONE,TR("选择网络","Pick network"),
                n->saved_ssid ? WIFI_EDIT_FORGET : NONE,TR("忘记网络","Forget network"));
            break;
        }
        case WIFI_SCAN: {
            if (n->scanning || !n->ap_count)
                text(160,102,n->scanning ? TR("正在扫描","Scanning") :
                    n->wifi_error==WIFI_SCAN_FAILED ? wifi_issue(n->wifi_error) : TR("未找到网络","No networks"),SUB);
            unsigned first=n->ap_page*WIFI_SCAN_ROWS;
            for (unsigned row=0;!n->scanning && row<WIFI_SCAN_ROWS && first+row<n->ap_count;++row) {
                const wifi_ap_t *ap=&n->aps[first+row];
                char ssid[120];
                network_line(ap->ssid,220,ssid);
                network_row(a,WIFI_AP_BASE+row,36+(int)row*48,48,ssid,ap->secure ? TR("加密","Secure") : TR("开放","Open"),SUB);
            }
            if (n->ap_count>WIFI_SCAN_ROWS) {
                button(a,n->ap_page ? WIFI_PREV : NONE,4,190,76,46,TR("上页","Prev"));
                button(a,WIFI_FIND,80,190,160,46,TR("重新扫描","Rescan"));
                button(a,first+WIFI_SCAN_ROWS<n->ap_count ? WIFI_NEXT : NONE,240,190,76,46,TR("下页","Next"));
            } else network_footer(a,n->scanning ? NONE : WIFI_FIND,TR("重新扫描","Rescan"),NONE,NULL);
            break;
        }
        case WIFI_FORGET:
            text(160,91,n->saved_ssid,INK);
            text(160,134,TR("忘记后需重新连接","You will need to reconnect"),SUB);
            network_footer(a,BACK,TR("取消","Cancel"),WIFI_ERASE,TR("确认忘记","Forget"));
            break;
        case OTA_UPDATE:
            ota_screen(a);
            break;
        case OTA_NOTES:
            ota_notes(a);
            break;
        case OTA_CONFIRM: {
            char version[40];
            snprintf(version,sizeof version,TR("安装 v%s","Install v%s"),n->candidate);
            text(160,66,version,MINT);
            text(160,103,TR("保留触摸校准和设备设置","Touch and settings stay"),INK);
            text(160,132,TR("保留 SD 卡存档","SD files stay"),INK);
            text(160,164,TR("安装期间请保持供电","Keep power on during install"),WARN);
            network_footer(a,BACK,TR("取消","Cancel"),!a->busy && !a->storage_cmd ? OTA_INSTALL : NONE,TR("确认安装","Install update"));
            break;
        }
        default: break;
    }
}
#endif

static void rounded_rect(int x,int y,int w,int h,int r,uint16_t color)
{
    rect(x+r,y,w-2*r,h,color);
    rect(x,y+r,w,h-2*r,color);
    for (int i=0;i<4;i++)
        disk(x+(i&1 ? w-r-1 : r),y+(i&2 ? h-r-1 : r),r,-1,color);
}

static void launcher_gear(int x,int y)
{
    const int radius=14, tooth=4;
    for (int i=-1;i<=1;i++) for (int j=-1;j<=1;j++) {
        if (!i && !j) continue;
        int d=i && j ? 10 : radius;
        rounded_rect(x+i*d-tooth,y+j*d-tooth,2*tooth+1,2*tooth+1,tooth/2,0xb67c);
    }
    disk(x,y,radius,-1,0xb67c);
    disk(x,y,radius-2,-1,0x5350);
    disk(x,y,radius/2,-1,0xe79f);
    disk(x,y,radius/2-2,-1,0x1126);
}

static void launcher_icon(int action,int x,int y)
{
    switch (action) {
        case PAGE_BASE+HOME:
            for (int i=-1;i<=1;i+=2) for (int j=-1;j<=1;j+=2) {
                rect(x+16*i-1,y+10*j-3,2,7,0xfd8d);
                rect(x+13*i-3,y+13*j-1,7,2,0xfd8d);
            }
            for (int d=-4;d<=4;d++) disk(x+d,y-d,10,-1,0x8abb);
            for (int d=-3;d<=3;d++) disk(x+d,y-d,8,-1,0xf22d);
            for (int d=-2;d<=2;d++) disk(x+d,y-d,6,-1,0xfc47);
            disk(x+2,y-2,4,-1,0xffb3);
            break;
        case SOUND_OPEN: {
            static const int heights[]={6,16,24,32,16,20,7};
            for (int i=0;i<7;i++)
                rounded_rect(x-17+5*i,y-heights[i]/2,4,heights[i],1,i<4 ? MINT : 0x4ddf);
            break;
        }
        case PAGE_BASE+ALBUM:
            rounded_rect(x-17,y-9,32,24,4,0xa47f);
            rounded_rect(x-15,y-7,28,20,2,0x1126);
            rounded_rect(x-13,y-14,31,25,4,0xc55f);
            rounded_rect(x-11,y-12,27,21,3,0x49d0);
            disk(x+10,y-6,3,-1,0xfed2);
            for (int i=-10;i<=14;i++) {
                int h=i<3 ? 11-abs(i+3)*3/2 : 7-abs(i-8);
                if (h>0) rect(x+i,y+7-h,1,h,0xb4df);
            }
            break;
        case PAGE_BASE+SETTINGS:
            launcher_gear(x,y);
            break;
    }
}

#ifdef UI_NETWORK
static void launcher_wifi(int cx,wifi_state_t link)
{
    uint16_t color=link==WIFI_CONNECTED ? MINT : link==WIFI_CONNECTING ? AMBER : SUB;
    // Link state only. No RSSI measurement is available on this screen.
    for (int y=3;y<=13;y++) for (int x=-y;x<=y;x++) {
        int r2=x*x+y*y;
        if ((r2>=16 && r2<36) || (r2>=64 && r2<100) || (r2>=144 && r2<196))
            rect(cx+x,26-y,1,1,color);
    }
    disk(cx,26,2,-1,color);
    text_left(cx+14,20,wifi_status(link),color);
}
#endif

static void launcher(app_t *a)
{
    enum { EDGE=8, GAP=6, TILE_W=(WIDTH-2*EDGE-GAP)/2, KEY_W=56,
           POWER_X=WIDTH-EDGE-KEY_W, FTP_X=POWER_X-GAP-KEY_W };
    static const struct { int action; const char *title; } tiles[]={
        {PAGE_BASE+HOME,TR("热像仪","Camera")}, {SOUND_OPEN,TR("频谱仪","Spectrum")},
        {PAGE_BASE+ALBUM,TR("相册","Album")}, {PAGE_BASE+SETTINGS,TR("系统设置","Settings")}
    };
    battery_label(EDGE-2,11,a->battery);
    // Extend touch targets outwards only. The gap between keys is inactive.
#ifdef UI_NETWORK
    launcher_wifi(108,a->network.link);
    labeled_area(a,SHARE_OPEN,FTP_X-EDGE,0,KEY_W+EDGE,40,TR("FTP 传输","FTP"));
    rounded_rect(FTP_X,5,KEY_W,30,5,a->pressed==SHARE_OPEN ? FOCUS : 0x1126);
    int arrows=FTP_X+KEY_W/2;
    for (int dir=-1;dir<=1;dir+=2) {
        int y=20-dir*4;
        uint16_t color=dir>0 ? MINT : 0x4ddf;
        rect(arrows-8,y-1,17,2,color);
        for (int i=-4;i<=4;i++) rect(arrows-1+dir*(8-abs(i)),y+i,3,1,color);
    }
#endif
    labeled_area(a,SHUTDOWN,POWER_X,0,KEY_W+EDGE,40,TR("关机","Power off"));
    uint16_t power=a->pressed==SHUTDOWN ? 0x7226 : 0x2905;
    rounded_rect(POWER_X,5,KEY_W,30,5,power);
    int center=POWER_X+KEY_W/2;
    disk(center,21,8,6,0xfd94);
    rect(center-4,12,9,7,power);
    rect(center-1,11,3,9,0xfd94);
    const int height=(HEIGHT-44-GAP-EDGE)/2;
    for (unsigned i=0;i<sizeof tiles/sizeof tiles[0];i++) {
        int x=EDGE+(TILE_W+GAP)*(i%2),y=44+(height+GAP)*(i/2),id=tiles[i].action;
        bool busy=id==PAGE_BASE+ALBUM && !app_card_slot_free(a);
        if (!busy) labeled_area(a,id,x,y,TILE_W,height,tiles[i].title);
        rounded_rect(x,y,TILE_W,height,8,0x29ea);
        rounded_rect(x+1,y+1,TILE_W-2,height-2,7,a->pressed==id ? 0x036e : 0x1126);
        launcher_icon(id,x+TILE_W/2,y+height/3);
        text(x+TILE_W/2,y+height-19,tiles[i].title,busy ? DIM : INK);
    }
}

static void device_info(const app_t *a)
{
    char line[40];
    if (a->version) snprintf(line,sizeof line,"v%s",a->version);
    text_right(308,17,a->version ? line : "DEV",MINT);
    text_left(12,52,TR("主控","CPU"),SUB);
    text_right(308,52,"ESP32-S3",INK);
    text_left(12,76,TR("热像探头","Sensor"),SUB);
    text_right(308,76,"MLX90642BCB  32×24",INK);
    rect(164,91,1,42,RULE);
    text_left(12,100,TR("I2C 地址","I2C addr"),SUB);
    snprintf(line,sizeof line,"0x%02X",a->address);
    text_right(156,100,a->address ? line : "--",INK);
    text_left(178,100,TR("刷新档位","Rate"),SUB);
    snprintf(line,sizeof line,"%d Hz",a->hz);
    text_right(308,100,a->hz ? line : "--",INK);
    text_left(12,124,TR("I2C 错误","I2C errors"),SUB);
    snprintf(line,sizeof line,"%u",a->errors);
    text_right(156,124,line,a->errors ? WARN : INK);
    text_left(178,124,TR("未显示","Skipped"),SUB);
    snprintf(line,sizeof line,"%u",a->skipped);
    text_right(308,124,line,INK);
    rect(12,146,296,1,RULE);
    text_left(12,171,TR("存储卡","SD card"),SUB);
    if (a->mounted) snprintf(line,sizeof line,TR("%u MB 可用","%u MB free"),a->free_mb);
    text_right(308,171,a->mounted ? line : TR("未挂载","Offline"),a->mounted ? MINT : SUB);
    text_left(12,208,TR("屏幕","Screen"),SUB);
    text_right(308,208,"320 × 240",INK);
}

#ifdef UI_NETWORK
static void share_screen(app_t *a)
{
    const share_view_t *v=&a->share.view;
    char line[64];
    page_header(a,TR("FTP 传输","FTP"));
    if (v->phase==SHARE_IDLE) {
        bool wifi=a->network.link==WIFI_CONNECTED;
        text(160,58,a->notice ? a->notice : !a->mounted ? TR("请先挂载存储卡","Mount SD card first") : !wifi ? TR("请先连接 Wi-Fi","Connect Wi-Fi first") : TR("请在可信局域网使用","Use a trusted LAN"),AMBER);
        text(160,88,TR("FTP 明文传输 · 被动模式","Plain FTP, passive mode"),SUB);
        text(160,113,TR("授权后可读写整张 SD 卡","Full SD read/write access"),INK);
        text(160,137,TR("删除和覆盖无法撤销","Deletes and writes are final"),INK);
        button(a,wifi ? (a->mounted && !a->busy && !a->storage_cmd ? SHARE_START : NONE) : SHARE_WIFI,
               10,178,300,50,wifi ? TR("开启 FTP","Start FTP") : TR("联网与更新","Network"));
        return;
    }
    if (a->share.stop || v->phase==SHARE_FINISHING || v->phase==SHARE_STARTING) {
        text(160,105,v->phase==SHARE_STARTING && !a->share.stop ? TR("正在开启","Starting") : TR("正在关闭","Closing"),MINT);
        return;
    }
    if (v->phase==SHARE_PAIR) {
        text(160,56,TR("允许这台设备读写全卡？","Allow full SD access?"),INK);
        text(160,82,v->peer,MINT);
        text(160,113,TR("可下载、覆盖或删除所有文件","May read, replace or delete files"),AMBER);
        text(160,140,TR("核对地址后再允许","Check address before allowing"),SUB);
        button(a,SHARE_CLOSE,6,176,148,52,TR("拒绝并关闭","Deny & stop"));
        button(a,SHARE_ALLOW,158,176,156,52,TR("允许读写","Allow"));
        return;
    }
    snprintf(line,sizeof line,"%s:2121",v->address);
    text(160,58,line,MINT);
    if (v->phase==SHARE_LISTEN) {
        text(160,87,TR("普通 FTP   用户名  mlx","Plain FTP   User mlx"),INK);
        snprintf(line,sizeof line,TR("临时密码  %s","Password  %s"),v->code);
        text(160,118,line,MINT);
        text(160,149,TR("3 分钟内登录并在此确认","Log in and approve in 3 min"),SUB);
    } else {
        snprintf(line,sizeof line,TR("已授权  %s","Allowed  %s"),v->peer);
        text(160,86,line,INK);
        snprintf(line,sizeof line,TR("收 %llu KiB   发 %llu KiB","In %llu KiB   Out %llu KiB"),
                 (unsigned long long)(v->received/1024),(unsigned long long)(v->sent/1024));
        text(160,117,line,MINT);
        text(160,148,TR("空闲 5 分钟自动关闭","Closes after 5 min idle"),SUB);
    }
    button(a,SHARE_CLOSE,10,180,300,48,TR("关闭 FTP","Stop FTP"));
}
#endif

static void menu(app_t *a)
{
    rect(0,0,WIDTH,HEIGHT,BG);
    if (a->page==FORMAT_BUSY) {
        text(160,95,TR("正在格式化 SD 卡","Formatting SD"),INK);
        text(160,134,TR("请勿拔卡或断电","Keep card in and power on"),AMBER);
        return;
    }
    if (a->page==FORMAT_CHECK || a->page==FORMAT_FINAL) {
        bool final=a->page==FORMAT_FINAL;
        page_header(a,TR("格式化 SD 卡","Format SD"));
        text(160,64,final ? TR("最后确认：清空整张卡？","Last check: erase card?") : TR("这会删除 SD 卡的全部内容","Deletes everything on the card"),WARN);
        text(160,98,final ? TR("无法撤销，请确认已备份","Permanent. Back up first") : TR("包括照片、录像和其他文件","Photos, videos and other files"),INK);
        text(160,129,final ? TR("格式化期间请勿拔卡或断电","Keep card in and power on") : TR("其他文件也会被删除","Other files will also be lost"),SUB);
        // Swap sides so a repeated tap never carries through to erasure.
        button(a,BACK,final ? 162 : 6,166,152,54,TR("取消","Cancel"));
        button(a,final ? FORMAT_CONFIRM : FORMAT_NEXT,final ? 6 : 162,166,152,54,final ? TR("确认格式化","Format") : TR("继续","Next"));
        return;
    }
    if (a->page==MEASURE) { measurement_menu(a); return; }
    if (a->page==ALBUM) { album_screen(a); return; }
    if (a->page==FACTORY_SETTINGS) { factory_screen(a); return; }
#ifdef UI_NETWORK
    if (a->page==CARD_SHARE) { share_screen(a); return; }
    if (network_page(a->page)) { network_screen(a); return; }
#endif
    if (a->page==LAUNCHER) { launcher(a); return; }
    if (a->page==RESET_CHECK) { reset_screen(a); return; }
    if (settings_page(a->page)) { settings_list(a); return; }
    if (choice_editor(a)) {
        rect(0,0,WIDTH,HEADER_H-1,HEADER);
        rect(0,HEADER_H-1,WIDTH,1,RULE);
        settings_detail(a);
        return;
    }
    page_header(a,a->page==EDIT ? options[a->option] : titles[a->page]);
    switch (a->page) {
        case EDIT: editor(a); break;
        case STORAGE: {
            char size[48];
            snprintf(size,sizeof size,TR("剩余 %u MiB","%u MiB free"),a->free_mb);
            text(160,75,a->busy?TR("处理中","Busy"):a->mounted?size:TR("无卡或未挂载","SD offline"),MUTE);
            cell(a,2,a->busy||a->recording?NONE:REMOUNT,TR("重新检测","Rescan"));
            cell(a,3,a->mounted&&!a->busy?EJECT:NONE,TR("安全弹出","Eject"));
#ifdef UI_NETWORK
            button(a,SHARE_OPEN,4,174,154,58,TR("FTP 传输","FTP"));
#endif
            button(a,a->mounted&&!a->busy&&!a->storage_cmd ? FORMAT_OPEN : NONE,162,174,154,58,TR("格式化 SD 卡","Format SD"));
            break;
        }
        case REVIEW_TOOLS:
            button(a,COMPARE_OPEN,218,1,100,40,TR("两点温差","Delta"));
            cell(a,0,CENTER,TR("中心","Center")); cell(a,1,SPOT,TR("点测","Spot")); cell(a,2,REGION,TR("区域","Area"));
            cell(a,3,EDIT_BASE+PALETTE,TR("配色","Palette")); cell(a,4,EDIT_BASE+RANGE,TR("色标","Scale"));
            cell(a,5,a->busy?NONE:EXPORT,TR("导出 CSV","CSV"));
            break;
        case INFO: device_info(a); break;
        default: text(160,110,TR("未检测到存储卡","No SD card"),MUTE); break;
    }
}

static void side(app_t *a,int index,int id,const char *title)
{
    int top=a->full && a->page==HOME ? 0 : 24;
    int h=HEIGHT-2*top;
    int y=top+index*h/4;
    button(a,id,256,y,64,top+(index+1)*h/4-y,title);
}

static void playback_footer(app_t *a,bool ready)
{
    bool seek=ready && a->duration;
    rect(0,PLAYER_FOOTER_Y,WIDTH,PLAYER_FOOTER_H,BG);
    button(a,seek ? JUMP_BACK : NONE,0,PLAYER_FOOTER_Y,PLAYER_SKIP_W,PLAYER_FOOTER_H,TR("-5 秒","-5 s"));
    button(a,seek ? JUMP_NEXT : NONE,WIDTH-PLAYER_SKIP_W,PLAYER_FOOTER_Y,PLAYER_SKIP_W,PLAYER_FOOTER_H,TR("+5 秒","+5 s"));
    if (seek) area(a,PLAY_SEEK,PLAYER_SKIP_W,PLAYER_FOOTER_Y,WIDTH-2*PLAYER_SKIP_W,PLAYER_FOOTER_H);
    if (a->pressed==PLAY_SEEK) rect(PLAYER_SKIP_W,PLAYER_FOOTER_Y,WIDTH-2*PLAYER_SKIP_W,PLAYER_FOOTER_H,FOCUS);
    char time[40];
    unsigned elapsed=a->play_ms, duration=a->duration;
    snprintf(time,sizeof time,"%u:%02u.%03u / %u:%02u.%03u",elapsed/60000,elapsed/1000%60,elapsed%1000,
             duration/60000,duration/1000%60,duration%1000);
    text(WIDTH/2,PLAYER_FOOTER_Y+11,time,CYAN);
    int y=HEIGHT-10;
    rect(PLAYER_TRACK_X,y,PLAYER_TRACK_W,3,RULE);
    if (a->duration) {
        uint32_t position=a->play_ms<a->duration ? a->play_ms : a->duration;
        int offset=(uint64_t)position*(PLAYER_TRACK_W-1)/a->duration;
        uint16_t color=seek ? MINT : SUB;
        rect(PLAYER_TRACK_X,y,offset+1,3,color);
        rect(PLAYER_TRACK_X+offset-1,y-2,3,7,color);
    }
}

static void player_controls(app_t *a)
{
    static const char *const speeds[PLAYBACK_SPEED_COUNT]={
        [PLAYBACK_NORMAL]=TR("1× 速度","1×"), [PLAYBACK_FAST]=TR("2× 速度","2×"), [PLAYBACK_SLOW]=TR("0.5× 速度","0.5×")
    };
    char title[36];
    snprintf(title,sizeof title,TR("录像 %07u","Clip %07u"),a->current_id);
    page_header(a,title);
    button(a,a->mounted && a->length>1 ? PLAY_SPEED : NONE,226,0,94,HEADER_H,speeds[a->playback_speed]);

    bool ready=app_playback_ready(a);
    int x=PLAYER_RIGHT, w=WIDTH-x, y=PLAYER_TOP, h=PLAYER_BUTTON_H;
    rect(x,y,w,PLAYER_FOOTER_Y-y,BG);
    button(a,a->playing || ready ? PLAY : NONE,x,y,w,h,a->playing ? TR("暂停","Pause") : TR("播放","Play"));
    button(a,ready && a->index ? STEP_BACK : NONE,x,y+h,w,h,TR("上一帧","Prev"));
    button(a,ready && a->index+1<a->length ? STEP_NEXT : NONE,x,y+2*h,w,h,TR("下一帧","Next"));
    button(a,a->playing || a->busy || a->storage_cmd ? NONE : RECHECK,x,y+3*h,w,h,TR("复测","Review"));
    rect(x+4,PLAYER_READOUT_Y,w-8,1,RULE);
    playback_footer(a,ready);
}

static void sidebar(app_t *a,const thermal_t *f)
{
    if (a->recording || a->starting) {
        // A normal recording retains the scale above the only active control.
        if (!a->full) {
            rect(256,24,64,192,BG);
            char limit[20];
            snprintf(limit,sizeof limit,"%d°C",f->high/50); text(288,37,limit,WHITE);
            snprintf(limit,sizeof limit,"%d°C",f->low/50); text(288,149,limit,WHITE);
            for (int j=0;j<88;++j) rect(280,49+j,16,1,palette[(87-j)*255/87]);
        }
        if (a->starting || a->stop_pending) return;
        if (a->full) area(a,TOGGLE,0,0,WIDTH,HEIGHT);
        if (!a->full || a->bar) {
            int y=a->full?178:161;
            area(a,STOP_VIDEO,256,y,64,54);
            rect(258,y+2,60,50,a->pressed==STOP_VIDEO?0xf986:0x9004);
            rect(283,y+10,10,10,WHITE);
            text(288,y+35,TR("停止","Stop"),WHITE);
        }
        return;
    }
    if (a->page==PICK) {
        rect(256,24,64,192,BG);
        bool roi=a->selecting_region;
        bool ready=a->selected>=0 && (!roi || a->second>=0);
        text(288,43,!roi?TR("选点","Pick"):a->selected<0?TR("首角","Start"):ready?TR("预览","View"):TR("对角","End"),CYAN);
        button(a,a->selected>=0?RESELECT:NONE,256,62,64,49,TR("重选","Redo"));
        button(a,ready?OK:NONE,256,112,64,49,TR("确定","OK"));
        button(a,CANCEL_PICK,256,162,64,53,TR("取消","Cancel"));
        if (!roi || !ready) area(a,SELECT,0,24,256,192);
    } else if (a->page==REVIEW) {
        rect(256,24,64,192,BG);
        side(a,0,TOOLS,TR("复测","Review")); side(a,1,EDIT_BASE+PALETTE,TR("配色","Palette"));
        side(a,2,EDIT_BASE+RANGE,TR("色标","Scale")); side(a,3,a->busy?NONE:EXPORT,"CSV");
    } else if (a->bar) {
        area(a,TOGGLE,0,a->full ? 0 : 24,256,a->full ? 240 : 192);
        rect(256,a->full?0:24,64,a->full?240:192,BG);
        side(a,0,FULL,a->full?TR("退出全屏","Exit"):TR("全屏","Full"));
        side(a,1,app_pick_ready(a)?FREEZE:NONE,a->frozen?TR("恢复","Resume"):TR("冻结","Hold"));
        side(a,2,a->mounted&&app_card_slot_free(a)&&app_pick_ready(a)?PHOTO:NONE,TR("拍照","Snap"));
        side(a,3,a->mounted&&app_card_slot_free(a)&&!a->live_missing?RECORD:NONE,TR("录像","Video"));
    } else if (a->full) {
        area(a,TOGGLE,0,0,320,240);
    } else {
        area(a,TOGGLE,256,24,64,192);
        rect(256,24,64,192,a->pressed==TOGGLE ? 0x1927 : BG);
        char buf[20];
        snprintf(buf,sizeof buf,"%d°C",f->high/50);
        text(288,37,buf,WHITE);
        snprintf(buf,sizeof buf,"%d°C",f->low/50);
        text(288,203,buf,WHITE);
        for (int j=0;j<136;++j) rect(280,52+j,16,1,palette[(135-j)*255/135]);
        for (int k=0;k<5;++k) {
            rect(272,52+135*k/4,5,1,MUTE);
            rect(299,52+135*k/4,5,1,MUTE);
        }
    }
}

static int screen_x(int i,int flip,int scale)
{
    return (flip&1 ? 31-i%32 : i%32)*scale+scale/2;
}

static int screen_y(int i,int flip,int scale,int top)
{
    return (flip&2 ? ROWS-1-i/COLS : i/COLS)*scale+scale/2+top;
}

static void box(int x,int y,int w,int h,uint16_t c)
{
    rect(x,y,w,1,c); rect(x,y+h-1,w,1,c);
    rect(x,y,1,h,c); rect(x+w-1,y,1,h,c);
}

static void reading_value(char *buf,size_t n,int t,const char *unit)
{
    if (t==INVALID_TENTHS) snprintf(buf,n,TR("无效","N/A"));
    else snprintf(buf,n,"%s%d.%d%s",t<0?"-":"",abs(t)/10,abs(t)%10,unit);
}

static void value(char *buf,size_t n,int t)
{
    reading_value(buf,n,t,"°C");
}

static void measured_value(char *buf,size_t n,int t,bool overrange)
{
    if (overrange) snprintf(buf,n,TR("超量程","Over"));
    else value(buf,n,t);
}

static void recording_status(app_t *a,int x,int y)
{
    char time[32];
    unsigned t=(a->now-a->started)/1000;
    if (t>=3600) snprintf(time,sizeof time,"%02uh%02u",t/3600,(t/60)%60);
    else snprintf(time,sizeof time,"%02u:%02u",t/60,t%60);
    if (!((a->now-a->started)/500%2)) {
        rect(x,y+2,8,10,0xf986); rect(x-1,y+3,10,8,0xf986);
    }
    text(x+36,y+7,time,WHITE);
}

static void top(app_t *a)
{
    rect(0,0,320,24,BG);
    if (a->reviewing) {
        char id[48];
        snprintf(id,sizeof id,TR("回放  %07u","View  %07u"),a->current_id);
        if (a->page==REVIEW) back_button(a,64,24);
        text(142,12,id,CYAN);
        text(262,12,a->page==PICK?TR("复测选点","Pick spot"):TR("原始数据","Raw"),MUTE);
        return;
    }
    if (a->recording) {
        recording_status(a,10,5);
        if (a->dropped) text(295,12,TR("丢帧","Lost"),AMBER);
    } else {
        if (a->page==HOME && !a->starting && !a->stop_pending && !a->waiting && !a->apply && a->touch) {
            back_button(a,62,24);
            labeled_area(a,OPEN,270,0,50,24,TR("热像设置","Thermal"));
            rect(270,0,50,24,a->pressed==OPEN ? FOCUS : HEADER);
            disk(295,12,6,3,MINT);
            for (int d=-1;d<=1;d+=2) {
                rect(294,11+d*7,3,3,MINT);
                rect(294+d*7,11,3,3,MINT);
                for (int e=-1;e<=1;e+=2) disk(295+d*5,12+e*5,2,-1,MINT);
            }
        }
        int x=a->page==HOME ? 73 : 14;
        if (a->frozen) {
            rect(x-5,6,4,12,AMBER);
            rect(x+2,6,4,12,AMBER);
        } else disk(x,12,4,-1,CYAN);
    }
    battery_label(84,3,a->battery);
    char value[20];
    snprintf(value,sizeof value,"%d",a->hz);
    text_right(186,12,value,WHITE);
    text(199,12,"Hz",MUTE);
    if (a->fps10<0 || a->frozen || a->live_missing) snprintf(value,sizeof value,"—");
    else snprintf(value,sizeof value,"%d.%d",a->fps10/10,a->fps10%10);
    text(226,12,value,CYAN);
    text(255,12,"FPS",MUTE);
}

static void thermal_markers(const app_t *a,const thermal_t *f,int scale,int top,int spot,int corner)
{
    int x=spot<0 ? COLS*scale/2 : screen_x(spot,a->flip,scale);
    int y=spot<0 ? top+ROWS*scale/2 : screen_y(spot,a->flip,scale,top);
    if (a->prefs.markers!=2 && f->peak_index>=0) {
        int px=screen_x(f->peak_index,a->flip,scale)-scale/2;
        int py=screen_y(f->peak_index,a->flip,scale,top)-scale/2;
        box(px,py,scale,scale,0);
        box(px+1,py+1,scale-2,scale-2,AMBER);
    }
    if (a->prefs.markers==1 && f->cold_index>=0) {
        int cx=screen_x(f->cold_index,a->flip,scale),cy=screen_y(f->cold_index,a->flip,scale,top);
        box(cx-3,cy-3,7,7,0);
        box(cx-2,cy-2,5,5,0x75df);
    }
    if (corner>=0 && spot>=0) {
        int x2=screen_x(corner,a->flip,scale), y2=screen_y(corner,a->flip,scale,top);
        int l=(x<x2?x:x2)-scale/2, t=(y<y2?y:y2)-scale/2;
        int w=abs(x-x2)+scale, h=abs(y-y2)+scale;
        box(l,t,w,h,0); box(l+1,t+1,w-2,h-2,CYAN);
    } else for (int d=-1;d<=1;d+=2) {
        int dx=x+(d<0?-10:4),dy=y+(d<0?-10:4);
        rect(dx-1,y-1,9,3,0); rect(x-1,dy-1,3,9,0);
        rect(dx,y,7,1,WHITE); rect(x,dy,1,7,WHITE);
    }
}

static void readings(app_t *a,const thermal_t *f,int scale,int spot,int corner)
{
    bool roi=corner>=0 && spot>=0;
    region_t stats=thermal_region(f,spot,corner);
    int p=roi ? stats.mean : thermal_point(f,spot);
    bool point_clipped=roi ? stats.overrange : thermal_point_overrange(f,spot);
    char buf[24];
    if (scale==10) {
        measured_value(buf,sizeof buf,p,point_clipped);
        if (roi) {
            char lo[24],hi[24];
            value(lo,sizeof lo,stats.lo); measured_value(hi,sizeof hi,stats.hi,stats.overrange);
            rect(3,213,250,23,BG);
            text(44,224,lo,0x75df); text(127,224,buf,CYAN); text(210,224,hi,AMBER);
        } else {
            rect(4,4,74,21,BG);
            text(41,14,buf,WHITE);
        }
        if (a->frozen) { rect(82,4,40,21,BG); text(102,14,TR("冻结","Hold"),AMBER); }
    } else {
        int t[]={roi ? stats.lo : f->cold_index>=0 ? thermal_tenths(f->minimum) : INVALID_TENTHS,
                 p,roi ? stats.hi : f->peak_index>=0 ? thermal_tenths(f->peak) : INVALID_TENTHS};
        const bool clipped[]={false,point_clipped,roi ? stats.overrange : f->overrange_count>0};
        const char *names[]={TR("最低","Min"),roi?TR("平均","Avg"):spot<0?TR("中心","Ctr"):TR("点测","Spot"),TR("最高","Max")};
        const uint16_t colors[]={0x75df,CYAN,AMBER};
        bool player=a->page==PLAYER;
        if (!player) rect(0,216,320,24,BG);
        for (int i=0;i<3;++i) {
            measured_value(buf,sizeof buf,t[i],clipped[i]);
            if (player) {
                int y=PLAYER_READOUT_Y+8+16*i;
                text_left(PLAYER_RIGHT+4,y,names[i],colors[i]);
                text_right(WIDTH-4,y,buf,WHITE);
            } else {
                int left=i*320/3;
                text(left+20,228,names[i],colors[i]);
                text(left+71,228,buf,WHITE);
                if (i) rect(left,221,1,14,0x3228);
            }
        }
    }
}

static void notice_box(app_t *a,int x,int y,int w,int h,int radius,uint16_t bg,uint16_t ink)
{
    if (radius) rounded_rect(x,y,w,h,radius,bg);
    else rect(x,y,w,h,bg);
    text(x+w/2,y+h/2,a->notice,ink);
    a->notice_rect=(screen_rect_t){x,y,x+w,y+h};
}

static void overlay(app_t *a)
{
    if (a->recording && a->page==HOME && a->full) {
        rect(124,4,85,22,BG);
        recording_status(a,132,8);
    }
    if (a->notice && a->page==RESET_CHECK) {
        text(160,213,a->notice,AMBER);
    } else if (a->notice && a->page==LAUNCHER) {
        int w=text_width(a->notice)+24;
        notice_box(a,160-w/2,125,w,26,5,0x10e4,INK);
    } else if (a->notice && a->page!=CARD_SHARE) {
        bool trend=a->page==TEMP_TREND;
        int x=trend ? 64 : a->page==STORAGE ? 38 : 8, y=a->page==STORAGE ? 60 : trend ? 104 : a->page==COMPARE ? COMPARE_BOTTOM-32 : 179;
        int width=trend ? 240 : a->page==COMPARE ? COMPARE_RIGHT-16 : 244;
        notice_box(a,x,y,width,28,0,0x10e4,WHITE);
    }
    if (!a->touch) {
        rect(4,185,196,24,BG);
        text(102,197,TR("触摸离线 正在重试","Touch offline. Retrying"),AMBER);
    }
    if (a->waiting || !a->touch) a->count=0;
}

static const thermal_t *prepare(app_t *a,const thermal_t *f)
{
    static thermal_t image;
    static int last=-1;
    if (last!=a->prefs.color) { last=a->prefs.color; ui_palette(palette,last); }
    image=*f;
    if (a->prefs.range) {
        image.low=a->prefs.low*50;
        image.high=a->prefs.high*50;
    }
    if (a->page!=HOT_MONITOR && a->page!=COMPARE) {
        a->low=image.low/50;
        a->high=image.high/50;
    }
    if (a->prefs.smooth) {
        for (int y=1;y<ROWS-1;++y) for (int x=1;x<COLS-1;++x) {
            int i=y*COLS+x;
            const int16_t *p=f->samples+i;
            image.samples[i]=(4*p[0]+p[-1]+p[1]+p[-COLS]+p[COLS])/8;
        }
    }
    return &image;
}

static void comparison_marker(const app_t *a,int pixel,const char *name,uint16_t color,bool left)
{
    if (pixel<0) return;
    int x=screen_x(pixel,a->flip,COMPACT_HEATMAP_SCALE);
    int y=screen_y(pixel,a->flip,COMPACT_HEATMAP_SCALE,COMPARE_TOP);
    box(x-4,y-4,9,9,BG);
    box(x-3,y-3,7,7,color);
    int width=strlen(name)>1 ? 22 : 14;
    int label_x=x+6;
    if ((left && x-6-width>=0) || label_x+width>COMPARE_RIGHT) label_x=x-6-width;
    int label_y=y-8;
    if (label_y<COMPARE_TOP) label_y=COMPARE_TOP;
    if (label_y+16>COMPARE_BOTTOM) label_y=COMPARE_BOTTOM-16;
    rect(label_x,label_y,width,16,BG);
    text(label_x+width/2,label_y+8,name,color);
}

static void comparison_screen(app_t *a,const thermal_t *f)
{
    bool ready=app_pick_ready(a) && f;
    point_comparison_t comparison=thermal_compare(ready ? f : NULL,a->compare_points);
    rect(0,0,WIDTH,HEIGHT,BG);
    if (ready) {
        const thermal_t *view=prepare(a,f);
        thermal_draw(fb+COMPARE_TOP*WIDTH,WIDTH,view,COMPACT_HEATMAP_SCALE,a->flip,palette,a->prefs.iso);
        if (comparison.pixel[0]==comparison.pixel[1])
            comparison_marker(a,comparison.pixel[0],"AB",MINT,false);
        else {
            comparison_marker(a,comparison.pixel[0],"A",CYAN,true);
            comparison_marker(a,comparison.pixel[1],"B",AMBER,false);
        }
        area(a,SELECT,0,COMPARE_TOP,COMPARE_RIGHT,COMPARE_BOTTOM-COMPARE_TOP);
    } else text(COMPARE_RIGHT/2,120,TR("等待新热帧","Waiting for frame"),SUB);

    page_header(a,TR("两点温差","Delta"));
    if (a->reviewing) text(273,17,a->video ? TR("录像帧","Frame") : TR("照片","Photo"),SUB);
    else button(a,ready ? FREEZE : NONE,226,0,94,HEADER_H,a->frozen ? TR("恢复","Resume") : TR("冻结","Hold"));
    rect(COMPARE_RIGHT,COMPARE_TOP,WIDTH-COMPARE_RIGHT,COMPARE_BOTTOM-COMPARE_TOP,BG);
    rect(COMPARE_RIGHT,COMPARE_TOP,1,COMPARE_BOTTOM-COMPARE_TOP,RULE);

    int center=(COMPARE_RIGHT+WIDTH)/2;
    char value_text[24];
    static const char *const names[]={TR("A 点","A"),TR("B 点","B")};
    static const uint16_t colors[]={CYAN,AMBER};
    for (int i=0;i<2;++i) {
        int y=53+i*54;
        text(center,y,names[i],colors[i]);
        if (comparison.pixel[i]<0) snprintf(value_text,sizeof value_text,TR("待选","Pick"));
        else if (!ready) snprintf(value_text,sizeof value_text,"—");
        else measured_value(value_text,sizeof value_text,comparison.tenths[i],comparison.overrange[i]);
        text(center,y+23,value_text,comparison.tenths[i]!=INVALID_TENTHS || comparison.overrange[i] ? INK : SUB);
        rect(COMPARE_RIGHT+6,y+38,WIDTH-COMPARE_RIGHT-12,1,RULE);
    }
    text(center,163,"B − A",MINT);
    if (comparison.difference==INVALID_TENTHS) snprintf(value_text,sizeof value_text,"—");
    else if (comparison.difference>0) {
        value_text[0]='+';
        value(value_text+1,sizeof value_text-1,comparison.difference);
    } else value(value_text,sizeof value_text,comparison.difference);
    text(center,187,value_text,comparison.difference==INVALID_TENTHS ? SUB : INK);

    rect(0,COMPARE_BOTTOM,WIDTH,HEIGHT-COMPARE_BOTTOM,BG);
    int y=COMPARE_BOTTOM, h=HEIGHT-y;
    button(a,COMPARE_A,4,y,78,h,TR("选 A","Set A"));
    button(a,COMPARE_B,82,y,78,h,TR("选 B","Set B"));
    rect(a->compare_target_b ? 84 : 6,HEIGHT-4,74,2,a->compare_target_b ? AMBER : CYAN);
    button(a,app_comparison_ready(a) ? COMPARE_SWAP : NONE,160,y,78,h,TR("交换","Swap"));
    button(a,ready && app_comparison_export_ready(a) ? COMPARE_EXPORT : NONE,238,y,78,h,TR("导出 CSV","CSV"));
}

static void watch_settings_screen(app_t *a)
{
    rect(0,0,WIDTH,HEIGHT,BG);
    rect(0,0,WIDTH,HEADER_H,HEADER);
    button(a,BACK,0,0,80,HEADER_H,TR("取消","Cancel"));
    text(160,17,TR("高温阈值","High limit"),INK);
    button(a,WATCH_SAVE,240,0,80,HEADER_H,TR("保存","Save"));

    int threshold=a->draft_watch_threshold;
    char number[12];
    snprintf(number,sizeof number,"%d",threshold);
    centered(150,59,number,3,MINT);
    text_left(156+(int)strlen(number)*9,71,"°C",SUB);
    static const int actions[]={WATCH_MINUS_FIVE,LESS,MORE,WATCH_PLUS_FIVE};
    static const char *const labels[]={"-5","-1","+1","+5"};
    for (int i=0;i<4;++i) {
        bool adjustable=i<2 ? threshold>WATCH_MIN_C : threshold<THERMAL_MAX_C;
        button(a,adjustable ? actions[i] : NONE,8+76*i,103,76,47,labels[i]);
    }

    char reading[36];
    measured_value(number,sizeof number,a->watch.ready && a->watch.have_current ?
                   thermal_tenths(a->watch.current) : INVALID_TENTHS,a->watch.ready && a->watch.current_overrange);
    snprintf(reading,sizeof reading,TR("当前最高 %s","Max %s"),number);
    text(160,169,reading,a->watch.ready ? INK : SUB);
    text(160,193,TR("达到阈值持续半秒提醒","Alert after 0.5 s at limit"),SUB);
    text(160,219,a->notice ? a->notice : TR("回落 2°C 持续半秒解除","Clear 2°C below for 0.5 s"),a->notice ? WARN : SUB);
    if (!a->touch || a->watch_save) a->count=0;
}

static void hot_monitor_screen(app_t *a,const thermal_t *f)
{
    enum { SCALE=COMPACT_HEATMAP_SCALE, RIGHT=COLS*SCALE, FOOTER=HEADER_H+ROWS*SCALE };
    const hot_monitor_t *m=&a->watch;
    rect(0,HEADER_H,WIDTH,HEIGHT-HEADER_H,BG);
    if (m->ready && f) {
        const thermal_t *view=prepare(a,f);
        thermal_draw(fb+HEADER_H*WIDTH,WIDTH,view,SCALE,a->flip,palette,a->prefs.iso);
        if (f->peak_index>=0) thermal_markers(a,f,SCALE,HEADER_H,f->peak_index,-1);
        if (m->alerted) box(0,HEADER_H,RIGHT,ROWS*SCALE,0xf986);
    } else text(RIGHT/2,120,TR("等待实时热帧","Waiting for live data"),SUB);

    rect(RIGHT,HEADER_H,WIDTH-RIGHT,ROWS*SCALE,BG);
    rect(RIGHT,HEADER_H,1,ROWS*SCALE,RULE);
    int center=(RIGHT+WIDTH)/2;
    char reading[32];
    text(center,55,TR("当前最高","Max"),SUB);
    measured_value(reading,sizeof reading,m->ready && m->have_current ?
                   thermal_tenths(m->current) : INVALID_TENTHS,m->ready && m->current_overrange);
    text(center,78,reading,m->alerted ? 0xf986 : INK);
    rect(RIGHT+6,95,WIDTH-RIGHT-12,1,RULE);
    text(center,112,TR("本次峰值","Peak"),SUB);
    measured_value(reading,sizeof reading,m->have_peak ? thermal_tenths(m->peak) : INVALID_TENTHS,m->peak_overrange);
    text(center,135,reading,m->have_peak || m->peak_overrange ? AMBER : SUB);

    rect(RIGHT+5,157,WIDTH-RIGHT-10,36,m->alerted ? 0x7804 : FOCUS);
    text(center,175,m->alerted ? TR("温度过高","Too hot") : m->ready ? TR("监测中","Active") : TR("等待热帧","Waiting"),
         m->alerted ? WHITE : m->ready ? MINT : SUB);

    // Paint the header and footer after the markers to clip the image edges.
    rect(0,FOOTER,WIDTH,HEIGHT-FOOTER,BG);
    page_header(a,TR("高温监测","High alert"));
    snprintf(reading,sizeof reading,TR("阈值 %d°C","Limit %d°C"),a->watch_threshold);
    button(a,WATCH_EDIT,8,FOOTER,150,HEIGHT-FOOTER,reading);
    button(a,m->have_peak || m->peak_overrange ? WATCH_RESET : NONE,162,FOOTER,150,HEIGHT-FOOTER,TR("清空峰值","Reset"));
}

enum { PLOT_SPAN=PLOT_BOTTOM-PLOT_TOP, SOUND_FOOTER=193 };

static int plot_y(int db10)
{
    return PLOT_TOP + (db10<=-900 ? PLOT_SPAN : (-db10*PLOT_SPAN+450)/900);
}

// Keep every FFT bin represented, including narrow peaks on wide ranges.
static void column_bins(const sound_t *v,int x,int *lo,int *hi)
{
    int n=sound_end(v), w=sound_right(v)-PLOT_X, i=x-PLOT_X;
    if (n<=w) { *lo=*hi=sound_bin(v,x); return; }
    *lo=i ? ((2*i-1)*n+w-1)/(2*w) : 0;
    *hi=i==w ? n : ((2*i+1)*n+w-1)/(2*w)-1;
}

static int trace_y(const sound_t *v, const int16_t *db, int x)
{
    int width=sound_right(v)-PLOT_X, end=sound_end(v);
    if (end<width && x<sound_right(v)) {
        // Join adjacent samples without changing the cursor's real FFT bin.
        int pos=(x-PLOT_X)*end, k=pos/width, frac=pos%width;
        int left=plot_y(db[k]), right=plot_y(db[k+1]);
        return (left*(width-frac)+right*frac+width/2)/width;
    }
    int lo,hi;
    column_bins(v,x,&lo,&hi);
    int level=db[lo];
    for (int k=lo+1;k<=hi;++k) if (db[k]>level) level=db[k];
    return plot_y(level);
}

static void trace(const sound_t *v, const int16_t *db, uint16_t color)
{
    int prev=PLOT_BOTTOM;
    for (int x=PLOT_X;x<=sound_right(v);++x) {
        int y=trace_y(v,db,x);
        if (x==PLOT_X) prev=y;
        if (color==CYAN) {
            for (int r=y+1;r<=PLOT_BOTTOM;++r)
                if (fb[r*WIDTH+x]==BG) fb[r*WIDTH+x]=0x0146;
        }
        rect(x,y<prev ? y : prev,1,abs(y-prev)+1,color);
        prev=y;
    }
}

static uint16_t waterfall_color(int attenuation)
{
    static const uint16_t colors[]={0xfffe,0xff0b,0xfce3,0x9e89,0x36f6,
                                    0x04d4,0x0330,0x11eb,0x10e6,0x0843};
    if (attenuation>=90) return colors[9];
    int i=attenuation/10, t=attenuation%10;
    int a=colors[i], b=colors[i+1];
    int r=((a>>11)*(10-t)+(b>>11)*t)/10;
    int g=(((a>>5)&63)*(10-t)+((b>>5)&63)*t)/10;
    int blue=((a&31)*(10-t)+(b&31)*t)/10;
    return (r<<11)|(g<<5)|blue;
}

static void waterfall(const sound_t *v)
{
    const levels_t *d=v->data;
    int right=sound_right(v), rows=v->four_seconds ? 40 : 80;
    uint16_t scale[91];
    for (int i=0;i<=90;++i) scale[i]=waterfall_color(i);
    for (int y=PLOT_TOP;y<=PLOT_BOTTOM;++y) {
        int age=(y-PLOT_TOP)*rows/(PLOT_SPAN+1);
        rect(right+5,y,6,1,scale[(y-PLOT_TOP)*90/PLOT_SPAN]);
        if (!d || age>=(int)d->count) continue;
        const uint8_t *row=d->history[(d->head+HISTORY-1-age)%HISTORY];
        for (int x=PLOT_X;x<=right;++x) {
            int lo,hi,db=90;
            column_bins(v,x,&lo,&hi);
            for (int k=lo;k<=hi;++k) if (row[k]<db) db=row[k];
            fb[y*WIDTH+x]=scale[db];
        }
    }
    for (int i=0;i<=3;++i) {
        char b[8];
        snprintf(b,sizeof b,"%d",-30*i);
        centered(306,PLOT_TOP-3+i*PLOT_SPAN/3,b,1,MUTE);
    }
}

static void sound_plot(app_t *a,int bin)
{
    const sound_t *v=&a->sound;
    int right=sound_right(v),w=right-PLOT_X;
    char b[20];
    for (int i=0;i<=4;++i) {
        int x=PLOT_X+i*w/4;
        int hz=(500<<v->span)*i/4;
        snprintf(b,sizeof b,"%d%s",hz,i==4 ? "HZ" : "");
        centered(i==4 ? right-17 : x,PLOT_BOTTOM+8,b,1,MUTE);
        rect(x,PLOT_TOP,1,PLOT_SPAN+1,0x1927);
    }
    int divisions=v->water ? 4 : 3;
    for (int i=0;i<=divisions;++i) {
        int y=PLOT_TOP+i*PLOT_SPAN/divisions;
        if (v->water) snprintf(b,sizeof b,"%dS",-i*(v->four_seconds ? 1 : 2));
        else snprintf(b,sizeof b,"%d",-i*30);
        centered(13,y-3,b,1,MUTE);
        rect(PLOT_X,y,w+1,1,0x1927);
    }
    if (v->water) waterfall(v);
    else if (v->data && v->data->count) {
        trace(v,v->data->live.db10,CYAN);
        if (v->hold) trace(v,v->data->peak.db10,AMBER);
    }
    if (bin>=0) {
        int x=PLOT_X+(bin*w+sound_end(v)/2)/sound_end(v);
        int y=v->water ? PLOT_TOP : plot_y(v->data->live.db10[bin]);
        for (int j=PLOT_TOP;j<PLOT_BOTTOM;j+=5) rect(x,j,1,3,AMBER);
        rect(x-2,y-2,5,5,AMBER);
    }
    int touch_top=PLOT_TOP-5;
    area(a,SOUND_CURSOR,PLOT_X,touch_top,w+1,SOUND_FOOTER-touch_top);
}

static void sound_screen(app_t *a)
{
    const sound_t *v=&a->sound;
    rect(0,0,WIDTH,HEIGHT,BG);
    page_header(a,v->water ? TR("瀑布图","Waterfall") : TR("频谱仪","Spectrum"));
    if (v->error) {
        text_right(306,17,TR("采样异常","Input error"),AMBER);
        text(160,99,v->error,AMBER);
        button(a,SOUND_RETRY,82,143,156,52,TR("重试","Retry"));
        return;
    }
    bool ready=v->data && v->data->count;
    if (v->paused) {
        rect(242,12,3,11,AMBER); rect(248,12,3,11,AMBER);
        text_right(306,17,TR("已暂停","Paused"),AMBER);
    } else {
        disk(246,17,4,-1,ready ? MINT : SUB);
        text_right(306,17,ready ? TR("采样中","Sampling") : TR("启动中","Starting"),ready ? MINT : SUB);
    }
    if (v->choosing) {
        static const char *ranges[]={"0 - 500 Hz","0 - 1 kHz","0 - 2 kHz","0 - 4 kHz","0 - 8 kHz",TR("取消","Cancel")};
        for (int i=0;i<6;++i) {
            int x=4+156*(i%2),y=44+49*(i/2);
            button(a,i==5 ? SOUND_PICK : SOUND_RANGE+i,x,y,156,49,ranges[i]);
            if (i==v->span) rect(x+2,y+2,4,45,CYAN);
        }
        return;
    }
    int bin=ready ? (v->cursor>=0 ? v->cursor : sound_peak(v)) : -1;
    char hz[16]="-- Hz",level[24]="-- dBFS";
    if (bin>=0) {
        int db=-v->data->live.db10[bin];
        snprintf(hz,sizeof hz,"%d Hz",bin_hz(bin));
        snprintf(level,sizeof level,"%s%d.%d dBFS",db ? "-" : "",db/10,db%10);
    }
    text_left(14,49,v->cursor<0 ? TR("主峰","Peak") : TR("游标","Cursor"),SUB);
    text_right(146,49,hz,AMBER);
    rect(160,42,1,14,RULE);
    text_left(174,49,TR("电平","Level"),SUB);
    text_right(306,49,level,CYAN);
    sound_plot(a,bin);
    if (!ready) {
        rect(82,96,156,26,BG);
        text(160,109,v->paused ? TR("已暂停","Paused") : TR("正在切换至麦克风","Starting mic"),MUTE);
    }
    button(a,SOUND_PICK,0,SOUND_FOOTER,77,HEIGHT-SOUND_FOOTER,TR("频段","Band"));
    button(a,SOUND_VIEW,77,SOUND_FOOTER,77,HEIGHT-SOUND_FOOTER,v->water ? TR("频谱图","FFT") : TR("瀑布图","Waterfall"));
    button(a,SOUND_MARK,154,SOUND_FOOTER,87,HEIGHT-SOUND_FOOTER,v->cursor>=0 ? TR("回主峰","Peak") :
           v->water ? (v->four_seconds ? TR("4 秒","4 s") : TR("8 秒","8 s")) : v->hold ? TR("清除峰值","Clear") : TR("峰值保持","Hold"));
    button(a,SOUND_PAUSE,241,SOUND_FOOTER,79,HEIGHT-SOUND_FOOTER,v->paused ? TR("继续","Resume") : TR("暂停","Pause"));
    if (v->cursor>=0 || (v->hold && !v->water)) rect(157,SOUND_FOOTER+2,81,2,AMBER);
    rect(244,SOUND_FOOTER+2,73,2,v->paused ? AMBER : CYAN);
}

static void trend_plot(const trend_t *t,int low,int high,const char *unit,unsigned seconds)
{
    enum { X=64, Y=83, H=74, PITCH=4, SPAN=(TREND_POINTS-1)*PITCH };
    int first=TREND_POINTS-(int)t->count;
    bool valid=low<=high;
    if (valid && high-low<10) {
        low=(low+high)/2-5;
        high=low+10;
    }
    for (int i=0;i<=4;++i) rect(X+i*SPAN/4,Y,1,H+1,RULE);
    for (int i=0;i<=2;++i) {
        int y=Y+i*H/2;
        rect(X,y,SPAN+1,1,RULE);
        if (valid) {
            char s[16];
            reading_value(s,sizeof s,high-(high-low)*i/2,unit);
            text_right(X-7,y,s,SUB);
        }
    }
    char time[20];
    snprintf(time,sizeof time,TR("-%u 秒","-%u s"),seconds);
    text(X,174,time,SUB);
    snprintf(time,sizeof time,TR("-%u 秒","-%u s"),seconds/2);
    text(X+SPAN/2,174,time,SUB);
    text_right(X+SPAN,174,TR("现在","Now"),SUB);
    if (!valid) {
        text(184,120,TR("等待有效读数","Waiting for data"),SUB);
        return;
    }
    int prev=-1;
    for (int i=first;i<TREND_POINTS;++i) {
        int v=t->values[i];
        if (v==INVALID_TENTHS) { prev=-1; continue; }
        int x=X+i*PITCH, y=Y+(high-v)*H/(high-low);
        if (prev<0) rect(x,y,1,1,MINT);
        else {
            int last=prev;
            for (int j=1;j<=PITCH;++j) {
                int next=prev+(y-prev)*j/PITCH;
                rect(x-PITCH+j,next<last?next:last,1,abs(next-last)+1,MINT);
                last=next;
            }
        }
        if (i==TREND_POINTS-1) disk(x,y,3,-1,MINT);
        prev=y;
    }
}

static void trend_screen(app_t *a)
{
    rect(0,0,WIDTH,HEIGHT,BG);
    page_header(a,TR("温度趋势","Trend"));
    static const char *const sources[]={TR("中心","Center"),TR("点测","Spot"),TR("区域平均","Area avg"),TR("全图最高","Max")};
    text_left(16,56,sources[app_trend_source(a)],INK);
    char line[32];
    value(line,sizeof line,a->trend.count ? a->trend.values[TREND_POINTS-1] : INVALID_TENTHS);
    text_right(304,56,line,MINT);
    int low,high;
    bool valid=trend_bounds(&a->trend,&low,&high);
    if (valid) {
        char span[16];
        value(span,sizeof span,high-low);
        snprintf(line,sizeof line,TR("温差 %s","Delta %s"),span);
        text(160,56,line,SUB);
    }
    trend_plot(&a->trend,low,high,"°C",(TREND_POINTS-1)*TREND_INTERVAL_MS/1000);
    button(a,TREND_SOURCE,8,192,142,44,a->trend_peak ? TR("查看当前测温","Reading") : TR("查看全图最高","Max"));
    button(a,TREND_RESET,154,192,68,44,TR("清空","Clear"));
    bool export_ready=valid && a->mounted && !a->busy && !a->storage_cmd;
    button(a,export_ready ? TREND_EXPORT : NONE,226,192,86,44,TR("导出 CSV","CSV"));
}

static void battery_plot(const battery_diag_t *d)
{
    enum { X=61, Y=96, H=112, AXIS=Y+H+19 };
    int lo=INT16_MAX,hi=-1;
    for (int i=BAT_POINTS-d->count;i<BAT_POINTS;i++) {
        int v=d->mv[i];
        if (v>=0 && v<lo) lo=v;
        if (v>hi) hi=v;
    }
    // At least 100 mV on the vertical axis to avoid magnifying ADC noise.
    int base=0,step=50;
    if (hi>=0) {
        base=((lo+hi)/2-50)/10*10;
        if (base>lo-10) base=(lo-10)/10*10;
        if (base<0) base=0;
        if (hi+10>base+100) step=(hi+10-base+19)/20*10;
    }
    for (int i=0;i<=4;i++) rect(X+i*15*BAT_HZ,Y,1,H+1,RULE);
    for (int i=0;i<=2;i++) {
        int y=Y+H-i*H/2, v=base+i*step;
        rect(X,y,BAT_POINTS,1,RULE);
        char s[16];
        snprintf(s,sizeof s,"%d.%02d",v/1000,v/10%100);
        text_right(X-8,y,hi>=0 ? s : "--",SUB);
    }
    text(23,AXIS,"V",SUB);
    text(X,AXIS,"-60s",SUB);
    text(X+30*BAT_HZ,AXIS,"-30s",SUB);
    text(X+60*BAT_HZ,AXIS,TR("现在","Now"),SUB);
    int prev=-1;
    for (int i=BAT_POINTS-d->count;i<BAT_POINTS;i++) {
        int v=d->mv[i];
        if (v<0) { prev=-1; continue; }
        int y=Y+H-((v-base)*H+step)/(2*step);
        if (prev<0) prev=y;
        rect(X+i,y<prev ? y : prev,1,abs(y-prev)+1,MINT);
        if (i==BAT_POINTS-1) disk(X+i,y,3,-1,MINT);
        prev=y;
    }
}

static void battery_screen(app_t *a)
{
    const battery_diag_t *d=a->diag;
    rect(0,0,WIDTH,HEIGHT,BG);
    rect(0,0,WIDTH,35,HEADER);
    rect(0,35,WIDTH,1,RULE);
    back_button(a,80,HEADER_H);
    area(a,DIAG_RESET,240,0,80,36);
    if (a->pressed==DIAG_RESET) rect(240,0,80,35,FOCUS);
    text(160,17,TR("电池诊断","Battery"),INK);
    text_right(304,17,TR("重测","Again"),MINT);

    text(53,50,TR("电池端电压","Battery"),SUB);
    text(160,50,TR("1 秒波动","1 s ripple"),SUB);
    text(267,50,TR("USB 主机","USB host"),SUB);
    rect(106,45,1,33,RULE);
    rect(213,45,1,33,RULE);
    char s[24];
    int mv=d->mv[BAT_POINTS-1];
    snprintf(s,sizeof s,"%d.%03d V",mv/1000,mv%1000);
    centered(53,64,d->continuous ? s : "--",2,d->continuous ? MINT : SUB);
    snprintf(s,sizeof s,"%d",d->ripple);
    bool valid=d->continuous>=BAT_HZ;
    centered(147,64,valid ? s : "--",2,valid ? INK : SUB);
    text_left(150+(valid ? (int)strlen(s) : 2)*6,71,"mV",SUB);
    text(267,71,!d->count ? "--" : d->host ? TR("已连接","Yes") : TR("未检测到","No"),d->host ? MINT : SUB);
    snprintf(s,sizeof s,"IO2 %d mV",d->io2_mv);
    text(160,87,d->io2_valid ? s : "IO2 -- mV",d->io2_valid ? MINT : SUB);
    battery_plot(d);
}

static void draw_screen(app_t *a,const thermal_t *f)
{
    a->count=0;
    a->recover_hz=0;
    if (a->page==TEMP_TREND) {
        trend_screen(a);
        overlay(a);
        return;
    }
    if (a->page==COMPARE) {
        comparison_screen(a,f);
        overlay(a);
        return;
    }
    if (a->page==HOT_MONITOR) {
        hot_monitor_screen(a,f);
        overlay(a);
        return;
    }
    if (a->page==WATCH_SETTINGS) {
        watch_settings_screen(a);
        return;
    }
    if (a->page==PICK && !app_pick_ready(a)) {
        rect(0,0,WIDTH,HEIGHT,BG);
        text(160,85,TR("正在等待新热帧","Waiting for new frame"),AMBER);
        text(160,117,TR("收到热帧后可继续选点","Wait for a frame to pick"),MUTE);
        button(a,CANCEL_PICK,256,162,64,53,TR("取消","Cancel"));
        overlay(a);
        return;
    }
    if (a->page==BATTERY_DIAG) {
        battery_screen(a);
        overlay(a);
        return;
    }
    if (a->page==SPECTRUM) {
        sound_screen(a);
        if (!a->touch) a->count=0;
        return;
    }
    if (a->page==CALIBRATE) {
        calibration_screen(a);
        if (!a->touch || a->cal_save) a->count=0;
        return;
    }
    if (a->page==PREVIEW && a->preview) {
        memcpy(fb,a->preview,WIDTH*HEIGHT*sizeof *fb);
        // Keep the top scale label visible and the original 40 px tap target.
        rect(0,0,WIDTH,24,BG);
        back_button(a,72,24);
        a->hits[0].h=40;
        text(196,12,TR("仅预览 无测温数据","Preview only. No data"),AMBER);
        overlay(a);
        return;
    }
    if (a->page!=HOME && a->page!=PICK && a->page!=REVIEW && a->page!=PLAYER) {
        menu(a);
        if (a->page==FACTORY_SETTINGS && a->touch) return;
        overlay(a);
        return;
    }
    bool player=a->page==PLAYER;
    int scale=player ? PLAYER_SCALE : a->full && a->page==HOME ? 10 : HEATMAP_SCALE;
    int heat_top=player ? PLAYER_TOP : scale==HEATMAP_SCALE ? HEATMAP_TOP : 0;
    int spot=a->page==PICK ? a->selected : a->spot;
    int corner=a->page==PICK ? (a->selecting_region ? a->second : -1) : a->corner;
    const thermal_t *view=prepare(a,f);
    thermal_draw(fb+heat_top*WIDTH,WIDTH,view,scale,a->flip,palette,a->prefs.iso);
    thermal_markers(a,f,scale,heat_top,spot,corner);
    if (player) player_controls(a);
    readings(a,f,scale,spot,corner);
    if (!player) {
        if (scale==HEATMAP_SCALE) top(a);
        sidebar(a,view);
    }
    overlay(a);
    if (scale==10 && f->overrange_count) {
        rect(208,4,48,21,0x7804);
        text(232,14,TR("超量程","Over"),WHITE);
    }
}

void ui_draw(app_t *a,const thermal_t *f)
{
    // Only these screens display the probe's busy state or disable controls
    // for it. Restore those controls when the worker finishes.
    page_t p=a->page;
    a->check_drawn=a->card_check &&
        (p==STORAGE || p==CARD_SHARE || p==FACTORY_SETTINGS || p==REVIEW_TOOLS ||
         p==REVIEW || p==PLAYER || p==COMPARE || p==TEMP_TREND
#ifdef UI_NETWORK
         || p==OTA_CONFIRM
#endif
        );
    a->notice_rect=(screen_rect_t){0};
    draw_screen(a,f);
    bool charge_header=(a->page==HOME && !a->full) || (a->page==PICK && !a->reviewing && app_pick_ready(a));
    draw_charge_prompt(a,charge_header ? 24 : 0);
    if (a->charge.prompt) a->notice_rect=(screen_rect_t){0};
    // The notice can appear and expire between two samples of a held finger.
    if (a->held && notice_covers_contact(a)) a->notice_contact=true;
}

void ui_snapshot(const app_t *a,const thermal_t *f,uint16_t *out)
{
    // Owned by the display task, also when taking a snapshot.
    static app_t copy;
    copy=*a;
    copy.bar=false;
    copy.pressed=NONE;
    copy.notice=NULL;
    copy.page=HOME;
    uint16_t *saved=fb;
    fb=out;
    draw_screen(&copy,f);
    fb=saved;
}
