#include "thermal.h"
#include <limits.h>
#include <string.h>

static bool usable(uint16_t raw)
{
    // Reject out-of-spec readings and the power-up sentinel, never clamp them to a real temperature.
    int value = (int16_t)raw;
    return raw != NO_TEMP && value >= THERMAL_MIN_C * 50 && !raw_overrange(raw);
}

bool thermal_point_overrange(const thermal_t *f,int index)
{
    if (index>=0) return overrange_at(f,index);
    int center=(ROWS/2-1)*COLS+COLS/2-1;
    return overrange_at(f,center) || overrange_at(f,center+1) ||
           overrange_at(f,center+COLS) || overrange_at(f,center+COLS+1);
}

point_comparison_t thermal_compare(const thermal_t *f,const int16_t pixels[2])
{
    point_comparison_t result={.pixel={pixels[0],pixels[1]},.tenths={INVALID_TENTHS,INVALID_TENTHS},
                               .difference=INVALID_TENTHS};
    if (!f) return result;
    for (int i=0;i<2;++i) {
        int pixel=pixels[i];
        result.overrange[i]=overrange_at(f,pixel);
        if (valid_at(f,pixel)) result.tenths[i]=thermal_tenths((int16_t)f->raw[pixel]);
    }
    if (result.tenths[0]!=INVALID_TENTHS && result.tenths[1]!=INVALID_TENTHS)
        result.difference=thermal_tenths((int16_t)f->raw[pixels[1]]-(int16_t)f->raw[pixels[0]]);
    return result;
}

static bool hot_monitor_unavailable(hot_monitor_t *m)
{
    bool changed=m->ready;
    m->ready=m->alerted=m->pending=false;
    return changed;
}

bool hot_monitor_update(hot_monitor_t *m,const thermal_t *frame,uint32_t sequence,uint32_t now,int threshold)
{
    if (!frame || (!valid_at(frame,frame->peak_index) && !frame->overrange_count))
        return hot_monitor_unavailable(m);
    uint32_t age=now-m->received;
    if (m->have_frame && sequence==m->sequence)
        return age>=WATCH_STALE_MS && hot_monitor_unavailable(m);

    if (!m->ready || age>=WATCH_STALE_MS) m->alerted=false;
    if (!m->ready || age>WATCH_MAX_GAP_MS) m->pending=false;
    m->have_frame=m->ready=true;
    m->sequence=sequence;
    m->received=now;
    m->current_overrange=frame->overrange_count>0;
    m->peak_overrange|=m->current_overrange;
    m->have_current=valid_at(frame,frame->peak_index);
    if (m->have_current) {
        m->current=frame->peak;
        if (!m->have_peak || m->current>m->peak) m->peak=m->current;
        m->have_peak=true;
    }

    bool changed_condition=m->alerted ? !m->current_overrange && m->current<=(threshold-WATCH_CLEAR_C)*50
                                      : m->current_overrange || m->current>=threshold*50;
    if (!changed_condition) m->pending=false;
    else if (!m->pending) {
        m->pending=true;
        m->pending_since=now;
    } else if (now-m->pending_since>=WATCH_CONFIRM_MS) {
        m->alerted=!m->alerted;
        m->pending=false;
    }
    return true;
}

static int floor_degree(int v)
{
    return (v - (v<0 ? 49 : 0))/50*50;
}

static void pad_range(int *lo, int *hi)
{
    if (*hi-*lo<300) {
        *lo=(*hi+*lo)/2-150;
        *hi=*lo+300;
    }
}

bool thermal_process(const uint16_t *raw, const uint16_t *defects, thermal_t *out)
{
    bool bad[PIXELS] = {false};
    for (int j = 0; j < MAX_BAD && defects[j] != UINT16_MAX; ++j) {
        unsigned i = defects[j] & 0x7fff;
        if (i >= PIXELS) return false;
        bad[i] = true;
    }
    int lo = INT_MAX, hi = INT_MIN, sum = 0, n = 0;
    out->repaired = 0;
    out->overrange_count = 0;
    out->peak_index = out->cold_index = -1;
    memcpy(out->raw, raw, sizeof(out->raw));
    memset(out->valid, 0, sizeof(out->valid));
    memset(out->overrange, 0, sizeof(out->overrange));
    for (int i = 0; i < PIXELS; ++i) {
        if (!bad[i] && raw_overrange(raw[i])) {
            out->overrange[i/8] |= 1u << (i%8);
            ++out->overrange_count;
            bad[i]=true;
            continue;
        }
        bad[i] |= !usable(raw[i]);
        if (bad[i]) {
            if (++out->repaired > MAX_BAD) return false;
            continue;
        }
        int v = (int16_t)raw[i];
        out->samples[i] = v;
        out->valid[i/8] |= 1u << (i%8);
        if (v < lo) { lo = v; out->cold_index = i; }
        if (v > hi) {
            hi = v;
            out->peak_index = i;
        }
        int x = i % COLS, y = i / COLS;
        if ((x == 15 || x == 16) && (y == 11 || y == 12)) {
            sum += v;
            ++n;
        }
    }
    out->center_tenths = !n || thermal_point_overrange(out,-1) ?
        INVALID_TENTHS : (sum + (sum < 0 ? -1 : 1) * (5 * n / 2)) / (5 * n);
    bool measured=out->peak_index>=0;
    out->minimum = measured ? lo : 0;
    out->peak = measured ? hi : 0;
    // Only original good samples contribute to readings and repairs.
    for (int i = 0; i < PIXELS; ++i) {
        if (!bad[i]) continue;
        if (overrange_at(out,i)) {
            out->samples[i]=measured ? hi : THERMAL_MAX_C*50;
            continue;
        }
        int count = 0, total = 0;
        for (int y = i / COLS - 1; y <= i / COLS + 1; ++y) {
            for (int x = i % COLS - 1; x <= i % COLS + 1; ++x) {
                if (x < 0 || x >= COLS || y < 0 || y >= ROWS) continue;
                int j = y * COLS + x;
                if (!bad[j]) {
                    total += (int16_t)raw[j];
                    ++count;
                }
            }
        }
        if (!count && !out->overrange_count) return false;
        out->samples[i] = count ? total/count : measured ? hi : THERMAL_MAX_C*50;
    }
    if (!measured) {
        out->low=THERMAL_MIN_C*50;
        out->high=THERMAL_MAX_C*50;
        return out->overrange_count>0;
    }
    // Quantize the scale outwards to whole degrees. Limit gain on uniform scenes.
    pad_range(&lo,&hi);
    out->low=floor_degree(lo);
    out->high=-floor_degree(-hi);
    return true;
}

static int median3(int16_t history[2],int sample)
{
    int a=history[0],b=history[1];
    history[0]=b;
    history[1]=sample;
    if (a>b) { int tmp=a; a=b; b=tmp; }
    return sample<a ? a : sample>b ? b : sample;
}

// Mirroring temperatures lets both edges use identical integer hysteresis.
// Keep padding from crossing a degree boundary on noise alone. A confirmed
// real extremum may extend the range without waiting for the extra margin.
static int stable_floor(int last,int target,int measured)
{
    enum { MARGIN=20 }; // 0.40 C, in 0.02 C units
    if (measured<last || target<last-MARGIN) return floor_degree(target);
    if (target>=last+50+MARGIN) return floor_degree(target-MARGIN);
    return last;
}

static bool scene_changed(const thermal_scale_t *s,const thermal_t *f)
{
    // Bypass the two-frame confirmation on a large change in the scene.
    int lo=s->low-50, hi=s->high+50;
    if (f->minimum>=lo && f->peak<=hi) return false;
    int outside=0;
    for (int i=0;i<PIXELS;++i) {
        if (valid_at(f,i) && (f->samples[i]<lo || f->samples[i]>hi) && ++outside>=PIXELS/8)
            return true;
    }
    return false;
}

void thermal_stabilize(thermal_scale_t *s, thermal_t *f)
{
    if (f->peak_index<0) {
        *s=(thermal_scale_t){0};
        return;
    }
    if (s->high<=s->low || scene_changed(s,f)) {
        s->mins[0]=s->mins[1]=f->minimum;
        s->peaks[0]=s->peaks[1]=f->peak;
        s->low=f->low;
        s->high=f->high;
        return;
    }
    int minimum=median3(s->mins,f->minimum), peak=median3(s->peaks,f->peak);
    int lo=minimum,hi=peak;
    pad_range(&lo,&hi);
    f->low=s->low=stable_floor(s->low,lo,minimum);
    f->high=s->high=-stable_floor(-s->high,-hi,-peak);
}

// 8x bilinear display, mapping each raw sample to the center of its 8x8 cell.
uint8_t thermal_color_index(const thermal_t *f, int x, int y)
{
    int u = x * 2 - 7, v = y * 2 - 7;
    if (u < 0) u = 0;
    if (v < 0) v = 0;
    int x0 = u / 16, y0 = v / 16;
    int x1 = x0 < COLS - 1 ? x0 + 1 : x0;
    int y1 = y0 < ROWS - 1 ? y0 + 1 : y0;
    int dx = u % 16, dy = v % 16;
    const int16_t *a = f->samples + y0 * COLS, *b = f->samples + y1 * COLS;
    int top = a[x0] * (16 - dx) + a[x1] * dx;
    int bottom = b[x0] * (16 - dx) + b[x1] * dx;
    int value = (top * (16 - dy) + bottom * dy) / 256;
    int index=(value - f->low) * 255 / (f->high - f->low);
    return index<0 ? 0 : index>255 ? 255 : index;
}

// Precompute both layouts lazily on the display task. Interpolate vertical
// sample pairs once per row, then reuse them across all display columns.
typedef struct { uint8_t a, b, weight; } axis_t;
static void axis(axis_t *map, int count, int scale, bool reverse)
{
    for (int i = 0; i < count * scale; ++i) {
        int u = (reverse ? count*scale-1-i : i)*2 + 1 - scale;
        if (u < 0) u = 0;
        int a = u / (2*scale);
        map[i] = (axis_t){a, a+1 < count ? a+1 : a, u % (2*scale)};
    }
}

void thermal_draw(uint16_t *dst, int stride, const thermal_t *f,
                  int scale, int flip, const uint16_t *palette, int iso)
{
    enum { MAX_SCALE=10 };
    static axis_t xm[COLS*MAX_SCALE], ym[ROWS*MAX_SCALE];
    static int last_scale, last_flip;
    if (scale<1 || scale>MAX_SCALE || stride<COLS*scale || f->high<=f->low) return;
    if (scale != last_scale || flip != last_flip) {
        axis(xm, COLS, scale, flip & 1);
        axis(ym, ROWS, scale, flip & 2);
        last_scale = scale;
        last_flip = flip;
    }
    const int den = 2*scale, range = f->high - f->low;
    uint16_t *origin = dst;
    for (int y = 0; y < ROWS*scale; ++y, dst += stride) {
        const int16_t *a = f->samples + ym[y].a * COLS, *b = f->samples + ym[y].b * COLS;
        int row[COLS];
        for (int i = 0; i < COLS; ++i)
            row[i] = a[i]*den + (b[i]-a[i])*ym[y].weight;
        for (int x = 0; x < COLS*scale; ++x) {
            axis_t u = xm[x];
            int t = (row[u.a]*den + (row[u.b]-row[u.a])*u.weight) / (den*den);
            int index = (t-f->low)*255/range;
            dst[x] = palette[index < 0 ? 0 : index > 255 ? 255 : index];
        }
    }
    // Threshold the actual sensor cells. A smoothed, interpolated or repaired
    // display value is never evidence for (or against) a measured hot spot.
    if (!iso && !f->overrange_count) return;
    for (int i=0;i<PIXELS;++i) {
        bool clipped=overrange_at(f,i);
        if (!clipped && (!iso || !valid_at(f,i) || (int16_t)f->raw[i]<iso*50)) continue;
        int x=i%COLS, y=i/COLS;
        if (flip&1) x=COLS-1-x;
        if (flip&2) y=ROWS-1-y;
        uint16_t *cell=origin+(y*stride+x)*scale;
        for (int row=0;row<scale;++row)
            for (int col=0;col<scale;++col)
                cell[row*stride+col]=clipped ? ((row+col)%4<2 ? 0xf81f : 0x4809) : 0x07ef;
    }
}

region_t thermal_region(const thermal_t *f,int a,int b)
{
    region_t r={.lo=INVALID_TENTHS,.mean=INVALID_TENTHS,.hi=INVALID_TENTHS};
    if ((unsigned)a>=PIXELS || (unsigned)b>=PIXELS) return r;
    int left=a%COLS, right=b%COLS, top=a/COLS, bottom=b/COLS;
    if (left>right) { int t=left; left=right; right=t; }
    if (top>bottom) { int t=top; top=bottom; bottom=t; }
    int total=0, lo=INT_MAX, hi=INT_MIN;
    for (int y=top;y<=bottom;++y) for (int x=left;x<=right;++x) {
        int i=y*COLS+x;
        r.overrange|=overrange_at(f,i);
        if (!valid_at(f,i)) continue;
        int v=(int16_t)f->raw[i];
        total+=v;
        if (v<lo) lo=v;
        if (v>hi) hi=v;
        ++r.count;
    }
    if (r.count) {
        int d=5*r.count;
        r.lo=thermal_tenths(lo);
        r.hi=thermal_tenths(hi);
        r.mean=(total+(total<0?-d/2:d/2))/d;
    }
    return r;
}
