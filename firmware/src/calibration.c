#include "calibration.h"
#include "screen.h"
#include <stdlib.h>

enum { INSET=32, MAX_OFFSET=24, MAX_SPAN_X=32, MAX_SPAN_Y=24, CORNER_ERROR=14, CENTER_ERROR=10 };
const touch_point_t cal_targets[5]={
    {INSET,INSET}, {WIDTH-1-INSET,INSET},
    {WIDTH-1-INSET,HEIGHT-1-INSET}, {INSET,HEIGHT-1-INSET},
    {WIDTH/2,HEIGHT/2}
};

bool touch_map_valid(const touch_map_t *m)
{
    return abs(m->left)<=MAX_OFFSET && abs(m->right)<=MAX_OFFSET &&
           abs(m->top)<=MAX_OFFSET && abs(m->bottom)<=MAX_OFFSET &&
           abs(m->right-m->left)<=MAX_SPAN_X && abs(m->bottom-m->top)<=MAX_SPAN_Y;
}

static int axis(int raw, int size, int first, int last)
{
    const int span=size-1-2*INSET, measured=span+last-first;
    const int d=(raw-INSET-first)*span;
    int v=INSET+(d+(d>=0 ? measured/2 : -measured/2))/measured;
    return v<0 ? 0 : v>=size ? size-1 : v;
}

touch_point_t touch_correct(const touch_map_t *m, touch_point_t raw)
{
    return (touch_point_t){axis(raw.x,WIDTH,m->left,m->right),
                           axis(raw.y,HEIGHT,m->top,m->bottom)};
}

static int median(int *v,int n)
{
    for (int i=1;i<n;++i) {
        int x=v[i],j=i;
        while (j && v[j-1]>x) { v[j]=v[j-1]; --j; }
        v[j]=x;
    }
    return (v[n/2]+v[(n-1)/2]+1)/2;
}

// A contact may report several positions. Ignore a noisy initial or final
// position without requiring a long press or taking extra I2C samples.
touch_point_t cal_median(const calibration_t *c)
{
    if (!c->samples) return c->down;
    int x[CAL_SAMPLES],y[CAL_SAMPLES];
    for (int i=0;i<c->samples;++i) {
        x[i]=c->contact[i].x;
        y[i]=c->contact[i].y;
    }
    return (touch_point_t){median(x,c->samples),median(y,c->samples)};
}

static int distance2(touch_point_t a,touch_point_t b)
{
    int x=a.x-b.x,y=a.y-b.y;
    return x*x+y*y;
}

static int limit(int v,int bound)
{
    return v>bound ? bound : v < -bound ? -bound : v;
}

// Fit the closest scale and translation inside the existing NVS limits.
// Still check the resulting error at every corner and the independent center.
static void constrain_axis(int16_t *first,int16_t *last,int span)
{
    int delta=*last-*first;
    if (abs(delta)>span) {
        int mid=limit((*first+*last)/2,MAX_OFFSET-span/2);
        int half=delta>0 ? span/2 : -span/2;
        *first=mid-half;
        *last=mid+half;
    } else {
        *first=limit(*first,MAX_OFFSET);
        *last=limit(*last,MAX_OFFSET);
    }
}

static int fit(calibration_t *c)
{
    const touch_point_t *p=c->corners;
    touch_map_t m={
        (p[0].x+p[3].x+1)/2-INSET, (p[1].x+p[2].x+1)/2-(WIDTH-1-INSET),
        (p[0].y+p[1].y+1)/2-INSET, (p[2].y+p[3].y+1)/2-(HEIGHT-1-INSET)
    };
    constrain_axis(&m.left,&m.right,MAX_SPAN_X);
    constrain_axis(&m.top,&m.bottom,MAX_SPAN_Y);
    int worst=-1,score=-1;
    for (int i=0;i<4;++i) {
        int error=distance2(touch_correct(&m,p[i]),cal_targets[i]);
        if (error<=CORNER_ERROR*CORNER_ERROR) continue;
        // Opposite ends of an edge can have the same residual. Prefer the
        // point that deviates most from the common translation in that case.
        int dx=2*(p[i].x-cal_targets[i].x)-m.left-m.right;
        int dy=2*(p[i].y-cal_targets[i].y)-m.top-m.bottom;
        int rank=error*16+dx*dx+dy*dy;
        if (rank>score) { worst=i; score=rank; }
    }
    if (worst<0) c->candidate=m;
    return worst;
}

bool cal_sample(calibration_t *c, touch_point_t raw, bool rotated)
{
    if (c->step<0 || c->step>=CAL_REVIEW) return false;
    touch_point_t target=cal_targets[c->step];
    if (rotated) {
        target.x=WIDTH-1-target.x;
        target.y=HEIGHT-1-target.y;
    }
    if (abs(raw.x-target.x)>CAL_RADIUS || abs(raw.y-target.y)>CAL_RADIUS) return false;
    if (c->step<4) {
        // Store in panel order even if the display has been turned upside down.
        c->corners[(c->step+(rotated ? 2 : 0))%4]=raw;
        if (c->step<3 && !c->retry) {
            ++c->step;
            return true;
        }
        int wrong=fit(c);
        if (wrong>=0) {
            c->step=(wrong+(rotated ? 2 : 0))%4;
            c->retry=true;
            return false;
        }
        c->step=4;
    } else {
        c->center=raw;
        if (distance2(touch_correct(&c->candidate,raw),target)>CENTER_ERROR*CENTER_ERROR) {
            c->retry=true;
            return false;
        }
        c->step=CAL_REVIEW;
    }
    c->retry=false;
    return true;
}
